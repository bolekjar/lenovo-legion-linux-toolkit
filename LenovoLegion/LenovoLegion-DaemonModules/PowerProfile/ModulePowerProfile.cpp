// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDataProviderPowerProfile.h"

#include <ModuleEntry.h>
#include <ProviderModule.h>

#include <Drivers/SysFsDriverLegionEvents.h>
#include <Drivers/SysFsDriverLegionGameZone.h>
#include <Drivers/SysFsDriverLegionOther.h>
#include <Drivers/SysFsDriverPowerSuplyBattery0.h>
#include <Drivers/SysFsDriverPowerProfilesDaemon.h>

#include <KitLog.h>

#include <PowerProfile.pb.h>

namespace LenovoLegionDaemon::Kit {

/*
 * Power profile (thermal mode, Legion WMI gamezone/other). Owns notification THERMAL_MODE_CHANGE
 * (Legion WMI event, e.g. Fn+Q), its settings are restored first.
 *
 * power-profiles-daemon sets the power mode of the firmware to its last profile at its start, which is after the daemon
 * (the daemon is before the display manager, power-profiles-daemon after multi-user.target): when it is enabled and does
 * not run yet at the start of the daemon, its start is awaited (PPD_WAIT, checked every PPD_CHECK) and the power mode set
 * by the daemon written again PPD_SETTLE later. A change by the keys (Fn+Q) before it is kept.
 */
class ModulePowerProfile : public ProviderModule
{
public:

    explicit ModulePowerProfile(Module::IModuleHost& host) :
        ProviderModule(host)
    {
        drivers().addDriver(std::make_unique<SysFsDriverLegionGameZone>());
        drivers().addDriver(std::make_unique<SysFsDriverLegionOther>());
        drivers().addDriver(std::make_unique<SysFsDriverLegionEvents>());
        drivers().addDriver(std::make_unique<SysFsDriverPowerSuplyBattery0>());   // power adapter: profiles which need it
        drivers().addDriver(std::make_unique<SysFsDriverPowerProfilesDaemon>());

        auto provider = std::make_unique<SysFsDataProviderPowerProfile>(&drivers());

        m_powerProfile = provider.get();

        setProvider(std::move(provider));
    }

    static constexpr std::chrono::milliseconds PPD_CHECK{1000};
    static constexpr std::chrono::milliseconds PPD_SETTLE{3000};
    static constexpr std::chrono::seconds      PPD_WAIT{90};

    void init() override
    {
        ProviderModule::init();

        if(drivers().isLoaded(SysFsDriverPowerProfilesDaemon::DRIVER_NAME))
        {
            const SysFsDriverPowerProfilesDaemon::Ppd ppd(drivers().getDriverDesriptor(SysFsDriverPowerProfilesDaemon::DRIVER_NAME));

            if(ppd.enabled() && !ppd.running())
            {
                LOG_I("power-profiles-daemon is not running yet: the power mode is set again after its start");

                m_ppdChecks = static_cast<int>(std::chrono::milliseconds(PPD_WAIT) / PPD_CHECK);
                m_ppdTimer  = host().addTimer(PPD_CHECK,[this] { checkPpd(); });
            }
        }
    }

    void clean() override
    {
        cancelPpd();

        ProviderModule::clean();
    }

    SettingsPolicy settingsPolicy() const override
    {
        return { .persistent = true, .order = 0, .customOnly = false };
    }

protected:

    std::optional<legion::messages::Notification> notificationFor(const SysFsDriver::SubsystemEvent& event) override
    {
        if(event.m_driverName == SysFsDriverLegionEvents::DRIVER_NAME && event.m_action == SysFsDriver::SubsystemEvent::Action::CHANGED &&
           eventType(event) == SysFsDriverLegionEvents::LegionVmiEventType::LEGION_WMI_EVENT_THERMAL_MODE)
        {
            // Fn+Q before power-profiles-daemon started: the mode of the keys is kept
            if(m_ppdTimer.has_value() && !m_ppdStarted)
            {
                m_powerProfile->forgetRequested();
            }

            return notification(legion::messages::Notification::THERMAL_MODE_CHANGE);
        }

        return {};
    }

    QByteArray readSettings(const Module::ISettingsStorage& storage) override
    {
        legion::messages::PowerProfile profile;

        if (storage.contains("PowerProfile"))       profile.set_current_value(static_cast<legion::messages::PowerProfile::Profiles>(storage.value("PowerProfile").toUInt()));
        if (storage.contains("custom_fnq_enabled")) profile.mutable_custom_fnq_enabled()->set_current_value(storage.value("custom_fnq_enabled").toBool());

        return serialize(profile);
    }

    void writeSettings(Module::ISettingsStorage& storage,const QByteArray& message) override
    {
        const auto profile = parse<legion::messages::PowerProfile>(message);

        if (profile.has_current_value())       storage.setValue("PowerProfile", static_cast<quint32>(profile.current_value()));
        if (profile.has_custom_fnq_enabled())  storage.setValue("custom_fnq_enabled", profile.custom_fnq_enabled().current_value());
    }

private:

    void checkPpd()
    {
        if(m_ppdStarted)
        {
            // PPD_SETTLE after its start: its profile is set
            if((m_ppdSettle -= PPD_CHECK) <= std::chrono::milliseconds::zero())
            {
                cancelPpd();

                if(m_powerProfile->restoreRequested())
                {
                    LOG_I("The power mode set by power-profiles-daemon at its start replaced by the restored one");
                }
            }

            return;
        }

        const SysFsDriverPowerProfilesDaemon::Ppd ppd(drivers().getDriverDesriptor(SysFsDriverPowerProfilesDaemon::DRIVER_NAME));

        if(ppd.running())
        {
            m_ppdStarted = true;
            m_ppdSettle  = PPD_SETTLE;
        }
        else if(--m_ppdChecks <= 0)
        {
            LOG_I("power-profiles-daemon did not start, the power mode stays");
            cancelPpd();
        }
    }

    void cancelPpd()
    {
        if(m_ppdTimer.has_value())
        {
            host().removeTimer(*m_ppdTimer);
            m_ppdTimer.reset();
        }
    }

    SysFsDataProviderPowerProfile*  m_powerProfile = nullptr;
    std::optional<Module::TimerId>  m_ppdTimer;
    int                             m_ppdChecks  = 0;
    bool                            m_ppdStarted = false;
    std::chrono::milliseconds       m_ppdSettle{0};
};

}

LEGION_KIT_MODULE(LenovoLegionDaemon::Kit::ModulePowerProfile,"PowerProfile","1.0",LenovoLegionDaemon::Kit::SysFsDataProviderPowerProfile::dataType,"PowerProfileData")
