// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDataProviderGPURuntimePM.h"

#include <DgpuPolicy.h>
#include <KitLog.h>

namespace LenovoLegionDaemon::Kit {

SysFsDataProviderGPURuntimePM::SysFsDataProviderGPURuntimePM(SysFsDriverManager* sysFsDriverManager) : SysFsDataProvider(sysFsDriverManager,dataType) {}

QByteArray SysFsDataProviderGPURuntimePM::serializeAndGetData()
{
    legion::messages::GpuRuntimePM pm;

    LOG_T(__PRETTY_FUNCTION__);

    /*
     * No discrete GPU: not available with the reason of the driver (the GUI shows it, e.g. the dGPU switched off in the
     * BIOS), not an error
     */
    if(const QString reason = m_sysFsDriverManager->notAvailableReason<SysFsDriverGPURuntimePM>(); !reason.isEmpty())
    {
        throw Module::NotAvailable(QString("GPURuntimePM: ").append(reason).toStdString());
    }

    if(const auto runtimePM = m_sysFsDriverManager->find<SysFsDriverGPURuntimePM>())
    {
        pm.set_present(true);
        pm.set_auto_suspend(runtimePM->autoSuspend());
        pm.set_runtime_status(runtimePM->runtimeStatus().toStdString());
        if(const auto address = runtimePM->address())
        {
            pm.set_device(address->toString());
        }
        pm.set_kept_on(DgpuPolicy::keptPowered(*m_sysFsDriverManager));
    }

    return serializeMessage(pm);
}

QByteArray SysFsDataProviderGPURuntimePM::serializeAndGetData(const QByteArray &requestData)
{
    const auto request = parseMessage<legion::messages::GpuRuntimePMRequest>(requestData);

    const QByteArray data = serializeAndGetData();

    const auto runtimePM = m_sysFsDriverManager->find<SysFsDriverGPURuntimePM>();

    if(!request.processes() || !runtimePM)
    {
        return data;
    }

    legion::messages::GpuRuntimePM pm = parseMessage<legion::messages::GpuRuntimePM>(data);

    readProcesses(pm,*runtimePM);

    return serializeMessage(pm);
}

void SysFsDataProviderGPURuntimePM::readProcesses(legion::messages::GpuRuntimePM &pm, const SysFsDriverGPURuntimePM::RuntimePM &driver)
{
    for(const auto& file : driver.deviceFiles())
    {
        pm.add_device_files(file);
    }

    // The daemon too: its NVML holds the GPU while a client reads its data (closed 30 s after the last request)
    for(const auto& process : driver.processes(true))
    {
        auto* entry = pm.add_processes();

        entry->set_pid(process.m_pid);
        entry->set_name(process.m_name);
        entry->set_user(process.m_user);

        for(const auto& device : process.m_devices)
        {
            entry->add_devices(device);
        }

        if(!process.m_executable.empty())
        {
            entry->set_executable(process.m_executable);
        }

        if(process.m_startTime > 0)
        {
            entry->set_start_time(process.m_startTime);
        }

        if(process.m_parentPid > 0)
        {
            entry->set_parent_pid(process.m_parentPid);
            entry->set_parent_name(process.m_parentName);
        }

        if(!process.m_unit.empty())
        {
            entry->set_unit(process.m_unit);
        }

        if(!process.m_flatpakId.empty())
        {
            entry->set_flatpak_id(process.m_flatpakId);
        }

        for(const auto& variable : process.m_offload)
        {
            entry->add_offload_env(variable);
        }
    }
}

QByteArray SysFsDataProviderGPURuntimePM::deserializeAndSetData(const QByteArray &data)
{
    legion::messages::GpuRuntimePM pm = parseMessage<legion::messages::GpuRuntimePM>(data);

    LOG_T(__PRETTY_FUNCTION__);

    settable(pm,DataProvider::Origin::REQUEST);

    if(!pm.has_auto_suspend())
    {
        return {};
    }

    m_sysFsDriverManager->view<SysFsDriverGPURuntimePM>().setAutoSuspend(pm.auto_suspend());

    return {};
}

QByteArray SysFsDataProviderGPURuntimePM::settableData(const QByteArray &data, Origin origin)
{
    return settableMessage<legion::messages::GpuRuntimePM>(data,[this,origin](legion::messages::GpuRuntimePM& pm) { settable(pm,origin); });
}

void SysFsDataProviderGPURuntimePM::settable(legion::messages::GpuRuntimePM &pm, Origin origin) const
{
    pm.clear_present();
    pm.clear_runtime_status();
    pm.clear_device();
    pm.clear_processes();
    pm.clear_device_files();
    pm.clear_kept_on();

    if(!m_sysFsDriverManager->isLoaded(SysFsDriverGPURuntimePM::DRIVER_NAME))
    {
        if(pm.has_auto_suspend())
        {
            skipField(origin,"GPU runtime power management","no discrete NVIDIA GPU");
        }

        pm.Clear();
    }
    else if(pm.has_auto_suspend() && DgpuPolicy::keptPowered(*m_sysFsDriverManager))
    {
        /*
         * iGPU only, Auto: kept powered by the GPU switch module (DgpuPolicy), a profile does not switch it on
         */
        skipField(origin,"GPU runtime power management","kept on by the GPU mode iGPU only / Auto (the firmware would eject the powered down GPU)");
        pm.clear_auto_suspend();
    }
}

}
