// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <SysFsDataProvider.h>

#include <MessageRegistry.pb.h>
#include <CPUOptions.pb.h>

#include <google/protobuf/util/message_differencer.h>

#include <set>

namespace LenovoLegionDaemon::Kit {

class SysFsDataProviderCPUPState : public SysFsDataProvider
{
public:

    SysFsDataProviderCPUPState(SysFsDriverManager* sysFsDriverManager);


    virtual QByteArray serializeAndGetData()                         override;
    virtual QByteArray deserializeAndSetData(const QByteArray &data) override;

    QByteArray settableData(const QByteArray& data,Origin origin) override;


    virtual void init()      override;
    virtual void clean()     override;

    /*
     * A CPU switched on after turbo was enabled while it was offline keeps the range without turbo
     * (cpuinfo_max_freq = base_frequency, kernels without commit a636989f93b4 "cpufreq: intel_pstate: Refresh
     * cpuinfo.max_freq when a CPU goes online"): no_turbo is switched off and on to refresh the range of all CPUs.
     * Called after CPUs were switched on / off.
     */
    void refreshTurboRange();

private:

    legion::messages::CPUPState readCPPPState() const;
    void settable(legion::messages::CPUPState& pstate,Origin origin) const;

    /*
     * "off" unloads the scaling driver, it is never set by the daemon
     */
    inline static const QStringList SETTABLE_STATUSES {"active","passive"};

    void timerEvent(QTimerEvent *event) override;

public:

    static constexpr quint8  dataType = legion::messages::DataType::CPU_PSTATE;

    legion::messages::CPUPState m_lastCpuPState;

    google::protobuf::util::MessageDifferencer m_differencer;

    int m_timerId = -1;

    std::set<int> m_withoutTurbo;    // CPUs with cpuinfo_max_freq = base_frequency also after a refresh (no turbo)
};

}
