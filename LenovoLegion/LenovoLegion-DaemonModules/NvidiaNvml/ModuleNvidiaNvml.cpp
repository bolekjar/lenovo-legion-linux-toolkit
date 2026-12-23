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

#include <Drivers/SysFsDriverCPUXList.h>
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
 * Once POWERD_RESTART_DELAY after the last such event, only when the service is enabled (installed); not in the iGPU
 * mode iGPU only of the firmware (the GPU module stops powerd there).
 *
 * In the iGPU mode iGPU only NVML is closed (released): the firmware removes the dGPU from the system only when nothing
 * holds it.
 */
class ModuleNvidiaNvml : public ProviderModule
{
public:

    static constexpr std::chrono::milliseconds POWERD_RESTART_DELAY{3000};

    explicit ModuleNvidiaNvml(Module::IModuleHost& host) :
        ProviderModule(host)
    {
        drivers().addDriver(std::make_unique<SysFsDriverCPUXList>());
        drivers().addDriver(std::make_unique<SysFsDriverPowerSuplyBattery0>());
        drivers().addDriver(std::make_unique<SysFsDriverLegionGameZone>());

        auto provider = std::make_unique<DataProviderNvidiaNvml>();

        provider->setReleased([this] { return iGpuOnly(); });

        setProvider(std::move(provider));
    }

    void init() override
    {
        ProviderModule::init();

        m_acOnline = acOnline();
    }

    void clean() override
    {
        cancelPowerdRestart();

        ProviderModule::clean();
    }

    SettingsPolicy settingsPolicy() const override
    {
        return { .persistent = true, .order = 80, .customOnly = false };
    }

protected:

    void onDriverEvent(const SysFsDriver::SubsystemEvent& event) override
    {
        if(event.m_driverName == SysFsDriverCPUXList::DRIVER_NAME && event.m_action == SysFsDriver::SubsystemEvent::Action::RELOADED)
        {
            schedulePowerdRestart("CPUs switched on / off");
        }
        else if(event.m_driverName == SysFsDriverPowerSuplyBattery0::DRIVER_NAME)
        {
            /*
             * The battery reports its changes too: only the adapter connected (offline -> online)
             */
            const std::optional<bool> online = acOnline();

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
     * The power adapter is connected, empty when it is not known (no adapter of type Mains)
     */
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
     * The iGPU mode of the firmware is iGPU only (the Lenovo driver, no other notebook)
     */
    bool iGpuOnly()
    {
        if(!drivers().isLoaded(SysFsDriverLegionGameZone::DRIVER_NAME))
        {
            return false;
        }

        const SysFsDriverLegionGameZone::GameZone gameZone(drivers().getDriverDesriptor(SysFsDriverLegionGameZone::DRIVER_NAME));

        return !gameZone.m_igpuMode.m_current_value.empty() &&
               SysFsDataProvider::getOptionalData(gameZone.m_igpuMode.m_current_value).value_or("0").trimmed() == "1";
    }

    void schedulePowerdRestart(const QString& reason)
    {
        if(iGpuOnly())
        {
            LOG_D(QString("nvidia-powerd not restarted in the iGPU mode iGPU only: ").append(reason));
            return;
        }

        cancelPowerdRestart();

        m_powerdRestart = host().addTimer(POWERD_RESTART_DELAY,[this,reason] {
            cancelPowerdRestart();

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
};

}

LEGION_KIT_MODULE(LenovoLegionDaemon::Kit::ModuleNvidiaNvml,"NvidiaNvml","1.0",LenovoLegionDaemon::Kit::DataProviderNvidiaNvml::dataType,"NvidiaNvmlData")
