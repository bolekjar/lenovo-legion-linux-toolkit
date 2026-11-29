// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "Finding.h"
#include "Registry.h"
#include "Snapshot.h"

#include <QStringList>

#include <memory>

namespace LenovoLegionGui::Advisor {

/*
 * Rule of the power assistant (UiDesign.md 9): reads a snapshot of the data, returns its findings. A rule knows
 * nothing about the GUI; a new rule is a new .cpp file with ADVISOR_RULE(Class).
 */
class Rule
{
public:

    virtual ~Rule() = default;

    virtual QString         id() const = 0;

    /*
     * Data types the rule reads (DataType names): the assistant keeps their data loaded and evaluates the rules
     * again when they change
     */
    virtual QStringList     dataTypes() const = 0;

    virtual QList<Finding>  evaluate(const Snapshot& snapshot) const = 0;
};

using RuleRegistry = Registry<Rule>;

}

#define ADVISOR_RULE(Class) \
    namespace { const bool registered##Class = LenovoLegionGui::Advisor::RuleRegistry::add(std::make_unique<Class>()); }
