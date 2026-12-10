// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "Assessment.h"
#include "Rules/Common.h"

#include <QList>

#include <cmath>

namespace LenovoLegionGui::Advisor {

using namespace Rules;

namespace {

/*
 * Level of a value against the default values of the modes: 0 Quiet, 1 Balanced, 2 Performance, 3 Extreme, the
 * nearest one; below the lowest / above the highest by more than 5 % is marked
 */
struct Level {
    int     index = -1;         // index into MODES
    int     outside = 0;        // -1 below the lowest mode, 1 above the highest one
};

struct ModeDefault {
    int    mode;
    double value;
};

const QList<int> MODES = { MODE_QUIET, MODE_BALANCED, MODE_PERFORMANCE, MODE_EXTREME };

/*
 * Defaults of the modes of a value: the sum of the limits (e.g. TGP + Dynamic Boost), only modes with all of them
 */
QList<ModeDefault> defaults(const Snapshot& snapshot,const QString& dataType,const QStringList& limits)
{
    QList<ModeDefault> result;

    for(const int mode : MODES)
    {
        double sum = 0;
        bool   all = true;

        for(const QString& limit : limits)
        {
            const auto value = snapshot.number(dataType,QString("%1.mode_descriptor_map[%2].default_value").arg(limit).arg(mode));

            if(!value)
            {
                all = false;
                break;
            }

            sum += *value;
        }

        if(all)
        {
            result.append({ mode, sum });
        }
    }

    return result;
}

std::optional<double> current(const Snapshot& snapshot,const QString& dataType,const QStringList& limits)
{
    double sum = 0;

    for(const QString& limit : limits)
    {
        const auto value = limitInMode(snapshot,dataType,limit);

        if(!value)
        {
            return std::nullopt;
        }

        sum += *value;
    }

    return sum;
}

/*
 * Level by the nearest default; also the text ("Performance", "above Extreme")
 */
std::optional<std::pair<int,QString>> level(const Snapshot& snapshot,const QString& dataType,const QStringList& limits)
{
    const QList<ModeDefault> modes = defaults(snapshot,dataType,limits);
    const auto               value = current(snapshot,dataType,limits);

    if(modes.size() < 2 || !value)
    {
        return std::nullopt;
    }

    int nearest = 0;

    for(int i = 1; i < modes.size(); ++i)
    {
        if(std::abs(modes.at(i).value - *value) < std::abs(modes.at(nearest).value - *value))
        {
            nearest = i;
        }
    }

    const int index = static_cast<int>(MODES.indexOf(modes.at(nearest).mode));

    if(*value > modes.last().value * 1.05)
    {
        return std::pair<int,QString> { index, "above " + powerModeName(modes.last().mode) };
    }

    if(*value < modes.first().value * 0.95)
    {
        return std::pair<int,QString> { index, "below " + powerModeName(modes.first().mode) };
    }

    return std::pair<int,QString> { index, powerModeName(modes.at(nearest).mode) };
}

/*
 * Use by the levels of the CPU and the GPU (0 Quiet ... 3 Extreme, -1 unknown)
 */
QString useCase(int cpu,int gpu)
{
    const bool cpuHigh = cpu >= 2;
    const bool gpuHigh = gpu >= 2;
    const bool cpuLow  = cpu == 0;
    const bool gpuLow  = gpu <= 0;      // also without a discrete GPU

    if(gpu < 0)
    {
        return cpuHigh ? "Heavy work on the CPU: compiling, rendering, encoding, simulations."
             : cpuLow  ? "Quiet everyday work: office, web, video; low noise and heat."
                       : "Everyday work and lighter demanding tasks with a moderate noise.";
    }

    if(cpuHigh && gpuHigh)
    {
        return "Gaming and heavy work loading the CPU and the GPU together; the most noise and heat.";
    }

    if(cpuHigh && gpuLow)
    {
        return "Work on the CPU (compiling, rendering, encoding); games are limited by the GPU.";
    }

    if(gpuHigh && cpuLow)
    {
        return "Games and GPU computing limited by the GPU; CPU heavy tasks and CPU bound games are slower.";
    }

    if(gpuHigh)
    {
        return "Gaming with a balanced CPU; good for most games with less heat of the CPU.";
    }

    if(cpuLow && gpuLow)
    {
        return "Quiet everyday work: office, web, video; low noise and heat, not for games.";
    }

    return "Everyday work and light games with a moderate noise.";
}

}

QStringList assessmentDataTypes()
{
    return { "CPU_POWER", "GPU_POWER", "POWER_PROFILE", "BATTERY", "CPU_PSTATE", "CPU_AMD_PSTATE", "CPU_OPTIONS" };
}

std::optional<Assessment> assess(const Snapshot& snapshot)
{
    const auto cpu = level(snapshot,"CPU_POWER",{ "cpu_ltp_limit" });

    if(!cpu)
    {
        return std::nullopt;
    }

    /*
     * GPU: TGP and Dynamic Boost together when the firmware has both, otherwise the TGP
     */
    auto gpu = level(snapshot,"GPU_POWER",{ "gpu_configurable_tgp", "gpu_power_boost" });

    if(!gpu)
    {
        gpu = level(snapshot,"GPU_POWER",{ "gpu_configurable_tgp" });
    }

    Assessment assessment;

    assessment.cpuLevel = cpu->second;
    assessment.gpuLevel = gpu ? gpu->second : QString();
    assessment.useCase  = useCase(cpu->first,gpu ? gpu->first : -1);

    if(onBattery(snapshot))
    {
        assessment.notes.append("On the battery the firmware lowers the power, the result is lower than the limits say.");
    }

    const bool turboOff = (snapshot.present("CPU_PSTATE","no_turbo") && snapshot.value("CPU_PSTATE","no_turbo").toBool()) ||
                          (snapshot.present("CPU_AMD_PSTATE","boost") && !snapshot.value("CPU_AMD_PSTATE","boost").toBool());

    if(turboOff)
    {
        assessment.notes.append("The turbo / boost is off: the CPU does not use its power limits for short tasks.");
    }

    const int cpus = snapshot.count("CPU_OPTIONS","cpus");
    int       offline = 0;

    for(int i = 0; i < cpus; ++i)
    {
        const QString path = QString("cpus[%1].cpu_online").arg(i);

        if(snapshot.present("CPU_OPTIONS",path) && !snapshot.value("CPU_OPTIONS",path).toBool())
        {
            ++offline;
        }
    }

    if(offline > 0)
    {
        assessment.notes.append(QString("%1 threads are disabled: multi-threaded work is slower.").arg(offline));
    }

    return assessment;
}

}
