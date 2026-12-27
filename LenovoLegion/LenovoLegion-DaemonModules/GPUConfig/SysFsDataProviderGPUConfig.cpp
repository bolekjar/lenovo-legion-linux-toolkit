// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDataProviderGPUConfig.h"

#include <Drivers/SysFsDriverGPURuntimePM.h>
#include <Drivers/SysFsDriverLegionGameZone.h>
#include <DgpuPolicy.h>

#include <KitLog.h>

#include <algorithm>
#include <iterator>
#include <set>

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

            m_fixes = fixes(system);

            checkManagers(config,system);
            checkDriver(config,system);
            checkGraphicsDrivers(config,system);
            checkPowerManagement(config,system);
            checkVariables(config,system);
        }
    }

    return serializeMessage(config);
}

QByteArray SysFsDataProviderGPUConfig::deserializeAndSetData(const QByteArray &data)
{
    const auto command = parseMessage<legion::messages::GpuConfigCommand>(data);

    LOG_T(__PRETTY_FUNCTION__);

    if(command.apply_fixes_size() == 0 || !m_sysFsDriverManager->isLoaded(SysFsDriverGpuConfig::DRIVER_NAME))
    {
        return {};
    }

    /*
     * The fixes of the state now (the configuration may have changed since the GUI showed it): only the requested ones
     * which are still possible, in their order; a failed fix does not stop the others, the errors together
     */
    const SysFsDriverGpuConfig::Config system(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverGpuConfig::DRIVER_NAME));
    const Fixes                        possible = fixes(system);

    QStringList requested;

    for(const auto& id : command.apply_fixes())
    {
        requested << QString::fromStdString(id);
    }

    QStringList errors;

    for(const auto& id : FIX_ORDER)
    {
        const auto fix = possible.find(id);

        if(!requested.contains(QString::fromStdString(id)) || fix == possible.end())
        {
            continue;
        }

        LOG_I(QString("GPU configuration: fix of %1: %2").arg(QString::fromStdString(id),fix->second.steps.join("; ")));

        if(QString error; !fix->second.apply(error))
        {
            LOG_W(QString("GPU configuration: fix of %1 failed: %2").arg(QString::fromStdString(id),error));
            errors << error;
        }
    }

    if(!errors.isEmpty())
    {
        THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::INVALID_DATA,errors.join("; ").toStdString());
    }

    return {};
}

const std::vector<std::string> SysFsDataProviderGPUConfig::FIX_ORDER = {
    "manager-supergfxd", "driver-blacklist", "udev-remove", "vulkan-icd", "runtime-pm", "pci-power-control", "dynamic-boost", "global-variables"
};

SysFsDataProviderGPUConfig::Fixes SysFsDataProviderGPUConfig::fixes(const SysFsDriverGpuConfig::Config &system)
{
    Fixes result;

    const auto editable = [](const std::vector<SysFsDriverGpuConfig::Line>& lines) {
        std::vector<SysFsDriverGpuConfig::Line> result;

        std::copy_if(lines.begin(),lines.end(),std::back_inserter(result),[](const auto& line) { return line.m_editable; });

        return result;
    };

    const auto commentSteps = [](const std::vector<SysFsDriverGpuConfig::Line>& lines) {
        QStringList steps;

        for(const auto& line : lines)
        {
            steps << QString("Comment out %1:%2: %3").arg(QString::fromStdString(line.m_file)).arg(line.m_number).arg(QString::fromStdString(line.m_text));
        }

        return steps;
    };

    /*
     * supergfxd running: stopped and disabled (its other changes are their own checks, fixed after it: it would make
     * them again at its start)
     */
    bool supergfxdRuns = false;

    for(const auto& manager : system.managers())
    {
        if(manager.m_name == "supergfxd" && manager.m_running)
        {
            supergfxdRuns = true;

            result["manager-supergfxd"] = { { "Stop and disable the service supergfxd (systemctl disable --now supergfxd)" },
                                            [system](QString& error) { return system.systemctl({ "disable", "--now", "supergfxd.service" },error); } };
        }
    }

    /*
     * The NVIDIA driver blacklisted: the file generated by supergfxd removed, the other lines of the administrator
     * commented out (the files of the packages are not changed)
     */
    {
        std::vector<SysFsDriverGpuConfig::Line> lines;
        std::set<std::string>                    generated;

        for(const auto& line : editable(system.driverBlacklists()))
        {
            if(system.generatedBy(line.m_file,"supergfxd"))
            {
                generated.insert(line.m_file);
            }
            else
            {
                lines.push_back(line);
            }
        }

        if(!generated.empty() || !lines.empty())
        {
            QStringList steps;

            for(const auto& file : generated)
            {
                steps << QString("Remove %1 (generated by supergfxd)").arg(QString::fromStdString(file));
            }

            steps << commentSteps(lines);
            steps << "The NVIDIA driver loads automatically after a restart of the system";

            if(supergfxdRuns && !generated.empty())
            {
                steps << "supergfxd writes its file again at its start: fix supergfxd too";
            }

            result["driver-blacklist"] = { steps, [system,generated,lines](QString& error) {
                for(const auto& file : generated)
                {
                    if(!system.removeGeneratedFile(file,"supergfxd",error))
                    {
                        return false;
                    }
                }

                return system.commentOut(lines,error);
            } };
        }
    }

    if(const auto lines = editable(system.removeRules()); !lines.empty())
    {
        result["udev-remove"] = { commentSteps(lines) << "Reload the udev rules (udevadm control --reload)",
                                  [system,lines](QString& error) { return system.commentOut(lines,error) && system.reloadUdev(error); } };
    }

    if(const auto inactive = system.vulkanIcdsInactive(); system.vulkanIcds().empty() && !inactive.empty())
    {
        const std::string file = inactive.front();
        const QString     name = QString::fromStdString(file);

        QStringList steps = { QString("Rename %1 to %2").arg(name,name.chopped(QString("_inactive").size())) };

        if(supergfxdRuns)
        {
            steps << "supergfxd renames it again at its start: fix supergfxd too";
        }

        result["vulkan-icd"] = { steps,
                                 [system,file](QString& error) { return system.activateVulkanIcd(file,error); } };
    }

    /*
     * Runtime power management of the NVIDIA driver off: the option lines of the administrator with only this option
     * commented out (a line with more options is left to the user)
     */
    if(const auto parameters = system.driverParameters(); parameters.contains("DynamicPowerManagement") && parameters.at("DynamicPowerManagement") == "0")
    {
        std::vector<SysFsDriverGpuConfig::Line> lines;

        for(const auto& line : editable(system.powerManagementOff()))
        {
            if(QString::fromStdString(line.m_text).count('=') == 1)
            {
                lines.push_back(line);
            }
        }

        if(!lines.empty())
        {
            result["runtime-pm"] = { commentSteps(lines) << "The power management of the driver is on after a restart of the system",
                                     [system,lines](QString& error) { return system.commentOut(lines,error); } };
        }
    }

    if(m_sysFsDriverManager->isLoaded(SysFsDriverGPURuntimePM::DRIVER_NAME))
    {
        const SysFsDriverGPURuntimePM::RuntimePM pm(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverGPURuntimePM::DRIVER_NAME));

        if(getData(pm.m_control).trimmed() == "on" && !DgpuPolicy::keptPowered(*m_sysFsDriverManager))
        {
            const std::filesystem::path control = pm.m_control;

            result["pci-power-control"] = { { "Set power/control of the GPU to auto (Power down when idle)" },
                                            [control](QString& error) {
                                                try {
                                                    setData(control,std::string_view("auto"));
                                                    return true;
                                                }
                                                catch(const std::exception& ex)
                                                {
                                                    error = ex.what();
                                                    return false;
                                                }
                                            } };
        }
    }

    if(const auto powerd = system.service("nvidia-powerd","nvidia-powerd"); powerd.m_installed && system.nvidiaLoaded() && !DgpuPolicy::released(*m_sysFsDriverManager))
    {
        if(!powerd.m_enabled)
        {
            result["dynamic-boost"] = { { "Enable and start nvidia-powerd (systemctl enable --now nvidia-powerd)" },
                                        [system](QString& error) { return system.systemctl({ "enable", "--now", "nvidia-powerd.service" },error); } };
        }
        else if(!powerd.m_running)
        {
            result["dynamic-boost"] = { { "Restart nvidia-powerd (systemctl restart nvidia-powerd)" },
                                        [system](QString& error) {
                                            QString ignored;
                                            system.systemctl({ "reset-failed", "nvidia-powerd.service" },ignored);
                                            return system.systemctl({ "restart", "nvidia-powerd.service" },error);
                                        } };
        }
    }

    if(const auto lines = editable(system.gpuVariables()); !lines.empty())
    {
        result["global-variables"] = { commentSteps(lines) << "The applications choose their GPU after the next login",
                                       [system,lines](QString& error) { return system.commentOut(lines,error); } };
    }

    return result;
}

void SysFsDataProviderGPUConfig::add(legion::messages::GpuConfig &config,const char* id,State state,const QString &title,const QString &detail,const QString &advice) const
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

    // The steps of its fix (only a check which is not OK has one)
    if(const auto fix = m_fixes.find(id); state != OK && fix != m_fixes.end())
    {
        for(const QString& step : fix->second.steps)
        {
            check->add_fix(step.toStdString());
        }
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
    if(SysFsDriverLegionGameZone::GameZone::Dgpu::driverUnloadHung())
    {
        add(config,"driver-unload",CONFLICT,"The NVIDIA driver hangs in its unload",
            "An NVIDIA kernel module never finished its unload (initstate going): the discrete GPU stays in the system, ACPI "
            "notifications of the firmware (power adapter, keys) may wait too. A deadlock of the NVIDIA driver when the "
            "firmware notifies it during the unload.",
            "Restart the system (it may need a long press of the power button).");
    }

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

        // iGPU only, Auto: kept powered by the daemon (DgpuPolicy)
        if(getData(pm.m_control).trimmed() == "on" && !DgpuPolicy::keptPowered(*m_sysFsDriverManager))
        {
            add(config,"pci-power-control",WARNING,"The discrete GPU is never powered down (PCI)",
                "power/control of the PCI device is \"on\": the runtime power management of the kernel is off for the GPU.",
                "Enable \"Power down when idle\" on the GPU page.");
        }
    }

    if(const auto powerd = system.service("nvidia-powerd","nvidia-powerd"); powerd.m_installed && system.nvidiaLoaded())
    {
        if(DgpuPolicy::released(*m_sysFsDriverManager))
        {
            add(config,"dynamic-boost",OK,"nvidia-powerd is stopped, the discrete GPU is not used",
                "The GPU mode iGPU only or Auto on the battery: the daemon stops nvidia-powerd, it would hold the discrete GPU.");
        }
        else if(!powerd.m_enabled)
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
