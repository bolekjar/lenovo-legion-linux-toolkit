// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2027
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDataProviderPowerConfig.h"

#include <ModuleEntry.h>
#include <ProviderModule.h>

#include <Drivers/SysFsDriverPowerConfig.h>

namespace LenovoLegionDaemon::Kit {

/*
 * Check of the configuration of the system for the power settings of the CPU (the other programs which change them),
 * no settings
 */
class ModulePowerConfig : public ProviderModule
{
public:

    explicit ModulePowerConfig(Module::IModuleHost& host) :
        ProviderModule(host)
    {
        drivers().addDriver(std::make_unique<SysFsDriverPowerConfig>());

        setProvider(std::make_unique<SysFsDataProviderPowerConfig>(&drivers()));
    }
};

}

LEGION_KIT_MODULE(LenovoLegionDaemon::Kit::ModulePowerConfig,"PowerConfig","1.0",LenovoLegionDaemon::Kit::SysFsDataProviderPowerConfig::dataType,nullptr)
