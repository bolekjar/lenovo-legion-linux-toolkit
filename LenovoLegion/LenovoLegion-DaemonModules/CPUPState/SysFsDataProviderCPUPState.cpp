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
        SysFsDriverCPUIntelPState::IntelPState intePState(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverCPUIntelPState::DRIVER_NAME));

        if(cpuPState.has_status() && intePState.m_status.has_value()) {
            //The driver change his structure need to block kernel event to avoid race condition
            m_sysFsDriverManager->blockKernelEvent(SysFsDriverCPUIntelPState::DRIVER_NAME,true);
            auto cleanup =  qScopeGuard([this] { m_sysFsDriverManager->blockKernelEvent(SysFsDriverCPUIntelPState::DRIVER_NAME,false); });

            if(batch.set(intePState.m_status.value(),std::string_view(cpuPState.status()),"intel_pstate status"))
            {
                m_lastCpuPState.set_status(cpuPState.status());
            }

            m_sysFsDriverManager->processAllUdevEvents(100);
            m_sysFsDriverManager->refreshDriver(SysFsDriverCPUIntelPState::DRIVER_NAME);
        }
    }

    SysFsDriverCPUIntelPState::IntelPState intePState(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverCPUIntelPState::DRIVER_NAME));


    /*
     * EPP after the status (it exists only in the active mode), checked against the values of the (new) mode
     */
    if(cpuPState.has_energy_performance_preference() && !intePState.m_epp.empty()) {
        const QStringList available = EppPolicies::offered(intePState.m_eppAvailable);
        const QString     epp       = QString::fromStdString(std::string(cpuPState.energy_performance_preference()));

        if(available.contains(epp))
        {
            /*
             * Only the policies which offer the value (EppPolicies): the governor performance keeps EPP at performance,
             * intel_pstate refuses to write it (-EBUSY, skipped quietly), another policy without the value is reported
             */
            const auto plan = EppPolicies::plan(intePState.m_epp,intePState.m_eppGovernor,intePState.m_eppAvailable,epp);

            for(const size_t i : plan.write)
            {
                batch.set(intePState.m_epp[i],std::string_view(cpuPState.energy_performance_preference()),
                          QString("intel_pstate energy_performance_preference (") + QString::fromStdString(intePState.m_epp[i].parent_path().filename().string()) + ")");
            }

            if(plan.performance > 0)
            {
                LOG_D(QString("intel_pstate energy_performance_preference=").append(epp).append(QString(": %1 policies with the governor performance skipped (EPP fixed to performance)").arg(plan.performance)));
            }

            if(!plan.notOffered.isEmpty())
            {
                skipField(Origin::REQUEST,QString("intel_pstate energy_performance_preference=").append(epp).append(" (").append(plan.notOffered.join(',')).append(')'),
                          "the value is not offered by these policies");
            }

            m_lastCpuPState.set_energy_performance_preference(cpuPState.energy_performance_preference());
        }
        else
        {
            skipField(Origin::REQUEST,QString("intel_pstate energy_performance_preference=").append(epp),QString("available: ").append(available.join(',')));
        }
    }

    if(cpuPState.has_hwp_dynamic_boost() && intePState.m_hwp_dynamic_boost.has_value()) {
        if(batch.set(intePState.m_hwp_dynamic_boost.value(),cpuPState.hwp_dynamic_boost(),"intel_pstate hwp_dynamic_boost"))
        {
            m_lastCpuPState.set_hwp_dynamic_boost(cpuPState.hwp_dynamic_boost());
        }
    }
    if(cpuPState.has_no_turbo() && intePState.m_no_turbo.has_value()) {
        if(batch.set(intePState.m_no_turbo.value(),cpuPState.no_turbo(),"intel_pstate no_turbo"))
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
        if(cpuPState.has_max_perf_pct() && intePState.m_max_perf_pct.has_value()) {
            setData(intePState.m_max_perf_pct.value(),cpuPState.max_perf_pct());
        }
        if(cpuPState.has_min_perf_pct() && intePState.m_min_perf_pct.has_value()) {
            setData(intePState.m_min_perf_pct.value(),cpuPState.min_perf_pct());
        }
    }
    catch(const exception_T& ex)
    {
        LOG_D(QString("intel_pstate perf_pct, the first pass: ").append(ex.what()));
    }

    if(cpuPState.has_max_perf_pct() && intePState.m_max_perf_pct.has_value()) {
        if(batch.set(intePState.m_max_perf_pct.value(),cpuPState.max_perf_pct(),"intel_pstate max_perf_pct"))
        {
            m_lastCpuPState.set_max_perf_pct(cpuPState.max_perf_pct());
        }
    }
    if(cpuPState.has_min_perf_pct() && intePState.m_min_perf_pct.has_value()) {
        if(batch.set(intePState.m_min_perf_pct.value(),cpuPState.min_perf_pct(),"intel_pstate min_perf_pct"))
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
    if(!m_sysFsDriverManager->isLoaded(SysFsDriverCPUIntelPState::DRIVER_NAME) || !m_sysFsDriverManager->isLoaded(SysFsDriverCPUXList::DRIVER_NAME))
    {
        return;
    }

    const SysFsDriverCPUIntelPState::IntelPState pstate(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverCPUIntelPState::DRIVER_NAME));

    if(!pstate.m_no_turbo.has_value() || getOptionalData(pstate.m_no_turbo.value()).value_or("1").trimmed() != "0")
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
    const std::optional<QString> minPerfPct = pstate.m_min_perf_pct.has_value() ? getOptionalData(pstate.m_min_perf_pct.value()) : std::nullopt;

    try
    {
        setData(pstate.m_no_turbo.value(),true);
        setData(pstate.m_no_turbo.value(),false);

        if(minPerfPct.has_value() && !minPerfPct->trimmed().isEmpty())
        {
            setData(pstate.m_min_perf_pct.value(),static_cast<quint8>(minPerfPct->trimmed().toUInt()));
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
        SysFsDriverCPUIntelPState::IntelPState intePState(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverCPUIntelPState::DRIVER_NAME));

        if(intePState.m_hwp_dynamic_boost.has_value())
        {
            cpuPState.set_hwp_dynamic_boost(getData(intePState.m_hwp_dynamic_boost.value()).toUShort() == 1);
        }

        if(intePState.m_min_perf_pct.has_value())
        {
            cpuPState.set_min_perf_pct(getData(intePState.m_min_perf_pct.value()).toUInt());
        }

        if(intePState.m_max_perf_pct.has_value())
        {
            cpuPState.set_max_perf_pct(getData(intePState.m_max_perf_pct.value()).toUInt());
        }

        if(intePState.m_no_turbo.has_value())
        {
            cpuPState.set_no_turbo(getData(intePState.m_no_turbo.value()).toShort() == 1);
        }

        /*
         * The first policy which can be read (a CPU going offline makes its policy inactive before the driver is
         * initialized again), a policy without the governor performance first (mixed governors: a policy with
         * performance keeps performance, the others show what was set); the values: the union of all policies
         */
        if(const int shown = EppPolicies::shown(intePState.m_epp,intePState.m_eppGovernor); shown >= 0)
        {
            if(const auto epp = getOptionalData(intePState.m_epp[shown]); epp.has_value())
            {
                cpuPState.set_energy_performance_preference(epp->trimmed().toStdString());
            }
        }

        for(const auto& epp : EppPolicies::offered(intePState.m_eppAvailable))
        {
            cpuPState.add_available_energy_performance_preferences(epp.toStdString());
        }

        /*
         * All policies with the governor performance: the EPP is fixed to performance
         */
        if(!intePState.m_epp.empty())
        {
            const bool fixed = std::all_of(intePState.m_eppGovernor.begin(),intePState.m_eppGovernor.end(),[](const std::filesystem::path& governor) {
                return getOptionalData(governor).value_or(QString()).trimmed() == "performance";
            });

            cpuPState.set_epp_fixed(fixed);
        }

        if (intePState.m_status.has_value())
        {
            cpuPState.set_status(getData(intePState.m_status.value()).toStdString());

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

        SysFsDriverCPUIntelPState::IntelPState intePState(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverCPUIntelPState::DRIVER_NAME));

        std::string curStatus;
        if (intePState.m_status.has_value())
        {
            curStatus = getData(intePState.m_status.value()).toStdString();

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