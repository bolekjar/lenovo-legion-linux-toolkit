// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <SysFsDataProvider.h>

#include <Drivers/SysFsDriverIGpuFrequency.h>

#include <MessageRegistry.pb.h>
#include <NvidiaNvml.pb.h>

namespace LenovoLegionDaemon::Kit {

/*
 * Frequency of the integrated GPU (Intel i915 / xe, AMD amdgpu of an APU): min, max, boost (i915) in the limits of the
 * hardware
 */
class SysFsDataProviderIGPUFrequency : public SysFsDataProvider
{
public:

    explicit SysFsDataProviderIGPUFrequency(SysFsDriverManager* sysFsDriverManager);

    QByteArray serializeAndGetData()                         override;
    QByteArray deserializeAndSetData(const QByteArray &data) override;
    QByteArray settableData(const QByteArray& data,Origin origin) override;

    static constexpr quint8  dataType = legion::messages::DataType::IGPU_FREQUENCY;

private:

    legion::messages::IGpuFrequency read() const;
    void settable(legion::messages::IGpuFrequency& frequency,Origin origin) const;

    /*
     * amdgpu: the soft limits in pp_od_clk_voltage (manual performance level), the whole range back to auto
     */
    void setAmd(const SysFsDriverIGpuFrequency::Frequency& driver,const legion::messages::IGpuFrequency& frequency) const;
};

}
