// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "Paths.h"

#include <Core/LoggerHolder.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>

#include <sys/stat.h>
#include <unistd.h>

namespace LenovoLegionDaemon::Paths {

namespace {

constexpr const char* DATA_DIR      = "/var/lib/lenovo-legion";
constexpr const char* LOG_DIR       = "/var/log/lenovo-legion";
constexpr const char* SETTINGS_NAME = "LenovoLegion-Daemon.ini";

QString fromEnvironment(const char* name,const char* fallback)
{
    const QString value = qEnvironmentVariable(name);

    return value.isEmpty() ? QString(fallback) : value;
}

}

QString dataDir()
{
    return fromEnvironment("LEGION_DATA_DIR",DATA_DIR);
}

QString logDir()
{
    return fromEnvironment("LEGION_LOG_DIR",LOG_DIR);
}

QString settingsFile()
{
    return QDir(dataDir()).filePath(SETTINGS_NAME);
}

void createDirectories()
{
    QDir().mkpath(dataDir());
    QDir().mkpath(logDir());

    /*
     * The settings file in the group of its directory (legion, readable by the group): a file copied or written before
     * the directory had the setgid bit has the group of root
     */
    struct stat directory {};

    if(::stat(QFile::encodeName(dataDir()).constData(),&directory) == 0 && QFileInfo::exists(settingsFile()))
    {
        if(::chown(QFile::encodeName(settingsFile()).constData(),static_cast<uid_t>(-1),directory.st_gid) != 0)
        {
            // not root (development): the group stays
        }
    }
}

QString importLegacySettings()
{
    if(QFileInfo::exists(settingsFile()))
    {
        return {};
    }

    /*
     * The directories of the installed versions (/opt/lenovo-legion-linux-toolkit-<version>/data) and the development
     * build (next to the binary): the newest settings
     */
    QFileInfoList candidates;

    const QDir opt("/opt");

    for(const QString& version : opt.entryList({ "lenovo-legion-linux-toolkit-*" },QDir::Dirs | QDir::NoDotAndDotDot))
    {
        candidates.append(QFileInfo(opt.filePath(version).append("/data/").append(SETTINGS_NAME)));
    }

    candidates.append(QFileInfo(QDir(QCoreApplication::applicationDirPath()).filePath(QString("data/").append(SETTINGS_NAME))));

    const QFileInfo* newest = nullptr;

    for(const QFileInfo& candidate : std::as_const(candidates))
    {
        if(candidate.isFile() && candidate.size() > 0 && (newest == nullptr || candidate.lastModified() > newest->lastModified()))
        {
            newest = &candidate;
        }
    }

    if(newest == nullptr)
    {
        LOG_I(QString("Settings: no settings of a previous version, new ").append(settingsFile()));
        return {};
    }

    if(!QFile::copy(newest->absoluteFilePath(),settingsFile()))
    {
        LOG_W(QString("Settings: ").append(newest->absoluteFilePath()).append(" can not be copied to ").append(settingsFile()));
        return {};
    }

    QFile::setPermissions(settingsFile(),QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup);

    LOG_I(QString("Settings: the settings of the previous version taken over from ").append(newest->absoluteFilePath()));

    return newest->absoluteFilePath();
}

void migrateSettings()
{
    QSettings settings(settingsFile(),QSettings::IniFormat);

    const int version = settings.value("SettingsVersion",SETTINGS_VERSION).toInt();

    if(version > SETTINGS_VERSION)
    {
        LOG_W(QString("Settings: the format %1 is newer than this version knows (%2, a downgrade?), used as it is")
              .arg(version).arg(SETTINGS_VERSION));
        return;
    }

    /*
     * Migration steps of the older formats (none yet: the format 1 is the settings of the versions up to 2.21)
     */

    settings.setValue("SettingsVersion",SETTINGS_VERSION);
}

}
