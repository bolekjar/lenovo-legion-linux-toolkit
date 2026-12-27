// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once
/*
 * Power limits of the other mode (SysFsDriverLegionOther) in the messages (CPUPower.Limit, GPUPower.Limit): the
 * descriptors of all power modes of the firmware. A limit has a range (default, min, max, scalar increment) or the
 * steps of the firmware (default, steps; its range is 0), the capability bits in both.
 */
#include "SysFsDataProvider.h"
#include "LimitFields.h"
#include "Drivers/SysFsDriverLegionOther.h"

#include <CpuPower.pb.h>
#include <GPUPower.pb.h>

#include <vector>

namespace LenovoLegionDaemon::Kit::OtherLimits {

enum class Kind { Range, Steps };

/*
 * A limit of the firmware in a message: the view of it, its kind, the number of the field of the message (its name is
 * the name of a refused write)
 */
struct Entry {
    const SysFsDriverLegionOther::Other::Limit& (SysFsDriverLegionOther::Other::*limit)() const;
    Kind kind;
    int  field;
};

template<class Message>
struct Table {
    std::vector<Entry> entries;
};

using Other = SysFsDriverLegionOther::Other;

/*
 * The limits of CPUPower and GPUPower, in the order of the writes
 */
using CPUPower = legion::messages::CPUPower;
using GPUPower = legion::messages::GPUPower;

inline const Table<CPUPower> CPU_POWER { {
    { &Other::cpuTmpLimit,          Kind::Range, CPUPower::kCpuTmpLimitFieldNumber          },
    { &Other::cpuClpLimit,          Kind::Range, CPUPower::kCpuClpLimitFieldNumber          },
    { &Other::cpuLtpLimit,          Kind::Range, CPUPower::kCpuLtpLimitFieldNumber          },
    { &Other::cpuStpLimit,          Kind::Range, CPUPower::kCpuStpLimitFieldNumber          },
    { &Other::cpuPpLimit,           Kind::Range, CPUPower::kCpuPpLimitFieldNumber           },     // AMD: only when the firmware has it
    { &Other::apusPptpLimit,        Kind::Range, CPUPower::kApusPptpLimitFieldNumber        },     // AMD: only when the firmware has it
    { &Other::cpuPl1Tau,            Kind::Steps, CPUPower::kCpuPl1TauFieldNumber            },
    { &Other::gpuTotalOnac,         Kind::Range, CPUPower::kGpuTotalOnacFieldNumber         },
    { &Other::gpuToCpuDynamicBoost, Kind::Steps, CPUPower::kGpuToCpuDynamicBoostFieldNumber },
} };

inline const Table<GPUPower> GPU_POWER { {
    { &Other::gpuPowerBoost,       Kind::Steps, GPUPower::kGpuPowerBoostFieldNumber       },
    { &Other::gpuConfigurableTgp,  Kind::Steps, GPUPower::kGpuConfigurableTgpFieldNumber  },
    { &Other::gpuTemperatureLimit, Kind::Range, GPUPower::kGpuTemperatureLimitFieldNumber },
} };

/*
 * A limit read from the firmware into the message (the field made only then: not in the message when the firmware
 * does not have the limit)
 */
template<class Limit>
void read(const SysFsDriverLegionOther::Other::Limit& firmware,Kind kind,Limit* limit)
{
    auto& descriptors = *limit->mutable_mode_descriptor_map();

    auto set = [&descriptors](const auto& modes,const auto& setter) {
        for(const auto& [mode,value] : modes)
        {
            setter(descriptors[static_cast<int>(mode)],value);
        }
    };

    limit->set_current_value(firmware.value());

    set(firmware.defaults(),[](auto& descriptor,quint32 value) { descriptor.set_default_value(value); });

    if(kind == Kind::Range)
    {
        set(firmware.maxValues(),[](auto& descriptor,quint32 value) { descriptor.set_max_value(value); });
        set(firmware.minValues(),[](auto& descriptor,quint32 value) { descriptor.set_min_value(value); });
        set(firmware.increments(),[](auto& descriptor,quint32 value) { descriptor.set_scalar_increment(value); });
    }

    set(firmware.capabilities(),[](auto& descriptor,quint32 value) { descriptor.set_supported(value); });

    if(kind == Kind::Steps)
    {
        set(firmware.steps(),[](auto& descriptor,const QList<quint32>& steps) {
            for(const auto step : steps)
            {
                descriptor.add_steps(step);
            }
        });
    }
}

template<class Message>
void read(const SysFsDriverLegionOther::Other& other,const Table<Message>& table,Message& message)
{
    for(const auto& entry : table.entries)
    {
        if(const auto& firmware = (other.*entry.limit)(); firmware.exists())
        {
            read(firmware,entry.kind,LimitFields::mutableLimit(message,entry.field));
        }
    }
}

/*
 * The limits of the request (checked by settable) written, a refused one is reported by the batch
 */
template<class Message>
void write(SysFsDataProvider::WriteBatch& batch,const SysFsDriverLegionOther::Other& other,const Table<Message>& table,const Message& request)
{
    for(const auto& entry : table.entries)
    {
        if(const auto* limit = LimitFields::limit(request,entry.field))
        {
            const quint32 value    = limit->current_value();
            const auto&   firmware = (other.*entry.limit)();

            batch.run(QString::fromStdString(LimitFields::name<Message>(entry.field)),[&firmware,value] { firmware.set(value); });
        }
    }
}

}
