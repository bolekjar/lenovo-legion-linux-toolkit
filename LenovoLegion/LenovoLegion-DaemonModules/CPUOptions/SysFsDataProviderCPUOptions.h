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

namespace LenovoLegionDaemon::Kit {

class SysFsDataProviderCPUOptions : public SysFsDataProvider
{
public:

    SysFsDataProviderCPUOptions(SysFsDriverManager* sysFsDriverManager);


    virtual QByteArray serializeAndGetData()                   override;
    virtual QByteArray deserializeAndSetData(const QByteArray&) override;

    QByteArray settableData(const QByteArray& data,Origin origin) override;

    // The governors watched (also changed by another program, e.g. tuned): CPU_OPTIONS_CHANGED of the module
    void init()  override;
    void clean() override;

private:

    void settable(legion::messages::CPUOptions& options,Origin origin) const;

    // The online state and the governor of every CPU (the watched state)
    std::unique_ptr<legion::messages::CPUOptions> governors() const;

    static constexpr std::chrono::milliseconds CHECK_INTERVAL{500};

public:

    static constexpr quint8  dataType = legion::messages::DataType::CPU_OPTIONS;
};

}
