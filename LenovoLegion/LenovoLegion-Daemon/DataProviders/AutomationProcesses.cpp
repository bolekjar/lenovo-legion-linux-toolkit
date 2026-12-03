// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "AutomationProcesses.h"

#include <QFile>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cctype>
#include <filesystem>

namespace LenovoLegionDaemon {

namespace {

constexpr uint FIRST_USER_UID = 1000;

QByteArray readFile(const std::filesystem::path& path)
{
    QFile file(QString::fromStdString(path.string()));

    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

/*
 * The last part of a path with '/' or '\' (Wine / Proton: "Z:\games\Cyberpunk 2077\bin\x64\Cyberpunk2077.exe")
 */
QString baseName(const QString& path)
{
    const qsizetype slash = std::max(path.lastIndexOf('/'),path.lastIndexOf('\\'));

    return slash >= 0 ? path.mid(slash + 1) : path;
}

uint realUid(const std::filesystem::path& process)
{
    for(const QByteArray& line : readFile(process / "status").split('\n'))
    {
        if(line.startsWith("Uid:"))
        {
            return line.mid(4).simplified().split(' ').value(0).toUInt();
        }
    }

    return 0;
}

bool steamClient(const QString& name)
{
    static const QStringList CLIENT = { "steam", "steam.sh", "steamwebhelper" };

    return CLIENT.contains(name,Qt::CaseInsensitive);
}

}

std::vector<AutomationProcesses::Process> AutomationProcesses::processes(bool environment)
{
    static const QStringList VARIABLES = { "SteamGameId=", "SteamAppId=", "WINEPREFIX=", "STEAM_COMPAT_DATA_PATH=", "LD_PRELOAD=" };

    std::vector<Process> result;
    std::error_code      error;

    for(const auto& entry : std::filesystem::directory_iterator("/proc",error))
    {
        const std::string pid = entry.path().filename().string();

        if(pid.empty() || !std::all_of(pid.begin(),pid.end(),[](char c) { return std::isdigit(static_cast<unsigned char>(c)); }))
        {
            continue;
        }

        /*
         * The processes of the users only (not the services, not the kernel threads)
         */
        if(realUid(entry.path()) < FIRST_USER_UID)
        {
            continue;
        }

        const QByteArray cmdline = readFile(entry.path() / "cmdline");

        if(cmdline.isEmpty())
        {
            continue;
        }

        Process process;

        process.name = baseName(QString::fromUtf8(cmdline.left(cmdline.indexOf('\0'))));
        process.comm = QString::fromUtf8(readFile(entry.path() / "comm")).trimmed();

        std::error_code linkError;
        const auto exe = std::filesystem::read_symlink(entry.path() / "exe",linkError);

        if(!linkError)
        {
            process.exe = QString::fromStdString(exe.filename().string());
        }

        if(environment)
        {
            for(const QByteArray& variable : readFile(entry.path() / "environ").split('\0'))
            {
                const QString text = QString::fromUtf8(variable);

                if(std::any_of(VARIABLES.begin(),VARIABLES.end(),[&text](const QString& prefix) { return text.startsWith(prefix); }))
                {
                    process.environment.append(text);
                }
            }
        }

        result.push_back(std::move(process));
    }

    return result;
}

AutomationProcesses::Match AutomationProcesses::match(const google::protobuf::RepeatedPtrField<legion::messages::Automation::AppRule>& rules)
{
    using Kind = legion::messages::Automation::AppRule;

    if(rules.empty())
    {
        return {};
    }

    const bool environment = std::any_of(rules.begin(),rules.end(),[](const legion::messages::Automation::AppRule& rule) {
        return rule.kind() != Kind::NAME;
    });

    const std::vector<Process> running = processes(environment);

    const auto variable = [](const Process& process,const QString& name) {
        for(const QString& text : process.environment)
        {
            if(text.startsWith(name + '='))
            {
                return text.mid(name.size() + 1);
            }
        }

        return QString();
    };

    for(int index = 0; index < rules.size(); ++index)
    {
        const auto& rule = rules.Get(index);

        switch(rule.kind())
        {
        case Kind::NAME:
        {
            const QString pattern = QString::fromStdString(std::string(rule.process())).trimmed();

            if(pattern.isEmpty())
            {
                break;
            }

            const QRegularExpression anchored(QRegularExpression::wildcardToRegularExpression(pattern,QRegularExpression::NonPathWildcardConversion),
                                              QRegularExpression::CaseInsensitiveOption);

            for(const Process& process : running)
            {
                if(anchored.match(process.name).hasMatch() || anchored.match(process.comm).hasMatch() || anchored.match(process.exe).hasMatch())
                {
                    return { index, process.name };
                }
            }
            break;
        }
        case Kind::STEAM_GAME:
        {
            /*
             * Steam gives the game and its helpers (reaper, pressure-vessel) the id of the game; the name of the game
             * is the process which is not a helper
             */
            QString game;
            bool    found = false;

            for(const Process& process : running)
            {
                const QString id = variable(process,"SteamGameId").isEmpty() ? variable(process,"SteamAppId") : variable(process,"SteamGameId");

                if(id.isEmpty() || id == "0" || steamClient(process.name))
                {
                    continue;
                }

                found = true;

                static const QStringList HELPERS = { "reaper", "pressure-vessel-wrap", "pv-bwrap", "srt-bwrap", "steam-launch-wrapper",
                                                     "bash", "sh", "python3", "proton", "wine", "wine64", "wineserver", "wine64-preloader" };

                if(!HELPERS.contains(process.name,Qt::CaseInsensitive))
                {
                    game = process.name;
                }
            }

            if(found)
            {
                return { index, game.isEmpty() ? QString("Steam game") : QString("Steam game ").append(game) };
            }
            break;
        }
        case Kind::WINE:
        {
            static const QStringList WINE = { "wine", "wine64", "wine-preloader", "wine64-preloader" };

            for(const Process& process : running)
            {
                if(process.name.endsWith(".exe",Qt::CaseInsensitive) || WINE.contains(process.name,Qt::CaseInsensitive) ||
                   !variable(process,"WINEPREFIX").isEmpty() || !variable(process,"STEAM_COMPAT_DATA_PATH").isEmpty())
                {
                    return { index, process.name };
                }
            }
            break;
        }
        case Kind::GAMEMODE:
        {
            for(const Process& process : running)
            {
                if(variable(process,"LD_PRELOAD").contains("libgamemode"))
                {
                    return { index, process.name };
                }
            }
            break;
        }
        default:
            break;
        }
    }

    return {};
}

QStringList AutomationProcesses::running()
{
    QSet<QString> names;

    for(const Process& process : processes(false))
    {
        if(!process.name.isEmpty())
        {
            names.insert(process.name);
        }
    }

    QStringList result(names.begin(),names.end());

    result.sort(Qt::CaseInsensitive);

    return result;
}

}
