// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDataProviderGPUConfig.h"

#include <Drivers/SysFsDriverGPURuntimePM.h>

#include <KitLog.h>

namespace LenovoLegionDaemon::Kit {

namespace {

constexpr auto OK       = legion::messages::GpuConfig_State_STATE_OK;
constexpr auto WARNING  = legion::messages::GpuConfig_State_STATE_WARNING;
constexpr auto CONFLICT = legion::messages::GpuConfig_State_STATE_CONFLICT;

/*
 * "file:line: text" of the lines found, one per line
 */
QString lines(const std::vector<SysFsDriverGpuConfig::Line>& found)
{
    QStringList result;

    for(const auto& line : found)
    {
        result << QString("%1:%2: %3").arg(QString::fromStdString(line.m_file)).arg(line.m_number).arg(QString::fromStdString(line.m_text));
    }

    return result.join('\n');
}

QString list(const std::vector<std::string>& values)
{
    QStringList result;

    for(const auto& value : values)
    {
        result << QString::fromStdString(value);
    }

    return result.join(", ");
}

}

SysFsDataProviderGPUConfig::SysFsDataProviderGPUConfig(SysFsDriverManager* sysFsDriverManager) : SysFsDataProvider(sysFsDriverManager,dataType) {}

QByteArray SysFsDataProviderGPUConfig::serializeAndGetData()
{
    legion::messages::GpuConfig config;

    LOG_T(__PRETTY_FUNCTION__);

    if(m_sysFsDriverManager->isLoaded(SysFsDriverGpuConfig::DRIVER_NAME))
    {
        const SysFsDriverGpuConfig::Config system(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverGpuConfig::DRIVER_NAME));

        /*
         * Without the NVIDIA driver installed nothing to check (a notebook with the iGPU only, nouveau)
         */
        if(system.nvidiaInstalled())
        {
            config.set_checked(true);

            checkManagers(config,system);
            checkDriver(config,system);
            checkGraphicsDrivers(config,system);
            checkPowerManagement(config,system);
            checkVariables(config,system);
        }
    }

    return serializeMessage(config);
}

QByteArray SysFsDataProviderGPUConfig::deserializeAndSetData(const QByteArray &)
{
    return {};
}

QByteArray SysFsDataProviderGPUConfig::settableData(const QByteArray &data, Origin)
{
    return settableMessage<legion::messages::GpuConfig>(data,[](legion::messages::GpuConfig& config) { config.Clear(); });
}

void SysFsDataProviderGPUConfig::add(legion::messages::GpuConfig &config,const char* id,State state,const QString &title,const QString &detail,const QString &advice)
{
    auto* check = config.add_checks();

    check->set_id(id);
    check->set_state(state);
    check->set_title(title.toStdString());
    check->set_detail(detail.toStdString());

    if(!advice.isEmpty())
    {
        check->set_advice(advice.toStdString());
    }
}

void SysFsDataProviderGPUConfig::checkManagers(legion::messages::GpuConfig &config,const SysFsDriverGpuConfig::Config &system) const
{
    bool found = false;

    for(const auto& manager : system.managers())
    {
        if(!manager.m_installed && !manager.m_running && manager.m_files.empty())
        {
            continue;
        }

        found = true;

        const QString name  = QString::fromStdString(manager.m_name);
        const QString files = manager.m_files.empty() ? QString() : QString("\nIts files: ").append(list(manager.m_files));

        QString detail = QString("%1 switches the GPU itself, without the firmware of Lenovo; two managers of the GPU work against each other.").arg(name);

        if(manager.m_name == "supergfxd")
        {
            const QString mode = QString::fromStdString(system.supergfxdMode());

            detail = QString("supergfxd%1 switches the GPU itself, without the firmware of Lenovo: in the dGPU only mode it does not see the "
                             "discrete GPU (the display is connected to it), its Integrated mode kills the processes of the discrete GPU and "
                             "removes it from the system; it blacklists the NVIDIA driver and disables its Vulkan driver.")
                         .arg(mode.isEmpty() ? QString() : QString(" (its mode: %1)").arg(mode));
        }

        if(manager.m_running)
        {
            add(config,("manager-" + manager.m_name).c_str(),CONFLICT,QString("%1 runs").arg(name),detail + files,
                QString("Use one manager of the GPU: Lenovo Legion Linux Toolkit sets the GPU modes through the firmware (Device page). "
                        "Stop and disable %1 and remove the changes it left.").arg(name));
        }
        else
        {
            add(config,("manager-" + manager.m_name).c_str(),WARNING,
                manager.m_installed ? QString("%1 is installed").arg(name) : QString("Files of %1 are left in the system").arg(name),
                detail + files,
                QString("Remove %1 or its files if you do not use it: it may switch the GPU or keep its changes.").arg(name));
        }
    }

    if(!found)
    {
        add(config,"managers",OK,"No other manager of the GPU","supergfxd, optimus-manager, system76-power, Bumblebee and EnvyControl were not found.");
    }
}

void SysFsDataProviderGPUConfig::checkDriver(legion::messages::GpuConfig &config,const SysFsDriverGpuConfig::Config &system) const
{
    if(const auto blacklists = system.driverBlacklists(); !blacklists.empty())
    {
        add(config,"driver-blacklist",CONFLICT,"The NVIDIA driver is blacklisted",
            "The modprobe configuration does not let the NVIDIA driver load automatically: the discrete GPU can not be used "
            "(only a driver loaded by other means, e.g. the initramfs, works).\n" + lines(blacklists),
            "Remove the lines (a file of another GPU manager: the file), or the manager which wrote them.");
    }
    else
    {
        add(config,"driver-blacklist",OK,"The NVIDIA driver is not blacklisted","No modprobe configuration disables the NVIDIA driver.");
    }

    if(const auto rules = system.removeRules(); !rules.empty())
    {
        add(config,"udev-remove",CONFLICT,"A udev rule removes the NVIDIA GPU",
            "The rule removes the discrete GPU from the system at the start (e.g. EnvyControl in its integrated mode).\n" + lines(rules),
            "Remove the rule (its file) if you want to use the discrete GPU.");
    }
    else
    {
        add(config,"udev-remove",OK,"No udev rule removes the NVIDIA GPU","No udev rule removes a device of NVIDIA.");
    }
}

void SysFsDataProviderGPUConfig::checkGraphicsDrivers(legion::messages::GpuConfig &config,const SysFsDriverGpuConfig::Config &system) const
{
    const auto icds     = system.vulkanIcds();
    const auto inactive = system.vulkanIcdsInactive();

    if(icds.empty() && !inactive.empty())
    {
        add(config,"vulkan-icd",CONFLICT,"Vulkan on the NVIDIA GPU is off",
            "The Vulkan driver of NVIDIA was renamed (supergfxd does it in its Integrated mode): Vulkan games and applications can not "
            "use the discrete GPU.\n" + QString::fromStdString(inactive.front()),
            "Rename the file back (without \"_inactive\") or switch supergfxd to Hybrid.");
    }
    else if(icds.empty())
    {
        add(config,"vulkan-icd",WARNING,"No Vulkan driver of NVIDIA",
            "No Vulkan driver of NVIDIA (nvidia_icd.json) was found: Vulkan applications can not use the discrete GPU.",
            "Install the Vulkan part of the NVIDIA driver (e.g. nvidia-utils, libnvidia-gl).");
    }
    else
    {
        add(config,"vulkan-icd",OK,"The Vulkan driver of NVIDIA is active",list(icds));
    }

    if(system.eglVendor())
    {
        add(config,"egl-vendor",OK,"The EGL driver of NVIDIA is installed","10_nvidia.json of glvnd: OpenGL / EGL applications can use the discrete GPU.");
    }
    else
    {
        add(config,"egl-vendor",WARNING,"No EGL driver of NVIDIA",
            "The EGL vendor file of NVIDIA (glvnd 10_nvidia.json) was not found: EGL applications (Wayland) can not use the discrete GPU.",
            "Install the OpenGL part of the NVIDIA driver.");
    }

    if(const std::string modeset = system.drmModeset(); modeset == "N")
    {
        add(config,"drm-modeset",CONFLICT,"Kernel modesetting of NVIDIA is off",
            "nvidia_drm modeset=0: Wayland compositors can not use the NVIDIA GPU (the outputs of the GPU, the dGPU only mode).",
            "Set the parameter nvidia_drm.modeset=1 (the kernel command line or a modprobe option); it is the default of the newer drivers.");
    }
    else if(modeset == "Y")
    {
        add(config,"drm-modeset",OK,"Kernel modesetting of NVIDIA is on","nvidia_drm modeset=1, needed by Wayland compositors.");
    }
}

void SysFsDataProviderGPUConfig::checkPowerManagement(legion::messages::GpuConfig &config,const SysFsDriverGpuConfig::Config &system) const
{
    if(system.nvidiaLoaded())
    {
        const auto parameters = system.driverParameters();

        if(const auto power = parameters.find("DynamicPowerManagement"); power != parameters.end())
        {
            if(power->second == "0")
            {
                add(config,"runtime-pm",WARNING,"Runtime power management of the NVIDIA driver is off",
                    "NVreg_DynamicPowerManagement=0: the discrete GPU is never powered down, it uses 5 - 15 W also when no application needs it.",
                    "Remove the option NVreg_DynamicPowerManagement=0 (modprobe configuration): the default of the driver powers the GPU down.");
            }
            else
            {
                add(config,"runtime-pm",OK,"Runtime power management of the NVIDIA driver is on",
                    QString("NVreg_DynamicPowerManagement=%1: the discrete GPU is powered down when it is idle.").arg(QString::fromStdString(power->second)));
            }
        }
    }

    if(m_sysFsDriverManager->isLoaded(SysFsDriverGPURuntimePM::DRIVER_NAME))
    {
        const SysFsDriverGPURuntimePM::RuntimePM pm(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverGPURuntimePM::DRIVER_NAME));

        if(getData(pm.m_control).trimmed() == "on")
        {
            add(config,"pci-power-control",WARNING,"The discrete GPU is never powered down (PCI)",
                "power/control of the PCI device is \"on\": the runtime power management of the kernel is off for the GPU.",
                "Enable \"Power down when idle\" on the GPU page.");
        }
    }

    if(const auto powerd = system.service("nvidia-powerd","nvidia-powerd"); powerd.m_installed && system.nvidiaLoaded())
    {
        if(!powerd.m_enabled)
        {
            add(config,"dynamic-boost",WARNING,"nvidia-powerd is not enabled",
                "nvidia-powerd moves power between the CPU and the GPU (Dynamic Boost): without it the GPU does not get its full power in games.",
                "Enable it: systemctl enable --now nvidia-powerd");
        }
        else if(!powerd.m_running)
        {
            add(config,"dynamic-boost",WARNING,"nvidia-powerd does not run",
                "nvidia-powerd is enabled but does not run (it failed or was stopped): the GPU does not get its full power in games.",
                "See journalctl -u nvidia-powerd; start it again: systemctl restart nvidia-powerd");
        }
        else
        {
            add(config,"dynamic-boost",OK,"nvidia-powerd runs","Dynamic Boost: the power moves between the CPU and the GPU.");
        }
    }
}

void SysFsDataProviderGPUConfig::checkVariables(legion::messages::GpuConfig &config,const SysFsDriverGpuConfig::Config &system) const
{
    if(const auto variables = system.gpuVariables(); !variables.empty())
    {
        add(config,"global-variables",WARNING,"The GPU is chosen for every application",
            "The global environment sets the variables of the GPU choice: every application uses the GPU they choose (on the discrete GPU "
            "it never powers down).\n" + lines(variables),
            "Remove the lines and choose the GPU for the applications which need it.");
    }
    else
    {
        add(config,"global-variables",OK,"No global choice of the GPU","/etc/environment and environment.d do not set the variables of the GPU choice.");
    }
}

}
