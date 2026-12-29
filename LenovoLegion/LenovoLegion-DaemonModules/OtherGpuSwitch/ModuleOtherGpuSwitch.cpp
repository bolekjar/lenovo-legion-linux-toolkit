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

#include <DgpuPolicy.h>
#include <Drivers/SysFsDriverGPURuntimePM.h>
#include <Drivers/SysFsDriverLegionGameZone.h>
#include <Drivers/SysFsDriverLegionOther.h>
#include <Drivers/SysFsDriverPowerSuplyBattery0.h>

#include <KitLog.h>

#include <QDateTime>
#include <QProcess>

#include <thread>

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
 * The firmware ejects a powered down dGPU (runtime D3) in iGPU only and in Auto on the battery, which the NVIDIA driver
 * with nvidia_drm loaded never finishes (DgpuPolicy): in iGPU only and Auto the runtime power management of the dGPU is
 * off (power/control "on", checked every RELEASE_CHECK; "auto" again with Default when the daemon switched it off).
 *
 * Released (iGPU only, Auto on the battery): the services of NVIDIA which hold the dGPU (nvidia-powerd,
 * nvidia-persistenced) are stopped (also at the start of the daemon), NVML is closed by the NVIDIA module, and the
 * daemon removes the dGPU itself, the NVIDIA driver unloaded first, as soon as no process holds it (never a process
 * killed; at the start of the daemon at once: the daemon is ready for systemd before the display manager starts, the
 * session does not open the dGPU). The removal is awaited (at most REMOVAL_TIMEOUT): the NVIDIA driver deadlocks when
 * the firmware notifies NVPCF during its unload (the power mode, the GPU limits), so nothing of the daemon writes to the
 * firmware meanwhile; at the start the saved settings are applied after it. A hung unload is not tried again (it stays
 * until a restart, GPU_CONFIG reports it). Not released (Default, Auto on the adapter): the firmware is notified and the PCI bus
 * scanned again (the dGPU is back), the services are started again (when enabled) SERVICES_DELAY after the dGPU is on
 * the PCI bus: systemd starts them only at the boot (no udev rule), without the dGPU they fail (StartLimitBurst of
 * nvidia-powerd, reset first). Still not on the bus NOT_BACK_DELAY after the rescan (DgpuPolicy::Absence::NOT_BACK: the
 * firmware does not power it in Default while a display is connected to an output wired to it: HDMI, often also
 * USB-C / DisplayPort) the user is told (dgpu_not_back)
 * until it is back; the firmware brings it back itself once the display is disconnected.
 */
class ModuleOtherGpuSwitch : public ProviderModule
{
public:

    static constexpr std::chrono::milliseconds NOTIFY_DELAY{5000};
    static constexpr std::chrono::milliseconds RELEASE_CHECK{5000};
    static constexpr std::chrono::seconds      REMOVAL_WAIT{30};       // the NVIDIA driver in use: the next try
    static constexpr std::chrono::milliseconds REMOVAL_TIMEOUT{15000}; // the removal awaited (the start of the daemon: TimeoutStartSec)
    static constexpr std::chrono::milliseconds RESCAN_DELAY{3000};
    static constexpr std::chrono::milliseconds NOT_BACK_DELAY{3000};   // after the rescan: the dGPU did not come back
    static constexpr std::chrono::milliseconds SERVICES_DELAY{3000};   // the NVIDIA driver bound to the dGPU
    static constexpr std::chrono::milliseconds SERVICES_STOP_TIMEOUT{10000};
    static constexpr int                       EJECT_RETRIES = 5;
    static constexpr std::chrono::milliseconds START_HOLDERS_WAIT{5000};  // the boot splash ends (the display manager waits)
    static constexpr std::chrono::milliseconds START_HOLDERS_POLL{250};

    explicit ModuleOtherGpuSwitch(Module::IModuleHost& host) :
        ProviderModule(host)
    {
        drivers().addDriver(std::make_unique<SysFsDriverLegionGameZone>());
        drivers().addDriver(std::make_unique<SysFsDriverPowerSuplyBattery0>());
        drivers().addDriver(std::make_unique<SysFsDriverGPURuntimePM>());
        drivers().addDriver(std::make_unique<SysFsDriverLegionOther>());   // the capability data of the iGPU mode (DgpuPolicy::absence)

        auto provider = std::make_unique<SysFsDataProviderOtherGpuSwitch>(&drivers());

        m_provider = provider.get();

        provider->setIGPUModeWritten([this](int mode) {
            if(DgpuPolicy::keptPowered(mode))
            {
                m_keptOn = true;
            }

            setNotBack(false);
            updateRelease(mode == DgpuPolicy::IGPU_MODE_IGPUONLY ? "iGPU only set" : (mode == DgpuPolicy::IGPU_MODE_AUTO ? "Auto set" : "Default set"),true);
            dgpuChecks(DgpuPolicy::keptPowered(mode));

            if(mode == DgpuPolicy::IGPU_MODE_IGPUONLY)
            {
                scheduleNotify("iGPU only set",EJECT_RETRIES,true);
            }
            else
            {
                scheduleNotify(mode == DgpuPolicy::IGPU_MODE_AUTO ? "Auto set" : "Default set",1,false);
            }
        });

        setProvider(std::move(provider));
    }

    void init() override
    {
        ProviderModule::init();

        m_acOnline = DgpuPolicy::acOnline(drivers());
        m_released = DgpuPolicy::released(drivers());

        if(m_released)
        {
            // at the boot they may run already (multi-user.target): stopped (a pending start cancelled) before the dGPU is removed
            nvidiaServices(false,true);
        }

        // the power management of the dGPU is the one of the daemon (also a dGPU plugged in later gets "auto" with Default)
        if(DgpuPolicy::keptPowered(drivers()))
        {
            m_keptOn = true;

            /*
             * Released: the processes of the boot which still hold the dGPU are awaited (at most START_HOLDERS_WAIT, the
             * display manager starts after the daemon): the boot splash of Omarchy (sway, seatd of the initramfs on every
             * GPU) ends at that time (omarchy-splash-stop.service, not ordered with the daemon) and sets power/control of
             * the GPUs back to "auto" (kept "on" again by every check)
             */
            const auto until = std::chrono::steady_clock::now() + START_HOLDERS_WAIT;

            while(checkDgpu() && m_released && std::chrono::steady_clock::now() < until)
            {
                std::this_thread::sleep_for(START_HOLDERS_POLL);
            }

            dgpuChecks(true);
        }

        scheduleNotify("start",1,false);
    }

    void clean() override
    {
        cancelNotify();
        cancelServicesStart();
        dgpuChecks(false);
        cancelRescan();
        cancelNotBackCheck();

        ProviderModule::clean();
    }

protected:

    void onDriverEvent(const SysFsDriver::SubsystemEvent& event) override
    {
        /*
         * The dGPU on the PCI bus again (Default / Auto, plugged in by the firmware): kept powered (iGPU only, Auto) at
         * once, its services started when not released
         */
        if(event.m_driverName == SysFsDriverLegionGameZone::DRIVER_NAME && event.m_action == SysFsDriver::SubsystemEvent::Action::DRIVER_SPECIFIC &&
           event.m_DriverSpecificEventType == "dgpu_presence")
        {
            // A graphical session started before does not use it (the GUI asks to log in again)
            m_provider->setDgpuPlugged(event.m_DriverSpecificEventValue == "1" ? std::optional<quint64>(QDateTime::currentSecsSinceEpoch())
                                                                               : std::nullopt);

            if(event.m_DriverSpecificEventValue == "1")
            {
                cancelNotBackCheck();
                setNotBack(false);   // the GUI reads it again with the presence
            }

            if(event.m_DriverSpecificEventValue == "1")
            {
                if(DgpuPolicy::keptPowered(drivers()))
                {
                    checkDgpu();
                }

                if(!DgpuPolicy::released(drivers()))
                {
                    scheduleServicesStart();
                }
            }

            return;
        }

        /*
         * The power adapter: Auto released on the battery, not on the adapter (the firmware plugs the dGPU in again on
         * the adapter, notified)
         */
        if(event.m_driverName == SysFsDriverPowerSuplyBattery0::DRIVER_NAME)
        {
            const std::optional<bool> online = DgpuPolicy::acOnline(drivers());

            if(online.has_value() && m_acOnline.has_value() && *online != *m_acOnline)
            {
                updateRelease(*online ? "power adapter connected" : "power adapter disconnected",false);

                if(*online)
                {
                    scheduleNotify("power adapter connected",1,false);
                }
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

    /*
     * Released or not after a change of the mode or the adapter: the NVIDIA services stopped / started (the mode set
     * always: the services are started also from Default to Auto on the adapter, a running one is not touched)
     */
    void updateRelease(const QString& reason,bool modeSet)
    {
        const bool released = DgpuPolicy::released(drivers());

        if(released == m_released && !modeSet)
        {
            return;
        }

        if(released != m_released)
        {
            LOG_I(QString("The dGPU is %1 (%2)").arg(released ? "released: the NVIDIA services stopped, removed when no process holds it" : "used again",reason));
        }

        m_released = released;

        if(released)
        {
            cancelServicesStart();
            nvidiaServices(false);
        }
        else if(dgpuPresent())
        {
            scheduleServicesStart();
        }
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
     * iGPU only, Auto: the dGPU checked every RELEASE_CHECK (kept powered, removed when released)
     */
    void dgpuChecks(bool run)
    {
        if(m_checks.has_value())
        {
            host().removeTimer(*m_checks);
            m_checks.reset();
        }

        if(run)
        {
            m_checks = host().addTimer(RELEASE_CHECK,[this] { checkDgpu(); });
        }
    }

    /*
     * The dGPU kept powered (iGPU only, Auto) and, when released, removed from the PCI bus once no process holds it
     * (also not the daemon); true when a process holds the released dGPU
     */
    bool checkDgpu()
    {
        const int mode = DgpuPolicy::iGpuMode(drivers());

        if(!drivers().isLoaded(SysFsDriverLegionGameZone::DRIVER_NAME) || !DgpuPolicy::keptPowered(mode))
        {
            dgpuChecks(false);
            return false;
        }

        const SysFsDriverLegionGameZone::GameZone gameZone(drivers().getDriverDesriptor(SysFsDriverLegionGameZone::DRIVER_NAME));

        // Not on the bus (removed, the firmware switched it off): the check goes on (it may come back)
        if(gameZone.m_dgpu.m_device.empty())
        {
            return false;
        }

        const bool released = DgpuPolicy::released(mode,DgpuPolicy::acOnline(drivers()));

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
                    m_keptOn = true;
                    LOG_I(QString("%1: the dGPU kept powered (the firmware would eject it powered down while the NVIDIA driver holds it)")
                              .arg(mode == DgpuPolicy::IGPU_MODE_IGPUONLY ? "iGPU only" : "Auto"));
                }
                catch(const std::exception& ex)
                {
                    LOG_W(QString("The runtime power management of the dGPU can not be switched off: ").append(ex.what()));
                }
            }

            if(!released)
            {
                m_lastHolders.clear();
                return false;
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
                    LOG_I(QString("The released dGPU is not removed, it is held by ").append(names.join(", ")));
                    m_lastHolders = names;
                }

                return true;
            }
        }
        else if(!released)
        {
            return false;
        }

        m_lastHolders.clear();

        /*
         * The last try did not remove it (the NVIDIA driver in use): the next one after REMOVAL_WAIT
         */
        if(m_removalTried.has_value() && std::chrono::steady_clock::now() - *m_removalTried < REMOVAL_WAIT)
        {
            return false;
        }

        const QString label = mode == DgpuPolicy::IGPU_MODE_IGPUONLY ? "iGPU only" : "Auto on the battery";

        // Hung in an unload (this daemon or another): no other try until a restart
        if(m_removalHung || SysFsDriverLegionGameZone::GameZone::Dgpu::driverUnloadHung())
        {
            if(!m_removalHung)
            {
                LOG_E(QString("%1: the NVIDIA driver hangs in its unload, the dGPU stays until the system is restarted").arg(label));
                m_removalHung = true;
            }

            return false;
        }

        LOG_I(QString("%1: no process holds the released dGPU, unloading the NVIDIA driver and removing the dGPU from the PCI bus (the steps in the journal)").arg(label));

        m_removalTried = std::chrono::steady_clock::now();

        QString error;

        switch(gameZone.m_dgpu.remove(label,REMOVAL_TIMEOUT,error))
        {
        case SysFsDriverLegionGameZone::GameZone::Dgpu::Removal::DONE:
            m_removalTried.reset();
            break;
        case SysFsDriverLegionGameZone::GameZone::Dgpu::Removal::IN_USE:
            LOG_W(QString("%1: the NVIDIA driver is in use, the dGPU is not removed (see the journal), the next try in %2 s").arg(label).arg(REMOVAL_WAIT.count()));
            break;
        case SysFsDriverLegionGameZone::GameZone::Dgpu::Removal::HUNG:
            LOG_E(QString("%1: %2: the NVIDIA driver hangs in its unload (a deadlock of the NVIDIA driver with an ACPI notification of the firmware), the dGPU stays until the system is restarted").arg(label,error));
            m_removalHung = true;
            break;
        case SysFsDriverLegionGameZone::GameZone::Dgpu::Removal::FAILED:
            LOG_W(QString("%1: the dGPU can not be removed: %2").arg(label,error));
            break;
        }

        return false;
    }

    /*
     * Default: the runtime power management of the dGPU on again when the daemon switched it off
     */
    void restorePowerManagement()
    {
        if(!m_keptOn || !drivers().isLoaded(SysFsDriverGPURuntimePM::DRIVER_NAME))
        {
            return;
        }

        const SysFsDriverGPURuntimePM::RuntimePM pm(drivers().getDriverDesriptor(SysFsDriverGPURuntimePM::DRIVER_NAME));

        if(pm.m_control.empty())
        {
            return;
        }

        m_keptOn = false;

        if(SysFsDataProvider::getOptionalData(pm.m_control).value_or("").trimmed() == "auto")
        {
            return;
        }

        try {
            SysFsDataProvider::setData(pm.m_control,std::string_view("auto"));
            LOG_I("Default: the runtime power management of the dGPU on again");
        }
        catch(const std::exception& ex)
        {
            LOG_W(QString("The runtime power management of the dGPU can not be switched on: ").append(ex.what()));
        }
    }

    /*
     * Not released: the PCI bus scanned again RESCAN_DELAY after the notification when the dGPU did not come back
     * through the hotplug of the firmware
     */
    void scheduleRescan()
    {
        cancelRescan();

        m_rescan = host().addTimer(RESCAN_DELAY,[this] {
            cancelRescan();

            if(!drivers().isLoaded(SysFsDriverLegionGameZone::DRIVER_NAME) || DgpuPolicy::released(drivers()))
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

                scheduleNotBackCheck();
            }
        });
    }

    /*
     * The dGPU still not on the bus NOT_BACK_DELAY after the rescan while it is expected there: told once per state
     */
    void scheduleNotBackCheck()
    {
        cancelNotBackCheck();

        m_notBackCheck = host().addTimer(NOT_BACK_DELAY,[this] {
            cancelNotBackCheck();

            if(DgpuPolicy::absence(drivers()) == DgpuPolicy::Absence::NOT_BACK && !m_notBack)
            {
                LOG_W("The dGPU did not come back to the PCI bus: the firmware does not switch it on in Default while "
                      "a display is connected to an output wired to the dGPU (HDMI, often also USB-C / DisplayPort); "
                      "disconnect the display, the firmware brings the dGPU back at once");
                setNotBack(true);
            }
        });
    }

    void cancelNotBackCheck()
    {
        if(m_notBackCheck.has_value())
        {
            host().removeTimer(*m_notBackCheck);
            m_notBackCheck.reset();
        }
    }

    void setNotBack(bool notBack)
    {
        if(notBack == m_notBack)
        {
            return;
        }

        m_notBack = notBack;
        m_provider->setDgpuNotBack(notBack);
        notify(notification(legion::messages::Notification::DGPU_NOT_BACK_CHANGED));
    }

    void cancelRescan()
    {
        if(m_rescan.has_value())
        {
            host().removeTimer(*m_rescan);
            m_rescan.reset();
        }
    }

    bool dgpuPresent()
    {
        if(!drivers().isLoaded(SysFsDriverLegionGameZone::DRIVER_NAME))
        {
            return false;
        }

        return !SysFsDriverLegionGameZone::GameZone(drivers().getDriverDesriptor(SysFsDriverLegionGameZone::DRIVER_NAME)).m_dgpu.m_device.empty();
    }

    /*
     * The services started SERVICES_DELAY later (the NVIDIA driver bound), in Default also the power management of the
     * dGPU on again (its driver of the runtime PM follows the PCI bus by then)
     */
    void scheduleServicesStart()
    {
        cancelServicesStart();

        m_servicesStart = host().addTimer(SERVICES_DELAY,[this] {
            cancelServicesStart();

            if(DgpuPolicy::released(drivers()) || !dgpuPresent())
            {
                return;
            }

            if(!DgpuPolicy::keptPowered(drivers()))
            {
                restorePowerManagement();
            }

            nvidiaServices(true);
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
     * The services of NVIDIA holding the dGPU: stopped (released), started again when they are enabled (the failed state
     * reset: without the dGPU they failed up to their start limit)
     */
    void nvidiaServices(bool run,bool wait = false)
    {
        LOG_I(QString(run ? "Starting" : "Stopping").append(" the NVIDIA services holding the dGPU (nvidia-powerd, nvidia-persistenced)"));

        /*
         * At the start of the daemon released: stopped before the dGPU is removed, the daemon waits (at most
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
        const int  mode    = DgpuPolicy::iGpuMode(drivers());

        /*
         * iGPU only: notified only while the dGPU is still on the bus in this mode, the retries end when it left the bus
         * or the mode changed
         */
        if(m_ejecting && (mode != DgpuPolicy::IGPU_MODE_IGPUONLY || !present))
        {
            cancelNotify();
            return;
        }

        // Released without the dGPU: nothing to tell (the firmware would be asked for the dGPU)
        if(!present && DgpuPolicy::released(mode,DgpuPolicy::acOnline(drivers())))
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
    std::optional<Module::TimerId>  m_checks;
    std::optional<Module::TimerId>  m_servicesStart;
    std::optional<std::chrono::steady_clock::time_point> m_removalTried;   // a try without the removal (in use, failed)
    std::optional<Module::TimerId>  m_rescan;
    std::optional<Module::TimerId>  m_notBackCheck;
    QStringList                     m_lastHolders;      // logged once per change
    int                             m_notifyLeft = 0;
    bool                            m_ejecting   = false;   // the retries of iGPU only
    bool                            m_released   = false;
    bool                            m_keptOn     = false;   // power/control "on" set by the daemon (iGPU only, Auto)
    bool                            m_removalHung = false;  // the NVIDIA driver hangs in its unload: no other try
    bool                            m_notBack    = false;   // the dGPU did not come back (dgpu_not_back)
    SysFsDataProviderOtherGpuSwitch* m_provider  = nullptr;  // owned by ProviderModule
};

}

LEGION_KIT_MODULE(LenovoLegionDaemon::Kit::ModuleOtherGpuSwitch,"OtherGpuSwitch","1.0",LenovoLegionDaemon::Kit::SysFsDataProviderOtherGpuSwitch::dataType,nullptr)
