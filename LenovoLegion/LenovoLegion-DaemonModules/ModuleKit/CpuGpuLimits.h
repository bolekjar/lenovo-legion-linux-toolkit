// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once
/*
 * Power limits of the older Legion firmware (SysFsDriverLegionCpuGpu) in the messages of the newer firmware
 * (CPUPower.Limit, GPUPower.Limit): the firmware has the values of the custom mode only, so the limit has
 * the descriptor of the custom mode only (the GUI shows the limits in the custom mode, the same as God mode of
 * Lenovo Legion Toolkit).
 */
#include "SysFsDataProvider.h"
#include "Drivers/SysFsDriverLegionCpuGpu.h"

#include <stdexcept>

namespace LenovoLegionDaemon::Kit::CpuGpuLimits {

/*
 * Limit read from the firmware, not set when the firmware does not support it
 */
template<class Limit>
void read(const SysFsDriverLegionCpuGpu::CpuGpu::Limit& firmware,Limit* limit)
{
    if(!firmware.exists())
    {
        return;
    }

    auto& descriptor = (*limit->mutable_mode_descriptor_map())[static_cast<int>(ThermalMode::Custom)];

    limit->set_current_value(firmware.value());

    descriptor.set_min_value(firmware.minValue());
    descriptor.set_max_value(firmware.maxValue());
    descriptor.set_scalar_increment(firmware.step());
    descriptor.set_supported(firmware.capability());

    for(const auto& [mode,value] : firmware.defaults())
    {
        (*limit->mutable_mode_descriptor_map())[static_cast<int>(mode)].set_default_value(value);
    }
}

/*
 * Write of a limit of the request (only a limit the firmware supports, the request was checked by settable), read back:
 * the kernel driver verifies the write and logs a value the firmware did not apply, the user gets the reason by the
 * batch (an error of the request, the summary of the saved settings). E.g. Legion 5 15ACH6H: the firmware takes the
 * GPU limits of 0 W as not set and returns its default when they are read (ASL WMB4), a bug of the firmware.
 */
template<class Limit>
void write(SysFsDataProvider::WriteBatch& batch,const SysFsDriverLegionCpuGpu::CpuGpu::Limit& firmware,bool has,const Limit& limit,
           const QString& label,const QString& unit)
{
    if(!has || !firmware.exists())
    {
        return;
    }

    const quint32 value = limit.current_value();

    batch.run(label,[&firmware,&unit,value] {
        firmware.set(value);

        const auto read = firmware.optionalValue();

        if(!read.has_value() || *read == value)
        {
            return;
        }

        /*
         * The first line is the error, the next one explains it (WriteBatch)
         */
        QString error = QString("the firmware keeps %3 %2 instead of %1 %2").arg(value).arg(unit).arg(*read);

        if(value == 0)
        {
            const auto step = firmware.optionalStep();

            error.append("\nThe firmware of this notebook takes 0 as not set and uses its default instead (a bug of the firmware).");

            if(step.has_value() && *step > 0)
            {
                error.append(" The lowest value it keeps is ").append(QString::number(*step)).append(' ').append(unit).append('.');
            }
        }

        throw std::runtime_error(error.toStdString());
    });
}

}
