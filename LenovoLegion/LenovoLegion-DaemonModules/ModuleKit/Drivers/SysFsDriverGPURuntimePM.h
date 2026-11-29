// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "../SysFsDriver.h"

namespace LenovoLegionDaemon::Kit {

/*
 * Runtime power management of the discrete NVIDIA GPU: the PCI display device of NVIDIA (vendor 0x10de, class 0x03),
 * its power/control (auto / on), power/runtime_status and the counters of the time awake / suspended
 */
class SysFsDriverGPURuntimePM : public SysFsDriver
{
public:

    struct RuntimePM {

        RuntimePM(const SysFsDriver::DescriptorType& descriptor) :
            m_control(descriptor.value("control")),
            m_status(descriptor.value("runtime_status")),
            m_device(descriptor.value("device")),
            m_activeTime(descriptor.value("runtime_active_time")),
            m_suspendedTime(descriptor.value("runtime_suspended_time"))
        {}

        const std::filesystem::path m_control;   // power/control (rw)
        const std::filesystem::path m_status;    // power/runtime_status
        const std::filesystem::path m_device;    // the PCI device (its name is the address)
        const std::filesystem::path m_activeTime;    // power/runtime_active_time (ms, monotonic), empty path without it
        const std::filesystem::path m_suspendedTime; // power/runtime_suspended_time (ms, monotonic)
    };

public:

    explicit SysFsDriverGPURuntimePM();
    ~SysFsDriverGPURuntimePM() override = default;

    void init() override;

public:

    static constexpr const char* DRIVER_NAME =  "__system_gpu_runtime_pm__";
};

}
