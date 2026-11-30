// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "AdvisorSettings.h"

namespace LenovoLegionGui::Advisor {

AdvisorSettings::AdvisorSettings() :
    Settings("Advisor")
{}

bool AdvisorSettings::enabled()
{
    return m_settings.value("Enabled",true).toBool();
}

void AdvisorSettings::setEnabled(bool enabled)
{
    m_settings.setValue("Enabled",enabled);
}

QStringList AdvisorSettings::ignored()
{
    return m_settings.value("Ignored").toStringList();
}

void AdvisorSettings::setIgnored(const QStringList &ignored)
{
    m_settings.setValue("Ignored",ignored);
}

int AdvisorSettings::statisticsRefreshMs()
{
    return m_settings.value("StatisticsRefreshMs",DEFAULT_STATISTICS_REFRESH_MS).toInt();
}

void AdvisorSettings::setStatisticsRefreshMs(int milliseconds)
{
    m_settings.setValue("StatisticsRefreshMs",milliseconds);
}

}
