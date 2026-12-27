// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */

#include "SysFsDriverLegionFanMode.h"

#include "../DataProvider.h"
#include "../FileIO.h"
#include "../KitLog.h"

#include <QTextStream>

namespace LenovoLegionDaemon::Kit {

SysFsDriverLegionFanMode::SysFsDriverLegionFanMode() : SysFsDriver(DRIVER_NAME,"/sys/class/legion-firmware-attributes/legion-wmi-fan-mode-0/attributes/",{"wmi",{"EVENT_TYPE","EVENT_VALUE"}},MODULE_NAME)
{}

void SysFsDriverLegionFanMode::init()
{
    LOG_T(__PRETTY_FUNCTION__);

    clean();

    std::filesystem::path fanCurvePath = std::filesystem::path(m_path).append("fan_curve");

    if(std::filesystem::exists(fanCurvePath))
    {
        LOG_D(QString("Found Legion Fan Mode fan curve driver in path: ") + fanCurvePath.c_str());



        /*
         * Default tables of the modes, not on the older firmware (its fan table has no mode)
         */
        if(std::filesystem::exists(std::filesystem::path(fanCurvePath).append("cpu_fan_default")) &&
           std::filesystem::exists(std::filesystem::path(fanCurvePath).append("cpu_sensor_default")))
        {
            m_descriptor["cpu_fan_default"] = std::filesystem::path(fanCurvePath).append("cpu_fan_default");
            m_descriptor["cpu_sensor_default"] = std::filesystem::path(fanCurvePath).append("cpu_sensor_default");
        }

        if(std::filesystem::exists(std::filesystem::path(fanCurvePath).append("gpu_fan_default")) &&
           std::filesystem::exists(std::filesystem::path(fanCurvePath).append("gpu_sensor_default")))
        {
            m_descriptor["gpu_fan_default"] = std::filesystem::path(fanCurvePath).append("gpu_fan_default");
            m_descriptor["gpu_sensor_default"] = std::filesystem::path(fanCurvePath).append("gpu_sensor_default");
        }

        m_descriptor["current_value"] = std::filesystem::path(fanCurvePath).append("current_value");
        m_descriptor["display_name"] = std::filesystem::path(fanCurvePath).append("display_name");

        /*
         * Limits of the points of the firmware (optional, older kernel module without them)
         */
        if(std::filesystem::exists(std::filesystem::path(fanCurvePath).append("min_value")) &&
           std::filesystem::exists(std::filesystem::path(fanCurvePath).append("max_value")))
        {
            m_descriptor["min_value"] = std::filesystem::path(fanCurvePath).append("min_value");
            m_descriptor["max_value"] = std::filesystem::path(fanCurvePath).append("max_value");
        }


        /*
         * Optional values for cpusen fan mode
         */

        if(std::filesystem::exists(std::filesystem::path(fanCurvePath).append("cpusen_fan_default")) &&
           std::filesystem::exists(std::filesystem::path(fanCurvePath).append("cpusen_sensor_default")))
        {
            LOG_D(QString("Found Legion Fan Mode cpusen fan mode support in path: ") + fanCurvePath.c_str());

            m_descriptor["cpusen_fan_default"]  = std::filesystem::path(fanCurvePath).append("cpusen_fan_default");
            m_descriptor["cpusen_sensor_default"] = std::filesystem::path(fanCurvePath).append("cpusen_sensor_default");
        }

        if(std::filesystem::exists(std::filesystem::path(fanCurvePath).append("sys_fan_default")) &&
            std::filesystem::exists(std::filesystem::path(fanCurvePath).append("sys_sensor_default")))
        {
            LOG_D(QString("Found Legion Fan Mode sys fan mode support in path: ") + fanCurvePath.c_str());

            m_descriptor["sys_fan_default"] = std::filesystem::path(fanCurvePath).append("sys_fan_default");
            m_descriptor["sys_sensor_default"] = std::filesystem::path(fanCurvePath).append("sys_sensor_default");
        }
    }

    /*
     * Fan full speed of the older firmware (optional)
     */
    std::filesystem::path fanFullSpeedPath = std::filesystem::path(m_path).append("fan_full_speed");

    if(std::filesystem::exists(fanFullSpeedPath))
    {
        LOG_D(QString("Found Legion Fan Mode fan full speed in path: ") + fanFullSpeedPath.c_str());

        m_descriptor["fan_full_speed_current_value"] = std::filesystem::path(fanFullSpeedPath).append("current_value");
        m_descriptor["fan_full_speed_default_value"] = std::filesystem::path(fanFullSpeedPath).append("default_value");
        m_descriptor["fan_full_speed_supported"]     = std::filesystem::path(fanFullSpeedPath).append("supported");
    }
}

void SysFsDriverLegionFanMode::handleKernelEvent(const KernelEvent::Event &event)
{
    LOG_D(__PRETTY_FUNCTION__ + QString(": Kernel event received ACTION=") + event.m_action + ", DRIVER=" + event.m_driver + ", SYSNAME=" + event.m_sysName + ", SUBSYSTEM=" + event.m_subSystem + ", DEVPATH=" + event.m_devPath);

    if(m_blockKernelEvent)
    {
        LOG_T(QString("Kernel event blocked for driver: ") + m_name);
        return;
    }


    if(event.m_driver == DRIVER_NAME)
    {
        LOG_T(QString("Handling kernel event for driver: ") + m_name);

        if(event.m_action == "bind")
        {
            init();
        }

        if(event.m_action == "unbind")
        {
            clean();
        }

        if(event.m_action == "change")
        {
            emit kernelEvent({
                .m_driverName = DRIVER_NAME,
                .m_action = SubsystemEvent::Action::CHANGED,
                .m_DriverSpecificEventType = event.m_properties.value("EVENT_TYPE", ""),
                .m_DriverSpecificEventValue = event.m_properties.value("EVENT_VALUE", "")
            });
        }
    }

    for(const auto& d : DEPENDENCY)
    {
        if(event.m_driver == d)
        {
            LOG_T(QString("Handling kernel event for dependency driver: ") + d);

            if(event.m_action == "bind")
            {
                init();
            }

            if(event.m_action == "unbind")
            {
                clean();
            }
        }
    }
}


SysFsDriverLegionFanMode::FanMode::FanCurve::FanCurve(const DescriptorType& descriptor) :
    m_current_value(descriptor.value("current_value")),
    m_min_value(descriptor.value("min_value")),
    m_max_value(descriptor.value("max_value")),
    m_cpu    { descriptor.value("cpu_fan_default"),    descriptor.value("cpu_sensor_default") },
    m_gpu    { descriptor.value("gpu_fan_default"),    descriptor.value("gpu_sensor_default") },
    m_cpusen { descriptor.value("cpusen_fan_default"), descriptor.value("cpusen_sensor_default") },
    m_sys    { descriptor.value("sys_fan_default"),    descriptor.value("sys_sensor_default") }
{}

bool SysFsDriverLegionFanMode::FanMode::FanCurve::exists() const
{
    return !m_current_value.empty();
}

QList<int> SysFsDriverLegionFanMode::FanMode::FanCurve::points() const
{
    const QString value = FileIO::read(m_current_value);

    QList<int> points;

    if(!value.isEmpty())
    {
        for(const auto& point : value.split(','))
        {
            points.append(point.toInt());
        }
    }

    return points;
}

void SysFsDriverLegionFanMode::FanMode::FanCurve::setPoints(const std::vector<quint8>& points) const
{
    FileIO::write(m_current_value,points);
}

bool SysFsDriverLegionFanMode::FanMode::FanCurve::hasLimits() const
{
    return !m_min_value.empty() && !m_max_value.empty();
}

namespace {

QList<quint32> values(const std::filesystem::path& path)
{
    QList<quint32> values;

    for(const auto& value : FileIO::read(path).trimmed().split(','))
    {
        values.append(value.toUInt());
    }

    return values;
}

/*
 * "step=value|value|...,step=..." (empty: no steps)
 */
SysFsDriverLegionFanMode::FanMode::FanCurve::Steps steps(const std::filesystem::path& path)
{
    SysFsDriverLegionFanMode::FanMode::FanCurve::Steps steps;

    const QString data = FileIO::read(path);

    if(data.trimmed().isEmpty())
    {
        return steps;
    }

    for(const auto& step : data.split(','))
    {
        const auto range = step.split('=');

        if(range.size() != 2)
        {
            THROW_EXCEPTION(DataProvider::exception_T,DataProvider::ERROR_CODES::INVALID_DATA,std::string("Invalid FanCurve data !").c_str());
        }

        auto& stepValues = steps[range.at(0).toUInt()];

        for(const auto& value : range.at(1).split('|'))
        {
            stepValues.append(value.toUInt());
        }
    }

    return steps;
}

}

QList<quint32> SysFsDriverLegionFanMode::FanMode::FanCurve::minValues() const
{
    return values(m_min_value);
}

QList<quint32> SysFsDriverLegionFanMode::FanMode::FanCurve::maxValues() const
{
    return values(m_max_value);
}

const SysFsDriverLegionFanMode::FanMode::FanCurve::Default& SysFsDriverLegionFanMode::FanMode::FanCurve::table(Table table) const
{
    switch(table)
    {
    case Table::CPU:    return m_cpu;
    case Table::GPU:    return m_gpu;
    case Table::CPUSEN: return m_cpusen;
    case Table::SYS:    return m_sys;
    }

    return m_cpu;
}

bool SysFsDriverLegionFanMode::FanMode::FanCurve::hasDefault(Table table) const
{
    return !this->table(table).m_fan.empty() && !this->table(table).m_sensor.empty();
}

SysFsDriverLegionFanMode::FanMode::FanCurve::Steps SysFsDriverLegionFanMode::FanMode::FanCurve::defaultFans(Table table) const
{
    return steps(this->table(table).m_fan);
}

SysFsDriverLegionFanMode::FanMode::FanCurve::Steps SysFsDriverLegionFanMode::FanMode::FanCurve::defaultSensors(Table table) const
{
    return steps(this->table(table).m_sensor);
}

}
