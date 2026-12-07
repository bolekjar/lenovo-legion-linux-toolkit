// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <QString>

/*
 * Directories of the daemon outside of the directory of the installed version (/opt/lenovo-legion-linux-toolkit-
 * <version>, replaced by every update): the settings and the profiles in /var/lib/lenovo-legion, the logs in
 * /var/log/lenovo-legion (both 2750 root:legion, readable by the group; created by systemd-tmpfiles of the package, by
 * the daemon otherwise). LEGION_DATA_DIR and LEGION_LOG_DIR of the environment change them (development).
 *
 * Up to 2.21 every version kept its settings in its own directory (data): the first start without the settings takes
 * the newest of them (importLegacySettings).
 */
namespace LenovoLegionDaemon::Paths {

/*
 * Version of the format of the settings file ([General] SettingsVersion), raised by a change the older settings do not
 * fit (migrateSettings)
 */
constexpr int SETTINGS_VERSION = 1;

QString dataDir();
QString logDir();
QString settingsFile();

/*
 * The directories, before the logger is started
 */
void createDirectories();

/*
 * Without the settings file: a copy of the newest settings of the directories of the versions up to 2.21 (and of the
 * development build), the path of the copied file, empty without one. Then the version of the format: older settings
 * are migrated, newer ones (a downgrade) are used as they are with a warning.
 */
QString importLegacySettings();
void    migrateSettings();

}
