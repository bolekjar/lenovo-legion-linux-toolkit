// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "DBusService.h"

#include "../Authorization.h"
#include "../DaemonSettingsManager.h"
#include "../DataProviderManager.h"
#include "../DesktopPowerProfile.h"
#include "../Modules/ModuleDataProviderAdapter.h"

#include "../LenovoLegion-PrepareBuild/Battery.pb.h"
#include "../LenovoLegion-PrepareBuild/MessageRegistry.pb.h"
#include "../LenovoLegion-PrepareBuild/Other.pb.h"
#include "../LenovoLegion-PrepareBuild/PowerProfile.pb.h"
#include "../LenovoLegion-PrepareBuild/Profiles.pb.h"
#include "../LenovoLegion-PrepareBuild/RGBController.pb.h"

#include "../LenovoLegion-PrepareBuild/UiOptions.pb.h"

#include <Core/LoggerHolder.h>

#include <google/protobuf/descriptor.h>
#include <google/protobuf/dynamic_message.h>
#include <google/protobuf/util/json_util.h>

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusError>
#include <QDBusMessage>
#include <QElapsedTimer>

#include <algorithm>

namespace LenovoLegionDaemon {

namespace {

/*
 * The active profile left by the change of the power mode: POWER_MODE_CHANGED_EXTERNALLY comes EXTERNAL_SETTLE (3 s)
 * after the change of the power mode (ModulePowerProfile)
 */
constexpr std::chrono::milliseconds PROFILE_LEFT_WINDOW{10000};

/*
 * Name of a power profile on D-Bus: the value without its prefix, lower case (POWER_PROFILE_QUIET -> "quiet")
 */
QString powerProfileName(int value)
{
    const auto* descriptor = legion::messages::PowerProfile::Profiles_descriptor()->FindValueByNumber(value);

    return descriptor != nullptr ? QString::fromStdString(std::string(descriptor->name())).remove("POWER_PROFILE_").toLower() : QString("unknown");
}

/*
 * A name of an enum value for the user: without its prefix, the first letter upper case (EFFECT_WAVE -> "Wave")
 */
QString displayName(QString name,const QString& prefix = {})
{
    name = name.remove(prefix).toLower().replace('_',' ');

    if(!name.isEmpty())
    {
        name[0] = name[0].toUpper();
    }

    return name;
}

int powerProfileValue(const QString& name)
{
    const auto* descriptor = legion::messages::PowerProfile::Profiles_descriptor()->FindValueByName(QString("POWER_PROFILE_").append(name.toUpper()).toStdString());

    return descriptor != nullptr ? descriptor->number() : -1;
}

/*
 * A power mode written by the program of the power profiles of the desktop while the daemon follows them
 * (DesktopPowerProfile): refused or set, the daemon sets the mode of the profile itself
 */
bool desktopApiProgram(const QString& writer)
{
    const auto* desktop = DesktopPowerProfile::instance();

    return desktop != nullptr && desktop->enabled() && DesktopPowerProfile::apiProgram(writer);
}

template<class Message>
bool read(DataProviderManager* manager,quint8 dataType,Message& message)
{
    try
    {
        const QByteArray data = manager->getDataProvider(dataType).serializeAndGetData();

        return message.ParseFromArray(data.data(),static_cast<int>(data.size()));
    }
    catch(...)
    {
        return false;
    }
}

/*
 * The message of an exception of the daemon or of a module for the error reply
 */
QString errorText(const std::exception_ptr& error)
{
    try
    {
        std::rethrow_exception(error);
    }
    catch(const bj::framework::exception::Exception& ex)
    {
        const QString text = QString::fromStdString(ex.descriptionInfo().value());
        return text.isEmpty() ? QString("Unknown error") : text;
    }
    catch(const std::exception& ex)
    {
        return QString::fromUtf8(ex.what());
    }
    catch(...)
    {
        return "Unknown error";
    }
}

/*
 * The message of a protobuf status: absl::string_view (protobuf 22 and newer) or StringPiece (3.21)
 */
template<typename Status>
std::string statusText(const Status& status)
{
    return std::string(status.message().data(),status.message().size());
}

}

DBusService::DBusService(DataProviderManager *dataProviderManager, QObject *parent) :
    QObject(parent),
    m_dataProviderManager(dataProviderManager)
{
    new DBusProfilesAdaptor(this);
    new DBusPowerAdaptor(this);
    new DBusNotificationsAdaptor(this);
    new DBusDataAdaptor(this);

    connect(m_dataProviderManager,&DataProviderManager::providerNotification,this,&DBusService::providerNotification);

    // A change by the GUI: the other D-Bus clients see it
    connect(m_dataProviderManager,&DataProviderManager::dataSet,this,[this](quint8 dataType) {
        if(!m_registered)
        {
            return;
        }

        if(dataType == legion::messages::DataType::OTHER)
        {
            m_keyLock = keyLockState();
        }

        const auto* value = legion::messages::DataType_descriptor()->FindValueByNumber(dataType);

        if(value != nullptr && dataTypes().contains(QString::fromStdString(std::string(value->name()))))
        {
            emit dataChanged(QString::fromStdString(std::string(value->name())));
        }
    });
}

DBusService::~DBusService()
{
    if(m_registered)
    {
        QDBusConnection::systemBus().unregisterObject(PATH);
        QDBusConnection::systemBus().unregisterService(SERVICE);
    }
}

bool DBusService::start()
{
    QDBusConnection bus = QDBusConnection::systemBus();

    if(!bus.isConnected())
    {
        LOG_W(QString("D-Bus: the system bus is not available, the daemon runs without D-Bus: ").append(bus.lastError().message()));
        return false;
    }

    if(!bus.registerObject(PATH,this))
    {
        LOG_W(QString("D-Bus: the object ").append(PATH).append(" can not be registered: ").append(bus.lastError().message()));
        return false;
    }

    if(!bus.registerService(SERVICE))
    {
        LOG_W(QString("D-Bus: the name ").append(SERVICE).append(" can not be owned (the policy io.github.bolekjar.LenovoLegion.conf missing?): ")
              .append(bus.lastError().message()));
        bus.unregisterObject(PATH);
        return false;
    }

    m_registered   = true;
    m_onBattery    = onBattery();
    m_lowWattage   = lowWattageAdapter();
    m_powerProfile = powerProfile();
    m_keyLock      = keyLockState();

    m_announcedPowerProfile = m_powerProfile;

    LOG_I(QString("D-Bus: ").append(SERVICE).append(" on the system bus"));
    return true;
}

bool DBusService::authorize(const QString &action)
{
    /*
     * Only a call of D-Bus is authorized (its caller is known), anything else is refused
     */
    if(!calledFromDBus())
    {
        LOG_E("D-Bus: a method was called without the context of a call, refused");
        return false;
    }

    const QDBusReply<uint> uid = connection().interface()->serviceUid(message().service());

    if(uid.isValid() && Authorization::isAuthorized(uid.value()))
    {
        return true;
    }

    LOG_W(QString("D-Bus: ").append(message().member()).append(" of ").append(message().service())
          .append(uid.isValid() ? QString(" (uid %1)").arg(uid.value()) : QString()).append(" refused, not authorized"));

    sendErrorReply(QDBusError::AccessDenied,QString("Only root and the members of the group ").append(Authorization::GROUP).append(" may ").append(action));
    return false;
}

void DBusService::broadcast(legion::messages::Notification_Action action,int dataType)
{
    legion::messages::Notification notification;

    notification.set_action(action);

    if(dataType >= 0)
    {
        notification.set_data_type(static_cast<uint32_t>(dataType));
    }

    broadcast(notification);
}

void DBusService::broadcast(const legion::messages::Notification &notification)
{
    QByteArray payload;

    payload.resize(notification.ByteSizeLong());

    if(notification.SerializeToArray(payload.data(),payload.size()))
    {
        emit m_dataProviderManager->providerNotification(payload);
    }
}

QString DBusService::activeProfile() const
{
    return DaemonSettingsManager::getInstance().activeProfile();
}

QStringList DBusService::profiles() const
{
    QStringList names;

    for(const auto& profile : DaemonSettingsManager::getInstance().profiles())
    {
        names.append(profile.name);
    }

    names.sort(Qt::CaseInsensitive);

    return names;
}

QString DBusService::powerProfile() const
{
    legion::messages::PowerProfile profile;

    if(!read(m_dataProviderManager,legion::messages::DataType::POWER_PROFILE,profile))
    {
        return "unknown";
    }

    // The effective mode (Custom shown as Custom also on the older firmware), as the GUI shows it
    return powerProfileName(profile.has_thermal_mode() ? profile.thermal_mode() : profile.current_value());
}

QStringList DBusService::supportedPowerProfiles() const
{
    legion::messages::PowerProfile profile;
    QStringList                    names;

    if(read(m_dataProviderManager,legion::messages::DataType::POWER_PROFILE,profile))
    {
        for(const auto value : profile.supported_profiles())
        {
            names.append(powerProfileName(value));
        }
    }

    return names;
}

int DBusService::keyLockState() const
{
    legion::messages::OtherSettings other;

    if(!read(m_dataProviderManager,legion::messages::DataType::OTHER,other))
    {
        return -1;
    }

    return (other.win_key().current()   ? legion::messages::Notification::WINDOWS_KEY  : 0) |
           (other.touch_pad().current() ? legion::messages::Notification::TOUCHPAD_KEY : 0);
}

bool DBusService::onBattery() const
{
    legion::messages::Battery battery;

    return read(m_dataProviderManager,legion::messages::DataType::BATTERY,battery) && battery.supported() && !battery.ac_online();
}

bool DBusService::lowWattageAdapter() const
{
    legion::messages::Battery battery;

    return read(m_dataProviderManager,legion::messages::DataType::BATTERY,battery) &&
           battery.power_adapter() == legion::messages::Battery::POWER_ADAPTER_CONNECTED_LOW_WATTAGE;
}

void DBusService::keyEvent(const legion::messages::Notification &notification)
{
    using legion::messages::Notification;

    switch(notification.action())
    {
    case Notification::THERMAL_MODE_CHANGE:
    {
        /*
         * Told when Fn+Q or the firmware (e.g. the power adapter) changed it (ModulePowerProfile by the writer of the
         * kernel module); also the event again after a resume (the same mode: nothing). The writes of the daemon are not
         * told (a client, a profile, the saved settings: the load of the profile is told), the ones of another program
         * by POWER_MODE_CHANGED_EXTERNALLY. An older kernel module (the source unknown): not told while the daemon
         * applies a profile or the saved settings
         */
        const QString profile = powerProfile();
        const bool    changed = profile != m_powerProfile;
        const auto    source  = notification.power_mode_source();
        const bool    byKeys  = source == Notification::POWER_MODE_SOURCE_KEYS_OR_FIRMWARE ||
                                (source == Notification::POWER_MODE_SOURCE_UNKNOWN && !DaemonSettingsManager::getInstance().applying());

        m_powerProfile = profile;

        if(changed && profile != "unknown" && byKeys)
        {
            emit userEvent("power-mode","info","Power mode",displayName(profile));
        }
        break;
    }
    case Notification::POWER_MODE_CHANGED_EXTERNALLY:
    {
        /*
         * Another program set the power mode: told with the previous one offered again (a category of its own: the user
         * may switch off the short events of Fn+Q and still want this one). The active profile which the change left
         * is offered first: the mode alone does not bring the rest of the profile back
         */
        const QString current  = powerProfileName(static_cast<int>(notification.power_mode()));
        const QString previous = powerProfileName(static_cast<int>(notification.previous_power_mode()));
        const QString profile  = DaemonSettingsManager::getInstance().profileLeftByPowerMode(PROFILE_LEFT_WINDOW);

        m_powerProfile = powerProfile();

        const QString writer = QString::fromStdString(notification.power_mode_writer());

        // The program of the power profiles of the desktop followed by the daemon: expected, not told
        if(desktopApiProgram(writer))
        {
            break;
        }

        QString     text = writer.isEmpty() ? QString("%1 (was %2): not by Lenovo Legion Linux Toolkit or Fn+Q").arg(displayName(current),displayName(previous)) :
                                              QString("%1 (was %2): set by %3").arg(displayName(current),displayName(previous),writer);
        QStringList actions;

        if(!profile.isEmpty())
        {
            text.append(QString(", profile %1 left").arg(profile));
            actions << QString("profile:").append(profile) << QString("Load %1 again").arg(profile);
        }

        actions << QString("power-profile:").append(previous) << QString("Set %1 again").arg(displayName(previous));

        emit userEventAction("power-mode-external","warning","Power mode changed by another program",text,actions);
        break;
    }
    case Notification::PROFILE_SETTINGS_RESTORED:
    case Notification::PROFILE_NOT_KEPT:
    {
        /*
         * A profile which keeps its settings: settings changed by another program set back (told once per settings and
         * run of the daemon), or left when they are changed again and again
         */
        const QString profile = QString::fromStdString(notification.profile());
        const QString what    = QString::fromStdString(notification.reason());
        QStringList   programs;

        for(const auto& program : notification.programs())
        {
            programs << QString::fromStdString(program);
        }

        // The programs found by the check of the power configuration: the probable writers
        const QString who = programs.isEmpty() ? QString("Another program") : QString("Another program (probably %1)").arg(programs.join(", "));

        if(notification.action() == Notification::PROFILE_SETTINGS_RESTORED)
        {
            emit userEvent("power-mode-external","info",QString("Profile %1: settings restored").arg(profile),
                           QString("%1 changed %2, set back to the profile").arg(who,what));
        }
        else
        {
            emit userEvent("power-mode-external","warning",QString("Profile %1 not kept").arg(profile),
                           QString("%1 changes %2 again and again: the profile is not kept any more. "
                                   "See CPU Power, Power Configuration").arg(who,what));
        }
        break;
    }
    case Notification::POWER_MODE_REFUSED:
    {
        /*
         * Another program was refused to set the power mode (exclusive control of the daemon), told once per program
         * (ModulePowerProfile)
         */
        const QString mode    = powerProfileName(static_cast<int>(notification.power_mode()));
        const QString program = QString::fromStdString(notification.power_mode_writer());

        // Told once per program; the program of the power profiles of the desktop: the daemon sets the mode itself
        if(notification.power_mode_told() || desktopApiProgram(program))
        {
            break;
        }

        emit userEvent("power-mode-external","info","Power mode change refused",
                       QString("%1 tried to set %2: Lenovo Legion Linux Toolkit controls the power mode "
                               "(Settings, Daemon, Exclusive power mode control)").arg(program.isEmpty() ? QString("A program") : program,displayName(mode)));
        break;
    }
    case Notification::KEYBOARD_FOUR_ZONE_CHANGED:
    {
        legion::messages::Keyboard4Zone keyboard;

        if(read(m_dataProviderManager,legion::messages::DataType::KEYBOARD_FOUR_ZONE,keyboard))
        {
            const uint32_t active = keyboard.active_preset();

            emit userEvent("keyboard","info","Keyboard lighting",active == 0 || static_cast<int>(active) > keyboard.presets_size()
                       ? QString("Off")
                       : QString("Preset %1 (%2)").arg(active).arg(displayName(QString::fromStdString(std::string(
                             legion::messages::Keyboard4Zone::Effect_Name(keyboard.presets(static_cast<int>(active) - 1).effect()))),"EFFECT_")));
        }
        break;
    }
    case Notification::KEYLOCK_STATUS_CHANGE:
    {
        /*
         * The keys disabled now: the ones which changed
         */
        const int disabled = static_cast<int>(notification.key_lock_key());
        const int changed  = m_keyLock < 0 ? 0 : (disabled ^ m_keyLock);

        m_keyLock = disabled;

        if(changed & Notification::TOUCHPAD_KEY)
        {
            emit userEvent("key-lock","info","Touchpad",(disabled & Notification::TOUCHPAD_KEY) ? "Off" : "On");
        }

        if(changed & Notification::WINDOWS_KEY)
        {
            emit userEvent("key-lock","info","Windows key",(disabled & Notification::WINDOWS_KEY) ? "Disabled" : "Enabled");
        }
        break;
    }
    case Notification::SPECIAL_KEY_PRESSED:
        switch(notification.special_key())
        {
        case Notification::CAMERAON:             emit userEvent("camera","info","Camera","On");                       break;
        case Notification::CAMERAOFF:            emit userEvent("camera","info","Camera","Off");                      break;
        case Notification::FNLOCKON:             emit userEvent("fn-lock","info","Fn lock","On");                     break;
        case Notification::FNLOCKOFF:            emit userEvent("fn-lock","info","Fn lock","Off");                    break;
        case Notification::LOGOBACKLIGHTON:      emit userEvent("logo","info","Logo light","On");                     break;
        case Notification::LOGOBACKLIGHTOFF:     emit userEvent("logo","info","Logo light","Off");                    break;
        case Notification::SPECTRUMBACKLIGHTOFF: emit userEvent("keyboard","info","Keyboard backlight","Off");        break;
        case Notification::SPECTRUMBACKLIGHT1:   emit userEvent("keyboard","info","Keyboard backlight","Brightness 1"); break;
        case Notification::SPECTRUMBACKLIGHT2:   emit userEvent("keyboard","info","Keyboard backlight","Brightness 2"); break;
        case Notification::SPECTRUMBACKLIGHT3:   emit userEvent("keyboard","info","Keyboard backlight","Brightness 3"); break;
        case Notification::SPECTRUMPRESET1:      emit userEvent("keyboard","info","Keyboard lighting","Preset 1");    break;
        case Notification::SPECTRUMPRESET2:      emit userEvent("keyboard","info","Keyboard lighting","Preset 2");    break;
        case Notification::SPECTRUMPRESET3:      emit userEvent("keyboard","info","Keyboard lighting","Preset 3");    break;
        case Notification::SPECTRUMPRESET4:      emit userEvent("keyboard","info","Keyboard lighting","Preset 4");    break;
        case Notification::SPECTRUMPRESET5:      emit userEvent("keyboard","info","Keyboard lighting","Preset 5");    break;
        case Notification::SPECTRUMPRESET6:      emit userEvent("keyboard","info","Keyboard lighting","Preset 6");    break;
        case Notification::WHITEBACKLIGHTOFF:    emit userEvent("keyboard","info","Keyboard backlight","Off");        break;
        case Notification::WHITEBACKLIGHT1:      emit userEvent("keyboard","info","Keyboard backlight","Low");        break;
        case Notification::WHITEBACKLIGHT2:      emit userEvent("keyboard","info","Keyboard backlight","High");       break;
        default:                                                                                                  break;
        }
        break;
    default:
        break;
    }
}

void DBusService::providerNotification(const QByteArray &payload)
{
    legion::messages::Notification notification;

    if(!m_registered || !notification.ParseFromArray(payload.data(),payload.size()))
    {
        return;
    }

    announceChanged(notification);

    const QString profile = QString::fromStdString(std::string(notification.profile()));

    switch(notification.action())
    {
    case legion::messages::Notification::DATA_CHANGED:
    case legion::messages::Notification::PROFILE_LOADED:
    case legion::messages::Notification::PROFILE_LOADED_AUTOMATICALLY:
        m_keyLock = keyLockState();
        break;
    default:
        break;
    }

    keyEvent(notification);

    switch(notification.action())
    {
    case legion::messages::Notification::PROFILE_LOADED_AUTOMATICALLY:
    {
        const QString     reason  = QString::fromStdString(std::string(notification.reason()));
        const QStringList skipped = DaemonSettingsManager::getInstance().lastSkipped(profile);
        const QString     kind    = skipped.isEmpty() ? "info" : "warning";

        emit profileLoaded(profile,reason,skipped);
        emit notify(kind,QString("Profile ").append(profile),QString("Loaded: ").append(reason));
        emit userEvent("profile",kind,QString("Profile ").append(profile),QString("Loaded: ").append(reason));
        break;
    }
    case legion::messages::Notification::PROFILE_LOADED:
        emit profileLoaded(profile,"loaded by a client",DaemonSettingsManager::getInstance().lastSkipped(profile));
        break;
    case legion::messages::Notification::PROFILE_ACTIVE_CHANGED:
        emit activeProfileChanged(activeProfile());
        propertiesChanged(INTERFACE_PROFILES,{ { "ActiveProfile", activeProfile() } });
        break;
    case legion::messages::Notification::PROFILES_CHANGED:
        propertiesChanged(INTERFACE_PROFILES,{ { "Profiles", profiles() } });
        break;
    case legion::messages::Notification::THERMAL_MODE_CHANGE:
    {
        // Only a change: a set by D-Bus is told by its broadcast and by the event of the firmware which follows
        if(const QString current = powerProfile(); current != m_announcedPowerProfile)
        {
            m_announcedPowerProfile = current;

            emit powerProfileChanged(current);
            propertiesChanged(INTERFACE_POWER,{ { "PowerProfile", current } });
        }
        break;
    }
    case legion::messages::Notification::POWER_SUPPLY_BATTERY0_CHANGE:
    case legion::messages::Notification::POWER_ADAPTER_LOW_WATTAGE:
    {
        const bool battery    = onBattery();
        const bool lowWattage = lowWattageAdapter();

        QVariantMap changed;

        if(battery != m_onBattery)
        {
            changed.insert("OnBattery",battery);
        }

        if(lowWattage != m_lowWattage)
        {
            changed.insert("LowWattageAdapter",lowWattage);
        }

        if(notification.action() == legion::messages::Notification::POWER_ADAPTER_LOW_WATTAGE)
        {
            emit notify("warning","Low wattage power adapter","The performance of the notebook is limited");
            emit userEvent("adapter","warning","Low wattage power adapter","The performance of the notebook is limited");
        }
        else if(battery != m_onBattery)
        {
            emit userEvent("charger","info","Power adapter",battery ? "Disconnected, on battery" : "Connected");
        }

        m_onBattery  = battery;
        m_lowWattage = lowWattage;

        if(!changed.isEmpty())
        {
            propertiesChanged(INTERFACE_POWER,changed);
        }
        break;
    }
    default:
        break;
    }
}

QStringList DBusService::dataTypes() const
{
    static const QStringList EXCLUDED = { "DIAGNOSTICS", "PROFILES", "AUTOMATION" };

    QStringList types;

    m_dataProviderManager->forEachDataProviderDo([&types](DataProvider& provider) {
        const auto* value = legion::messages::DataType_descriptor()->FindValueByNumber(provider.m_dataType);

        if(value == nullptr || value->options().GetExtension(legion::ui::message).empty())
        {
            return;
        }

        const QString name = QString::fromStdString(std::string(value->name()));

        if(!EXCLUDED.contains(name))
        {
            types.append(name);
        }
    });

    types.sort();

    return types;
}

namespace {

/*
 * The data provider and the message type of a data type offered by ...Data
 */
std::pair<DataProvider*,const google::protobuf::Descriptor*> dataOf(DataProviderManager* manager,const QStringList& offered,const QString& type)
{
    const auto* value = legion::messages::DataType_descriptor()->FindValueByName(type.toStdString());

    if(value == nullptr || !offered.contains(type))
    {
        throw std::runtime_error(QString("Unknown data type ").append(type).append(", see the property DataTypes").toStdString());
    }

    const auto* descriptor = google::protobuf::DescriptorPool::generated_pool()->FindMessageTypeByName(value->options().GetExtension(legion::ui::message));

    if(descriptor == nullptr)
    {
        throw std::runtime_error(QString("Data type ").append(type).append(" has no message").toStdString());
    }

    return { &manager->getDataProvider(static_cast<quint8>(value->number())), descriptor };
}

}

QString DBusService::getJson(const QString &type,const QString &request) const
{
    const auto [provider,descriptor] = dataOf(m_dataProviderManager,dataTypes(),type);

    QByteArray data;

    if(request.trimmed().isEmpty())
    {
        data = provider->serializeAndGetData();
    }
    else
    {
        /*
         * The request message of the data type (legion.ui.request), from JSON
         */
        const auto* value       = legion::messages::DataType_descriptor()->FindValueByName(type.toStdString());
        const auto* requestType = google::protobuf::DescriptorPool::generated_pool()->FindMessageTypeByName(value->options().GetExtension(legion::ui::request));

        if(requestType == nullptr)
        {
            throw std::runtime_error(QString("Data type ").append(type).append(" takes no request, use Get").toStdString());
        }

        std::unique_ptr<google::protobuf::Message> message(google::protobuf::MessageFactory::generated_factory()->GetPrototype(requestType)->New());

        if(const auto status = google::protobuf::util::JsonStringToMessage(request.toStdString(),message.get()); !status.ok())
        {
            throw std::runtime_error(std::string("Invalid JSON of the request of ").append(type.toStdString()).append(": ").append(statusText(status)));
        }

        data = provider->serializeAndGetData(QByteArray::fromStdString(message->SerializeAsString()));
    }

    std::unique_ptr<google::protobuf::Message> message(google::protobuf::MessageFactory::generated_factory()->GetPrototype(descriptor)->New());

    if(!message->ParseFromArray(data.data(),static_cast<int>(data.size())))
    {
        throw std::runtime_error("The data can not be read");
    }

    google::protobuf::util::JsonPrintOptions options;

    options.preserve_proto_field_names = true;

    std::string json;

    if(const auto status = google::protobuf::util::MessageToJsonString(*message,&json,options); !status.ok())
    {
        throw std::runtime_error(statusText(status));
    }

    return QString::fromStdString(json);
}

void DBusService::setJson(const QString &type, const QString &json)
{
    auto [provider,descriptor] = dataOf(m_dataProviderManager,dataTypes(),type);

    /*
     * A data type with a command message is set by it, the same as the GUI (RGB_CONTROLLER: RGBControllerSetRequest,
     * another message than the one Get returns)
     */
    if(const auto* value = legion::messages::DataType_descriptor()->FindValueByName(type.toStdString()); value != nullptr)
    {
        if(const std::string command = value->options().GetExtension(legion::ui::command); !command.empty())
        {
            if(const auto* commandType = google::protobuf::DescriptorPool::generated_pool()->FindMessageTypeByName(command))
            {
                descriptor = commandType;
            }
        }
    }

    std::unique_ptr<google::protobuf::Message> message(google::protobuf::MessageFactory::generated_factory()->GetPrototype(descriptor)->New());

    if(const auto status = google::protobuf::util::JsonStringToMessage(json.toStdString(),message.get()); !status.ok())
    {
        throw std::runtime_error(std::string("Invalid JSON for ").append(type.toStdString()).append(": ").append(statusText(status)));
    }

    LOG_I(QString("D-Bus: set ").append(type).append(' ').append(json.left(200)));

    /*
     * The power limits and the fan curve only in the Custom mode (the same as the saved settings and profiles)
     */
    if(auto* module = dynamic_cast<ModuleDataProviderAdapter*>(provider))
    {
        if(const QString refused = DaemonSettingsManager::customOnlyRefused(m_dataProviderManager,*module); !refused.isEmpty())
        {
            throw std::runtime_error(refused.toStdString());
        }
    }

    /*
     * The same as a request of the GUI: the module checks the values; the active profile is checked, the clients read
     * the type again. The values the module skipped are the error of the reply (the other ones are set).
     */
    QElapsedTimer timer;

    timer.start();

    const QStringList skipped = DaemonSettingsManager::getInstance().collectSkipped([&] {
        provider->deserializeAndSetData(QByteArray::fromStdString(message->SerializeAsString()));
    });

    const qint64 setMs = timer.restart();

    if(auto* module = dynamic_cast<ModuleDataProviderAdapter*>(provider))
    {
        DaemonSettingsManager::getInstance().moduleChanged(m_dataProviderManager,*module);

        DaemonSettingsManager::getInstance().clientSet(provider->m_dataType);
    }

    broadcast(legion::messages::Notification::DATA_CHANGED,provider->m_dataType);

    LOG_D(QString("D-Bus: set %1: %2 ms (set %3 ms, active profile and clients %4 ms)").arg(type).arg(setMs + timer.elapsed()).arg(setMs).arg(timer.elapsed()));

    if(!skipped.isEmpty())
    {
        LOG_W(QString("D-Bus: set ").append(type).append(": not applied ").append(skipped.join("; ")));

        throw std::runtime_error(QString("Not applied (the other values are set): ").append(skipped.join("; ")).toStdString());
    }
}

void DBusService::announceChanged(const legion::messages::Notification &notification)
{
    const QStringList offered = dataTypes();
    QStringList       types;

    if(notification.action() == legion::messages::Notification::DATA_CHANGED)
    {
        const auto* value = legion::messages::DataType_descriptor()->FindValueByNumber(static_cast<int>(notification.data_type()));

        if(value != nullptr)
        {
            types.append(QString::fromStdString(std::string(value->name())));
        }
    }
    else
    {
        const auto* action = legion::messages::Notification::Action_descriptor()->FindValueByNumber(notification.action());
        const QString reload = action != nullptr ? QString::fromStdString(action->options().GetExtension(legion::ui::reload)) : QString();

        // Without the annotation the clients read everything (e.g. a profile loaded)
        types = reload.isEmpty() ? offered : reload.split(',',Qt::SkipEmptyParts);
    }

    for(const QString& type : std::as_const(types))
    {
        if(offered.contains(type.trimmed()))
        {
            emit dataChanged(type.trimmed());
        }
    }
}

void DBusService::propertiesChanged(const QString &interface, const QVariantMap &properties)
{
    QDBusMessage signal = QDBusMessage::createSignal(PATH,"org.freedesktop.DBus.Properties","PropertiesChanged");

    signal << interface << properties << QStringList();

    QDBusConnection::systemBus().send(signal);
}


/*
 * Profiles
 */
DBusProfilesAdaptor::DBusProfilesAdaptor(DBusService *service) :
    QDBusAbstractAdaptor(service),
    m_service(service)
{
    setAutoRelaySignals(false);

    connect(service,&DBusService::profileLoaded,this,&DBusProfilesAdaptor::ProfileLoaded);
    connect(service,&DBusService::activeProfileChanged,this,&DBusProfilesAdaptor::ActiveProfileChanged);
}

QString DBusProfilesAdaptor::activeProfile() const
{
    return m_service->activeProfile();
}

QStringList DBusProfilesAdaptor::profiles() const
{
    return m_service->profiles();
}

void DBusProfilesAdaptor::Load(const QString &name)
{
    if(!m_service->authorize())
    {
        return;
    }

    LOG_I(QString("D-Bus: loading profile \"").append(name).append('"'));

    /*
     * The same request as the one of the socket (DataProviderProfiles): it sends PROFILE_LOADED, the GUI reads the
     * data again
     */
    legion::messages::ProfileCommand command;

    command.set_action(legion::messages::ProfileCommand::LOAD);
    command.set_name(name.toStdString());

    try
    {
        const std::string data = command.SerializeAsString();

        m_service->dataProviderManager()->getDataProvider(legion::messages::DataType::PROFILES).deserializeAndSetData(QByteArray::fromStdString(data));
    }
    catch(...)
    {
        m_service->sendErrorReply(QDBusError::Failed,errorText(std::current_exception()));
    }
}

void DBusProfilesAdaptor::Save(const QString &name, const QString &description)
{
    if(!m_service->authorize())
    {
        return;
    }

    LOG_I(QString("D-Bus: saving profile \"").append(name).append('"'));

    legion::messages::ProfileCommand command;

    command.set_action(legion::messages::ProfileCommand::SAVE);
    command.set_name(name.toStdString());
    command.set_description(description.toStdString());

    try
    {
        const std::string data = command.SerializeAsString();

        m_service->dataProviderManager()->getDataProvider(legion::messages::DataType::PROFILES).deserializeAndSetData(QByteArray::fromStdString(data));
    }
    catch(...)
    {
        m_service->sendErrorReply(QDBusError::Failed,errorText(std::current_exception()));
    }
}

void DBusProfilesAdaptor::Delete(const QString &name)
{
    if(!m_service->authorize())
    {
        return;
    }

    if(!m_service->profiles().contains(name))
    {
        m_service->sendErrorReply(QDBusError::InvalidArgs,QString("Profile \"").append(name).append("\" does not exist"));
        return;
    }

    LOG_I(QString("D-Bus: deleting profile \"").append(name).append('"'));

    legion::messages::ProfileCommand command;

    command.set_action(legion::messages::ProfileCommand::DELETE);
    command.set_name(name.toStdString());

    try
    {
        const std::string data = command.SerializeAsString();

        m_service->dataProviderManager()->getDataProvider(legion::messages::DataType::PROFILES).deserializeAndSetData(QByteArray::fromStdString(data));
    }
    catch(...)
    {
        m_service->sendErrorReply(QDBusError::Failed,errorText(std::current_exception()));
    }
}

/*
 * Power
 */
DBusPowerAdaptor::DBusPowerAdaptor(DBusService *service) :
    QDBusAbstractAdaptor(service),
    m_service(service)
{
    setAutoRelaySignals(false);

    connect(service,&DBusService::powerProfileChanged,this,&DBusPowerAdaptor::PowerProfileChanged);
}

QString DBusPowerAdaptor::powerProfile() const
{
    return m_service->powerProfile();
}

QStringList DBusPowerAdaptor::supportedPowerProfiles() const
{
    return m_service->supportedPowerProfiles();
}

bool DBusPowerAdaptor::onBattery() const
{
    return m_service->onBattery();
}

bool DBusPowerAdaptor::lowWattageAdapter() const
{
    return m_service->lowWattageAdapter();
}

void DBusPowerAdaptor::SetPowerProfile(const QString &name)
{
    if(!m_service->authorize())
    {
        return;
    }

    const int value = powerProfileValue(name);

    legion::messages::PowerProfile current;

    if(!read(m_service->dataProviderManager(),legion::messages::DataType::POWER_PROFILE,current))
    {
        m_service->sendErrorReply(QDBusError::NotSupported,"The power profile is not available (no Lenovo Legion driver)");
        return;
    }

    if(value < 0 || std::find(current.supported_profiles().begin(),current.supported_profiles().end(),value) == current.supported_profiles().end())
    {
        m_service->sendErrorReply(QDBusError::InvalidArgs,QString("Power profile ").append(name).append(" is not supported, supported: ").append(m_service->supportedPowerProfiles().join(", ")));
        return;
    }

    if(std::find(current.ac_required_profiles().begin(),current.ac_required_profiles().end(),value) != current.ac_required_profiles().end())
    {
        m_service->sendErrorReply(QDBusError::Failed,QString("Power profile ").append(name).append(" needs the charger"));
        return;
    }

    LOG_I(QString("D-Bus: power profile ").append(name));

    try
    {
        legion::messages::PowerProfile request;

        request.set_current_value(static_cast<legion::messages::PowerProfile::Profiles>(value));

        DataProvider& provider = m_service->dataProviderManager()->getDataProvider(legion::messages::DataType::POWER_PROFILE);

        provider.deserializeAndSetData(QByteArray::fromStdString(request.SerializeAsString()));

        /*
         * The same as a change by the GUI: the active profile is checked, the clients read the data again (the own
         * write of the module sends no event)
         */
        if(auto* module = dynamic_cast<ModuleDataProviderAdapter*>(&provider))
        {
            DaemonSettingsManager::getInstance().moduleChanged(m_service->dataProviderManager(),*module);
        }

        // Its own write: not told as a change by the keys
        legion::messages::Notification notification;

        notification.set_action(legion::messages::Notification::THERMAL_MODE_CHANGE);
        notification.set_power_mode_source(legion::messages::Notification::POWER_MODE_SOURCE_DAEMON);

        m_service->broadcast(notification);
    }
    catch(...)
    {
        m_service->sendErrorReply(QDBusError::Failed,errorText(std::current_exception()));
    }
}


/*
 * Data
 */
DBusDataAdaptor::DBusDataAdaptor(DBusService *service) :
    QDBusAbstractAdaptor(service),
    m_service(service)
{
    setAutoRelaySignals(false);

    connect(service,&DBusService::dataChanged,this,&DBusDataAdaptor::Changed);
}

QStringList DBusDataAdaptor::dataTypes() const
{
    return m_service->dataTypes();
}

QString DBusDataAdaptor::Get(const QString &type)
{
    try
    {
        return m_service->getJson(type);
    }
    catch(...)
    {
        m_service->sendErrorReply(QDBusError::InvalidArgs,errorText(std::current_exception()));
        return {};
    }
}

QString DBusDataAdaptor::GetWith(const QString &type, const QString &request)
{
    /*
     * The processes of all users which hold the GPU (GPU_RUNTIME_PM with processes) are read from /proc/<pid>/fd, which
     * only the owner of a process may read: only for the users of the GUI (the socket of the GUI has the same rule)
     */
    if(type == "GPU_RUNTIME_PM" && !request.trimmed().isEmpty() && !m_service->authorize("read the processes of the GPU"))
    {
        return {};
    }

    try
    {
        return m_service->getJson(type,request);
    }
    catch(...)
    {
        m_service->sendErrorReply(QDBusError::InvalidArgs,errorText(std::current_exception()));
        return {};
    }
}

void DBusDataAdaptor::Set(const QString &type, const QString &json)
{
    if(!m_service->authorize())
    {
        return;
    }

    try
    {
        m_service->setJson(type,json);
    }
    catch(...)
    {
        m_service->sendErrorReply(QDBusError::Failed,errorText(std::current_exception()));
    }
}


/*
 * Notifications
 */
DBusNotificationsAdaptor::DBusNotificationsAdaptor(DBusService *service) :
    QDBusAbstractAdaptor(service)
{
    setAutoRelaySignals(false);

    connect(service,&DBusService::notify,this,&DBusNotificationsAdaptor::Notify);
    connect(service,&DBusService::userEvent,this,&DBusNotificationsAdaptor::Event);
    connect(service,&DBusService::userEventAction,this,&DBusNotificationsAdaptor::EventAction);
}

}
