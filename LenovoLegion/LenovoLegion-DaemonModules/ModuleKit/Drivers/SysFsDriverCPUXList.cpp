// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDriverCPUXList.h"

#include "../KitLog.h"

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

}

