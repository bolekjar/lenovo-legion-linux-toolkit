// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */

#include "SysFsDriverLegionHWMon.h"

#include "../FileIO.h"
#include "../KitLog.h"

#include <SysFs.h>


namespace LenovoLegionDaemon::Kit {


SysFsDriverLegionHWMon::SysFsDriverLegionHWMon() : SysFsDriver(DRIVER_NAME,"/sys/class/hwmon/",{},MODULE_NAME)
{}

void SysFsDriverLegionHWMon::init()
{
    LOG_T(__PRETTY_FUNCTION__);

    clean();

    for(const auto& entry : std::filesystem::directory_iterator(std::filesystem::path(m_path)))
    {

        std::filesystem::path  pathToName = std::filesystem::path(entry.path()).append(std::string("name"));

        if(std::filesystem::exists(pathToName))
        {
            if(Module::SysFs::readOptional(pathToName) == QString("legion"))
            {
                LOG_D(QString("Found Legion HWMon driver in path: ") + entry.path().c_str());
                /*
                 * Fans
                 */
                for(const auto& entry : std::filesystem::directory_iterator(std::filesystem::path(entry)))
                {
                    if(entry.is_regular_file() && entry.path().filename().begin()->string().find("fan") != std::string::npos)
                    {
                        qsizetype fanCount = 0;
                        char name[64] = {0};

                        sscanf(entry.path().filename().string().c_str(),"fan%llu_%s",&fanCount,name);

                        m_descriptorsInVector.resize(std::max(fanCount,m_descriptorsInVector.size()));
                        m_descriptorsInVector[fanCount - 1]["fan_" + QString(name)] = entry.path();

                        LOG_T(QString("Legion HWMon Fan(") + entry.path().filename().string().c_str() + ")driver file: " + entry.path().c_str());
                    }

                    if(entry.is_regular_file() && entry.path().filename().string().find("temp") != std::string::npos)
                    {
                        qsizetype tempCount = 0;
                        char name[64] = {0};

                        sscanf(entry.path().filename().string().c_str(),"temp%llu_%s",&tempCount,name);

                        m_descriptorsInVector.resize(std::max(tempCount,m_descriptorsInVector.size()));
                        m_descriptorsInVector[tempCount - 1]["temp_" + QString(name)] = entry.path();

                        LOG_T(QString("Legion HWMon Temp(") + entry.path().filename().string().c_str() + ")driver file: " + entry.path().c_str());
                    }
                }
            }
        }

    }
}

SysFsDriverLegionHWMon::HWMon::Fan::Fan(const DescriptorType& descriptor) :
    m_input(descriptor.value("fan_input")),
    m_min(descriptor.value("fan_min")),
    m_max(descriptor.value("fan_max")),
    m_label(descriptor.value("fan_label"))
{}

QString SysFsDriverLegionHWMon::HWMon::Fan::label() const
{
    return FileIO::read(m_label);
}

quint32 SysFsDriverLegionHWMon::HWMon::Fan::speed() const
{
    return FileIO::read(m_input).toUInt();
}

quint32 SysFsDriverLegionHWMon::HWMon::Fan::minSpeed() const
{
    return FileIO::read(m_min).toUInt();
}

quint32 SysFsDriverLegionHWMon::HWMon::Fan::maxSpeed() const
{
    return FileIO::read(m_max).toUInt();
}

SysFsDriverLegionHWMon::HWMon::Temp::Temp(const DescriptorType& descriptor) :
    m_input(descriptor.value("temp_input")),
    m_label(descriptor.value("temp_label"))
{}

QString SysFsDriverLegionHWMon::HWMon::Temp::label() const
{
    return FileIO::read(m_label);
}

quint32 SysFsDriverLegionHWMon::HWMon::Temp::value() const
{
    return FileIO::read(m_input).toUInt();
}

SysFsDriverLegionHWMon::HWMon::HWMon(const DescriptorsInVectorType& descriptorInVector)
{
    for(const auto& descriptor : descriptorInVector)
    {
        if(descriptor.contains("fan_input"))
        {
            m_fans.emplace_back(descriptor);
        }

        if(descriptor.contains("temp_input"))
        {
            m_temps.emplace_back(descriptor);
        }
    }
}

}
