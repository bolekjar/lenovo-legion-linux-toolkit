// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "Finding.h"
#include "Snapshot.h"

#include <QStringList>

#include <memory>
#include <vector>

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

/*
 * Rules registered by ADVISOR_RULE (static initialization of the application)
 */
class RuleRegistry
{
public:

    static const std::vector<std::unique_ptr<Rule>>& rules();

    static bool add(std::unique_ptr<Rule> rule);

private:

    static std::vector<std::unique_ptr<Rule>>& storage();
};

}

#define ADVISOR_RULE(Class) \
    namespace { const bool registered##Class = LenovoLegionGui::Advisor::RuleRegistry::add(std::make_unique<Class>()); }
