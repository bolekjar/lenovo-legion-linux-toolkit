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
        std::string              m_executable;  // the path of the executable, empty when it is not readable
        quint64                  m_startTime = 0; // start of the process, seconds since the epoch (0 unknown)
        quint32                  m_parentPid = 0;
        std::string              m_parentName;
        std::string              m_unit;        // the systemd unit of its cgroup (e.g. app-Hyprland-chrome-1234.scope)
        std::string              m_flatpakId;   // the application ID of a Flatpak (from the unit app-flatpak-<id>-<n>.scope)
        std::vector<std::string> m_offload;     // the variables of the GPU choice at its start ("__NV_PRIME_RENDER_OFFLOAD=1"),
                                                // only these are read from /proc/<pid>/environ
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
         * /proc/<pid>/fd, the GPU is not touched (it stays suspended). Without the calling process (the daemon: NVML)
         * unless includeSelf (nothing may hold the GPU before it is removed).
         */
        std::vector<Process> processes(bool includeSelf = false) const;

        /*
         * The device files of the GPU: /dev/nvidiaN (while the NVIDIA driver is loaded), /dev/dri/cardN, /dev/dri/renderDN
         */
        std::vector<std::string> deviceFiles() const;

        const std::filesystem::path m_control;   // power/control (rw)
        const std::filesystem::path m_status;    // power/runtime_status
        const std::filesystem::path m_device;    // the PCI device (its name is the address)
        const std::filesystem::path m_activeTime;    // power/runtime_active_time (ms, monotonic), empty path without it
        const std::filesystem::path m_suspendedTime; // power/runtime_suspended_time (ms, monotonic)
        const std::filesystem::path m_nvidiaInformation; // /proc/driver/nvidia/gpus/<address>/information (its "Device Minor": /dev/nvidiaN), empty path without the NVIDIA driver
        const std::filesystem::path m_drm;           // drm of the PCI device (cardN, renderDN: /dev/dri/...), empty path without nvidia_drm
        const std::filesystem::path m_proc;          // /proc (the processes)
    };

public:

    explicit SysFsDriverGPURuntimePM();
    ~SysFsDriverGPURuntimePM() override = default;

    void init() override;
    void handleKernelEvent(const KernelEvent::Event& event) override;

public:

    static constexpr const char* DRIVER_NAME =  "__system_gpu_runtime_pm__";
};

}
