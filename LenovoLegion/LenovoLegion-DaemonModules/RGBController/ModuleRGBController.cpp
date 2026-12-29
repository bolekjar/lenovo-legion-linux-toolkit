// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "DataProviderRGBController.h"

#include <ModuleEntry.h>
#include <ProviderModule.h>

#include <Drivers/SysFsDriverLegionEvents.h>

#include <RGBController.pb.h>

namespace LenovoLegionDaemon::Kit {

/*
 * RGB keyboard (HID, the only part of the daemon which uses hidapi).
 * Reacts to Legion WMI utility events (keyboard backlight keys) and owns notification SPECIAL_KEY_PRESSED.
 *
 * Settings (the profiles of the toolkit, the automation): the active profile of the keyboard, its brightness and the
 * logo. The effects are not saved: every profile of the keyboard keeps its own in the keyboard (Fn+Space switches
 * them), so a profile of the toolkit only chooses one of them (GitHub issue #8: another keyboard profile on the
 * charger and on the battery).
 */
class ModuleRGBController : public ProviderModule
{
public:

    explicit ModuleRGBController(Module::IModuleHost& host) :
        ProviderModule(host)
    {
        drivers().addDriver(std::make_unique<SysFsDriverLegionEvents>());

        setProvider(std::make_unique<DataProviderRGBController>());
    }

    SettingsPolicy settingsPolicy() const override
    {
        // The keyboard keeps its state (no deviceMemory): applied on the start only with "apply settings on start"
        return { .persistent = true, .order = 200, .customOnly = false, .deviceMemory = false };
    }

protected:

    /*
     * The saved state as the set request of the provider (loaded, checked)
     */
    QByteArray readSettings(const Module::ISettingsStorage& storage) override
    {
        legion::messages::RGBControllerSetRequest request;

        if(storage.contains(PROFILE))    request.mutable_profile()->set_current(storage.value(PROFILE).toUInt());
        if(storage.contains(BRIGHTNESS)) request.mutable_britness()->set_current(storage.value(BRIGHTNESS).toUInt());
        if(storage.contains(LOGO))       request.mutable_logo_status()->set_logo_on(storage.value(LOGO).toBool());

        if(!request.has_profile() && !request.has_britness() && !request.has_logo_status())
        {
            return {};
        }

        return serialize(request);
    }

    /*
     * The saved state as the message of the data type (RGBControllerResponse), shown with the profile
     */
    QByteArray savedSettings(const Module::ISettingsStorage& storage) override
    {
        const QByteArray saved = readSettings(storage);

        if(saved.isEmpty())
        {
            return {};
        }

        const auto request = parse<legion::messages::RGBControllerSetRequest>(saved);

        legion::messages::RGBControllerResponse response;

        if(request.has_profile())     response.mutable_profile()->set_current(request.profile().current());
        if(request.has_britness())    response.mutable_britness()->set_current(request.britness().current());
        if(request.has_logo_status()) response.mutable_logo_status()->set_logo_on(request.logo_status().logo_on());

        return serialize(response);
    }

    /*
     * The current state of the keyboard (no keyboard: nothing); the logo only of a keyboard which has it
     */
    void saveSettings(Module::ISettingsStorage& storage) override
    {
        using Request = legion::messages::RGBControllerRequest;

        Request request;

        request.set_request_flags(Request::REQUEST_PROFILE | Request::REQUEST_BRITNESS | Request::REQUEST_LOGO_STATUS);

        const auto state = parse<legion::messages::RGBControllerResponse>(provider().serializeAndGetData(serialize(request)));

        if(state.has_profile())                                        storage.setValue(PROFILE,state.profile().current());
        if(state.has_britness())                                       storage.setValue(BRIGHTNESS,state.britness().current());
        if(state.has_logo_status() && state.logo_status().has_logo())  storage.setValue(LOGO,state.logo_status().logo_on());
    }

    std::optional<legion::messages::Notification> notificationFor(const SysFsDriver::SubsystemEvent& event) override
    {
        if(event.m_driverName == SysFsDriverLegionEvents::DRIVER_NAME && event.m_action == SysFsDriver::SubsystemEvent::Action::CHANGED &&
           eventType(event) == SysFsDriverLegionEvents::LegionVmiEventType::LENOVO_WMI_EVENT_UTILITY)
        {
            auto message = notification(legion::messages::Notification::SPECIAL_KEY_PRESSED);

            message.set_special_key(static_cast<legion::messages::Notification_SpecialKey>(event.m_DriverSpecificEventValue.toUInt()));

            return message;
        }

        return {};
    }

private:

    static constexpr const char* PROFILE    = "profile";
    static constexpr const char* BRIGHTNESS = "brightness";
    static constexpr const char* LOGO       = "logo";
};

}

LEGION_KIT_MODULE(LenovoLegionDaemon::Kit::ModuleRGBController,"RGBController","1.0",LenovoLegionDaemon::Kit::DataProviderRGBController::dataType,"RGBControllerData")
