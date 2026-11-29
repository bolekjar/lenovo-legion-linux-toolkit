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
 * Settings of the power assistant (group "Advisor" of LenovoLegionGui.ini): switched on, ignored findings (ids)
 */
class AdvisorSettings : protected Settings
{
public:

    AdvisorSettings();

    bool        enabled();
    void        setEnabled(bool enabled);

    QStringList ignored();
    void        setIgnored(const QStringList& ignored);
};

}
