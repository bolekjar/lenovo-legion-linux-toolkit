// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <QStringList>

#include <google/protobuf/message.h>

namespace LenovoLegionGui::SettingsDescription {

/*
 * Saved settings of a module (its message) as text lines for the user, by the (legion.ui.field) options of the fields:
 *  - "Label: value unit" for every present field (label and unit inherited from the parents like FieldModel, displayed
 *    value = stored * scale, enum by its value_label, bool on / off), hidden fields skipped,
 *  - elements of a repeated message with the same values joined into a range ("CPU 8–23: Min 800 MHz · Max 4700 MHz"),
 *  - values of a repeated scalar joined by ", ".
 */
QStringList describe(const google::protobuf::Message& message);

}
