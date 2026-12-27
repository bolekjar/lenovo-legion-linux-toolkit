// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDriverCPUIntelPState.h"
#include "../FileIO.h"
#include "../KitLog.h"

#include <SysFs.h>

#include <algorithm>
#include <vector>


namespace LenovoLegionDaemon::Kit {

SysFsDriverCPUIntelPState::SysFsDriverCPUIntelPState() : SysFsDriver(DRIVER_NAME,"/sys/devices/system/cpu/intel_pstate",{"cpu",{}})
{

}

void SysFsDriverCPUIntelPState::init()
{
    LOG_D(__PRETTY_FUNCTION__);

    clean();

    if(std::filesystem::exists(std::filesystem::path(m_path)))
    {
        LOG_D(QString("CPU Intel P-State driver found in path: ") + m_path.c_str());

        if(std::filesystem::exists(std::filesystem::path(m_path).append("hwp_dynamic_boost")))
        {
            m_descriptor["hwp_dynamic_boost"] = std::filesystem::path(m_path).append("hwp_dynamic_boost");
        }

        if(std::filesystem::exists(std::filesystem::path(m_path).append("max_perf_pct")))
        {
            m_descriptor["max_perf_pct"] = std::filesystem::path(m_path).append("max_perf_pct");
        }

        if(std::filesystem::exists(std::filesystem::path(m_path).append("min_perf_pct")))
        {
            m_descriptor["min_perf_pct"] = std::filesystem::path(m_path).append("min_perf_pct");
        }

        if(std::filesystem::exists(std::filesystem::path(m_path).append("no_turbo")))
        {
            m_descriptor["no_turbo"] = std::filesystem::path(m_path).append("no_turbo");
        }

        if(std::filesystem::exists(std::filesystem::path(m_path).append("status")))
        {
            m_descriptor["status"] = std::filesystem::path(m_path).append("status");
        }

        /*
         * Energy performance preference of the policies handled by intel_pstate (active mode only, not intel_cpufreq)
         */
        std::error_code                    error;
        std::vector<std::filesystem::path> policies;

        for(const auto& entry : std::filesystem::directory_iterator("/sys/devices/system/cpu/cpufreq",error))
        {
            policies.push_back(entry.path());
        }

        /*
         * The policies of the offline CPUs are inactive (their files can not be read, -EBUSY) and skipped: the scaling
         * driver is not read; the driver is initialized again when a CPU goes online / offline
         */
        std::sort(policies.begin(),policies.end());

        for(const auto& policy : policies)
        {
            const std::filesystem::directory_entry entry(policy);
            const std::filesystem::path epp = entry.path() / "energy_performance_preference";

            if(!entry.path().filename().string().starts_with("policy") || !std::filesystem::exists(epp))
            {
                continue;
            }

            if(Module::SysFs::readOptional(entry.path() / "scaling_driver") != QString("intel_pstate"))
            {
                continue;
            }

            m_descriptor[QString("epp/").append(entry.path().filename().c_str())]      = epp;
            m_descriptor[QString("governor/").append(entry.path().filename().c_str())] = entry.path() / "scaling_governor";

            if(std::filesystem::exists(entry.path() / "energy_performance_available_preferences"))
            {
                m_descriptor[QString("epp_available/").append(entry.path().filename().c_str())] = entry.path() / "energy_performance_available_preferences";
            }
        }
    }
    else
    {
        LOG_D(QString("CPU Intel P-State driver not found in path: ") + m_path.c_str());
    }
}


void SysFsDriverCPUIntelPState::handleKernelEvent(const KernelEvent::Event &event)
{
    LOG_D(__PRETTY_FUNCTION__ + QString(": Kernel event received ACTION=") + event.m_action + ", DRIVER=" + event.m_driver + ", SYSNAME=" + event.m_sysName + ", SUBSYSTEM=" + event.m_subSystem + ", DEVPATH=" + event.m_devPath);

    if(m_blockKernelEvent)
    {
        LOG_T(QString("Kernel event blocked for driver: ") + m_name);
        return;
    }

    /*
     * A CPU online / offline (processor): its policy is active / inactive, the EPP files are found again
     */
    if(event.m_driver == DRIVER_NAME || event.m_subSystem == "cpu")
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


QString SysFsDriverCPUIntelPState::IntelPState::status() const                      { return FileIO::read(m_status); }
void    SysFsDriverCPUIntelPState::IntelPState::setStatus(std::string_view status) const { FileIO::write(m_status,status); }

bool SysFsDriverCPUIntelPState::IntelPState::Switch::enabled() const { return FileIO::read(m_path).toUShort() == 1; }

std::optional<bool> SysFsDriverCPUIntelPState::IntelPState::Switch::optionalEnabled() const
{
    const auto value = m_path.empty() ? std::nullopt : FileIO::readOptional(m_path);

    return value ? std::optional<bool>(value->trimmed() == "1") : std::nullopt;
}

void SysFsDriverCPUIntelPState::IntelPState::Switch::setEnabled(bool enabled) const { FileIO::write(m_path,enabled); }

quint32 SysFsDriverCPUIntelPState::IntelPState::Percent::value() const { return FileIO::read(m_path).toUInt(); }

std::optional<quint32> SysFsDriverCPUIntelPState::IntelPState::Percent::optionalValue() const
{
    bool       ok    = false;
    const auto text  = m_path.empty() ? std::nullopt : FileIO::readOptional(m_path);
    const auto value = text ? text->trimmed().toUInt(&ok) : 0;

    return ok ? std::optional<quint32>(value) : std::nullopt;
}

void SysFsDriverCPUIntelPState::IntelPState::Percent::set(quint32 percent) const { FileIO::write(m_path,percent); }

}
