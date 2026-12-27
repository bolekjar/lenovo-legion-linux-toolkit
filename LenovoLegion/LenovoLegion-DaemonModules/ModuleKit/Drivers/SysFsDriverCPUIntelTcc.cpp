// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDriverCPUIntelTcc.h"
#include "../FileIO.h"
#include "../KitLog.h"

#include <SysFs.h>

namespace LenovoLegionDaemon::Kit {

SysFsDriverCPUIntelTcc::SysFsDriverCPUIntelTcc() : SysFsDriver(DRIVER_NAME,"/sys/bus/pci/devices",{}) {}

void SysFsDriverCPUIntelTcc::init()
{
    LOG_D(__PRETTY_FUNCTION__);

    clean();

    std::error_code error;

    for(const auto& entry : std::filesystem::directory_iterator(m_path,error))
    {
        if(std::filesystem::exists(entry.path() / "tcc_offset_degree_celsius"))
        {
            m_descriptor["tcc_offset"] = entry.path() / "tcc_offset_degree_celsius";
            LOG_D(QString("CPU Intel TCC offset found: ") + (entry.path() / "tcc_offset_degree_celsius").c_str());
            break;
        }
    }

    if(m_descriptor.isEmpty())
    {
        LOG_D("CPU Intel TCC offset not found");
        return;
    }

    /*
     * TjMax: the critical temperature of the package of coretemp
     */
    for(const auto& entry : std::filesystem::directory_iterator("/sys/class/hwmon",error))
    {
        if(Module::SysFs::readOptional(entry.path() / "name") == QString("coretemp") && std::filesystem::exists(entry.path() / "temp1_crit"))
        {
            m_descriptor["tjmax"] = entry.path() / "temp1_crit";
            break;
        }
    }
}


quint32 SysFsDriverCPUIntelTcc::Tcc::offset() const
{
    return FileIO::read(m_offset).trimmed().toUInt();
}

std::optional<quint32> SysFsDriverCPUIntelTcc::Tcc::optionalOffset() const
{
    bool       ok    = false;
    const auto text  = m_offset.empty() ? std::nullopt : FileIO::readOptional(m_offset);
    const auto value = text ? text->trimmed().toUInt(&ok) : 0;

    return ok ? std::optional<quint32>(value) : std::nullopt;
}

void SysFsDriverCPUIntelTcc::Tcc::setOffset(quint32 celsius) const
{
    FileIO::write(m_offset,celsius);
}

quint32 SysFsDriverCPUIntelTcc::Tcc::tjMax() const
{
    return FileIO::read(m_tjMax).trimmed().toUInt();
}

}
