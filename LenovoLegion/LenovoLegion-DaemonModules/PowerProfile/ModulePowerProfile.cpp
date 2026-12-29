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

#include <PowerSource.h>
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
 *
 * A power mode set by another program (power-profiles-daemon for a desktop, e.g. Omarchy at the login and at a change of
 * the power adapter) is told to the user (POWER_MODE_CHANGED_EXTERNALLY, the agent offers the previous mode again), it is
 * not changed back: who set it can not be known. The firmware reports every change by its thermal mode event (0xE7, also
 * the writes of the daemon), Fn+Q also by the smart fan mode event (0xE3, EC query _Q13, DSDT of 16IAX10H). Checked
 * EXTERNAL_SETTLE after the thermal mode event (the events of the firmware come in any order, the automation loads its
 * profile ~2 s after the power adapter): another mode than the last one seen, not the one the daemon set, no Fn+Q, no
 * change of the power adapter in AC_WINDOW (the firmware itself), not while power-profiles-daemon is awaited.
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
    static constexpr std::chrono::milliseconds EXTERNAL_SETTLE{3000};
    static constexpr std::chrono::milliseconds KEY_WINDOW{EXTERNAL_SETTLE + std::chrono::milliseconds(1000)};
    static constexpr std::chrono::milliseconds AC_WINDOW{EXTERNAL_SETTLE + std::chrono::milliseconds(2000)};

    void init() override
    {
        ProviderModule::init();

        m_lastSeen = m_powerProfile->currentMode();
        m_fullAdapter = PowerSource::fullAdapter(drivers());

        if(const auto ppd = drivers().find<SysFsDriverPowerProfilesDaemon>())
        {
            if(ppd->enabled() && !ppd->running())
            {
                LOG_I("power-profiles-daemon is not running yet: the power mode is set again after its start");

                m_ppdChecks = static_cast<int>(std::chrono::milliseconds(PPD_WAIT) / PPD_CHECK);
                m_ppdTimer  = host().addTimer(PPD_CHECK,[this] { checkPpd(); });

                /*
                 * The profiles of the automation wait: power-profiles-daemon sets its mode at its start, the limits of
                 * the Custom mode of a profile applied meanwhile would be refused (the kernel takes them in Custom only)
                 */
                host().holdAutomation(true);
            }
        }
    }

    void clean() override
    {
        cancelPpd();
        cancelExternalCheck();

        ProviderModule::clean();
    }

    SettingsPolicy settingsPolicy() const override
    {
        return { .persistent = true, .order = 0, .customOnly = false };
    }

protected:

    void onDriverEvent(const SysFsDriver::SubsystemEvent& event) override
    {
        if(event.m_driverName == SysFsDriverLegionEvents::DRIVER_NAME && event.m_action == SysFsDriver::SubsystemEvent::Action::CHANGED)
        {
            if(eventType(event) == SysFsDriverLegionEvents::LegionVmiEventType::LEGION_WMI_EVENT_SMART_FAN_MODE)
            {
                m_keyChange = std::chrono::steady_clock::now();     // Fn+Q
            }
            else if(eventType(event) == SysFsDriverLegionEvents::LegionVmiEventType::LEGION_WMI_EVENT_THERMAL_MODE)
            {
                scheduleExternalCheck();
            }
            else if(eventType(event) == SysFsDriverLegionEvents::LegionVmiEventType::LEGION_WMI_EVENT_POWER_CHARGE_MODE)
            {
                powerSourceChanged();   // the full adapter of the firmware
            }
        }
        else if(event.m_driverName == SysFsDriverPowerSuplyBattery0::DRIVER_NAME)
        {
            powerSourceChanged();
        }
    }

    /*
     * The full power adapter connected / disconnected (PowerSource; the battery reports its changes too): the firmware
     * changes the power mode itself then
     */
    void powerSourceChanged()
    {
        if(const bool online = PowerSource::fullAdapter(drivers()); online != m_fullAdapter)
        {
            m_fullAdapter = online;
            m_acChange = std::chrono::steady_clock::now();
        }
    }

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
                // The mode restored before the profiles of the automation are released
                if(m_powerProfile->restoreRequested())
                {
                    LOG_I("The power mode set by power-profiles-daemon at its start replaced by the restored one");
                }

                cancelPpd();
            }

            return;
        }

        const auto ppd = drivers().find<SysFsDriverPowerProfilesDaemon>();

        if(ppd && ppd->running())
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

    void scheduleExternalCheck()
    {
        cancelExternalCheck();

        m_externalCheck = host().addTimer(EXTERNAL_SETTLE,[this] {
            cancelExternalCheck();
            checkExternalChange();
        });
    }

    void cancelExternalCheck()
    {
        if(m_externalCheck.has_value())
        {
            host().removeTimer(*m_externalCheck);
            m_externalCheck.reset();
        }
    }

    void checkExternalChange()
    {
        const std::optional<ThermalMode> current = m_powerProfile->currentMode();

        if(!current.has_value())
        {
            return;
        }

        const std::optional<ThermalMode> previous = std::exchange(m_lastSeen,current);
        const auto                  now      = std::chrono::steady_clock::now();
        const auto                  recent   = [now](const auto& time,std::chrono::milliseconds window) { return time.has_value() && now - *time < window; };
        const std::optional<ThermalMode> own      = m_powerProfile->requested();

        if(!previous.has_value() || *previous == *current || (own.has_value() && *own == *current))
        {
            return;
        }

        if(recent(m_keyChange,KEY_WINDOW) || recent(m_acChange,AC_WINDOW) || m_ppdTimer.has_value())
        {
            LOG_D(QString("Power mode %1 -> %2: by the keys, the power adapter or the start of power-profiles-daemon").arg(static_cast<int>(*previous)).arg(static_cast<int>(*current)));
            return;
        }

        LOG_I(QString("The power mode was set by another program: %1 -> %2 (not changed back, the user is told)").arg(static_cast<int>(*previous)).arg(static_cast<int>(*current)));

        auto message = notification(legion::messages::Notification::POWER_MODE_CHANGED_EXTERNALLY);

        message.set_power_mode(static_cast<int>(*current));
        message.set_previous_power_mode(static_cast<int>(*previous));

        notify(message);
    }

    void cancelPpd()
    {
        if(m_ppdTimer.has_value())
        {
            host().removeTimer(*m_ppdTimer);
            m_ppdTimer.reset();

            host().holdAutomation(false);
        }
    }

    SysFsDataProviderPowerProfile*  m_powerProfile = nullptr;
    std::optional<Module::TimerId>  m_ppdTimer;
    int                             m_ppdChecks  = 0;
    bool                            m_ppdStarted = false;
    std::chrono::milliseconds       m_ppdSettle{0};
    std::optional<Module::TimerId>  m_externalCheck;
    std::optional<ThermalMode>           m_lastSeen;     // the power mode at the last thermal mode event
    std::optional<std::chrono::steady_clock::time_point> m_keyChange;   // the last smart fan mode event (Fn+Q)
    std::optional<std::chrono::steady_clock::time_point> m_acChange;    // the last change of the power adapter
    std::optional<bool>             m_fullAdapter;      // on the full power adapter (PowerSource)
};

}

LEGION_KIT_MODULE(LenovoLegionDaemon::Kit::ModulePowerProfile,"PowerProfile","1.0",LenovoLegionDaemon::Kit::SysFsDataProviderPowerProfile::dataType,"PowerProfileData")
