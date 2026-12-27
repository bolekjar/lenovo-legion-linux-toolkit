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
        const auto amd = m_sysFsDriverManager->view<SysFsDriverCPUAmdPState>();

        m_sysFsDriverManager->blockKernelEvent(SysFsDriverCPUAmdPState::DRIVER_NAME,true);
        auto cleanup = qScopeGuard([this] { m_sysFsDriverManager->blockKernelEvent(SysFsDriverCPUAmdPState::DRIVER_NAME,false); });

        if(amd.status().toStdString() != pstate.status())
        {
            batch.run("amd_pstate status",[&] { amd.setStatus(pstate.status()); });
            m_sysFsDriverManager->processAllUdevEvents(100);
        }

        m_sysFsDriverManager->refreshDriver(SysFsDriverCPUAmdPState::DRIVER_NAME);
    }

    const auto amd = m_sysFsDriverManager->view<SysFsDriverCPUAmdPState>();

    if(pstate.has_boost())
    {
        for(const auto& boost : amd.boosts())
        {
            batch.run(QString("amd_pstate boost (%1)").arg(boost.name()),[&] { boost.setEnabled(pstate.boost()); });
        }
    }

    /*
     * EPP after the mode: checked again against the values of the (new) mode; only the policies which offer the value
     * (EppPolicies), the others keep their EPP (skipped quietly): the governor performance keeps EPP at performance
     */
    if(pstate.has_energy_performance_preference())
    {
        const std::string epp(pstate.energy_performance_preference());

        if(!EppPolicies::write(batch,amd.eppPolicies(),epp,"amd_pstate"))
        {
            skipField(Origin::REQUEST,QString("amd_pstate energy_performance_preference=").append(QString::fromStdString(epp)),
                      QString("available: ").append(EppPolicies::offered(amd.eppPolicies()).join(',')));
        }
    }

    m_last = read();

    batch.finish();
    return {};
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

    if(pstate.has_boost() && m_sysFsDriverManager->view<SysFsDriverCPUAmdPState>().boosts().empty())
    {
        skipField(origin,"amd_pstate boost","not available");
        pstate.clear_boost();
    }
}

legion::messages::CPUAmdPState SysFsDataProviderCPUAmdPState::read() const
{
    legion::messages::CPUAmdPState pstate;

    const auto amd = m_sysFsDriverManager->find<SysFsDriverCPUAmdPState>();

    if(!amd)
    {
        return pstate;
    }

    pstate.set_status(amd->status().toStdString());

    for(const auto& status : SETTABLE_STATUSES)
    {
        pstate.add_settable_statuses(status.toStdString());
    }

    if(!amd->boosts().empty())
    {
        pstate.set_boost(amd->boosts().front().enabled());
    }

    const auto& policies = amd->eppPolicies();

    if(!policies.empty())
    {
        /*
         * The EPP of the first policy without the governor performance (EppPolicies::shown, mixed governors: a policy
         * with performance keeps performance). Dynamic EPP (by the platform profile) is read as
         * "dynamic(profile:<name>)", written as "dynamic"
         */
        const int shown = EppPolicies::shown(policies);
        QString   epp   = shown >= 0 ? policies[shown].preference().value_or(QString()) : QString();

        if(epp.startsWith("dynamic("))
        {
            epp = "dynamic";
        }

        pstate.set_energy_performance_preference(epp.toStdString());

        // All policies with the governor performance: the EPP is fixed to performance
        pstate.set_epp_fixed(EppPolicies::fixed(policies));
    }

    // The union of the values of all policies (a value is written to the policies which offer it)
    for(const auto& epp : EppPolicies::offered(policies))
    {
        pstate.add_available_energy_performance_preferences(epp.toStdString());
    }

    if(amd->hasPrefcore())
    {
        pstate.set_prefcore(amd->prefcore().toStdString());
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
    const QString status = m_sysFsDriverManager->view<SysFsDriverCPUAmdPState>().status();

    if(status.toStdString() != m_last.status())
    {
        LOG_D(QString(__PRETTY_FUNCTION__) + "- AMD P-State status changed to " + status);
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
