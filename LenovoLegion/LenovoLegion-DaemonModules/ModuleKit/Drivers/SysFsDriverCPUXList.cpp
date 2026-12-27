// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDriverCPUXList.h"

#include "../FileIO.h"
#include "../KitLog.h"

#include <algorithm>

namespace LenovoLegionDaemon::Kit {

SysFsDriverCPUXList::SysFsDriverCPUXList() : SysFsDriver(DRIVER_NAME,"/sys/devices/system/cpu/",{"cpu",{}}) {}

void SysFsDriverCPUXList::init()
{
    LOG_T(__PRETTY_FUNCTION__);

    clean();

    /*
     * CPUX driver
     */
    for(const auto& entry : std::filesystem::directory_iterator(std::filesystem::path(m_path)))
    {
        if(entry.is_directory())
        {

            auto dir = (--entry.path().end())->string();
            if(dir.find("cpu") != std::string::npos && dir.substr(std::string("cpu").size()).size() > 0 && std::isdigit(dir.substr(std::string("cpu").size())[0]))
            {
                LOG_D(QString("Found CPUX driver in path: ") + entry.path().c_str());

                qsizetype cpuIndex = std::stoi(dir.substr(std::string("cpu").size()));

                m_descriptorsInVector.resize(std::max(cpuIndex + 1,m_descriptorsInVector.size()));

                const std::filesystem::path cpu     = std::filesystem::path(m_path).append(std::string("cpu") + std::to_string(cpuIndex));
                const std::filesystem::path cpufreq = cpu / "cpufreq";
                const std::filesystem::path topo    = cpu / "topology";

                auto& descriptor = m_descriptorsInVector[cpuIndex];

                /*
                 * Online state: also of an offline CPU (it has no cpufreq and no topology then)
                 */
                if(std::filesystem::exists(cpu / "online"))
                {
                    descriptor["cpuOnline"] = cpu / "online";
                }

                /*
                 * cpufreq: the files of an online CPU, always the paths (the directory is removed while the CPU is offline
                 * and re-created when the scaling driver changes, e.g. intel_pstate passive -> active); the readers read
                 * them only for an online CPU and tolerate a missing file
                 */
                descriptor["affectedCpus"]                 = cpufreq / "affected_cpus";
                descriptor["cpuInfoMinFreq"]               = cpufreq / "cpuinfo_min_freq";
                descriptor["cpuInfoMaxFreq"]               = cpufreq / "cpuinfo_max_freq";
                descriptor["cpuScalingAvailableGovernors"] = cpufreq / "scaling_available_governors";
                descriptor["cpuScalingGovernor"]           = cpufreq / "scaling_governor";
                descriptor["cpuScalingCurFreq"]            = cpufreq / "scaling_cur_freq";
                descriptor["cpuScalingMinFreq"]            = cpufreq / "scaling_min_freq";
                descriptor["cpuScalingMaxFreq"]            = cpufreq / "scaling_max_freq";

                if(std::filesystem::exists(cpufreq / "base_frequency"))
                {
                    descriptor["cpuBaseFreq"] = cpufreq / "base_frequency";
                }

                if(std::filesystem::exists(topo))
                {
                    LOG_D(QString("Found CPUX topology driver in path: ") + topo.c_str());

                    descriptor["clusterId"]          = topo / "cluster_id";
                    descriptor["physicalPackageId"]  = topo / "physical_package_id";
                    descriptor["coreId"]             = topo / "core_id";
                    descriptor["dieId"]              = topo / "die_id";
                    descriptor["clusterCpusList"]    = topo / "cluster_cpus_list";
                    descriptor["packageCpusList"]    = topo / "package_cpus_list";
                    descriptor["dieCpusList"]        = topo / "die_cpus_list";
                    descriptor["coreCpusList"]       = topo / "core_cpus_list";
                    descriptor["coreSiblingsList"]   = topo / "core_siblings_list";
                    descriptor["threadSiblingsList"] = topo / "thread_siblings_list";
                }
            }
        }
    }
}

void SysFsDriverCPUXList::validate() const
{
    /*
     * The files of the CPUs come and go with the online state and the scaling driver, only the directory is checked
     */
    if(!std::filesystem::exists(m_path))
    {
        THROW_EXCEPTION(exception_T,ERROR_CODES::VALIDATION_ERROR,std::string("Driver not found in path: ").append(m_path.string()));
    }
}

void SysFsDriverCPUXList::handleKernelEvent(const KernelEvent::Event &event)
{
    LOG_D(__PRETTY_FUNCTION__ + QString(": Kernel event received ACTION=") + event.m_action + ", DRIVER=" + event.m_driver + ", SYSNAME=" + event.m_sysName + ", SUBSYSTEM=" + event.m_subSystem + ", DEVPATH=" + event.m_devPath);

    if(m_blockKernelEvent)
    {
        LOG_T(QString("Kernel event blocked for driver: ") + m_name);
        return;
    }

    if(event.m_driver == DRIVER_NAME)
    {
        init();
        validate();

        emit kernelEvent({
            .m_driverName = DRIVER_NAME,
            .m_action = SubsystemEvent::Action::RELOADED,
            .m_DriverSpecificEventType = "reloaded",
            .m_DriverSpecificEventValue = {}
        });
    }
}


namespace {

std::optional<quint32> optionalNumber(const std::filesystem::path& path)
{
    bool       ok    = false;
    const auto text  = path.empty() ? std::nullopt : FileIO::readOptional(path);
    const auto value = text ? text->trimmed().toUInt(&ok) : 0;

    return ok ? std::optional<quint32>(value) : std::nullopt;
}

quint32 number(const std::filesystem::path& path)
{
    return FileIO::read(path).toUInt();
}

// The files of the topology (all of them or no topology)
constexpr const char* TOPOLOGY[] = { "clusterId","physicalPackageId","coreId","dieId","clusterCpusList","packageCpusList","dieCpusList",
                                     "coreCpusList","coreSiblingsList","threadSiblingsList" };

}

SysFsDriverCPUXList::CPUXList::CPU::CPU(const SysFsDriver::DescriptorType& descriptor) :
    m_online(descriptor.value("cpuOnline")),
    m_baseFreq(descriptor.value("cpuBaseFreq")),
    m_infoMinFreq(descriptor.value("cpuInfoMinFreq")),
    m_infoMaxFreq(descriptor.value("cpuInfoMaxFreq")),
    m_scalingCurFreq(descriptor.value("cpuScalingCurFreq")),
    m_scalingMinFreq(descriptor.value("cpuScalingMinFreq")),
    m_scalingMaxFreq(descriptor.value("cpuScalingMaxFreq")),
    m_scalingGovernor(descriptor.value("cpuScalingGovernor")),
    m_availableGovernors(descriptor.value("cpuScalingAvailableGovernors")),
    m_hasTopology(std::all_of(std::begin(TOPOLOGY),std::end(TOPOLOGY),[&descriptor](const char* key) { return descriptor.contains(key); })),
    m_coreId(descriptor.value("coreId")),
    m_dieId(descriptor.value("dieId")),
    m_clusterId(descriptor.value("clusterId")),
    m_physicalPackageId(descriptor.value("physicalPackageId"))
{}

bool SysFsDriverCPUXList::CPUXList::CPU::online() const
{
    return m_online.empty() || FileIO::read(m_online).toUShort() == 1;
}

std::optional<bool> SysFsDriverCPUXList::CPUXList::CPU::optionalOnline() const
{
    if(m_online.empty())
    {
        return true;
    }

    const auto value = FileIO::readOptional(m_online);

    return value ? std::optional<bool>(value->trimmed() == "1") : std::nullopt;
}

void SysFsDriverCPUXList::CPUXList::CPU::setOnline(bool online) const { FileIO::write(m_online,online); }

quint32                SysFsDriverCPUXList::CPUXList::CPU::baseFreq() const            { return number(m_baseFreq); }
std::optional<quint32> SysFsDriverCPUXList::CPUXList::CPU::optionalBaseFreq() const    { return optionalNumber(m_baseFreq); }
quint32                SysFsDriverCPUXList::CPUXList::CPU::infoMinFreq() const         { return number(m_infoMinFreq); }
quint32                SysFsDriverCPUXList::CPUXList::CPU::infoMaxFreq() const         { return number(m_infoMaxFreq); }
std::optional<quint32> SysFsDriverCPUXList::CPUXList::CPU::optionalInfoMinFreq() const { return optionalNumber(m_infoMinFreq); }
std::optional<quint32> SysFsDriverCPUXList::CPUXList::CPU::optionalInfoMaxFreq() const { return optionalNumber(m_infoMaxFreq); }
quint32                SysFsDriverCPUXList::CPUXList::CPU::scalingCurFreq() const      { return number(m_scalingCurFreq); }
quint32                SysFsDriverCPUXList::CPUXList::CPU::scalingMinFreq() const      { return number(m_scalingMinFreq); }
quint32                SysFsDriverCPUXList::CPUXList::CPU::scalingMaxFreq() const      { return number(m_scalingMaxFreq); }

void SysFsDriverCPUXList::CPUXList::CPU::setScalingMinFreq(quint32 khz) const { FileIO::write(m_scalingMinFreq,khz); }
void SysFsDriverCPUXList::CPUXList::CPU::setScalingMaxFreq(quint32 khz) const { FileIO::write(m_scalingMaxFreq,khz); }

std::optional<QString> SysFsDriverCPUXList::CPUXList::CPU::scalingGovernor() const
{
    return m_scalingGovernor.empty() ? std::nullopt : FileIO::readOptional(m_scalingGovernor);
}

void SysFsDriverCPUXList::CPUXList::CPU::setScalingGovernor(std::string_view governor) const { FileIO::write(m_scalingGovernor,governor); }

std::optional<QStringList> SysFsDriverCPUXList::CPUXList::CPU::availableGovernors() const
{
    const auto text = m_availableGovernors.empty() ? std::nullopt : FileIO::readOptional(m_availableGovernors);

    return text ? std::optional<QStringList>(text->split(' ',Qt::SkipEmptyParts)) : std::nullopt;
}

quint32 SysFsDriverCPUXList::CPUXList::CPU::coreId() const            { return number(m_coreId); }
quint32 SysFsDriverCPUXList::CPUXList::CPU::dieId() const             { return number(m_dieId); }
quint32 SysFsDriverCPUXList::CPUXList::CPU::clusterId() const         { return number(m_clusterId); }
quint32 SysFsDriverCPUXList::CPUXList::CPU::physicalPackageId() const { return number(m_physicalPackageId); }

}
