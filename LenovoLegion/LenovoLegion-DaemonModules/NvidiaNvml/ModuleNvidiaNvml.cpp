// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "DataProviderNvidiaNvml.h"

#include <ModuleEntry.h>
#include <ProviderModule.h>
#include <KitLog.h>
#include <SysFsDataProvider.h>
#include <DgpuPolicy.h>

#include <Drivers/SysFsDriverCPUXList.h>
#include <Drivers/SysFsDriverGPURuntimePM.h>
#include <Drivers/SysFsDriverLegionGameZone.h>
#include <Drivers/SysFsDriverPowerSuplyBattery0.h>

#include <QProcess>

#include <NvidiaNvml.pb.h>

namespace LenovoLegionDaemon::Kit {

/*
 * NVIDIA GPU (NVML, the only part of the daemon which uses libnvidia-ml)
 *
 * NVIDIA Dynamic Boost (the service nvidia-powerd) is restarted:
 *  - after the power adapter was connected: on the battery the firmware disables Dynamic Boost (powerd: "Client
 *    (presumably SBIOS) has requested to disable Dynamic Boost DC controller") and powerd does not enable it again on
 *    the adapter, the GPU stays at the power of the battery until powerd starts again (16IAX10H, NVIDIA 615, also
 *    without any change of the daemon),
 *  - after CPUs were switched on / off: powerd reads the MSRs of the CPUs it found at its start ("Error opening msr").
 * Once POWERD_RESTART_DELAY after the last such event, only when the service is enabled (installed); not while the
 * dGPU is released or not on the PCI bus (the GPU module stops powerd and starts it again when the dGPU is back).
 *
 * While the dGPU is released (iGPU only, Auto on the battery: DgpuPolicy) NVML is closed: the dGPU is removed from the
 * system only when nothing holds it.
 *
 * The first open of NVML is notified (NVIDIA_GPU_AVAILABLE, the clients read the data again): after the dGPU came back
 * to the PCI bus (the daemon started without it, iGPU only) its driver binds later than the event of the PCI bus, the
 * reload of DGPU_PRESENCE_CHANGED finds no GPU; NVML is tried every PROBE_INTERVAL up to PROBE_TIME then.
 */
class ModuleNvidiaNvml : public ProviderModule
{
public:

    static constexpr std::chrono::milliseconds POWERD_RESTART_DELAY{3000};
    static constexpr std::chrono::milliseconds PROBE_INTERVAL{5000};
    static constexpr int                       PROBE_TRIES = 12;   // PROBE_TIME 60 s

    explicit ModuleNvidiaNvml(Module::IModuleHost& host) :
        ProviderModule(host)
    {
        drivers().addDriver(std::make_unique<SysFsDriverCPUXList>());
        drivers().addDriver(std::make_unique<SysFsDriverPowerSuplyBattery0>());
        drivers().addDriver(std::make_unique<SysFsDriverLegionGameZone>());
        drivers().addDriver(std::make_unique<SysFsDriverGPURuntimePM>());      // the GPU powered down: not queried

        auto provider = std::make_unique<DataProviderNvidiaNvml>();

        provider->setReleased([this] { return DgpuPolicy::released(drivers()); });
        provider->setPresent([this] { return dgpuPresent(); });
        provider->setSuspended([this] {
            const auto pm = drivers().find<SysFsDriverGPURuntimePM>();
            return pm && pm->suspended();
        });
        // The first open: the clients read the data again, the clock offsets set again (the driver lost them)
        provider->setOpened([this] {
            notify(notification(legion::messages::Notification::NVIDIA_GPU_AVAILABLE));
            this->host().hardwareAvailable();
        });

        m_provider = provider.get();

        setProvider(std::move(provider));
    }

    void init() override
    {
        ProviderModule::init();

        m_acOnline = DgpuPolicy::acOnline(drivers());
    }

    void clean() override
    {
        cancelPowerdRestart();
        cancelProbe();

        ProviderModule::clean();
    }

    SettingsPolicy settingsPolicy() const override
    {
        return { .persistent = true, .order = 80, .customOnly = false };
    }

protected:

    void onDriverEvent(const SysFsDriver::SubsystemEvent& event) override
    {
        if(event.m_driverName == SysFsDriverLegionGameZone::DRIVER_NAME && event.m_action == SysFsDriver::SubsystemEvent::Action::DRIVER_SPECIFIC &&
           event.m_DriverSpecificEventType == "dgpu_presence")
        {
            if(event.m_DriverSpecificEventValue == "1")
            {
                startProbe();
            }
            else
            {
                m_provider->gpuRemoved();
            }

            return;
        }

        if(event.m_driverName == SysFsDriverCPUXList::DRIVER_NAME && event.m_action == SysFsDriver::SubsystemEvent::Action::RELOADED)
        {
            schedulePowerdRestart("CPUs switched on / off");
        }
        else if(event.m_driverName == SysFsDriverPowerSuplyBattery0::DRIVER_NAME)
        {
            /*
             * The battery reports its changes too: only the adapter connected (offline -> online)
             */
            const std::optional<bool> online = DgpuPolicy::acOnline(drivers());

            if(online.has_value() && *online && m_acOnline.has_value() && !*m_acOnline)
            {
                schedulePowerdRestart("power adapter connected");
            }

            m_acOnline = online;
        }
    }

    QByteArray readSettings(const Module::ISettingsStorage& storage) override
    {
        legion::messages::NvidiaNvml nvml;

        if (storage.contains("gpu_offset"))    nvml.mutable_gpu_offset()->set_value(storage.value("gpu_offset").toInt());
        if (storage.contains("memory_offset")) nvml.mutable_memory_offset()->set_value(storage.value("memory_offset").toInt());
        if (storage.contains("statistics"))    nvml.set_statistics_enabled(storage.value("statistics").toBool());

        return serialize(nvml);
    }

    void writeSettings(Module::ISettingsStorage& storage,const QByteArray& message) override
    {
        const auto nvml = parse<legion::messages::NvidiaNvml>(message);

        if (nvml.has_gpu_offset())    storage.setValue("gpu_offset", nvml.gpu_offset().value());
        if (nvml.has_memory_offset()) storage.setValue("memory_offset", nvml.memory_offset().value());
        if (nvml.has_statistics_enabled()) storage.setValue("statistics", nvml.statistics_enabled());
    }

private:

    /*
     * The dGPU of the firmware is on the PCI bus (true without the Lenovo driver or the hardware ID of the firmware)
     */
    bool dgpuPresent()
    {
        if(!drivers().isLoaded(SysFsDriverLegionGameZone::DRIVER_NAME))
        {
            return true;
        }

        const SysFsDriverLegionGameZone::GameZone gameZone(drivers().getDriverDesriptor(SysFsDriverLegionGameZone::DRIVER_NAME));

        return gameZone.m_dgpu.m_hwid.empty() || !gameZone.m_dgpu.m_device.empty();
    }

    void schedulePowerdRestart(const QString& reason)
    {
        if(DgpuPolicy::released(drivers()))
        {
            LOG_D(QString("nvidia-powerd not restarted, the dGPU is released: ").append(reason));
            return;
        }

        cancelPowerdRestart();

        m_powerdRestart = host().addTimer(POWERD_RESTART_DELAY,[this,reason] {
            cancelPowerdRestart();

            if(DgpuPolicy::released(drivers()) || !dgpuPresent())
            {
                LOG_D(QString("nvidia-powerd not restarted, the dGPU is released or not on the PCI bus: ").append(reason));
                return;
            }

            LOG_I(QString("Restarting NVIDIA Dynamic Boost (nvidia-powerd): ").append(reason));

            /*
             * The unit of NVIDIA allows 5 starts per boot (StartLimitIntervalSec=infinity, StartLimitBurst=5):
             * reset-failed clears the counter (and a unit failed by it); restarted only when it is enabled (installed
             * and wanted by the user), without waiting for it
             */
            if(!QProcess::startDetached("/bin/sh",{ "-c", "systemctl reset-failed nvidia-powerd.service 2>/dev/null; "
                                                          "systemctl is-enabled --quiet nvidia-powerd.service && "
                                                          "systemctl restart --no-block nvidia-powerd.service" }))
            {
                LOG_W("systemctl can not be started, nvidia-powerd not restarted");
            }
        });
    }

    /*
     * NVML tried while its static data are not known (the dGPU back on the PCI bus, its driver not bound yet)
     */
    void startProbe()
    {
        cancelProbe();

        m_probeLeft = PROBE_TRIES;
        m_probe     = host().addTimer(PROBE_INTERVAL,[this] {
            if(--m_probeLeft <= 0 || m_provider->probe())
            {
                cancelProbe();
            }
        });
    }

    void cancelProbe()
    {
        if(m_probe.has_value())
        {
            host().removeTimer(*m_probe);
            m_probe.reset();
        }
    }

    void cancelPowerdRestart()
    {
        if(m_powerdRestart.has_value())
        {
            host().removeTimer(*m_powerdRestart);
            m_powerdRestart.reset();
        }
    }

private:

    std::optional<bool>             m_acOnline;
    std::optional<Module::TimerId>  m_powerdRestart;
    std::optional<Module::TimerId>  m_probe;
    DataProviderNvidiaNvml*         m_provider  = nullptr;   // owned by ProviderModule
    int                             m_probeLeft = 0;
};

}

LEGION_KIT_MODULE(LenovoLegionDaemon::Kit::ModuleNvidiaNvml,"NvidiaNvml","1.0",LenovoLegionDaemon::Kit::DataProviderNvidiaNvml::dataType,"NvidiaNvmlData")
