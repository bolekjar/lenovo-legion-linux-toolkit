// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <SysFsDataProvider.h>

#include <Drivers/SysFsDriverGpuConfig.h>

#include <MessageRegistry.pb.h>
#include <NvidiaNvml.pb.h>

namespace LenovoLegionDaemon::Kit {

/*
 * Check of the configuration of the system for the discrete NVIDIA GPU: the facts of SysFsDriverGpuConfig evaluated,
 * a check of every area (OK, warning, conflict) with its explanation and advice; read only
 */
class SysFsDataProviderGPUConfig : public SysFsDataProvider
{
public:

    explicit SysFsDataProviderGPUConfig(SysFsDriverManager* sysFsDriverManager);

    QByteArray serializeAndGetData()                         override;
    QByteArray deserializeAndSetData(const QByteArray &data) override;
    QByteArray settableData(const QByteArray& data,Origin origin) override;

    static constexpr quint8  dataType = legion::messages::DataType::GPU_CONFIG;

private:

    using State = legion::messages::GpuConfig_State;

    static void add(legion::messages::GpuConfig& config,const char* id,State state,const QString& title,const QString& detail,const QString& advice = {});

    void checkManagers(legion::messages::GpuConfig& config,const SysFsDriverGpuConfig::Config& system) const;
    void checkDriver(legion::messages::GpuConfig& config,const SysFsDriverGpuConfig::Config& system) const;
    void checkGraphicsDrivers(legion::messages::GpuConfig& config,const SysFsDriverGpuConfig::Config& system) const;
    void checkPowerManagement(legion::messages::GpuConfig& config,const SysFsDriverGpuConfig::Config& system) const;
    void checkVariables(legion::messages::GpuConfig& config,const SysFsDriverGpuConfig::Config& system) const;
};

}
