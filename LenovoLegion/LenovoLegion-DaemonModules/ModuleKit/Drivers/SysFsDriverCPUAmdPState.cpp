// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDriverCPUAmdPState.h"
#include "../FileIO.h"
#include "../KitLog.h"

#include <SysFs.h>

#include <algorithm>

namespace LenovoLegionDaemon::Kit {

namespace {

const std::filesystem::path CPUFREQ_PATH = "/sys/devices/system/cpu/cpufreq";

/*
 * Scaling driver of a cpufreq policy ("amd-pstate", "amd-pstate-epp")
 */
QString scalingDriver(const std::filesystem::path& policy)
{
    return Module::SysFs::readOptional(policy / "scaling_driver").value_or(QString());
}

}

SysFsDriverCPUAmdPState::SysFsDriverCPUAmdPState() : SysFsDriver(DRIVER_NAME,"/sys/devices/system/cpu/amd_pstate",{"cpu",{}}) {}

void SysFsDriverCPUAmdPState::handleKernelEvent(const KernelEvent::Event &event)
{
    if(m_blockKernelEvent)
    {
        return;
    }

    /*
     * A CPU online / offline: the policies of the offline CPUs are inactive (their files can not be read), the
     * boost and EPP files are found again
     */
    if(event.m_subSystem == "cpu")
    {
        LOG_D(QString("AMD P-State: CPU ").append(event.m_sysName).append(' ').append(event.m_action).append(", the policies found again"));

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

void SysFsDriverCPUAmdPState::init()
{
    LOG_D(__PRETTY_FUNCTION__);

    clean();

    const std::filesystem::path status = std::filesystem::path(m_path) / "status";

    if(!std::filesystem::exists(status))
    {
        LOG_D(QString("CPU AMD P-State driver not found in path: ") + m_path.c_str());
        return;
    }

    LOG_D(QString("CPU AMD P-State driver found in path: ") + m_path.c_str());

    m_descriptor["status"] = status;

    if(std::filesystem::exists(std::filesystem::path(m_path) / "prefcore"))
    {
        m_descriptor["prefcore"] = std::filesystem::path(m_path) / "prefcore";
    }

    /*
     * Policies handled by amd-pstate (none in the mode "disable"): boost and EPP
     */
    std::error_code                    error;
    std::vector<std::filesystem::path> policies;

    for(const auto& entry : std::filesystem::directory_iterator(CPUFREQ_PATH,error))
    {
        if(entry.path().filename().string().starts_with("policy") && scalingDriver(entry.path()).startsWith("amd-pstate"))
        {
            policies.push_back(entry.path());
        }
    }

    std::sort(policies.begin(),policies.end());

    if(std::filesystem::exists(CPUFREQ_PATH / "boost"))
    {
        m_descriptor["boost"] = CPUFREQ_PATH / "boost";
    }
    else
    {
        for(const auto& policy : policies)
        {
            if(std::filesystem::exists(policy / "boost"))
            {
                m_descriptor[QString("boost/").append(policy.filename().c_str())] = policy / "boost";
            }
        }
    }

    for(const auto& policy : policies)
    {
        if(std::filesystem::exists(policy / "energy_performance_preference"))
        {
            m_descriptor[QString("epp/").append(policy.filename().c_str())]      = policy / "energy_performance_preference";
            m_descriptor[QString("governor/").append(policy.filename().c_str())] = policy / "scaling_governor";

            if(std::filesystem::exists(policy / "energy_performance_available_preferences"))
            {
                m_descriptor[QString("epp_available/").append(policy.filename().c_str())] = policy / "energy_performance_available_preferences";
            }
        }
    }
}


SysFsDriverCPUAmdPState::AmdPState::AmdPState(const SysFsDriver::DescriptorType& descriptor) :
    m_status(descriptor.value("status")),
    m_prefcore(descriptor.value("prefcore")),
    m_eppPolicies(CpufreqEppPolicy::of(descriptor))
{
    for(auto it = descriptor.cbegin(); it != descriptor.cend(); ++it)
    {
        if(it.key().startsWith("boost"))
        {
            m_boosts.emplace_back(it.value());
        }
    }
}

QString SysFsDriverCPUAmdPState::AmdPState::status() const                        { return FileIO::read(m_status).trimmed(); }
void    SysFsDriverCPUAmdPState::AmdPState::setStatus(std::string_view status) const { FileIO::write(m_status,status); }
QString SysFsDriverCPUAmdPState::AmdPState::prefcore() const                      { return FileIO::read(m_prefcore).trimmed(); }

bool SysFsDriverCPUAmdPState::AmdPState::Boost::enabled() const                { return FileIO::read(m_path).trimmed() == "1"; }
void SysFsDriverCPUAmdPState::AmdPState::Boost::setEnabled(bool enabled) const { FileIO::write(m_path,enabled); }

}
