// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <QList>
#include <QString>
#include <QVariant>

namespace LenovoLegionGui::Advisor {

/*
 * Severity of a finding, ordered (the worst one colors the banner)
 */
enum class Severity : int {
    Info     = 0,     // a fact worth knowing (conservation mode, a lower throttling temperature)
    Warning  = 1,     // a risk or a waste (high limits with a slow fan curve, battery drain)
    Conflict = 2      // a setting does not work (limits outside the Custom mode, a limit hidden by another one)
};

/*
 * Change of a fix: value of a field of a data type (shown value, the same as the presets of the pages)
 */
struct FixChange {
    QString  dataType;
    QString  path;
    QVariant value;
};

/*
 * Fix offered by a finding, not binding: the user sees the changes and confirms them (UiDesign.md 9, phase 3)
 */
struct Fix {
    QString          text;        // what the fix does ("Switch to the Custom mode")
    QList<FixChange> changes;

    bool empty() const { return changes.isEmpty(); }
};

/*
 * Finding of a rule
 */
struct Finding {
    QString  id;                // stable: "<rule>" or "<rule>:<key>", also the key of an ignored finding
    Severity severity = Severity::Info;
    QString  title;             // short ("Custom power limits are not used")
    QString  text;              // why
    QString  recommendation;    // what to do
    QString  target;            // advisorId of the page with the settings ("power"), empty: none
    Fix      fix;
};

}
