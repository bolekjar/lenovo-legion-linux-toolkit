// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "Authorization.h"

#include <Core/LoggerHolder.h>

#include <QString>

#include <algorithm>
#include <vector>

#include <grp.h>
#include <pwd.h>

namespace LenovoLegionDaemon::Authorization {

bool isAuthorized(uid_t uid, gid_t gid)
{
    if(uid == 0)
    {
        return true;
    }

    const struct group*  grp = getgrnam(GROUP);
    const struct passwd* pwd = getpwuid(uid);

    if(grp == nullptr || pwd == nullptr)
    {
        LOG_W(QString("Client uid=").append(QString::number(uid)).append(" is not authorized !"));
        return false;
    }

    if(gid == grp->gr_gid)
    {
        return true;
    }

    const gid_t groupId  = grp->gr_gid;
    int         ngroups  = 0;

    getgrouplist(pwd->pw_name,pwd->pw_gid,nullptr,&ngroups);

    std::vector<gid_t> groups(static_cast<size_t>(ngroups));

    if(getgrouplist(pwd->pw_name,pwd->pw_gid,groups.data(),&ngroups) >= 0 &&
       std::find(groups.begin(),groups.begin() + ngroups,groupId) != groups.begin() + ngroups)
    {
        return true;
    }

    LOG_W(QString("Client uid=").append(QString::number(uid)).append(" is not member of group ").append(GROUP).append(", not authorized !"));
    return false;
}

bool isAuthorized(uid_t uid)
{
    const struct passwd* pwd = getpwuid(uid);

    return isAuthorized(uid,pwd != nullptr ? pwd->pw_gid : static_cast<gid_t>(-1));
}

}
