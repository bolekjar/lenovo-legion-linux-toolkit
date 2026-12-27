// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */

#include "SysFsDataProviderOther.h"

#include <functional>
#include <Drivers/SysFsDriverLegionGameZone.h>
#include <Drivers/SysFsDriverLegionEvents.h>
#include <Drivers/SysFsDriverLegionVpc.h>


#include <Other.pb.h>

#include <QStringList>

#include <algorithm>
#include <optional>
#include <stdexcept>


#include <KitLog.h>


namespace LenovoLegionDaemon::Kit {

SysFsDataProviderOther::SysFsDataProviderOther(SysFsDriverManager* sysFsDriverManager) : SysFsDataProvider(sysFsDriverManager,dataType) {}

std::optional<SysFsDriverLegionVpc::Vpc> SysFsDataProviderOther::vpc() const
{
    /*
     * Optional: the ACPI device VPC2004 is not on every model, the other settings work without it
     */
    return m_sysFsDriverManager->find<SysFsDriverLegionVpc>();
}

uint SysFsDataProviderOther::keyboardBacklightHighest(const SysFsDriverLegionLighting::Lighting& lights)
{
    using Backlight = legion::messages::OtherSettings::KeyboardBacklightValue;

    constexpr uint HIGH = Backlight::KEYBOARD_BACKLIGHT_HIGH;

    return std::min(lights.keyboardBacklight().maxLevel().value_or(HIGH),HIGH);
}

std::optional<SysFsDriverLegionLighting::Lighting> SysFsDataProviderOther::lighting() const
{
    return m_sysFsDriverManager->find<SysFsDriverLegionLighting>();
}

std::optional<SysFsDriverLegionOther::Other> SysFsDataProviderOther::other() const
{
    return m_sysFsDriverManager->find<SysFsDriverLegionOther>();
}

namespace {

using legion::messages::OtherSettings;
using Value = OtherSettings::EnableDisableValue;

/*
 * The label of a field of the message for the user (legion.ui.field label of Other.proto, the same as on the Device
 * page), its name without it
 */
QString label(const std::string& name)
{
    const auto* field = OtherSettings::descriptor()->FindFieldByName(name);

    if(field == nullptr || !field->options().HasExtension(legion::ui::field) || field->options().GetExtension(legion::ui::field).label().empty())
    {
        return QString::fromStdString(name);
    }

    return QString::fromStdString(std::string(field->options().GetExtension(legion::ui::field).label()));
}

const google::protobuf::FieldDescriptor* switchField(const std::string& name)
{
    const auto* field = OtherSettings::descriptor()->FindFieldByName(name);

    if(field == nullptr || field->message_type() != Value::descriptor())
    {
        throw std::logic_error(std::string("No switch ").append(name).append(" in OtherSettings"));
    }

    return field;
}

Value* mutableSwitch(OtherSettings& settings,const std::string& name)
{
    return static_cast<Value*>(settings.GetReflection()->MutableMessage(&settings,switchField(name)));
}

// nullptr when the field is not set
const Value* switchValue(const OtherSettings& settings,const std::string& name)
{
    const auto* field = switchField(name);

    return settings.GetReflection()->HasField(settings,field) ? static_cast<const Value*>(&settings.GetReflection()->GetMessage(settings,field))
                                                              : nullptr;
}

/*
 * The switches of a driver in the message: the field of the message, the view of the switch; settable by the
 * firmware (supported, the other mode: writable), the reason for a field without the driver or the switch
 */
template<class View,class Switch>
struct Switches {
    std::vector<std::pair<const char*,const Switch& (View::*)() const>> entries;
    bool (Switch::*settable)() const;
    const char* missing;
};

/*
 * The features of the other mode: offered when the firmware marks them supported and writable (capability bits valid
 * and set)
 */
const Switches<SysFsDriverLegionOther::Other,LegionFirmwareSwitch> OTHER_SWITCHES { {
        { "instant_boot_ac",     &SysFsDriverLegionOther::Other::instantBootAc               },
        { "instant_boot_usb_pd", &SysFsDriverLegionOther::Other::instantBootUsbPowerDelivery },
        { "flip_to_start",       &SysFsDriverLegionOther::Other::flipToStart                 },
        { "over_drive",          &SysFsDriverLegionOther::Other::overDrive                   },
    },
    &LegionFirmwareSwitch::writable,"not supported" };

// The features of the ACPI device VPC2004 (not on every model): an unsupported feature has no current value
const Switches<SysFsDriverLegionVpc::Vpc,SysFsDriverLegionVpc::Vpc::Feature> VPC_SWITCHES { {
        { "conservation_mode", &SysFsDriverLegionVpc::Vpc::conservationMode },
        { "usb_charging",      &SysFsDriverLegionVpc::Vpc::usbCharging      },
        { "fn_lock",           &SysFsDriverLegionVpc::Vpc::fnLock           },
        { "camera_power",      &SysFsDriverLegionVpc::Vpc::cameraPower      },
        { "rapid_charge",      &SysFsDriverLegionVpc::Vpc::rapidCharge      },
    },
    &SysFsDriverLegionVpc::Vpc::Feature::supported,"no VPC driver" };

// The lights of the firmware: the files of a light only when the firmware controls it
const Switches<SysFsDriverLegionLighting::Lighting,SysFsDriverLegionLighting::Lighting::Light> LIGHT_SWITCHES { {
        { "logo_light",  &SysFsDriverLegionLighting::Lighting::logoLight  },
        { "ports_light", &SysFsDriverLegionLighting::Lighting::portsLight },
    },
    &SysFsDriverLegionLighting::Lighting::Light::supported,"not controlled by the firmware" };

template<class View,class Switch>
void readSwitches(const std::optional<View>& view,const Switches<View,Switch>& switches,OtherSettings& settings)
{
    if(!view)
    {
        return;
    }

    for(const auto& [name,member] : switches.entries)
    {
        if(const auto& feature = ((*view).*member)(); feature.exists())
        {
            auto* value = mutableSwitch(settings,name);

            value->set_supported((feature.*switches.settable)());

            if(value->supported())
            {
                value->set_current(feature.enabled());
            }
        }
    }
}

/*
 * The switches of the request written (settable() removed the fields without the driver or support); verify: the
 * labels of the switches the firmware ignored (the kernel verifies the write: it refuses it, -EIO, and marks the switch
 * not supported; reported as ignored, not as a failed write)
 */
template<class View,class Switch>
QStringList writeSwitches(SysFsDataProvider::WriteBatch& batch,const View& view,const Switches<View,Switch>& switches,const OtherSettings& settings,
                  bool verify)
{
    QStringList ignored;

    for(const auto& [name,member] : switches.entries)
    {
        const auto* value = switchValue(settings,name);

        if(value == nullptr || !value->has_current())
        {
            continue;
        }

        const auto&   feature = (view.*member)();
        const QString text    = label(name);

        bool ignoredByFirmware = false;

        if(!batch.run(text,[&] {
               try {
                   feature.setEnabled(value->current());
               }
               catch(const std::exception&)
               {
                   if(!verify || (feature.*switches.settable)())
                   {
                       throw;
                   }

                   ignoredByFirmware = true;
               }
           }))
        {
            continue;
        }

        LOG_D(QString("Setting ").append(text).append(" to: ").append(QString::number(value->current())));

        if(verify && (ignoredByFirmware || !(feature.*switches.settable)()))
        {
            ignored.append(text);
        }
    }

    return ignored;
}

/*
 * The switches of a request checked: without the driver or the switch, or not settable by the firmware, the field is
 * removed (skip: the label with the value, the reason)
 */
template<class View,class Switch,class Skip>
void settableSwitches(const std::optional<View>& view,const Switches<View,Switch>& switches,OtherSettings& settings,const Skip& skip)
{
    for(const auto& [name,member] : switches.entries)
    {
        if(!switchValue(settings,name))
        {
            continue;
        }

        auto* value = mutableSwitch(settings,name);

        value->clear_supported();

        const QString text = label(name).append('=').append(QString::number(value->current()));

        if(!value->has_current())
        {
            settings.GetReflection()->ClearField(&settings,switchField(name));
        }
        else if(!view || !((*view).*member)().exists())
        {
            skip(text,switches.missing);
            settings.GetReflection()->ClearField(&settings,switchField(name));
        }
        else if(!((((*view).*member)()).*switches.settable)())
        {
            skip(text,"not supported");
            settings.GetReflection()->ClearField(&settings,switchField(name));
        }
    }
}

}

QByteArray SysFsDataProviderOther::serializeAndGetData()
{
    legion::messages::OtherSettings     otherSettingsMsg;
    QByteArray                          byteArray;

    LOG_T(__PRETTY_FUNCTION__);


    try {
        const auto gameZone = m_sysFsDriverManager->view<SysFsDriverLegionGameZone>();

        // DisableTouchPad (disable_tp)
        // Note: disable_tp current_value = 1 means touchpad is DISABLED
        otherSettingsMsg.mutable_touch_pad()->set_current(gameZone.disableTouchPad().enabled());
        otherSettingsMsg.mutable_touch_pad()->set_supported(gameZone.disableTouchPad().supported());

        // DisableWinKey (disable_win_key)
        // Note: disable_win_key current_value = 1 means win key is DISABLED
        otherSettingsMsg.mutable_win_key()->set_current(gameZone.disableWinKey().enabled());
        otherSettingsMsg.mutable_win_key()->set_supported(gameZone.disableWinKey().supported());

        // Legion WMI other mode (instant boot, flip to start, overdrive), ACPI device VPC2004, lights of the firmware
        readSwitches(other(),OTHER_SWITCHES,otherSettingsMsg);
        readSwitches(vpc(),VPC_SWITCHES,otherSettingsMsg);
        readSwitches(lighting(),LIGHT_SWITCHES,otherSettingsMsg);

        // The white keyboard backlight: its levels up to the highest one of the firmware (Off, Low, High)
        if(const auto lights = lighting())
        {
            if(const auto& keyboard = lights->keyboardBacklight(); keyboard.exists())
            {
                using Backlight = legion::messages::OtherSettings::KeyboardBacklightValue;

                auto* value = otherSettingsMsg.mutable_keyboard_backlight();

                value->set_supported(keyboard.supported());

                if(value->supported())
                {
                    const uint highest = keyboardBacklightHighest(*lights);

                    for(uint level = Backlight::KEYBOARD_BACKLIGHT_OFF; level <= highest; ++level)
                    {
                        value->add_settable_levels(static_cast<Backlight::Level>(level));
                    }

                    value->set_current(static_cast<Backlight::Level>(std::min(keyboard.level(),highest)));
                }
            }
        }

    } catch(SysFsDriver::exception_T& ex)
    {
        /*
         * Lenovo Legion kernel driver not loaded: an error, not an empty message. The GUI shows the data type as
         * not available (pages grayed, Help system check) and no empty settings are saved over the saved ones.
         */
        if(ex.errcodeInfo().value() == SysFsDriver::ERROR_CODES::DRIVER_NOT_AVAILABLE)
        {
            LOG_D(QString(__PRETTY_FUNCTION__) + "- Driver not available");
        }

        throw;
    }

    byteArray.resize(otherSettingsMsg.ByteSizeLong());
    if(!otherSettingsMsg.SerializeToArray(byteArray.data(),byteArray.size()))
    {
        THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::SERIALIZE_ERROR,"Serialize of data message error !");
    }

    return byteArray;
}

QByteArray SysFsDataProviderOther::deserializeAndSetData(const QByteArray &data)
{
    const auto gameZone = m_sysFsDriverManager->view<SysFsDriverLegionGameZone>();
    legion::messages::OtherSettings     otherSettingsMsg;

    LOG_T(__PRETTY_FUNCTION__);

    if(!otherSettingsMsg.ParseFromArray(data.data(),data.size()))
    {
        THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::INVALID_DATA,"Parse of data message error !");
    }

    settable(otherSettingsMsg,Origin::REQUEST);

    m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionEvents::DRIVER_NAME,true);
    auto cleanup =  qScopeGuard([this] { m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionEvents::DRIVER_NAME,false); });

    /*
     * A feature refused by the firmware does not stop the others
     */
    WriteBatch batch(*this);

    // Set DisableTouchPad if provided
    if(otherSettingsMsg.has_touch_pad() && otherSettingsMsg.touch_pad().has_current()) {
        batch.run(label("touch_pad"),[&] { gameZone.disableTouchPad().setEnabled(otherSettingsMsg.touch_pad().current()); });
        LOG_D(QString("Setting disable touchpad to: ").append(QString::number(otherSettingsMsg.touch_pad().current())));
    }

    // Set DisableWinKey if provided
    if(otherSettingsMsg.has_win_key() && otherSettingsMsg.win_key().has_current()) {
        batch.run(label("win_key"),[&] { gameZone.disableWinKey().setEnabled(otherSettingsMsg.win_key().current()); });
        LOG_D(QString("Setting disable win key to: ").append(QString::number(otherSettingsMsg.win_key().current())));
    }

    // Legion WMI other mode (settable() removed the fields without the driver or support), own uevents blocked
    if(const auto features = other())
    {
        m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionOther::DRIVER_NAME,true);
        auto cleanupOther =  qScopeGuard([this] { m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionOther::DRIVER_NAME,false); });

        writeSwitches(batch,*features,OTHER_SWITCHES,otherSettingsMsg,false);

        m_sysFsDriverManager->processAllUdevEvents(100);
    }

    // Lights of the firmware (settable() removed the fields without the driver or the light), own uevents blocked
    if(const auto lights = lighting())
    {
        m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionLighting::DRIVER_NAME,true);
        auto cleanupLighting =  qScopeGuard([this] { m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionLighting::DRIVER_NAME,false); });

        writeSwitches(batch,*lights,LIGHT_SWITCHES,otherSettingsMsg,false);

        if(otherSettingsMsg.has_keyboard_backlight() && otherSettingsMsg.keyboard_backlight().has_current())
        {
            const auto level = static_cast<quint32>(otherSettingsMsg.keyboard_backlight().current());

            batch.run("keyboard backlight",[&lights,level] { lights->keyboardBacklight().setLevel(level); });
            LOG_D(QString("Setting the keyboard backlight to: ").append(QString::number(level)));
        }

        m_sysFsDriverManager->processAllUdevEvents(100);
    }

    // ACPI device VPC2004 (settable() removed the fields without the driver or support), own uevents blocked
    if(const auto features = vpc())
    {
        m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionVpc::DRIVER_NAME,true);
        auto cleanupVpc =  qScopeGuard([this] { m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionVpc::DRIVER_NAME,false); });

        /*
         * The kernel verifies the write: a write ignored by the firmware (e.g. camera power reported by the firmware but
         * not controlled by it) marks the feature as not supported
         */
        const QStringList ignored = writeSwitches(batch,*features,VPC_SWITCHES,otherSettingsMsg,true);

        m_sysFsDriverManager->processAllUdevEvents(100);

        batch.finish();

        /*
         * The client gets the error (notification in the GUI), it reads the data again and does not show the option
         */
        if(!ignored.isEmpty())
        {
            THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::INVALID_DATA,
                            QString("Not applied\n- ").append(ignored.join(": ignored by the firmware\n- ")).append(": ignored by the firmware")
                            .append("\nThe firmware of this notebook does not support ").append(ignored.size() == 1 ? "it" : "them")
                            .append(", the option is removed.").toStdString());
        }
    }

    m_sysFsDriverManager->processAllUdevEvents(100);

    batch.finish();
    return {};
}

QByteArray SysFsDataProviderOther::settableData(const QByteArray &data, Origin origin)
{
    return settableMessage<legion::messages::OtherSettings>(data,[this,origin](legion::messages::OtherSettings& settings) { settable(settings,origin); });
}

void SysFsDataProviderOther::settable(legion::messages::OtherSettings &settings, Origin origin) const
{
    // supported: asked only for a value to set (it may throw without the attribute)
    auto check = [&](bool has,legion::messages::OtherSettings::EnableDisableValue* value,const std::function<bool()>& supported,const QString& field) {
        if(!has)
        {
            return true;
        }

        value->clear_supported();

        if(!value->has_current())
        {
            return false;
        }

        if(!supported())
        {
            skipField(origin,QString(field).append('=').append(QString::number(value->current())),"not supported");
            return false;
        }

        return true;
    };

    if(settings.has_touch_pad() || settings.has_win_key())
    {
        const auto gameZone = m_sysFsDriverManager->view<SysFsDriverLegionGameZone>();

        if(!check(settings.has_touch_pad(),settings.mutable_touch_pad(),[&] { return gameZone.disableTouchPad().supported(); },label("touch_pad")))
        {
            settings.clear_touch_pad();
        }

        if(!check(settings.has_win_key(),settings.mutable_win_key(),[&] { return gameZone.disableWinKey().supported(); },label("win_key")))
        {
            settings.clear_win_key();
        }
    }

    /*
     * Legion WMI other mode, lights of the firmware, ACPI device VPC2004: without the driver or the switch, or not
     * settable, the field is skipped
     */
    const auto skip = [this,origin](const QString& field,const char* reason) { skipField(origin,field,reason); };

    settableSwitches(other(),OTHER_SWITCHES,settings,skip);
    settableSwitches(lighting(),LIGHT_SWITCHES,settings,skip);

    /*
     * The white keyboard backlight: without the driver or the light the field is skipped, a level over the highest
     * one of the firmware as well
     */
    if(settings.has_keyboard_backlight())
    {
        auto*         value = settings.mutable_keyboard_backlight();
        const auto    lights = lighting();
        const QString field = QString("keyboard backlight=").append(QString::number(value->current()));

        value->clear_supported();
        value->clear_settable_levels();

        if(!value->has_current())
        {
            settings.clear_keyboard_backlight();
        }
        else if(!lights.has_value() || !lights->keyboardBacklight().exists())
        {
            skipField(origin,field,"not controlled by the firmware");
            settings.clear_keyboard_backlight();
        }
        else if(!lights->keyboardBacklight().supported())
        {
            skipField(origin,field,"not supported");
            settings.clear_keyboard_backlight();
        }
        else if(static_cast<uint>(value->current()) > keyboardBacklightHighest(*lights))
        {
            skipField(origin,field,QString("the highest level of the firmware is ").append(QString::number(keyboardBacklightHighest(*lights))));
            settings.clear_keyboard_backlight();
        }
    }

    settableSwitches(vpc(),VPC_SWITCHES,settings,skip);
}

}
