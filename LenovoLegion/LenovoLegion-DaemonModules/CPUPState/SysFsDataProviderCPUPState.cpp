// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDataProviderCPUPState.h"
#include <Drivers/SysFsDriverCPUIntelPState.h>
#include <EppPolicies.h>
#include <Drivers/SysFsDriverCPUXList.h>

#include <KitLog.h>

#include <algorithm>
#include <optional>

#include <QTimerEvent>

namespace LenovoLegionDaemon::Kit {


SysFsDataProviderCPUPState::SysFsDataProviderCPUPState(SysFsDriverManager* sysFsDriverManager) : SysFsDataProvider(sysFsDriverManager,dataType) {}

QByteArray SysFsDataProviderCPUPState::serializeAndGetData()
{
    QByteArray                     byteArray;

    LOG_T(__PRETTY_FUNCTION__);

    legion::messages::CPUPState    cpuPState = readCPPPState();

    byteArray.resize(cpuPState.ByteSizeLong());
    if(!cpuPState.SerializeToArray(byteArray.data(),byteArray.size()))
    {
        THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::SERIALIZE_ERROR,"Serialize of data message error !");
    }

    return byteArray;
}

QByteArray SysFsDataProviderCPUPState::deserializeAndSetData(const QByteArray &data)
{
    legion::messages::CPUPState cpuPState;

    LOG_T(__PRETTY_FUNCTION__);

    if(!cpuPState.ParseFromArray(data.data(),data.size()))
    {
        THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::INVALID_DATA,"Parse of data message error !");
    }

    settable(cpuPState,Origin::REQUEST);

    /*
     * A value refused by the kernel does not stop the others
     */
    WriteBatch batch(*this);

    {
        const auto intePState = m_sysFsDriverManager->view<SysFsDriverCPUIntelPState>();

        if(cpuPState.has_status() && intePState.hasStatus()) {
            //The driver change his structure need to block kernel event to avoid race condition
            m_sysFsDriverManager->blockKernelEvent(SysFsDriverCPUIntelPState::DRIVER_NAME,true);
            auto cleanup =  qScopeGuard([this] { m_sysFsDriverManager->blockKernelEvent(SysFsDriverCPUIntelPState::DRIVER_NAME,false); });

            if(batch.run("intel_pstate status",[&] { intePState.setStatus(cpuPState.status()); }))
            {
                m_lastCpuPState.set_status(cpuPState.status());
            }

            m_sysFsDriverManager->processAllUdevEvents(100);
            m_sysFsDriverManager->refreshDriver(SysFsDriverCPUIntelPState::DRIVER_NAME);
        }
    }

    const auto intePState = m_sysFsDriverManager->view<SysFsDriverCPUIntelPState>();

    /*
     * EPP after the status (it exists only in the active mode), checked against the values of the (new) mode; only the
     * policies which offer the value (EppPolicies), the others keep their EPP (skipped quietly): the governor
     * performance keeps EPP at performance, intel_pstate refuses to write it (-EBUSY)
     */
    if(cpuPState.has_energy_performance_preference() && !intePState.eppPolicies().empty()) {
        const std::string epp(cpuPState.energy_performance_preference());

        if(EppPolicies::write(batch,intePState.eppPolicies(),epp,"intel_pstate"))
        {
            m_lastCpuPState.set_energy_performance_preference(epp);
        }
        else
        {
            skipField(Origin::REQUEST,QString("intel_pstate energy_performance_preference=").append(QString::fromStdString(epp)),
                      QString("available: ").append(EppPolicies::offered(intePState.eppPolicies()).join(',')));
        }
    }

    if(cpuPState.has_hwp_dynamic_boost() && intePState.hwpDynamicBoost().exists()) {
        if(batch.run("intel_pstate hwp_dynamic_boost",[&] { intePState.hwpDynamicBoost().setEnabled(cpuPState.hwp_dynamic_boost()); }))
        {
            m_lastCpuPState.set_hwp_dynamic_boost(cpuPState.hwp_dynamic_boost());
        }
    }
    if(cpuPState.has_no_turbo() && intePState.noTurbo().exists()) {
        if(batch.run("intel_pstate no_turbo",[&] { intePState.noTurbo().setEnabled(cpuPState.no_turbo()); }))
        {
            m_lastCpuPState.set_no_turbo(cpuPState.no_turbo());
        }
    }


    //
    // You have to set twice becase only one can be set due to min < max. You do not know what is set.
    // So you have to set twice to make sure both are set: the first pass may be refused, only the second one counts.
    //
    try
    {
        if(cpuPState.has_max_perf_pct() && intePState.maxPerfPct().exists()) {
            intePState.maxPerfPct().set(cpuPState.max_perf_pct());
        }
        if(cpuPState.has_min_perf_pct() && intePState.minPerfPct().exists()) {
            intePState.minPerfPct().set(cpuPState.min_perf_pct());
        }
    }
    catch(const exception_T& ex)
    {
        LOG_D(QString("intel_pstate perf_pct, the first pass: ").append(ex.what()));
    }

    if(cpuPState.has_max_perf_pct() && intePState.maxPerfPct().exists()) {
        if(batch.run("intel_pstate max_perf_pct",[&] { intePState.maxPerfPct().set(cpuPState.max_perf_pct()); }))
        {
            m_lastCpuPState.set_max_perf_pct(cpuPState.max_perf_pct());
        }
    }
    if(cpuPState.has_min_perf_pct() && intePState.minPerfPct().exists()) {
        if(batch.run("intel_pstate min_perf_pct",[&] { intePState.minPerfPct().set(cpuPState.min_perf_pct()); }))
        {
            m_lastCpuPState.set_min_perf_pct(cpuPState.min_perf_pct());
        }
    }

    batch.finish();
    return {};
}

void SysFsDataProviderCPUPState::init()
{
    clean();

    if(m_timerId == -1)
    {
        m_lastCpuPState = readCPPPState();
        m_timerId = startTimer(std::chrono::milliseconds(500));
    }
}

void SysFsDataProviderCPUPState::clean()
{
    if(m_timerId != -1)
    {
        killTimer(m_timerId);
        m_timerId = -1;
    }
}

void SysFsDataProviderCPUPState::refreshTurboRange()
{
    const auto pstate = m_sysFsDriverManager->find<SysFsDriverCPUIntelPState>();

    if(!pstate || !m_sysFsDriverManager->isLoaded(SysFsDriverCPUXList::DRIVER_NAME) || pstate->noTurbo().optionalEnabled() != std::optional<bool>(false))
    {
        return;
    }

    const SysFsDriverCPUXList::CPUXList cpuXlist(m_sysFsDriverManager->getDriverDescriptorsInVector(SysFsDriverCPUXList::DRIVER_NAME));

    /*
     * Online CPUs with the maximum of the range at the base frequency
     */
    auto stale = [&]() {
        std::vector<int> result;

        for(size_t i = 0; i < cpuXlist.cpuList().size(); ++i)
        {
            const auto& cpu = cpuXlist.cpuList().at(i);

            if(m_withoutTurbo.contains(static_cast<int>(i)) || !cpu.m_freq.m_cpuBaseFreq.has_value() ||
               (cpu.isOnlineAvailable() && getOptionalData(cpu.m_cpuOnline.value()).value_or("0").trimmed() != "1"))
            {
                continue;
            }

            const auto max  = getOptionalData(cpu.m_freq.m_cpuInfoMaxFreq);
            const auto base = getOptionalData(cpu.m_freq.m_cpuBaseFreq.value());

            if(max.has_value() && base.has_value() && max->trimmed().toUInt() > 0 && max->trimmed() == base->trimmed())
            {
                result.push_back(static_cast<int>(i));
            }
        }

        return result;
    };

    const std::vector<int> before = stale();

    if(before.empty())
    {
        return;
    }

    /*
     * no_turbo = 1 squashes min_perf_pct into the range without turbo: restored after
     */
    const std::optional<quint32> minPerfPct = pstate->minPerfPct().optionalValue();

    try
    {
        pstate->noTurbo().setEnabled(true);
        pstate->noTurbo().setEnabled(false);

        if(minPerfPct.has_value())
        {
            pstate->minPerfPct().set(*minPerfPct);
        }
    }
    catch(const exception_T& ex)
    {
        LOG_W(QString("Turbo range of the CPUs not refreshed: ").append(ex.what()));
        return;
    }

    /*
     * A CPU still at the base frequency has no turbo: not checked again
     */
    const std::vector<int> after = stale();

    m_withoutTurbo.insert(after.begin(),after.end());

    LOG_I(QString("Turbo range of %1 CPUs switched on refreshed (stale after turbo was enabled while they were offline)").arg(before.size() - after.size()));
}

QByteArray SysFsDataProviderCPUPState::settableData(const QByteArray &data, Origin origin)
{
    return settableMessage<legion::messages::CPUPState>(data,[this,origin](legion::messages::CPUPState& pstate) { settable(pstate,origin); });
}

void SysFsDataProviderCPUPState::settable(legion::messages::CPUPState &pstate, Origin origin) const
{
    /*
     * Presence of the other attributes depends on the status, it is checked when they are written (after the status is set)
     */
    pstate.clear_settable_statuses();
    pstate.clear_available_energy_performance_preferences();
    pstate.clear_epp_fixed();

    if(pstate.has_status())
    {
        const QString status = QString::fromStdString(std::string(pstate.status())).trimmed();

        if(!SETTABLE_STATUSES.contains(status))
        {
            skipField(origin,QString("intel_pstate status=").append(status),QString("settable: ").append(SETTABLE_STATUSES.join(',')));
            pstate.clear_status();
        }
        else
        {
            pstate.set_status(status.toStdString());
        }
    }

    if(pstate.has_min_perf_pct() && pstate.min_perf_pct() > 100)
    {
        skipField(origin,QString("intel_pstate min_perf_pct=").append(QString::number(pstate.min_perf_pct())),"range <0,100>");
        pstate.clear_min_perf_pct();
    }

    if(pstate.has_max_perf_pct() && pstate.max_perf_pct() > 100)
    {
        skipField(origin,QString("intel_pstate max_perf_pct=").append(QString::number(pstate.max_perf_pct())),"range <0,100>");
        pstate.clear_max_perf_pct();
    }
}

legion::messages::CPUPState SysFsDataProviderCPUPState::readCPPPState() const
{
    legion::messages::CPUPState    cpuPState;

    try {
        const auto intePState = m_sysFsDriverManager->view<SysFsDriverCPUIntelPState>();

        if(intePState.hwpDynamicBoost().exists())
        {
            cpuPState.set_hwp_dynamic_boost(intePState.hwpDynamicBoost().enabled());
        }

        if(intePState.minPerfPct().exists())
        {
            cpuPState.set_min_perf_pct(intePState.minPerfPct().value());
        }

        if(intePState.maxPerfPct().exists())
        {
            cpuPState.set_max_perf_pct(intePState.maxPerfPct().value());
        }

        if(intePState.noTurbo().exists())
        {
            cpuPState.set_no_turbo(intePState.noTurbo().enabled());
        }

        /*
         * The first policy which can be read (a CPU going offline makes its policy inactive before the driver is
         * initialized again), a policy without the governor performance first (mixed governors: a policy with
         * performance keeps performance, the others show what was set); the values: the union of all policies
         */
        const auto& policies = intePState.eppPolicies();

        if(const int shown = EppPolicies::shown(policies); shown >= 0)
        {
            if(const auto epp = policies[shown].preference(); epp.has_value())
            {
                cpuPState.set_energy_performance_preference(epp->toStdString());
            }
        }

        for(const auto& epp : EppPolicies::offered(policies))
        {
            cpuPState.add_available_energy_performance_preferences(epp.toStdString());
        }

        // All policies with the governor performance: the EPP is fixed to performance
        if(!policies.empty())
        {
            cpuPState.set_epp_fixed(EppPolicies::fixed(policies));
        }

        if (intePState.hasStatus())
        {
            cpuPState.set_status(intePState.status().toStdString());

            for(const auto& status : SETTABLE_STATUSES)
            {
                cpuPState.add_settable_statuses(status.toStdString());
            }
        }
    } catch(SysFsDriver::exception_T& ex)
    {
        if(ex.errcodeInfo().value() == SysFsDriver::ERROR_CODES::DRIVER_NOT_AVAILABLE)
        {
            LOG_D(QString(__PRETTY_FUNCTION__) + "- Driver not available");
            cpuPState.Clear();
        }
        else
        {
            throw;
        }
    }

    return cpuPState;
}


void SysFsDataProviderCPUPState::timerEvent(QTimerEvent *event)
{
    if(event->timerId() == m_timerId)
    {
        /*
         * Without intel_pstate (AMD CPU, other scaling driver) there is nothing to watch
         */
        if(!m_sysFsDriverManager->isLoaded(SysFsDriverCPUIntelPState::DRIVER_NAME))
        {
            return;
        }

        const auto intePState = m_sysFsDriverManager->view<SysFsDriverCPUIntelPState>();

        std::string curStatus;
        if (intePState.hasStatus())
        {
            curStatus = intePState.status().toStdString();

            if(curStatus != m_lastCpuPState.status())
            {
                LOG_D(QString(__PRETTY_FUNCTION__) + "- CPU PState status changed from " + QString::fromStdString(std::string(m_lastCpuPState.status())) + " to " + QString::fromStdString(std::string(curStatus)));
                m_sysFsDriverManager->refreshDriver(SysFsDriverCPUIntelPState::DRIVER_NAME);
            }
        }

        legion::messages::CPUPState cpuPstate = readCPPPState();

        if (!m_differencer.Compare(cpuPstate, m_lastCpuPState))
        {
            m_lastCpuPState = cpuPstate;

            LOG_D(QString(__PRETTY_FUNCTION__) + "- CPU PState changed, emitting dataChanged signal");

            emit dataProviderEvent(DataProvider::SubsystemEvent {
                .m_dataType = this->m_dataType,
                .m_action = DataProvider::SubsystemEvent::Action::CHANGED,
                .m_DataProviderSpecificEventType    = {},
                .m_DataProviderSpecificEventValue   = {}
            });
        }
    }
}



}