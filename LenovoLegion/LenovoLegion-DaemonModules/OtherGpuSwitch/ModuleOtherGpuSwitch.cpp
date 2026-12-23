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
 * start of the daemon), with Default or Auto started again when they are enabled; NVML is closed by the NVIDIA module.
 */
class ModuleOtherGpuSwitch : public ProviderModule
{
public:

    static constexpr std::chrono::milliseconds NOTIFY_DELAY{5000};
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

        auto provider = std::make_unique<SysFsDataProviderOtherGpuSwitch>(&drivers());

        provider->setIGPUModeWritten([this](int mode) {
            nvidiaServices(mode != IGPU_MODE_IGPUONLY);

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
            nvidiaServices(false);
        }

        scheduleNotify("start",1,false);
    }

    void clean() override
    {
        cancelNotify();

        ProviderModule::clean();
    }

protected:

    void onDriverEvent(const SysFsDriver::SubsystemEvent& event) override
    {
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

    /*
     * The services of NVIDIA holding the dGPU: stopped (iGPU only), started again when they are enabled
     */
    void nvidiaServices(bool run)
    {
        LOG_I(QString(run ? "Starting" : "Stopping").append(" the NVIDIA services holding the dGPU (nvidia-powerd, nvidia-persistenced)"));

        const QString script = run ? "for s in nvidia-powerd nvidia-persistenced; do systemctl is-enabled --quiet $s.service && systemctl start --no-block $s.service; done; true"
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

        LOG_I(QString("Notifying the firmware: the dGPU is %1 the PCI bus (%2)").arg(present ? "on" : "not on",reason));

        try {
            SysFsDataProvider::setData(gameZone.m_dgpu.m_notify,std::string_view(present ? "1" : "0"));
        }
        catch(const std::exception& ex)
        {
            LOG_W(QString("The firmware can not be notified about the dGPU: ").append(ex.what()));
        }
    }

    std::optional<bool>             m_acOnline;
    std::optional<Module::TimerId>  m_notify;
    int                             m_notifyLeft = 0;
    bool                            m_ejecting   = false;   // the retries of iGPU only
};

}

LEGION_KIT_MODULE(LenovoLegionDaemon::Kit::ModuleOtherGpuSwitch,"OtherGpuSwitch","1.0",LenovoLegionDaemon::Kit::SysFsDataProviderOtherGpuSwitch::dataType,nullptr)
