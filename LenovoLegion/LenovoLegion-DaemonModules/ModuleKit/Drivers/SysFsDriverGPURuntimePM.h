// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "../SysFsDriver.h"

#include <string>
#include <vector>

namespace LenovoLegionDaemon::Kit {

/*
 * Runtime power management of the discrete NVIDIA GPU: the PCI display device of NVIDIA (vendor 0x10de, class 0x03),
 * its power/control (auto / on), power/runtime_status and the counters of the time awake / suspended
 */
class SysFsDriverGPURuntimePM : public SysFsDriver
{
public:

    /*
     * A process which holds the GPU open
     */
    struct Process {
        quint32                  m_pid = 0;
        std::string              m_name;      // the name of the executable (the command name when it is not readable)
        std::string              m_user;      // the owner (the user name, the uid without the name)
        std::vector<std::string> m_devices;   // the device files open: "nvidia0", "card1", "renderD128"
    };

    struct RuntimePM {

        RuntimePM(const SysFsDriver::DescriptorType& descriptor) :
            m_control(descriptor.value("control")),
            m_status(descriptor.value("runtime_status")),
            m_device(descriptor.value("device")),
            m_activeTime(descriptor.value("runtime_active_time")),
            m_suspendedTime(descriptor.value("runtime_suspended_time")),
            m_nvidiaInformation(descriptor.value("nvidia_information")),
            m_drm(descriptor.value("drm")),
            m_proc(descriptor.value("proc"))
        {}

        /*
         * The processes which hold the GPU open: its device files (/dev/nvidiaN, the DRM card and render node) in
         * /proc/<pid>/fd, the GPU is not touched (it stays suspended). Without the calling process (the daemon: NVML).
         */
        std::vector<Process> processes() const;

        const std::filesystem::path m_control;   // power/control (rw)
        const std::filesystem::path m_status;    // power/runtime_status
        const std::filesystem::path m_device;    // the PCI device (its name is the address)
        const std::filesystem::path m_activeTime;    // power/runtime_active_time (ms, monotonic), empty path without it
        const std::filesystem::path m_suspendedTime; // power/runtime_suspended_time (ms, monotonic)
        const std::filesystem::path m_nvidiaInformation; // /proc/driver/nvidia/gpus/<address>/information (its "Device Minor": /dev/nvidiaN), only while the NVIDIA driver is loaded
        const std::filesystem::path m_drm;           // drm of the PCI device (cardN, renderDN: /dev/dri/...)
        const std::filesystem::path m_proc;          // /proc (the processes)
    };

public:

    explicit SysFsDriverGPURuntimePM();
    ~SysFsDriverGPURuntimePM() override = default;

    void init() override;

public:

    static constexpr const char* DRIVER_NAME =  "__system_gpu_runtime_pm__";
};

}
