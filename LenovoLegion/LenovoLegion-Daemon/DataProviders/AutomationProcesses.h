// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "../LenovoLegion-PrepareBuild/Profiles.pb.h"

#include <QString>
#include <QStringList>

#include <vector>

namespace LenovoLegionDaemon {

/*
 * Processes of the users (/proc, real uid >= 1000) for the application rules of the automatic switching:
 *  - the executable name: the last part of argv[0] (also a Windows path of Wine / Proton, "Z:\...\game.exe"), comm and
 *    the name of /proc/<pid>/exe,
 *  - the environment variables of the kinds of the rules (SteamGameId, SteamAppId, WINEPREFIX, STEAM_COMPAT_DATA_PATH,
 *    LD_PRELOAD), read only when a rule needs them.
 */
class AutomationProcesses
{
public:

    struct Match
    {
        int     rule = -1;          // index of the first matching rule, -1 = none
        QString application;        // what matched: "cs2", "Steam game Cyberpunk2077.exe"
    };

    /*
     * The first rule (in the order of the list) with a matching process
     */
    static Match match(const google::protobuf::RepeatedPtrField<legion::messages::Automation::AppRule>& rules);

    /*
     * Executable names of the running processes of the users, sorted, without the duplicates (to choose a rule)
     */
    static QStringList running();

private:

    struct Process
    {
        QString     name;           // last part of argv[0]
        QString     comm;
        QString     exe;            // name of /proc/<pid>/exe
        QStringList environment;    // only the variables of the kinds of the rules
    };

    static std::vector<Process> processes(bool environment);
};

}
