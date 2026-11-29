// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "Snapshot.h"

#include <QStringList>

#include <optional>

namespace LenovoLegionGui::Advisor {

/*
 * What the settings are good for (UiDesign.md 9, phase 5): the effective power limits of the CPU and the GPU compared
 * with the default values of the modes of the firmware (mode_descriptor_map[mode].default_value), the use by the
 * combination of both. No own estimate: the levels come from the firmware of the notebook.
 */
struct Assessment {
    QString     cpuLevel;       // "Performance", "above Extreme", ... (empty: unknown)
    QString     gpuLevel;
    QString     useCase;        // "Gaming and heavy work ..."
    QStringList notes;          // what lowers the result (frequency capped, threads disabled, battery, ...)
};

/*
 * Nothing without the default values of the modes (other notebook, the data not loaded yet)
 */
std::optional<Assessment> assess(const Snapshot& snapshot);

/*
 * Data types read by assess()
 */
QStringList assessmentDataTypes();

}
