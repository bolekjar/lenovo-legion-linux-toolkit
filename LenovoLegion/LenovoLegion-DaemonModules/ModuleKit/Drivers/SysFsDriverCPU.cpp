// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDriverCPU.h"

#include "../FileIO.h"
#include "../KitLog.h"

namespace LenovoLegionDaemon::Kit {


SysFsDriverCPU::SysFsDriverCPU() : SysFsDriver(DRIVER_NAME,"/sys/devices/system/cpu/",{}) {}

void SysFsDriverCPU::init()
{
    LOG_T(__PRETTY_FUNCTION__);

    clean();

    if(std::filesystem::exists(m_path))
    {

        LOG_D(QString("CPU driver found in path: ") + m_path.c_str());

        /*
         * CPU Topology
         */
        m_descriptor["kernelMax"] = std::filesystem::path(m_path).append("kernel_max");
        m_descriptor["offline"] = std::filesystem::path(m_path).append("offline");
        m_descriptor["online"] = std::filesystem::path(m_path).append("online");
        m_descriptor["possible"] = std::filesystem::path(m_path).append("possible");
        m_descriptor["present"] = std::filesystem::path(m_path).append("present");

        /*
         * CPU SMT
         */
        if(std::filesystem::exists(std::filesystem::path(m_path).append("smt")))
        {
            LOG_D(QString("CPU SMT driver found in path: ") + std::filesystem::path(m_path).append("smt").c_str());

            m_descriptor["smtActive"] = std::filesystem::path(m_path).append("smt").append("active");
            m_descriptor["smtControl"] = std::filesystem::path(m_path).append("smt").append("control");
        }
        else
        {
            LOG_T(QString("CPU SMT driver not found in path: ") + std::filesystem::path(m_path).append("smt").c_str());
        }
    }
    else
    {
        LOG_T(QString("CPU driver not found in path: ") + m_path.c_str());
    }
}


std::vector<CpuList::Range> SysFsDriverCPU::CPU::online() const   { return CpuList::parse(FileIO::read(m_online)); }
std::vector<CpuList::Range> SysFsDriverCPU::CPU::possible() const { return CpuList::parse(FileIO::read(m_possible)); }

void SysFsDriverCPU::CPU::requireSmt() const
{
    if(!hasSmt())
    {
        THROW_EXCEPTION(exception_T,ERROR_CODES::DRIVER_NOT_AVAILABLE,"Driver " + std::string(DRIVER_NAME) + " has no SMT control !");
    }
}

QString SysFsDriverCPU::CPU::smtControl() const
{
    requireSmt();

    return FileIO::read(m_smtControl);
}

bool SysFsDriverCPU::CPU::smtActive() const
{
    requireSmt();

    return FileIO::read(m_smtActive).toUShort() == 1;
}

void SysFsDriverCPU::CPU::setSmtControl(std::string_view control) const
{
    requireSmt();

    FileIO::write(m_smtControl,control);
}

}
