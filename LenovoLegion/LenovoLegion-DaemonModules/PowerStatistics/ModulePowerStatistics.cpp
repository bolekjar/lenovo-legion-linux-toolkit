// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDataProviderPowerStatistics.h"

#include <ModuleEntry.h>
#include <ProviderModule.h>

#include <Drivers/SysFsDriverCPUIntelTcc.h>
#include <Drivers/SysFsDriverCPUThermal.h>
#include <Drivers/SysFsDriverGPURuntimePM.h>
#include <Drivers/SysFsDriverIGpuFrequency.h>
#include <Drivers/SysFsDriverIntelPowercapRapl.h>

namespace LenovoLegionDaemon::Kit {

/*
 * Statistics of the power behaviour for the power assistant of the GUI (UiDesign.md 9.3): RAPL, the CPU thermal state
 * and the iGPU throttling reasons by their drivers (all optional), no notifications (the GUI reads the statistics
 * periodically). The switch of the collection is saved with the settings.
 */
class ModulePowerStatistics : public ProviderModule
{
public:

    explicit ModulePowerStatistics(Module::IModuleHost& host) :
        ProviderModule(host)
    {
        drivers().addDriver(std::make_unique<SysFsDriverIntelPowercapRapl>());
        drivers().addDriver(std::make_unique<SysFsDriverCPUThermal>());
        drivers().addDriver(std::make_unique<SysFsDriverCPUIntelTcc>());      // TCC offset: the throttling temperature
        drivers().addDriver(std::make_unique<SysFsDriverIGpuFrequency>());
        drivers().addDriver(std::make_unique<SysFsDriverGPURuntimePM>());

        setProvider(std::make_unique<SysFsDataProviderPowerStatistics>(&drivers()));
    }

    SettingsPolicy settingsPolicy() const override
    {
        return { .persistent = true, .order = 200, .customOnly = false };
    }

protected:

    QByteArray readSettings(const Module::ISettingsStorage& storage) override
    {
        legion::messages::PowerStatistics statistics;

        if (storage.contains("enabled"))  statistics.set_enabled(storage.value("enabled").toBool());
        if (storage.contains("interval")) statistics.set_sample_interval_ms(storage.value("interval").toUInt());

        return serialize(statistics);
    }

    void writeSettings(Module::ISettingsStorage& storage,const QByteArray& message) override
    {
        const auto statistics = parse<legion::messages::PowerStatistics>(message);

        if (statistics.has_enabled())            storage.setValue("enabled", statistics.enabled());
        if (statistics.has_sample_interval_ms()) storage.setValue("interval", statistics.sample_interval_ms());
    }
};

}

LEGION_KIT_MODULE(LenovoLegionDaemon::Kit::ModulePowerStatistics,"PowerStatistics","1.0",LenovoLegionDaemon::Kit::SysFsDataProviderPowerStatistics::dataType,"PowerStatisticsData")
