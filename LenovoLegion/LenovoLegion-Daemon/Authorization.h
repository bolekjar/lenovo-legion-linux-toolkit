// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <sys/types.h>

namespace LenovoLegionDaemon::Authorization {

/*
 * Group of the users who may change the settings (the sockets, the methods of D-Bus)
 */
constexpr const char* const GROUP = "legion";

/*
 * Root or a member of GROUP (primary group gid, or a supplementary one of the user); the reason is logged
 */
bool isAuthorized(uid_t uid,gid_t gid);

/*
 * The same with the primary group of the user (D-Bus gives only the uid)
 */
bool isAuthorized(uid_t uid);

}
