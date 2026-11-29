// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDriverCPUThermal.h"
#include "../KitLog.h"

#include <SysFs.h>

#include <QSet>

#include <algorithm>

namespace LenovoLegionDaemon::Kit {

SysFsDriverCPUThermal::SysFsDriverCPUThermal() : SysFsDriver(DRIVER_NAME,"/sys/devices/system/cpu",{}) {}

void SysFsDriverCPUThermal::init()
{
    LOG_D(__PRETTY_FUNCTION__);

    clean();

    std::error_code error;

    /*
     * Package temperature: coretemp "Package id N" or k10temp Tctl
     */
    for(const auto& hwmon : std::filesystem::directory_iterator("/sys/class/hwmon",error))
    {
        const QString name = Module::SysFs::readOptional(hwmon.path() / "name").value_or(QString());

        if(name != "coretemp" && name != "k10temp")
        {
            continue;
        }

        for(int i = 1; i < 64; ++i)
        {
            const auto label = Module::SysFs::readOptional(hwmon.path() / QString("temp%1_label").arg(i).toStdString());

            if(label && (label->startsWith("Package") || *label == "Tctl"))
            {
                m_descriptor["temperature"] = hwmon.path() / QString("temp%1_input").arg(i).toStdString();

                if(const auto crit = hwmon.path() / QString("temp%1_crit").arg(i).toStdString(); std::filesystem::exists(crit))
                {
                    m_descriptor["tjmax"] = crit;
                }

                break;
            }
        }

        if(m_descriptor.contains("temperature"))
        {
            break;
        }
    }

    /*
     * Thermal throttling counters (Intel): the first thread of every package and of every core
     */
    std::vector<std::filesystem::path> cpus;

    for(const auto& entry : std::filesystem::directory_iterator(m_path,error))
    {
        const std::string name = entry.path().filename().string();

        if(name.size() > 3 && name.starts_with("cpu") && std::all_of(name.begin() + 3,name.end(),[](char c) { return std::isdigit(static_cast<unsigned char>(c)); }) &&
           std::filesystem::exists(entry.path() / "thermal_throttle"))
        {
            cpus.push_back(entry.path());
        }
    }

    std::sort(cpus.begin(),cpus.end());

    QSet<QString> packages;
    QSet<QString> cores;

    for(const auto& cpu : cpus)
    {
        const QString               name     = cpu.filename().c_str();
        const QString               package  = Module::SysFs::readOptional(cpu / "topology" / "physical_package_id").value_or("0");
        const QString               core     = package + ':' + Module::SysFs::readOptional(cpu / "topology" / "core_id").value_or(name);
        const std::filesystem::path throttle = cpu / "thermal_throttle";

        if(!packages.contains(package) && std::filesystem::exists(throttle / "package_throttle_count"))
        {
            packages.insert(package);
            m_descriptor["package_count/" + package] = throttle / "package_throttle_count";
            m_descriptor["package_time/" + package]  = throttle / "package_throttle_total_time_ms";
        }

        if(!cores.contains(core) && std::filesystem::exists(throttle / "core_throttle_count"))
        {
            cores.insert(core);
            m_descriptor["core_count/" + core] = throttle / "core_throttle_count";
            m_descriptor["core_time/" + core]  = throttle / "core_throttle_total_time_ms";
        }
    }

    LOG_D(QString("CPU thermal: temperature ").append(m_descriptor.contains("temperature") ? "found" : "not found")
          .append(", throttling counters of ").append(QString::number(packages.size())).append(" packages and ")
          .append(QString::number(cores.size())).append(" cores"));
}

}
