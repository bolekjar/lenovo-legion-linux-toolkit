// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDriverGPURuntimePM.h"
#include "../KitLog.h"

#include <SysFs.h>

namespace LenovoLegionDaemon::Kit {

SysFsDriverGPURuntimePM::SysFsDriverGPURuntimePM() : SysFsDriver(DRIVER_NAME,"/sys/bus/pci/devices",{}) {}

void SysFsDriverGPURuntimePM::init()
{
    LOG_D(__PRETTY_FUNCTION__);

    clean();

    std::error_code error;

    for(const auto& entry : std::filesystem::directory_iterator(m_path,error))
    {
        const std::filesystem::path device = entry.path();

        /*
         * Display controller (class 0x03xxxx) of NVIDIA with the runtime power management of the PCI core
         */
        if(Module::SysFs::readOptional(device / "vendor") != QString("0x10de") || !Module::SysFs::readOptional(device / "class").value_or(QString()).startsWith("0x03") ||
           !std::filesystem::exists(device / "power" / "control"))
        {
            continue;
        }

        m_descriptor["device"]         = device;
        m_descriptor["control"]        = device / "power" / "control";
        m_descriptor["runtime_status"] = device / "power" / "runtime_status";

        if(std::filesystem::exists(device / "power" / "runtime_active_time") && std::filesystem::exists(device / "power" / "runtime_suspended_time"))
        {
            m_descriptor["runtime_active_time"]    = device / "power" / "runtime_active_time";
            m_descriptor["runtime_suspended_time"] = device / "power" / "runtime_suspended_time";
        }

        LOG_D(QString("Discrete NVIDIA GPU found: ") + device.c_str());
        break;
    }
}

}
