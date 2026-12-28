// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */

#include "SysFsDriverLegionOther.h"

#include "../DataProvider.h"
#include "../FileIO.h"
#include "../KitLog.h"

#include <QTextStream>
#include <QString>

namespace LenovoLegionDaemon::Kit {

SysFsDriverLegionOther::SysFsDriverLegionOther() : SysFsDriver(DRIVER_NAME,"/sys/class/legion-firmware-attributes/legion-wmi-other-0/attributes/",{"wmi",{"EVENT_TYPE","EVENT_VALUE"}},MODULE_NAME)
{}

void SysFsDriverLegionOther::init()
{
    LOG_T(__PRETTY_FUNCTION__);

    clean();

    auto buildSstandardAttributesCapData01 = [this] (std::filesystem::path path, const QString& prefix)
    {
        m_descriptor[prefix + "current_value"] = std::filesystem::path(path).append("current_value");
        m_descriptor[prefix + "default_value"] = std::filesystem::path(path).append("default_value");
        m_descriptor[prefix + "display_name"] = std::filesystem::path(path).append("display_name");
        m_descriptor[prefix + "max_value"] = std::filesystem::path(path).append("max_value");
        m_descriptor[prefix + "min_value"] = std::filesystem::path(path).append("min_value");
        m_descriptor[prefix + "scalar_increment"] = std::filesystem::path(path).append("scalar_increment");
        m_descriptor[prefix + "steps"] = std::filesystem::path(path).append("steps");
        m_descriptor[prefix + "supported"] = std::filesystem::path(path).append("supported");
        m_descriptor[prefix + "type"] = std::filesystem::path(path).append("type");
    };

    auto buildSstandardAttributesCapData00 = [this] (std::filesystem::path path, const QString& prefix)
    {
        m_descriptor[prefix + "current_value"] = std::filesystem::path(path).append("current_value");
        m_descriptor[prefix + "default_value"] = std::filesystem::path(path).append("default_value");
        m_descriptor[prefix + "display_name"] = std::filesystem::path(path).append("display_name");
        m_descriptor[prefix + "supported"] = std::filesystem::path(path).append("supported");
        m_descriptor[prefix + "type"] = std::filesystem::path(path).append("type");
    };


    std::vector<QString> standardSttributesCapData01 = {
                                                        "apus_pptp_limit","cpu_clp_limit","cpu_ltp_limit","cpu_pl1_tau","cpu_pp_limit","cpu_stp_limit","cpu_tmp_limit",
                                                        "gpu_configurable_tgp","gpu_power_boost","gpu_temperature_limit","gpu_to_cpu_dynamic_boost","gpu_total_onac"
                                                       };

    for (const auto& attr : standardSttributesCapData01)
    {
        std::filesystem::path path = std::filesystem::path(m_path).append(attr.toStdString().c_str());
        if(std::filesystem::exists(path))
        {
            LOG_D(QString("Found Legion Other ").append(attr).append(" driver in path: ") + path.c_str());

            buildSstandardAttributesCapData01(path,attr.toStdString().c_str());
        }
    };


    std::vector<QString> standardSttributesCapData00 = {"fan_full_speed","god_mode_fnq_switchable","instant_boot_ac",
                                                        "instant_boot_usb_power_delivery","flip_to_start","over_drive","igpu_mode"};
    for (const auto& attr : standardSttributesCapData00)
    {
        std::filesystem::path path = std::filesystem::path(m_path).append(attr.toStdString().c_str());
        if(std::filesystem::exists(path))
        {
            LOG_D(QString("Found Legion Other ").append(attr).append(" driver in path: ") + path.c_str());

            buildSstandardAttributesCapData00(path,attr.toStdString().c_str());
        }
    };
}

void SysFsDriverLegionOther::handleKernelEvent(const KernelEvent::Event &event)
{
    LOG_D(__PRETTY_FUNCTION__ + QString(": Kernel event received ACTION=") + event.m_action + ", DRIVER=" + event.m_driver + ", SYSNAME=" + event.m_sysName + ", SUBSYSTEM=" + event.m_subSystem + ", DEVPATH=" + event.m_devPath);

    if(m_blockKernelEvent)
    {
        LOG_D(QString("Kernel event blocked for driver: ") + m_name);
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


namespace {

/*
 * "<mode>=<value>,...", each value by the parser
 */
template<class Value,class Parse>
std::map<ThermalMode,Value> modes(const std::filesystem::path& path,Parse parse)
{
    const QString text = FileIO::read(path);

    if(text.trimmed().isEmpty())
    {
        THROW_EXCEPTION(DataProvider::exception_T,DataProvider::ERROR_CODES::INVALID_DATA,std::string("Invalid power data !").c_str());
    }

    std::map<ThermalMode,Value> values;

    for(const auto& pair : text.split(','))
    {
        const auto modeValue = pair.split('=');

        if(modeValue.size() != 2)
        {
            THROW_EXCEPTION(DataProvider::exception_T,DataProvider::ERROR_CODES::INVALID_DATA,std::string("Invalid power data !").c_str());
        }

        values[static_cast<ThermalMode>(modeValue.at(0).toUInt())] = parse(modeValue.at(1));
    }

    return values;
}

std::map<ThermalMode,quint32> numbers(const std::filesystem::path& path)
{
    return modes<quint32>(path,[](const QString& value) { return value.toUInt(); });
}

}

quint32 SysFsDriverLegionOther::Other::Limit::value() const
{
    return FileIO::read(m_current_value).toUInt();
}

void SysFsDriverLegionOther::Other::Limit::set(quint32 value) const
{
    FileIO::write(m_current_value,value);
}

SysFsDriverLegionOther::Other::Limit::Modes<quint32> SysFsDriverLegionOther::Other::Limit::defaults() const     { return numbers(m_default_value); }
SysFsDriverLegionOther::Other::Limit::Modes<quint32> SysFsDriverLegionOther::Other::Limit::minValues() const    { return numbers(m_min_value); }
SysFsDriverLegionOther::Other::Limit::Modes<quint32> SysFsDriverLegionOther::Other::Limit::maxValues() const    { return numbers(m_max_value); }
SysFsDriverLegionOther::Other::Limit::Modes<quint32> SysFsDriverLegionOther::Other::Limit::increments() const   { return numbers(m_scalar_increment); }
SysFsDriverLegionOther::Other::Limit::Modes<quint32> SysFsDriverLegionOther::Other::Limit::capabilities() const { return numbers(m_supported); }

SysFsDriverLegionOther::Other::Limit::Modes<QList<quint32>> SysFsDriverLegionOther::Other::Limit::steps() const
{
    return modes<QList<quint32>>(m_steps,[](const QString& value) {
        QList<quint32> steps;

        for(const auto& step : value.split('|',Qt::SkipEmptyParts))
        {
            steps.append(step.toUInt());
        }

        return steps;
    });
}

}
