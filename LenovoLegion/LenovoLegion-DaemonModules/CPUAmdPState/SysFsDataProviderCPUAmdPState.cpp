// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDataProviderCPUAmdPState.h"
#include <EppPolicies.h>

#include <Drivers/SysFsDriverCPUAmdPState.h>

#include <KitLog.h>

#include <algorithm>

#include <QScopeGuard>
#include <QTimerEvent>

namespace LenovoLegionDaemon::Kit {

SysFsDataProviderCPUAmdPState::SysFsDataProviderCPUAmdPState(SysFsDriverManager* sysFsDriverManager) : SysFsDataProvider(sysFsDriverManager,dataType) {}

QByteArray SysFsDataProviderCPUAmdPState::serializeAndGetData()
{
    LOG_T(__PRETTY_FUNCTION__);

    return serializeMessage(read());
}

QByteArray SysFsDataProviderCPUAmdPState::deserializeAndSetData(const QByteArray &data)
{
    legion::messages::CPUAmdPState pstate = parseMessage<legion::messages::CPUAmdPState>(data);

    LOG_T(__PRETTY_FUNCTION__);

    settable(pstate,Origin::REQUEST);

    if(!m_sysFsDriverManager->isLoaded(SysFsDriverCPUAmdPState::DRIVER_NAME))
    {
        return {};
    }

    /*
     * A value refused by the kernel does not stop the others
     */
    WriteBatch batch(*this);

    /*
     * Mode first: it recreates the cpufreq policies (EPP exists only in the active mode)
     */
    if(pstate.has_status())
    {
        const SysFsDriverCPUAmdPState::AmdPState amd(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverCPUAmdPState::DRIVER_NAME));

        m_sysFsDriverManager->blockKernelEvent(SysFsDriverCPUAmdPState::DRIVER_NAME,true);
        auto cleanup = qScopeGuard([this] { m_sysFsDriverManager->blockKernelEvent(SysFsDriverCPUAmdPState::DRIVER_NAME,false); });

        if(getData(amd.m_status).trimmed().toStdString() != pstate.status())
        {
            batch.set(amd.m_status,std::string_view(pstate.status()),"amd_pstate status");
            m_sysFsDriverManager->processAllUdevEvents(100);
        }

        m_sysFsDriverManager->refreshDriver(SysFsDriverCPUAmdPState::DRIVER_NAME);
    }

    const SysFsDriverCPUAmdPState::AmdPState amd(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverCPUAmdPState::DRIVER_NAME));

    if(pstate.has_boost())
    {
        for(const auto& path : amd.m_boost)
        {
            batch.set(path,pstate.boost(),QString("amd_pstate boost (") + QString::fromStdString(path.parent_path().filename().string()) + ")");
        }
    }

    /*
     * EPP after the mode: checked again against the values of the (new) mode
     */
    if(pstate.has_energy_performance_preference())
    {
        const QStringList available = settableEpp(amd);
        const QString     epp       = QString::fromStdString(std::string(pstate.energy_performance_preference()));

        if(available.contains(epp))
        {
            /*
             * Only the policies which offer the value (EppPolicies): the governor performance keeps EPP at performance
             * (skipped quietly), another policy without the value is reported
             */
            const auto plan = EppPolicies::plan(amd.m_epp,amd.m_eppGovernor,amd.m_eppAvailable,epp);

            for(const size_t i : plan.write)
            {
                batch.set(amd.m_epp[i],std::string_view(pstate.energy_performance_preference()),
                          QString("amd_pstate energy_performance_preference (") + QString::fromStdString(amd.m_epp[i].parent_path().filename().string()) + ")");
            }

            if(plan.performance > 0)
            {
                LOG_D(QString("amd_pstate energy_performance_preference=").append(epp).append(QString(": %1 policies with the governor performance skipped (EPP fixed to performance)").arg(plan.performance)));
            }

            if(!plan.notOffered.isEmpty())
            {
                skipField(Origin::REQUEST,QString("amd_pstate energy_performance_preference=").append(epp).append(" (").append(plan.notOffered.join(',')).append(')'),
                          "the value is not offered by these policies");
            }
        }
        else
        {
            skipField(Origin::REQUEST,QString("amd_pstate energy_performance_preference=").append(epp),
                      QString("available: ").append(available.join(',')));
        }
    }

    m_last = read();

    batch.finish();
    return {};
}

QStringList SysFsDataProviderCPUAmdPState::settableEpp(const SysFsDriverCPUAmdPState::AmdPState& amd) const
{
    /*
     * The union of the values of all policies (a value is written to the policies which offer it)
     */
    return EppPolicies::offered(amd.m_eppAvailable);
}

void SysFsDataProviderCPUAmdPState::init()
{
    clean();

    if(m_timerId == -1)
    {
        m_last    = read();
        m_timerId = startTimer(std::chrono::milliseconds(500));
    }
}

void SysFsDataProviderCPUAmdPState::clean()
{
    if(m_timerId != -1)
    {
        killTimer(m_timerId);
        m_timerId = -1;
    }
}

QByteArray SysFsDataProviderCPUAmdPState::settableData(const QByteArray &data, Origin origin)
{
    return settableMessage<legion::messages::CPUAmdPState>(data,[this,origin](legion::messages::CPUAmdPState& pstate) { settable(pstate,origin); });
}

void SysFsDataProviderCPUAmdPState::settable(legion::messages::CPUAmdPState &pstate, Origin origin) const
{
    /*
     * Read-only values; the EPP is checked when it is written (its values depend on the mode set before it)
     */
    pstate.clear_settable_statuses();
    pstate.clear_available_energy_performance_preferences();
    pstate.clear_epp_fixed();
    pstate.clear_prefcore();

    if(!m_sysFsDriverManager->isLoaded(SysFsDriverCPUAmdPState::DRIVER_NAME))
    {
        if(pstate.has_status() || pstate.has_boost() || pstate.has_energy_performance_preference())
        {
            skipField(origin,"amd_pstate","driver not available");
        }

        pstate.Clear();
        return;
    }

    if(pstate.has_status())
    {
        const QString status = QString::fromStdString(std::string(pstate.status())).trimmed();

        if(!SETTABLE_STATUSES.contains(status))
        {
            skipField(origin,QString("amd_pstate status=").append(status),QString("settable: ").append(SETTABLE_STATUSES.join(',')));
            pstate.clear_status();
        }
        else
        {
            pstate.set_status(status.toStdString());
        }
    }

    if(pstate.has_boost() && SysFsDriverCPUAmdPState::AmdPState(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverCPUAmdPState::DRIVER_NAME)).m_boost.empty())
    {
        skipField(origin,"amd_pstate boost","not available");
        pstate.clear_boost();
    }
}

legion::messages::CPUAmdPState SysFsDataProviderCPUAmdPState::read() const
{
    legion::messages::CPUAmdPState pstate;

    if(!m_sysFsDriverManager->isLoaded(SysFsDriverCPUAmdPState::DRIVER_NAME))
    {
        return pstate;
    }

    const SysFsDriverCPUAmdPState::AmdPState amd(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverCPUAmdPState::DRIVER_NAME));

    pstate.set_status(getData(amd.m_status).trimmed().toStdString());

    for(const auto& status : SETTABLE_STATUSES)
    {
        pstate.add_settable_statuses(status.toStdString());
    }

    if(!amd.m_boost.empty())
    {
        pstate.set_boost(getData(amd.m_boost.front()).trimmed() == "1");
    }

    if(!amd.m_epp.empty())
    {
        /*
         * The EPP of the first policy without the governor performance (EppPolicies::shown, mixed governors: a policy
         * with performance keeps performance). Dynamic EPP (by the platform profile) is read as
         * "dynamic(profile:<name>)", written as "dynamic"
         */
        const int shown = EppPolicies::shown(amd.m_epp,amd.m_eppGovernor);
        QString   epp   = shown >= 0 ? getData(amd.m_epp[shown]).trimmed() : QString();

        if(epp.startsWith("dynamic("))
        {
            epp = "dynamic";
        }

        pstate.set_energy_performance_preference(epp.toStdString());
    }

    for(const auto& epp : settableEpp(amd))
    {
        pstate.add_available_energy_performance_preferences(epp.toStdString());
    }

    /*
     * All policies with the governor performance: the EPP is fixed to performance
     */
    if(!amd.m_epp.empty())
    {
        pstate.set_epp_fixed(std::all_of(amd.m_eppGovernor.begin(),amd.m_eppGovernor.end(),[](const std::filesystem::path& governor) {
            return getOptionalData(governor).value_or(QString()).trimmed() == "performance";
        }));
    }

    if(!amd.m_prefcore.empty())
    {
        pstate.set_prefcore(getData(amd.m_prefcore).trimmed().toStdString());
    }

    return pstate;
}

void SysFsDataProviderCPUAmdPState::timerEvent(QTimerEvent *event)
{
    if(event->timerId() != m_timerId || !m_sysFsDriverManager->isLoaded(SysFsDriverCPUAmdPState::DRIVER_NAME))
    {
        return;
    }

    /*
     * The mode changed by another tool recreates the policies (EPP files)
     */
    const SysFsDriverCPUAmdPState::AmdPState amd(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverCPUAmdPState::DRIVER_NAME));

    if(getData(amd.m_status).trimmed().toStdString() != m_last.status())
    {
        LOG_D(QString(__PRETTY_FUNCTION__) + "- AMD P-State status changed to " + getData(amd.m_status).trimmed());
        m_sysFsDriverManager->refreshDriver(SysFsDriverCPUAmdPState::DRIVER_NAME);
    }

    const legion::messages::CPUAmdPState current = read();

    if(!m_differencer.Compare(current,m_last))
    {
        m_last = current;

        LOG_D(QString(__PRETTY_FUNCTION__) + "- AMD P-State changed, emitting dataChanged signal");

        emit dataProviderEvent(DataProvider::SubsystemEvent {
            .m_dataType = this->m_dataType,
            .m_action = DataProvider::SubsystemEvent::Action::CHANGED,
            .m_DataProviderSpecificEventType    = {},
            .m_DataProviderSpecificEventValue   = {}
        });
    }
}

}
