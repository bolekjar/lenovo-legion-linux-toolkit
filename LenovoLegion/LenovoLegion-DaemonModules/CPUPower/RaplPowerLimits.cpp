// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "RaplPowerLimits.h"

#include <SysFsDataProvider.h>
#include <SysFsDriverManager.h>
#include <Drivers/SysFsDriverIntelPowercapRapl.h>

#include <KitLog.h>

#include <algorithm>

namespace LenovoLegionDaemon::Kit {

namespace {

using Limit      = legion::messages::CPUPower::Limit;
using Descriptor = legion::messages::CPUPower::Limit::Descriptor;

const Descriptor* descriptor(const Limit& limit,ThermalMode thermalMode)
{
    const auto it = limit.mode_descriptor_map().find(static_cast<int>(thermalMode));

    return it != limit.mode_descriptor_map().end() ? &it->second : nullptr;
}

}

RaplPowerLimits::RaplPowerLimits(SysFsDriverManager &drivers) :
    m_drivers(drivers)
{}

RaplPowerLimits::Limits RaplPowerLimits::mmioLimits(ThermalMode thermalMode, const legion::messages::CPUPower &cpuPower)
{
    Limits limits;

    if(thermalMode == ThermalMode::Custom)
    {
        limits.pl1Watts   = cpuPower.cpu_ltp_limit().current_value();
        limits.pl2Watts   = cpuPower.cpu_stp_limit().current_value();
        limits.pl1Seconds = cpuPower.cpu_pl1_tau().current_value();

        return limits;
    }

    if(const auto* ltp = descriptor(cpuPower.cpu_ltp_limit(),thermalMode))  limits.pl1Watts   = ltp->default_value();
    if(const auto* stp = descriptor(cpuPower.cpu_stp_limit(),thermalMode))  limits.pl2Watts   = stp->default_value();
    if(const auto* tau = descriptor(cpuPower.cpu_pl1_tau(),thermalMode))    limits.pl1Seconds = tau->default_value();

    return limits;
}

RaplPowerLimits::Limits RaplPowerLimits::msrLimits(ThermalMode thermalMode, const legion::messages::CPUPower &cpuPower)
{
    Limits limits;

    if(const auto* ltp = descriptor(cpuPower.cpu_ltp_limit(),thermalMode))  limits.pl1Watts = ltp->max_value();
    if(const auto* stp = descriptor(cpuPower.cpu_stp_limit(),thermalMode))  limits.pl2Watts = stp->max_value();

    /*
     * The longest time window of the mode (steps of the discrete data), without steps the default value
     */
    if(const auto* tau = descriptor(cpuPower.cpu_pl1_tau(),thermalMode))
    {
        limits.pl1Seconds = tau->steps_size() > 0 ? *std::max_element(tau->steps().begin(),tau->steps().end()) : tau->default_value();
    }

    return limits;
}

bool RaplPowerLimits::write(const QString &name, const Limits &limits, const SysFsDriverIntelPowercapRapl::Rapl::Domain &domain)
{
    QStringList errors;
    QString     error;

    const auto writeLimit = [&](const auto& constraint,auto set,quint64 value) {
        if(value > 0 && constraint.exists() && !(constraint.*set)(value,error))
        {
            errors.push_back(error);
        }
    };

    using Constraint = SysFsDriverIntelPowercapRapl::Rapl::Constraint;

    writeLimit(domain.longTerm(), &Constraint::setTimeWindowUs,static_cast<quint64>(limits.pl1Seconds) * 1000000);
    writeLimit(domain.longTerm(), &Constraint::setPowerLimitUw,static_cast<quint64>(limits.pl1Watts)   * 1000000);
    writeLimit(domain.shortTerm(),&Constraint::setPowerLimitUw,static_cast<quint64>(limits.pl2Watts)   * 1000000);

    if(!errors.isEmpty())
    {
        LOG_W(QString("RAPL ").append(name).append(": power limits not written (locked by the BIOS ?): ").append(errors.join(", ")));
        return false;
    }

    LOG_D(QString("RAPL ").append(name).append(": PL1 ").append(QString::number(limits.pl1Watts)).append(" W, PL2 ").append(QString::number(limits.pl2Watts))
          .append(" W, PL1 time window ").append(QString::number(limits.pl1Seconds)).append(" s"));

    return true;
}

void RaplPowerLimits::apply(ThermalMode thermalMode, const legion::messages::CPUPower &cpuPower)
{
    try {
        if(!m_drivers.isLoaded(SysFsDriverIntelPowercapRapl::DRIVER_NAME))
        {
            LOG_D("RAPL: powercap is not available, power limits of the thermal mode are not written");
            return;
        }

        const auto  rapl = m_drivers.view<SysFsDriverIntelPowercapRapl>();
        const auto& mmio = rapl.mmio();
        const auto& msr  = rapl.package();

        LOG_D(QString("RAPL: power limits of the thermal mode ").append(QString::number(static_cast<int>(thermalMode))));

        if(!mmio.longTerm().exists())
        {
            LOG_D("RAPL: intel-rapl-mmio is not available");
            return;
        }

        /*
         * The limits of the mode are used only when enabled (the kernel module enabled PL1 and PL2 as well)
         */
        if(const auto enabled = mmio.enabled(); enabled && !*enabled)
        {
            QString error;

            if(!mmio.enable(error))
            {
                LOG_W(QString("RAPL intel-rapl-mmio:0: not enabled: ").append(error));
            }
        }

        if(!write("intel-rapl-mmio:0",mmioLimits(thermalMode,cpuPower),mmio))
        {
            return;
        }

        if(!msr.longTerm().exists() || msr.enabled() != std::optional<bool>(true))
        {
            LOG_D("RAPL intel-rapl:0: not available or disabled, only the MMIO limits are written");
            return;
        }

        write("intel-rapl:0",msrLimits(thermalMode,cpuPower),msr);
    }
    catch(const std::exception& ex)
    {
        LOG_W(QString("RAPL: power limits of the thermal mode not written: ").append(ex.what()));
    }
}

}
