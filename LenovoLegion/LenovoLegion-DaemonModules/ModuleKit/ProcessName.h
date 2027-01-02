// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2027
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <QString>

#include <chrono>
#include <filesystem>
#include <optional>

#include <sys/types.h>

namespace LenovoLegionDaemon::Kit {

/*
 * The name of a process for the user, e.g. the program which changed the power mode (the kernel tells only comm, at
 * most 15 characters: "power-profiles-"): its systemd service of the system ("power-profiles-daemon", "tuned"),
 * otherwise the file of its executable, of the script for an interpreter ("tuned-ppd" instead of "python3"); comm when
 * the process is gone or can not be read. proc: /proc (another directory in the tests).
 */
QString processName(const std::filesystem::path& proc,pid_t pid,const QString& comm);

/*
 * The start of a process since the boot (CLOCK_BOOTTIME, the field starttime of /proc/<pid>/stat), nothing when it is
 * gone or can not be read: e.g. a program refused at its start (power-profiles-daemon restoring its saved profile)
 */
std::optional<std::chrono::nanoseconds> processStart(const std::filesystem::path& proc,pid_t pid);

}
