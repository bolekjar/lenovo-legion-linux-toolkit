// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2027
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <SysFsDataProvider.h>

#include <Drivers/SysFsDriverPowerConfig.h>

#include <CPUOptions.pb.h>
#include <MessageRegistry.pb.h>

#include <functional>
#include <map>

namespace LenovoLegionDaemon::Kit {

/*
 * Check of the configuration of the system for the power settings of the CPU: the other programs which change what the
 * toolkit sets and its profiles keep (power-profiles-daemon writes the EPP by its CPU driver, tuned, TLP, thermald,
 * throttled, legiond, ...), a check of every program found (OK, warning, conflict) with its explanation, advice and
 * the steps of its fix. The command (PowerConfigCommand) applies the fixes chosen by the user (confirmed in the GUI)
 * and undoes the changes of the fixes still in effect (the services stopped, recorded by the driver; the drop-in of
 * power-profiles-daemon).
 */
class SysFsDataProviderPowerConfig : public SysFsDataProvider
{
public:

    explicit SysFsDataProviderPowerConfig(SysFsDriverManager* sysFsDriverManager);

    QByteArray serializeAndGetData()                         override;
    QByteArray deserializeAndSetData(const QByteArray &data) override;

    static constexpr quint8 dataType = legion::messages::DataType::POWER_CONFIG;

private:

    using State = legion::messages::PowerConfig_State;

    // A fix of a check: its steps (shown before it is confirmed), false with the error
    struct Fix {
        QStringList                    steps;
        std::function<bool(QString&)>  apply;
    };

    using Fixes = std::map<std::string,Fix>;

    // An undo of a change recorded by a fix (PowerConfig.Change): what was changed
    struct Undo : Fix {
        QString title;
    };

    using Undos = std::map<std::string,Undo>;

    Fixes fixes(const SysFsDriverPowerConfig::Config& system) const;
    Undos undos(const SysFsDriverPowerConfig::Config& system) const;

    static void add(legion::messages::PowerConfig& config,const char* id,State state,const QString& title,const QString& detail,
                    const QString& advice,const Fixes& fixes);

    static void checkPowerProfilesDaemon(legion::messages::PowerConfig& config,const SysFsDriverPowerConfig::Config& system,const Fixes& fixes);
    static void checkTlp(legion::messages::PowerConfig& config,const SysFsDriverPowerConfig::Config& system,const Fixes& fixes);
    static void checkTuned(legion::messages::PowerConfig& config,const SysFsDriverPowerConfig::Config& system,const Fixes& fixes);
    static void checkGameMode(legion::messages::PowerConfig& config,const SysFsDriverPowerConfig::Config& system,const Fixes& fixes);
    static void checkOthers(legion::messages::PowerConfig& config,const SysFsDriverPowerConfig::Config& system,const Fixes& fixes);
};

}
