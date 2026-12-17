// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDataProviderHWMon.h"

#include <ModuleEntry.h>
#include <ProviderModule.h>

#include <Drivers/SysFsDriverCPUXList.h>
#include <Drivers/SysFsDriverIntelPowercapRapl.h>
#include <Drivers/SysFsDriverLegionHWMon.h>
#include <Drivers/SysFsDriverCPUCore.h>
#include <Drivers/SysFsDriverCPUAtom.h>
#include <Drivers/SysFsDriverIGpuFrequency.h>
#include <Drivers/SysFsDriverCPUThermal.h>

#include <HWMonitoring.pb.h>

namespace LenovoLegionDaemon::Kit {

/*
 * Hardware monitoring (temperatures, fans, CPU frequencies and core temperatures, RAPL power) and the history of its charts; the switch and the
 * length of the history are saved with the settings
 */
class ModuleHWMon : public ProviderModule
{
public:

    explicit ModuleHWMon(Module::IModuleHost& host) :
        ProviderModule(host)
    {
        drivers().addDriver(std::make_unique<SysFsDriverCPUXList>());
        drivers().addDriver(std::make_unique<SysFsDriverIntelPowercapRapl>());
        drivers().addDriver(std::make_unique<SysFsDriverLegionHWMon>());
        drivers().addDriver(std::make_unique<SysFsDriverCPUCore>());     // P-cores and E-cores of the history
        drivers().addDriver(std::make_unique<SysFsDriverCPUAtom>());
        drivers().addDriver(std::make_unique<SysFsDriverIGpuFrequency>());   // load of the iGPU of the history
        drivers().addDriver(std::make_unique<SysFsDriverCPUThermal>());      // temperatures of the cores

        setProvider(std::make_unique<SysFsDataProviderHWMon>(&drivers()));
    }

    SettingsPolicy settingsPolicy() const override
    {
        return { .persistent = true, .order = 200, .customOnly = false };
    }

protected:

    QByteArray readSettings(const Module::ISettingsStorage& storage) override
    {
        legion::messages::HardwareMonitor monitor;

        if (storage.contains("history_enabled")) monitor.set_history_enabled(storage.value("history_enabled").toBool());
        if (storage.contains("history_minutes")) monitor.set_history_minutes(storage.value("history_minutes").toUInt());

        return serialize(monitor);
    }

    void writeSettings(Module::ISettingsStorage& storage,const QByteArray& message) override
    {
        const auto monitor = parse<legion::messages::HardwareMonitor>(message);

        if (monitor.has_history_enabled()) storage.setValue("history_enabled", monitor.history_enabled());
        if (monitor.has_history_minutes()) storage.setValue("history_minutes", monitor.history_minutes());
    }
};

}

LEGION_KIT_MODULE(LenovoLegionDaemon::Kit::ModuleHWMon,"HWMon","1.0",LenovoLegionDaemon::Kit::SysFsDataProviderHWMon::dataType,"HWMonData")
