// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "../SysFsDriver.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace LenovoLegionDaemon::Kit {

/*
 * Configuration of the system for the discrete NVIDIA GPU, read for the check of the configuration (GPU_CONFIG): other
 * managers of the GPU, blacklists of the NVIDIA driver, udev rules removing the GPU, the Vulkan / EGL drivers of NVIDIA,
 * the parameters of the NVIDIA driver, nvidia-powerd, global variables choosing the GPU. Only facts, the evaluation is
 * the data provider's. The descriptor has the directories which exist at the start of the daemon, the files in them are
 * read at every request (installed, changed or removed while the daemon runs).
 */
class SysFsDriverGpuConfig : public SysFsDriver
{
public:

    /*
     * A line of a configuration file
     */
    struct Line {
        std::string m_file;
        int         m_number = 0;
        std::string m_text;
    };

    /*
     * Another manager of the GPU: installed (its executable or configuration), its daemon runs, its files in the system
     */
    struct Manager {
        std::string              m_name;
        bool                     m_installed = false;
        bool                     m_running   = false;
        std::vector<std::string> m_files;
    };

    /*
     * State of a systemd service
     */
    struct Service {
        bool m_installed = false;   // the unit file exists
        bool m_enabled   = false;   // linked to a target (systemctl enable)
        bool m_running   = false;   // its process runs
    };

    struct Config {

        Config(const SysFsDriver::DescriptorType& descriptor) :
            m_proc(descriptor.value("proc")),
            m_etc(descriptor.value("etc")),
            m_usrBin(descriptor.value("usr_bin")),
            m_usrSbin(descriptor.value("usr_sbin")),
            m_sysModule(descriptor.value("sys_module")),
            m_systemdEtc(descriptor.value("systemd_etc")),
            m_modprobe(directories(descriptor,"modprobe")),
            m_udev(directories(descriptor,"udev")),
            m_vulkanIcd(directories(descriptor,"vulkan_icd")),
            m_eglVendor(directories(descriptor,"egl_vendor")),
            m_environmentD(directories(descriptor,"environment_d")),
            m_systemdUnits(directories(descriptor,"systemd_units"))
        {}

        std::vector<Manager> managers() const;

        // supergfxd: "mode" of /etc/supergfxd.conf ("Integrated", "Hybrid", ...), empty without it
        std::string supergfxdMode() const;

        // Lines of the modprobe configuration which blacklist the NVIDIA driver or disable it (install ... /bin/false)
        std::vector<Line> driverBlacklists() const;

        // udev rules which remove a device of NVIDIA (vendor 0x10de) from the system
        std::vector<Line> removeRules() const;

        // The NVIDIA driver is installed (its EGL / Vulkan driver, nvidia-smi) / loaded (/proc/driver/nvidia)
        bool nvidiaInstalled() const;
        bool nvidiaLoaded() const;

        // Vulkan driver of NVIDIA: the active JSON file, a renamed one (supergfxd: nvidia_icd.json_inactive)
        std::vector<std::string> vulkanIcds() const;
        std::vector<std::string> vulkanIcdsInactive() const;

        // EGL vendor of NVIDIA (glvnd 10_nvidia.json)
        bool eglVendor() const;

        // Parameters of the loaded NVIDIA driver (/proc/driver/nvidia/params, "DynamicPowerManagement": "3")
        std::map<std::string,std::string> driverParameters() const;

        // nvidia_drm modeset (Y / N), empty without the module
        std::string drmModeset() const;

        Service service(const std::string& name,const std::string& process) const;

        // Lines of the global environment which choose the GPU (/etc/environment, environment.d)
        std::vector<Line> gpuVariables() const;

        /*
         * Directories of the descriptor (empty paths without them); the lists in their order, the administrator's (/etc)
         * before the packages' (/usr/lib, /lib)
         */
        const std::filesystem::path m_proc;         // /proc (the processes, /proc/driver/nvidia of the loaded driver)
        const std::filesystem::path m_etc;          // /etc (environment, the configuration of the other managers)
        const std::filesystem::path m_usrBin;       // /usr/bin (the programs of the other managers, nvidia-smi)
        const std::filesystem::path m_usrSbin;      // /usr/sbin
        const std::filesystem::path m_sysModule;    // /sys/module (nvidia_drm of the loaded driver)
        const std::filesystem::path m_systemdEtc;   // /etc/systemd/system (the services enabled)

        const std::vector<std::filesystem::path> m_modprobe;     // modprobe.d
        const std::vector<std::filesystem::path> m_udev;         // udev/rules.d
        const std::vector<std::filesystem::path> m_vulkanIcd;    // vulkan/icd.d
        const std::vector<std::filesystem::path> m_eglVendor;    // glvnd/egl_vendor.d
        const std::vector<std::filesystem::path> m_environmentD; // environment.d
        const std::vector<std::filesystem::path> m_systemdUnits; // the unit directories of systemd

    private:

        // "<prefix>0", "<prefix>1", ... of the descriptor in their order
        static std::vector<std::filesystem::path> directories(const SysFsDriver::DescriptorType& descriptor,const QString& prefix);
    };

public:

    explicit SysFsDriverGpuConfig();
    ~SysFsDriverGpuConfig() override = default;

    void init() override;

public:

    static constexpr const char* DRIVER_NAME =  "__system_gpu_config__";
};

}
