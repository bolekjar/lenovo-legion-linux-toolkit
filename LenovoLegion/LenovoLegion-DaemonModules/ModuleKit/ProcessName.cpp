// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2027
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "ProcessName.h"

#include <QFile>
#include <QRegularExpression>
#include <QStringList>

#include <system_error>

#include <unistd.h>

namespace LenovoLegionDaemon::Kit {

namespace {

QByteArray readProcFile(const std::filesystem::path& path)
{
    QFile file(QString::fromStdString(path.string()));

    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// "0::/system.slice/tuned.service" -> "tuned", empty for a process out of a service of the system (a user session)
QString systemService(const QByteArray& cgroup)
{
    for(const QByteArray& line : cgroup.split('\n'))
    {
        const QString path = QString::fromUtf8(line.mid(line.lastIndexOf(':') + 1));

        if(!path.startsWith("/system.slice/"))
        {
            continue;
        }

        static const QString SUFFIX(".service");

        if(const QString unit = path.section('/',2,2); unit.endsWith(SUFFIX))
        {
            return unit.chopped(SUFFIX.size());
        }
    }

    return {};
}

QString baseName(const QString& path)
{
    return path.section('/',-1);
}

}

QString processName(const std::filesystem::path& proc,pid_t pid,const QString& comm)
{
    if(pid <= 0)
    {
        return comm;
    }

    const std::filesystem::path process = proc / std::to_string(pid);

    if(const QString service = systemService(readProcFile(process / "cgroup")); !service.isEmpty())
    {
        return service;
    }

    // The arguments (separated by NUL), the executable (" (deleted)" after an update of its file)
    const QList<QByteArray> arguments = readProcFile(process / "cmdline").split('\0');
    std::error_code         error;
    QString                 executable = baseName(QString::fromStdString(std::filesystem::read_symlink(process / "exe",error).string()))
                                             .remove(QRegularExpression(" \\(deleted\\)$"));

    if(executable.isEmpty() && !arguments.isEmpty())
    {
        executable = baseName(QString::fromUtf8(arguments.first()));
    }

    // An interpreter: its script, the first argument which is not an option
    static const QRegularExpression interpreter("^(python[0-9.]*|perl[0-9.]*|ruby[0-9.]*|node|sh|bash|dash|zsh)$");

    if(interpreter.match(executable).hasMatch())
    {
        for(qsizetype index = 1; index < arguments.size(); ++index)
        {
            if(!arguments.at(index).isEmpty() && !arguments.at(index).startsWith('-'))
            {
                return baseName(QString::fromUtf8(arguments.at(index)));
            }
        }
    }

    return executable.isEmpty() ? comm : executable;
}

std::optional<std::chrono::nanoseconds> processStart(const std::filesystem::path& proc,pid_t pid)
{
    // "<pid> (<comm>) <state> ...": the fields after the comm (which may contain spaces and ')'), starttime the 22nd
    const QByteArray stat  = readProcFile(proc / std::to_string(pid) / "stat");
    const qsizetype  close = stat.lastIndexOf(')');

    if(pid <= 0 || close < 0)
    {
        return std::nullopt;
    }

    const QList<QByteArray> fields = stat.mid(close + 1).simplified().split(' ');
    constexpr qsizetype     STARTTIME = 22 - 3;   // the fields after the comm start by the 3rd
    const long              ticks = sysconf(_SC_CLK_TCK);
    bool                    ok    = false;
    const qulonglong        start = fields.size() > STARTTIME ? fields.at(STARTTIME).toULongLong(&ok) : 0;

    if(!ok || ticks <= 0)
    {
        return std::nullopt;
    }

    return std::chrono::nanoseconds(static_cast<long long>(start * 1000000000ULL / static_cast<qulonglong>(ticks)));
}

}
