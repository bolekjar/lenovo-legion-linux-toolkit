// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDataProviderOtherGpuSwitch.h"

#include <ModuleEntry.h>
#include <ProviderModule.h>

#include <Drivers/SysFsDriverGPURuntimePM.h>
#include <Drivers/SysFsDriverLegionGameZone.h>
#include <Drivers/SysFsDriverPowerSuplyBattery0.h>

#include <KitLog.h>

#include <QProcess>

namespace LenovoLegionDaemon::Kit {

/*
 * GPU switch (hybrid/discrete, Legion WMI gamezone), no settings
 *
 * The firmware is told whether the system sees the dGPU (NotifyDGPUStatus, the same as Lenovo Legion Toolkit): after
 * the iGPU mode iGPU only the firmware brings the dGPU back to the PCI bus only with it (16IAX10H: Default and even a
 * restart did not, the notification did at once). Notified NOTIFY_DELAY after:
 *  - the start of the daemon,
 *  - the iGPU mode Default or Auto set,
 *  - the power adapter connected (Auto plugs the dGPU in on the charger),
 * and in iGPU only up to EJECT_RETRIES times every NOTIFY_DELAY while the dGPU is still on the bus.
 *
 * In iGPU only the services of NVIDIA which hold the dGPU (nvidia-powerd, nvidia-persistenced) are stopped (also at the
 * start of the daemon); they are started again (when enabled) SERVICES_DELAY after the dGPU is on the PCI bus in Default
 * or Auto: systemd starts them only at the boot (no udev rule), without the dGPU they fail (StartLimitBurst of
 * nvidia-powerd, reset first). NVML is closed by the NVIDIA module.
 *
 * The firmware ejects the dGPU (ACPI Eject Request) in iGPU only once it is powered down (runtime D3), but the NVIDIA
 * driver with nvidia_drm loaded never finishes its removal (nv_pci_remove waits for its own users, the PCI lock of the
 * kernel stays held: Ubuntu): in iGPU only the runtime power management of the dGPU is off (power/control "on", the
 * firmware does not eject it) and the daemon removes the dGPU itself, the NVIDIA driver unloaded first, as soon as no
 * process holds
 * it (checked every RELEASE_CHECK, never a process killed; at the start of the daemon at once: the daemon is ready for
 * systemd before the display manager starts, the session does not open the dGPU). With Default or Auto the firmware is
 * notified and the PCI bus scanned again: the dGPU is back.
 */
class ModuleOtherGpuSwitch : public ProviderModule
{
public:

    static constexpr std::chrono::milliseconds NOTIFY_DELAY{5000};
    static constexpr std::chrono::milliseconds RELEASE_CHECK{5000};
    static constexpr std::chrono::seconds      REMOVAL_WAIT{30};       // a removal started, its result awaited
    static constexpr std::chrono::milliseconds RESCAN_DELAY{3000};
    static constexpr std::chrono::milliseconds SERVICES_DELAY{3000};   // the NVIDIA driver bound to the dGPU
    static constexpr std::chrono::milliseconds SERVICES_STOP_TIMEOUT{10000};
    static constexpr int                       EJECT_RETRIES = 5;

    enum IGPUMode : int {
        IGPU_MODE_DEFAULT  = 0,
        IGPU_MODE_IGPUONLY = 1,
        IGPU_MODE_AUTO     = 2
    };

    explicit ModuleOtherGpuSwitch(Module::IModuleHost& host) :
        ProviderModule(host)
    {
        drivers().addDriver(std::make_unique<SysFsDriverLegionGameZone>());
        drivers().addDriver(std::make_unique<SysFsDriverPowerSuplyBattery0>());
        drivers().addDriver(std::make_unique<SysFsDriverGPURuntimePM>());

        auto provider = std::make_unique<SysFsDataProviderOtherGpuSwitch>(&drivers());

        provider->setIGPUModeWritten([this](int mode) {
            if(mode == IGPU_MODE_IGPUONLY)
            {
                cancelServicesStart();
                nvidiaServices(false);
            }
            else if(dgpuPresent())
            {
                scheduleServicesStart();
            }
            releaseChecks(mode == IGPU_MODE_IGPUONLY);

            if(mode == IGPU_MODE_IGPUONLY)
            {
                scheduleNotify("iGPU only set",EJECT_RETRIES,true);
            }
            else
            {
                scheduleNotify(mode == IGPU_MODE_AUTO ? "Auto set" : "Default set",1,false);
            }
        });

        setProvider(std::move(provider));
    }

    void init() override
    {
        ProviderModule::init();

        m_acOnline = acOnline();

        if(iGpuMode() == IGPU_MODE_IGPUONLY)
        {
            // at the boot they may run already (multi-user.target): stopped (a pending start cancelled) before the dGPU is removed
            nvidiaServices(false,true);
            releaseDgpu();
            releaseChecks(true);
        }

        scheduleNotify("start",1,false);
    }

    void clean() override
    {
        cancelNotify();
        cancelServicesStart();
        releaseChecks(false);
        cancelRescan();

        ProviderModule::clean();
    }

protected:

    void onDriverEvent(const SysFsDriver::SubsystemEvent& event) override
    {
        /*
         * The dGPU on the PCI bus again (Default / Auto, plugged in by the firmware): its services started
         */
        if(event.m_driverName == SysFsDriverLegionGameZone::DRIVER_NAME && event.m_action == SysFsDriver::SubsystemEvent::Action::DRIVER_SPECIFIC &&
           event.m_DriverSpecificEventType == "dgpu_presence")
        {
            m_removalStarted.reset();

            if(event.m_DriverSpecificEventValue == "1" && iGpuMode() != IGPU_MODE_IGPUONLY)
            {
                scheduleServicesStart();
            }

            return;
        }

        if(event.m_driverName == SysFsDriverPowerSuplyBattery0::DRIVER_NAME)
        {
            const std::optional<bool> online = acOnline();

            if(online.has_value() && *online && m_acOnline.has_value() && !*m_acOnline)
            {
                scheduleNotify("power adapter connected",1,false);
            }

            m_acOnline = online;
        }
    }

    std::optional<legion::messages::Notification> notificationFor(const SysFsDriver::SubsystemEvent& event) override
    {
        if(event.m_driverName == SysFsDriverLegionGameZone::DRIVER_NAME && event.m_action == SysFsDriver::SubsystemEvent::Action::DRIVER_SPECIFIC &&
           event.m_DriverSpecificEventType == "dgpu_presence")
        {
            return notification(legion::messages::Notification::DGPU_PRESENCE_CHANGED);
        }

        return {};
    }

private:

    std::optional<bool> acOnline()
    {
        if(!drivers().isLoaded(SysFsDriverPowerSuplyBattery0::DRIVER_NAME))
        {
            return {};
        }

        const SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0 battery(drivers().getDriverDesriptor(SysFsDriverPowerSuplyBattery0::DRIVER_NAME));

        if(battery.m_acOnline.empty())
        {
            return {};
        }

        const std::optional<QString> online = SysFsDataProvider::getOptionalData(battery.m_acOnline);

        return online.has_value() ? std::optional<bool>(online->trimmed() == "1") : std::nullopt;
    }

    /*
     * Notification NOTIFY_DELAY later, `times` times every NOTIFY_DELAY (iGPU only: while the dGPU is on the bus and the
     * mode is still iGPU only); a new one replaces the waiting one
     */
    void scheduleNotify(const QString& reason,int times,bool ejecting)
    {
        cancelNotify();

        m_notifyLeft = times;
        m_ejecting   = ejecting;
        m_notify     = host().addTimer(NOTIFY_DELAY,[this,reason] {
            if(--m_notifyLeft <= 0)
            {
                cancelNotify();
            }

            notifyDgpu(reason);
        });
    }

    void cancelNotify()
    {
        if(m_notify.has_value())
        {
            host().removeTimer(*m_notify);
            m_notify.reset();
        }
    }

    /*
     * iGPU only: the dGPU removed from the PCI bus once no process holds it (also not the daemon), checked every
     * RELEASE_CHECK while it is on the bus
     */
    void releaseChecks(bool run)
    {
        if(m_release.has_value())
        {
            host().removeTimer(*m_release);
            m_release.reset();
        }

        if(run)
        {
            m_release = host().addTimer(RELEASE_CHECK,[this] { releaseDgpu(); });
        }
    }

    void releaseDgpu()
    {
        if(!drivers().isLoaded(SysFsDriverLegionGameZone::DRIVER_NAME) || iGpuMode() != IGPU_MODE_IGPUONLY)
        {
            releaseChecks(false);
            return;
        }

        const SysFsDriverLegionGameZone::GameZone gameZone(drivers().getDriverDesriptor(SysFsDriverLegionGameZone::DRIVER_NAME));

        // Not on the bus (removed, the firmware switched it off): the check goes on (it may come back)
        if(gameZone.m_dgpu.m_device.empty())
        {
            return;
        }

        if(drivers().isLoaded(SysFsDriverGPURuntimePM::DRIVER_NAME))
        {
            const SysFsDriverGPURuntimePM::RuntimePM pm(drivers().getDriverDesriptor(SysFsDriverGPURuntimePM::DRIVER_NAME));

            /*
             * Kept powered: the firmware ejects a powered down dGPU itself, which the NVIDIA driver blocks
             */
            if(!pm.m_control.empty() && SysFsDataProvider::getOptionalData(pm.m_control).value_or("").trimmed() != "on")
            {
                try {
                    SysFsDataProvider::setData(pm.m_control,std::string_view("on"));
                    LOG_I("iGPU only: the dGPU kept powered until the daemon removes it (the firmware would eject it while the NVIDIA driver holds it)");
                }
                catch(const std::exception& ex)
                {
                    LOG_W(QString("iGPU only: the runtime power management of the dGPU can not be switched off: ").append(ex.what()));
                }
            }

            const auto holders = pm.processes(true);

            if(!holders.empty())
            {
                QStringList names;

                for(const auto& process : holders)
                {
                    names << QString("%1 (%2)").arg(QString::fromStdString(process.m_name)).arg(process.m_pid);
                }

                if(names != m_lastHolders)
                {
                    LOG_I(QString("iGPU only: the dGPU is not removed, it is held by ").append(names.join(", ")));
                    m_lastHolders = names;
                }

                return;
            }
        }

        m_lastHolders.clear();

        /*
         * The removal runs in its own process (the result is the event of the PCI bus): not started again while it may
         * still run (the NVIDIA driver in use: the next try after REMOVAL_WAIT)
         */
        if(m_removalStarted.has_value() && std::chrono::steady_clock::now() - *m_removalStarted < REMOVAL_WAIT)
        {
            return;
        }

        LOG_I("iGPU only: no process holds the dGPU, unloading the NVIDIA driver and removing the dGPU from the PCI bus (the steps in the journal)");

        if(QString error; !gameZone.m_dgpu.remove(error))
        {
            LOG_W(QString("iGPU only: the dGPU can not be removed: ").append(error));
            return;
        }

        m_removalStarted = std::chrono::steady_clock::now();
    }

    /*
     * Default / Auto: the PCI bus scanned again RESCAN_DELAY after the notification when the dGPU did not come back
     * through the hotplug of the firmware
     */
    void scheduleRescan()
    {
        cancelRescan();

        m_rescan = host().addTimer(RESCAN_DELAY,[this] {
            cancelRescan();

            if(!drivers().isLoaded(SysFsDriverLegionGameZone::DRIVER_NAME) || iGpuMode() == IGPU_MODE_IGPUONLY)
            {
                return;
            }

            const SysFsDriverLegionGameZone::GameZone gameZone(drivers().getDriverDesriptor(SysFsDriverLegionGameZone::DRIVER_NAME));

            if(gameZone.m_dgpu.m_device.empty() && !gameZone.m_dgpu.m_hwid.empty())
            {
                LOG_I("The dGPU is not on the PCI bus, scanning it again");

                if(QString error; !SysFsDriverLegionGameZone::GameZone::Dgpu::rescan(error))
                {
                    LOG_W(error);
                }
            }
        });
    }

    void cancelRescan()
    {
        if(m_rescan.has_value())
        {
            host().removeTimer(*m_rescan);
            m_rescan.reset();
        }
    }

    int iGpuMode()
    {
        if(!drivers().isLoaded(SysFsDriverLegionGameZone::DRIVER_NAME))
        {
            return IGPU_MODE_DEFAULT;
        }

        const SysFsDriverLegionGameZone::GameZone gameZone(drivers().getDriverDesriptor(SysFsDriverLegionGameZone::DRIVER_NAME));

        return gameZone.m_igpuMode.m_current_value.empty() ? IGPU_MODE_DEFAULT
                                                           : SysFsDataProvider::getOptionalData(gameZone.m_igpuMode.m_current_value).value_or("0").trimmed().toInt();
    }

    bool dgpuPresent()
    {
        if(!drivers().isLoaded(SysFsDriverLegionGameZone::DRIVER_NAME))
        {
            return false;
        }

        return !SysFsDriverLegionGameZone::GameZone(drivers().getDriverDesriptor(SysFsDriverLegionGameZone::DRIVER_NAME)).m_dgpu.m_device.empty();
    }

    void scheduleServicesStart()
    {
        cancelServicesStart();

        m_servicesStart = host().addTimer(SERVICES_DELAY,[this] {
            cancelServicesStart();

            if(iGpuMode() != IGPU_MODE_IGPUONLY && dgpuPresent())
            {
                nvidiaServices(true);
            }
        });
    }

    void cancelServicesStart()
    {
        if(m_servicesStart.has_value())
        {
            host().removeTimer(*m_servicesStart);
            m_servicesStart.reset();
        }
    }

    /*
     * The services of NVIDIA holding the dGPU: stopped (iGPU only), started again when they are enabled (the failed state
     * reset: without the dGPU they failed up to their start limit)
     */
    void nvidiaServices(bool run,bool wait = false)
    {
        LOG_I(QString(run ? "Starting" : "Stopping").append(" the NVIDIA services holding the dGPU (nvidia-powerd, nvidia-persistenced)"));

        /*
         * At the start of the daemon in iGPU only: stopped before the dGPU is removed, the daemon waits (at most
         * SERVICES_STOP_TIMEOUT, the display manager waits for the daemon)
         */
        if(wait && !run)
        {
            QProcess process;

            process.start("systemctl",{ "stop", "nvidia-powerd.service", "nvidia-persistenced.service" });

            if(!process.waitForFinished(static_cast<int>(SERVICES_STOP_TIMEOUT.count())))
            {
                LOG_W("The NVIDIA services were not stopped in time");
                process.kill();
                process.waitForFinished(1000);
            }

            return;
        }

        const QString script = run ? "for s in nvidia-powerd nvidia-persistenced; do systemctl is-enabled --quiet $s.service && "
                                     "{ systemctl reset-failed $s.service 2>/dev/null; systemctl start --no-block $s.service; }; done; true"
                                   : "systemctl stop --no-block nvidia-powerd.service nvidia-persistenced.service 2>/dev/null; true";

        if(!QProcess::startDetached("/bin/sh",{ "-c", script }))
        {
            LOG_W("systemctl can not be started, the NVIDIA services not changed");
        }
    }

    void notifyDgpu(const QString& reason)
    {
        if(!drivers().isLoaded(SysFsDriverLegionGameZone::DRIVER_NAME))
        {
            return;
        }

        const SysFsDriverLegionGameZone::GameZone gameZone(drivers().getDriverDesriptor(SysFsDriverLegionGameZone::DRIVER_NAME));

        if(gameZone.m_dgpu.m_notify.empty() || gameZone.m_dgpu.m_hwid.empty())
        {
            cancelNotify();
            return;
        }

        const bool present = !gameZone.m_dgpu.m_device.empty();
        const int  mode    = iGpuMode();

        /*
         * iGPU only: notified only while the dGPU is still on the bus in this mode, the retries end when it left the bus
         * or the mode changed
         */
        if(m_ejecting && (mode != IGPU_MODE_IGPUONLY || !present))
        {
            cancelNotify();
            return;
        }

        // iGPU only without the dGPU: nothing to tell (the firmware would be asked for the dGPU)
        if(mode == IGPU_MODE_IGPUONLY && !present)
        {
            return;
        }

        LOG_I(QString("Notifying the firmware: the dGPU is %1 the PCI bus (%2)").arg(present ? "on" : "not on",reason));

        try {
            SysFsDataProvider::setData(gameZone.m_dgpu.m_notify,std::string_view(present ? "1" : "0"));

            if(!present)
            {
                scheduleRescan();
            }
        }
        catch(const std::exception& ex)
        {
            LOG_W(QString("The firmware can not be notified about the dGPU: ").append(ex.what()));
        }
    }

    std::optional<bool>             m_acOnline;
    std::optional<Module::TimerId>  m_notify;
    std::optional<Module::TimerId>  m_release;
    std::optional<Module::TimerId>  m_servicesStart;
    std::optional<std::chrono::steady_clock::time_point> m_removalStarted;
    std::optional<Module::TimerId>  m_rescan;
    QStringList                     m_lastHolders;      // logged once per change
    int                             m_notifyLeft = 0;
    bool                            m_ejecting   = false;   // the retries of iGPU only
};

}

LEGION_KIT_MODULE(LenovoLegionDaemon::Kit::ModuleOtherGpuSwitch,"OtherGpuSwitch","1.0",LenovoLegionDaemon::Kit::SysFsDataProviderOtherGpuSwitch::dataType,nullptr)
