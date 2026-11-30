// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "../../Settings.h"

#include <QStringList>

namespace LenovoLegionGui::Advisor {

/*
 * Settings of the power assistant (group "Advisor" of LenovoLegionGui.ini): switched on, ignored findings (ids), how
 * often the statistics of the daemon are read
 */
class AdvisorSettings : protected Settings
{
public:

    AdvisorSettings();

    bool        enabled();
    void        setEnabled(bool enabled);

    QStringList ignored();
    void        setIgnored(const QStringList& ignored);

    /*
     * How often the statistics collected by the daemon are read (ms)
     */
    int         statisticsRefreshMs();
    void        setStatisticsRefreshMs(int milliseconds);

    static constexpr int DEFAULT_STATISTICS_REFRESH_MS = 5000;
};

}
