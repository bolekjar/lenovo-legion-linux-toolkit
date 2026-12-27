// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDriverCPUCore.h"

#include "../FileIO.h"
#include "../KitLog.h"

namespace LenovoLegionDaemon::Kit {


SysFsDriverCPUCore::SysFsDriverCPUCore() : SysFsDriver(DRIVER_NAME,"/sys/devices/cpu_core/",{}) {}

void SysFsDriverCPUCore::init()
{
    LOG_T(__PRETTY_FUNCTION__);

    clean();

    if(std::filesystem::exists(std::filesystem::path(m_path)))
    {
        LOG_D(QString("CPU Core topology driver found in path: ") + m_path.c_str());

        m_descriptor["cpus"] = std::filesystem::path(m_path).append("cpus");
    }
    else
    {
        LOG_T(QString("CPU Core topology driver not found in path: ") + m_path.c_str());
    }
}



std::vector<CpuList::Range> SysFsDriverCPUCore::CPUs::cpus() const
{
    return CpuList::parse(FileIO::read(m_cpus));
}

std::optional<std::vector<CpuList::Range>> SysFsDriverCPUCore::CPUs::optionalCpus() const
{
    const auto list = m_cpus.empty() ? std::nullopt : FileIO::readOptional(m_cpus);

    return list ? std::optional<std::vector<CpuList::Range>>(CpuList::parse(*list)) : std::nullopt;
}

}
