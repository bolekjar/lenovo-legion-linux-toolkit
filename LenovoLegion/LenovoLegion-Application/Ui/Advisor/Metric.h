// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "Registry.h"
#include "Snapshot.h"

#include <QStringList>

#include <memory>
#include <optional>

namespace LenovoLegionGui::Advisor {

/*
 * Effective value computed from the settings: what the settings really give and what limits it
 */
struct MetricValue {
    QString text;           // shown value ("45 W", "5.4 GHz")
    QString limitedBy;      // what limits the value, empty: nothing of the settings
    QString detail;         // more about the value ("while the GPU is loaded: 35 W")

    // Optional table of details (the tile can be opened): the names of the columns and the rows of texts, e.g. the
    // throttling of every core
    QStringList       columns = {};
    QList<QStringList> rows   = {};
};

/*
 * Metric of the power assistant (UiDesign.md 9): an effective value of the settings, e.g. the sustained power of the
 * CPU. Like a rule it reads a snapshot only; a new metric is a new .cpp file with ADVISOR_METRIC(Class).
 */
class Metric
{
public:

    virtual ~Metric() = default;

    virtual QString     id() const = 0;
    virtual QString     group() const = 0;        // "CPU", "GPU"
    virtual QString     label() const = 0;        // "Sustained power"
    virtual int         order() const = 0;        // order of the metrics in the panel and in the headline
    virtual bool        headline() const { return false; }   // shown in the banner ("CPU 45 W sustained")
    virtual QString     headlineText(const MetricValue& value) const { return value.text; }

    virtual QStringList dataTypes() const = 0;

    /*
     * Part of the statistics of the daemon the metric shows (POWER_STATISTICS reset: "cpu_power", ...), empty for a
     * metric of the settings: the panel offers a reset of the part at the metric
     */
    virtual QString     resetPart() const { return {}; }

    /*
     * Nothing when the data are not available (not supported, not loaded yet)
     */
    virtual std::optional<MetricValue> evaluate(const Snapshot& snapshot) const = 0;
};

using MetricRegistry = Registry<Metric>;

}

#define ADVISOR_METRIC(Class) \
    namespace { const bool registered##Class = LenovoLegionGui::Advisor::MetricRegistry::add(std::make_unique<Class>()); }
