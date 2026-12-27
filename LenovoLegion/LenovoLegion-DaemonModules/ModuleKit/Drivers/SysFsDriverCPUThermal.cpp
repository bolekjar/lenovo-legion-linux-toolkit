// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDriverCPUThermal.h"
#include "../FileIO.h"
#include "../KitLog.h"

#include <SysFs.h>

#include <QHash>
#include <QSet>

#include <algorithm>

namespace LenovoLegionDaemon::Kit {

SysFsDriverCPUThermal::SysFsDriverCPUThermal() : SysFsDriver(DRIVER_NAME,"/sys/devices/system/cpu",{"cpu",{}}) {}

void SysFsDriverCPUThermal::handleKernelEvent(const KernelEvent::Event &event)
{
    if(m_blockKernelEvent || event.m_driver != CPU_DRIVER)
    {
        return;
    }

    LOG_D(QString("CPU thermal: CPU ").append(event.m_sysName).append(' ').append(event.m_action).append(", the cores are found again"));

    init();
    validate();

    emit kernelEvent({
        .m_driverName = DRIVER_NAME,
        .m_action = SubsystemEvent::Action::RELOADED,
        .m_DriverSpecificEventType = "reloaded",
        .m_DriverSpecificEventValue = {}
    });
}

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

    std::sort(cpus.begin(),cpus.end(),[](const std::filesystem::path& a,const std::filesystem::path& b) {
        return QString(a.filename().c_str()).mid(3).toInt() < QString(b.filename().c_str()).mid(3).toInt();
    });

    /*
     * Temperatures of the cores of coretemp by their core_id ("Core 8"), the package of the hwmon by "Package id N"
     */
    QHash<QString,std::filesystem::path> coreTemperatures;

    for(const auto& hwmon : std::filesystem::directory_iterator("/sys/class/hwmon",error))
    {
        if(Module::SysFs::readOptional(hwmon.path() / "name") != QString("coretemp"))
        {
            continue;
        }

        QString                                 package = "0";
        QHash<QString,std::filesystem::path>    cores;

        for(int i = 1; i < 256; ++i)
        {
            const auto label = Module::SysFs::readOptional(hwmon.path() / QString("temp%1_label").arg(i).toStdString());

            if(!label)
            {
                continue;
            }

            if(label->startsWith("Package id "))
            {
                package = label->mid(11);
            }
            else if(label->startsWith("Core "))
            {
                cores.insert(label->mid(5),hwmon.path() / QString("temp%1_input").arg(i).toStdString());
            }
        }

        for(auto it = cores.cbegin(); it != cores.cend(); ++it)
        {
            coreTemperatures.insert(package + ':' + it.key(),it.value());
        }
    }

    /*
     * Temperature of the core of every online thread (coretemp, also without the throttling counters): the threads of
     * a core have the same temperature
     */
    int threads = 0;

    for(const auto& entry : std::filesystem::directory_iterator(m_path,error))
    {
        const std::string name = entry.path().filename().string();

        if(name.size() <= 3 || !name.starts_with("cpu") || !std::all_of(name.begin() + 3,name.end(),[](char c) { return std::isdigit(static_cast<unsigned char>(c)); }))
        {
            continue;
        }

        const auto coreId = Module::SysFs::readOptional(entry.path() / "topology" / "core_id");

        if(!coreId)
        {
            continue;       // offline thread: no topology
        }

        const QString core = Module::SysFs::readOptional(entry.path() / "topology" / "physical_package_id").value_or("0") + ':' + *coreId;

        if(coreTemperatures.contains(core))
        {
            m_descriptor["thread_temp/" + QString(name.c_str()).mid(3)] = coreTemperatures.value(core);
            ++threads;
        }
    }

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
            m_descriptor["core_count/" + core]   = throttle / "core_throttle_count";
            m_descriptor["core_time/" + core]    = throttle / "core_throttle_total_time_ms";
            m_descriptor["core_threads/" + core] = cpu / "topology" / "thread_siblings_list";

            if(coreTemperatures.contains(core))
            {
                m_descriptor["core_temp/" + core] = coreTemperatures.value(core);
            }
        }
    }

    LOG_D(QString("CPU thermal: temperature ").append(m_descriptor.contains("temperature") ? "found" : "not found")
          .append(", throttling counters of ").append(QString::number(packages.size())).append(" packages and ")
          .append(QString::number(cores.size())).append(" cores, core temperature of ").append(QString::number(threads))
          .append(" threads"));
}


namespace {

std::optional<quint64> number(const std::filesystem::path& path)
{
    bool       ok    = false;
    const auto text  = path.empty() ? std::nullopt : FileIO::readOptional(path);
    const auto value = text ? text->trimmed().toULongLong(&ok) : 0;

    return ok ? std::optional<quint64>(value) : std::nullopt;
}

}

SysFsDriverCPUThermal::Thermal::Thermal(const SysFsDriver::DescriptorType& descriptor) :
    m_temperature(descriptor.value("temperature")),
    m_tjMax(descriptor.value("tjmax"))
{
    for(auto it = descriptor.cbegin(); it != descriptor.cend(); ++it)
    {
        if(it.key().startsWith("thread_temp/"))
        {
            m_threadTemperatures.emplace(it.key().mid(12).toInt(),it.value());
        }
        else if(it.key().startsWith("package_count/"))
        {
            const QString id = it.key().mid(14);

            m_packages.emplace_back(id,it.value(),descriptor.value("package_time/" + id));
        }
        else if(it.key().startsWith("core_count/"))
        {
            const QString id = it.key().mid(11);

            m_cores.emplace_back(id,it.value(),descriptor.value("core_time/" + id),descriptor.value("core_temp/" + id),
                                 descriptor.value("core_threads/" + id));
        }
    }
}

std::optional<quint64> SysFsDriverCPUThermal::Thermal::Throttle::count() const  { return number(m_count); }
std::optional<quint64> SysFsDriverCPUThermal::Thermal::Throttle::timeMs() const { return number(m_time); }

std::optional<quint64> SysFsDriverCPUThermal::Thermal::Core::temperature() const
{
    return number(m_temperature);
}

std::optional<QString> SysFsDriverCPUThermal::Thermal::Core::threads() const
{
    return m_threads.empty() ? std::nullopt : FileIO::readOptional(m_threads);
}

std::optional<quint64> SysFsDriverCPUThermal::Thermal::temperature() const { return number(m_temperature); }
std::optional<quint64> SysFsDriverCPUThermal::Thermal::tjMax() const       { return number(m_tjMax); }

std::map<int,std::optional<quint64>> SysFsDriverCPUThermal::Thermal::threadTemperatures() const
{
    std::map<int,std::optional<quint64>>                    result;
    std::map<std::filesystem::path,std::optional<quint64>>  cores;      // the threads of a core share its file

    for(const auto& [cpu,path] : m_threadTemperatures)
    {
        auto core = cores.find(path);

        if(core == cores.end())
        {
            core = cores.emplace(path,number(path)).first;
        }

        result.emplace(cpu,core->second);
    }

    return result;
}

}
