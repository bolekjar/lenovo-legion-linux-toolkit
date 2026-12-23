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

#include <functional>
#include <map>
#include <NvidiaNvml.pb.h>

namespace LenovoLegionDaemon::Kit {

/*
 * Check of the configuration of the system for the discrete NVIDIA GPU: the facts of SysFsDriverGpuConfig evaluated,
 * a check of every area (OK, warning, conflict) with its explanation, advice and the steps of its fix. The command
 * (GpuConfigCommand) applies the fixes chosen by the user (confirmed in the GUI).
 */
class SysFsDataProviderGPUConfig : public SysFsDataProvider
{
public:

    explicit SysFsDataProviderGPUConfig(SysFsDriverManager* sysFsDriverManager);

    QByteArray serializeAndGetData()                         override;
    QByteArray deserializeAndSetData(const QByteArray &data) override;

    static constexpr quint8  dataType = legion::messages::DataType::GPU_CONFIG;

private:

    using State = legion::messages::GpuConfig_State;

    /*
     * A fix of a check: its steps (shown before it is confirmed) and the steps done, false with the error
     */
    struct Fix {
        QStringList                    steps;
        std::function<bool(QString&)>  apply;
    };

    using Fixes = std::map<std::string,Fix>;

    /*
     * The fixes possible now, by the id of the check; the order of the ids applied (another manager stopped first)
     */
    Fixes fixes(const SysFsDriverGpuConfig::Config& system);

    static const std::vector<std::string> FIX_ORDER;

    void add(legion::messages::GpuConfig& config,const char* id,State state,const QString& title,const QString& detail,const QString& advice = {}) const;

    Fixes m_fixes;      // of the last check (the steps of the checks)

    void checkManagers(legion::messages::GpuConfig& config,const SysFsDriverGpuConfig::Config& system) const;
    void checkDriver(legion::messages::GpuConfig& config,const SysFsDriverGpuConfig::Config& system) const;
    void checkGraphicsDrivers(legion::messages::GpuConfig& config,const SysFsDriverGpuConfig::Config& system) const;
    void checkPowerManagement(legion::messages::GpuConfig& config,const SysFsDriverGpuConfig::Config& system) const;
    void checkVariables(legion::messages::GpuConfig& config,const SysFsDriverGpuConfig::Config& system) const;

    // The iGPU mode of the firmware is iGPU only (nvidia-powerd is stopped by the GPU switch module then)
    bool iGpuOnly() const;
};

}
