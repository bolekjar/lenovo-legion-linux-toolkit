// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDriverPcieAspm.h"
#include "../FileIO.h"

#include <SysFs.h>
#include "../KitLog.h"

namespace LenovoLegionDaemon::Kit {

SysFsDriverPcieAspm::SysFsDriverPcieAspm() : SysFsDriver(DRIVER_NAME,"/sys/module/pcie_aspm/parameters",{}) {}

void SysFsDriverPcieAspm::init()
{
    LOG_D(__PRETTY_FUNCTION__);

    clean();

    if(std::filesystem::exists(std::filesystem::path(m_path) / "policy"))
    {
        m_descriptor["policy"] = std::filesystem::path(m_path) / "policy";
        LOG_D("PCIe ASPM policy found");
    }
}

SysFsDriverPcieAspm::Aspm::Policies SysFsDriverPcieAspm::Aspm::policies() const
{
    Policies result;

    for(QString policy : FileIO::read(m_policy).split(' ',Qt::SkipEmptyParts))
    {
        if(policy.startsWith('[') && policy.endsWith(']'))
        {
            policy = policy.mid(1,policy.size() - 2);
            result.current = policy;
        }

        result.available.append(policy);
    }

    return result;
}

void SysFsDriverPcieAspm::Aspm::setPolicy(std::string_view policy) const
{
    FileIO::write(m_policy,policy);
}

bool SysFsDriverPcieAspm::Aspm::changeable() const
{
    return Module::SysFs::write(m_policy,policies().current.toUtf8());
}

}
