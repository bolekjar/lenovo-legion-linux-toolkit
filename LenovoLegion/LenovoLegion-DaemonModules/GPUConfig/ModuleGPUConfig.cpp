// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDataProviderGPUConfig.h"

#include <ModuleEntry.h>
#include <ProviderModule.h>

#include <Drivers/SysFsDriverGpuConfig.h>
#include <Drivers/SysFsDriverGPURuntimePM.h>
#include <Drivers/SysFsDriverLegionGameZone.h>
#include <Drivers/SysFsDriverPowerSuplyBattery0.h>

namespace LenovoLegionDaemon::Kit {

/*
 * Check of the configuration of the system for the discrete NVIDIA GPU, no settings
 */
class ModuleGPUConfig : public ProviderModule
{
public:

    explicit ModuleGPUConfig(Module::IModuleHost& host) :
        ProviderModule(host)
    {
        drivers().addDriver(std::make_unique<SysFsDriverGpuConfig>());
        drivers().addDriver(std::make_unique<SysFsDriverGPURuntimePM>());
        drivers().addDriver(std::make_unique<SysFsDriverLegionGameZone>());
        drivers().addDriver(std::make_unique<SysFsDriverPowerSuplyBattery0>());

        setProvider(std::make_unique<SysFsDataProviderGPUConfig>(&drivers()));
    }
};

}

LEGION_KIT_MODULE(LenovoLegionDaemon::Kit::ModuleGPUConfig,"GPUConfig","1.0",LenovoLegionDaemon::Kit::SysFsDataProviderGPUConfig::dataType,nullptr)
