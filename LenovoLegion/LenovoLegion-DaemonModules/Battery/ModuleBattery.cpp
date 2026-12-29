// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDataProviderBattery.h"

#include <ModuleEntry.h>
#include <ProviderModule.h>

#include <Drivers/SysFsDriverLegionEvents.h>
#include <Drivers/SysFsDriverLegionGameZone.h>
#include <Drivers/SysFsDriverPowerSuplyBattery0.h>

#include <Battery.pb.h>

namespace LenovoLegionDaemon::Kit {

/*
 * Battery (power_supply of the notebook battery BAT0 / BAT1, charge mode and power adapter from Legion gamezone).
 * Owns notifications POWER_SUPPLY_BATTERY0_CHANGE and POWER_ADAPTER_LOW_WATTAGE.
 */
class ModuleBattery : public ProviderModule
{
public:

    explicit ModuleBattery(Module::IModuleHost& host) :
        ProviderModule(host)
    {
        drivers().addDriver(std::make_unique<SysFsDriverLegionEvents>());
        drivers().addDriver(std::make_unique<SysFsDriverLegionGameZone>());
        drivers().addDriver(std::make_unique<SysFsDriverPowerSuplyBattery0>());

        auto provider = std::make_unique<SysFsDataProviderBattery>(&drivers());
        m_battery = provider.get();
        setProvider(std::move(provider));
    }

    /*
     * The USB-C chargers scanned again START_RESCAN after the start: the kernel registers the power supplies of UCSI
     * during the start of the daemon (16IAX10H), without an event of them later a connected one would stay unknown
     */
    void init() override
    {
        ProviderModule::init();

        m_rescan = host().addTimer(START_RESCAN,[this] {
            if(m_rescan.has_value())
            {
                host().removeTimer(*m_rescan);
                m_rescan.reset();
            }

            drivers().refreshDriver(SysFsDriverPowerSuplyBattery0::DRIVER_NAME);
            notify(notification(legion::messages::Notification::POWER_SUPPLY_BATTERY0_CHANGE));
        });
    }

    void clean() override
    {
        if(m_rescan.has_value())
        {
            host().removeTimer(*m_rescan);
            m_rescan.reset();
        }

        ProviderModule::clean();
    }

protected:

    std::optional<legion::messages::Notification> notificationFor(const SysFsDriver::SubsystemEvent& event) override
    {
        const bool powerSupply = event.m_driverName == SysFsDriverPowerSuplyBattery0::DRIVER_NAME &&
                                 event.m_action == SysFsDriver::SubsystemEvent::Action::CHANGED;
        // The firmware: AC / PD and its charge mode (the full adapter, PowerSource)
        const bool acPd        = event.m_driverName == SysFsDriverLegionEvents::DRIVER_NAME &&
                                 event.m_action == SysFsDriver::SubsystemEvent::Action::CHANGED &&
                                 (eventType(event) == SysFsDriverLegionEvents::LegionVmiEventType::LEGION_WMI_EVENT_AC_PD ||
                                  eventType(event) == SysFsDriverLegionEvents::LegionVmiEventType::LEGION_WMI_EVENT_POWER_CHARGE_MODE);

        if(!powerSupply && !acPd)
        {
            return {};
        }

        /*
         * A low wattage adapter connected now (not before): the user is told once, the GUI shows it with the battery
         */
        const auto adapter = m_battery->powerAdapter();
        const bool lowNow  = adapter == legion::messages::Battery::POWER_ADAPTER_CONNECTED_LOW_WATTAGE &&
                             m_lastAdapter != legion::messages::Battery::POWER_ADAPTER_CONNECTED_LOW_WATTAGE;

        m_lastAdapter = adapter;

        return notification(lowNow ? legion::messages::Notification::POWER_ADAPTER_LOW_WATTAGE
                                   : legion::messages::Notification::POWER_SUPPLY_BATTERY0_CHANGE);
    }

private:

    static constexpr std::chrono::milliseconds START_RESCAN{5000};

    std::optional<Module::TimerId>          m_rescan;
    SysFsDataProviderBattery*               m_battery     = nullptr;   // owned by the module (setProvider)
    legion::messages::Battery::PowerAdapter m_lastAdapter = legion::messages::Battery::POWER_ADAPTER_UNKNOWN;
};

}

LEGION_KIT_MODULE(LenovoLegionDaemon::Kit::ModuleBattery,"Battery","1.0",LenovoLegionDaemon::Kit::SysFsDataProviderBattery::dataType,nullptr)
