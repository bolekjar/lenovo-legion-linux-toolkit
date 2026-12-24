// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDataProviderGPURuntimePM.h"

#include <ModuleEntry.h>
#include <ProviderModule.h>

#include <Drivers/SysFsDriverGPURuntimePM.h>
#include <Drivers/SysFsDriverLegionGameZone.h>

namespace LenovoLegionDaemon::Kit {

/*
 * Runtime power management of the discrete NVIDIA GPU. Not saved: the NVIDIA driver sets it on every start (udev rule),
 * a change in the application is meant for the diagnostics (the GUI warns when it is disabled). Not settable in the GPU
 * modes iGPU only and Auto: the GPU switch module keeps the GPU powered (DgpuPolicy).
 */
class ModuleGPURuntimePM : public ProviderModule
{
public:

    explicit ModuleGPURuntimePM(Module::IModuleHost& host) :
        ProviderModule(host)
    {
        drivers().addDriver(std::make_unique<SysFsDriverGPURuntimePM>());
        drivers().addDriver(std::make_unique<SysFsDriverLegionGameZone>());

        setProvider(std::make_unique<SysFsDataProviderGPURuntimePM>(&drivers()));
    }
};

}

LEGION_KIT_MODULE(LenovoLegionDaemon::Kit::ModuleGPURuntimePM,"GPURuntimePM","1.0",LenovoLegionDaemon::Kit::SysFsDataProviderGPURuntimePM::dataType,nullptr)
