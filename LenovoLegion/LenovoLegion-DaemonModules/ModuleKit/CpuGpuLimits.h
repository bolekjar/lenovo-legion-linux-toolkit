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
#include "LimitFields.h"
#include "Drivers/SysFsDriverLegionCpuGpu.h"

#include <CpuPower.pb.h>
#include <GPUPower.pb.h>

#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace LenovoLegionDaemon::Kit::CpuGpuLimits {

/*
 * A limit of the firmware in a message: the view of it, the number of the field of the message, the label and the unit
 * of a refused write
 */
template<class View>
struct Entry {
    const SysFsDriverLegionCpuGpu::CpuGpu::Limit& (View::*limit)() const;
    int         field;      // the number of the field of the message
    const char* label;
    const char* unit;
};

template<class View,class Message>
struct Table {
    std::vector<Entry<View>> entries;
};

using CPU = SysFsDriverLegionCpuGpu::CpuGpu::CPU;
using GPU = SysFsDriverLegionCpuGpu::CpuGpu::GPU;

/*
 * The limits of CPUPower and GPUPower in the order of Lenovo Legion Toolkit (the order of the writes)
 */
using CPUPower = legion::messages::CPUPower;
using GPUPower = legion::messages::GPUPower;

inline const Table<CPU,CPUPower> CPU_POWER { {
    { &CPU::cpuLtpLimit,   CPUPower::kCpuLtpLimitFieldNumber,   "CPU long term power limit",     "W"  },
    { &CPU::cpuStpLimit,   CPUPower::kCpuStpLimitFieldNumber,   "CPU short term power limit",    "W"  },
    { &CPU::cpuPpLimit,    CPUPower::kCpuPpLimitFieldNumber,    "CPU peak power limit",          "W"  },
    { &CPU::cpuClpLimit,   CPUPower::kCpuClpLimitFieldNumber,   "CPU cross loading power limit", "W"  },
    { &CPU::apusPptpLimit, CPUPower::kApusPptpLimitFieldNumber, "APU sPPT power limit",          "W"  },
    { &CPU::cpuTmpLimit,   CPUPower::kCpuTmpLimitFieldNumber,   "CPU temperature limit",         "°C" },
} };

inline const Table<GPU,GPUPower> GPU_POWER { {
    { &GPU::gpuPowerBoost,       GPUPower::kGpuPowerBoostFieldNumber,       "GPU Dynamic Boost",     "W"  },
    { &GPU::gpuConfigurableTgp,  GPUPower::kGpuConfigurableTgpFieldNumber,  "GPU configurable TGP",  "W"  },
    { &GPU::gpuTemperatureLimit, GPUPower::kGpuTemperatureLimitFieldNumber, "GPU temperature limit", "°C" },
} };

/*
 * A limit read from the firmware into the message (the field made only then: not in the message when the firmware
 * does not support the limit)
 */
template<class Limit>
void read(const SysFsDriverLegionCpuGpu::CpuGpu::Limit& firmware,Limit* limit)
{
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

template<class View,class Message>
void read(const View& view,const Table<View,Message>& table,Message& message)
{
    for(const auto& entry : table.entries)
    {
        if(const auto& firmware = (view.*entry.limit)(); firmware.exists())
        {
            read(firmware,LimitFields::mutableLimit(message,entry.field));
        }
    }
}

/*
 * Write of a limit of the request (only a limit the firmware supports, the request was checked by settable), read back:
 * the kernel driver verifies the write and refuses a value the firmware did not apply, the user gets the reason by the
 * batch (an error of the request, the summary of the saved settings). E.g. Legion 5 15ACH6H: the firmware takes the
 * GPU limits of 0 W as not set and returns its default when they are read (ASL WMB4), a bug of the firmware.
 */
inline void write(SysFsDataProvider::WriteBatch& batch,const SysFsDriverLegionCpuGpu::CpuGpu::Limit& firmware,quint32 value,
                  const QString& label,const QString& unit)
{
    batch.run(label,[&firmware,&unit,value] {
        /*
         * The kernel refuses (-EIO) a value the firmware did not apply: the value it keeps explains it
         */
        std::optional<std::string> refused;

        try {
            firmware.set(value);
        }
        catch(const std::exception& ex)
        {
            refused = ex.what();
        }

        const auto read = firmware.optionalValue();

        if(!read.has_value() || *read == value)
        {
            if(refused)
            {
                throw std::runtime_error(*refused);
            }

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

/*
 * The limits of the request the firmware supports, a failed write does not stop the next ones (reported at the end)
 */
template<class View,class Message>
void write(SysFsDataProvider::WriteBatch& batch,const View& view,const Table<View,Message>& table,const Message& request)
{
    for(const auto& entry : table.entries)
    {
        const auto& firmware = (view.*entry.limit)();

        if(const auto* limit = LimitFields::limit(request,entry.field); limit && firmware.exists())
        {
            write(batch,firmware,limit->current_value(),entry.label,entry.unit);
        }
    }
}

}
