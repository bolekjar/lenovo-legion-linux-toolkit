// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "Rule.h"

namespace LenovoLegionGui::Advisor {

std::vector<std::unique_ptr<Rule>> &RuleRegistry::storage()
{
    /*
     * Function static: the rules register themselves during the static initialization, in any order of the files
     */
    static std::vector<std::unique_ptr<Rule>> rules;

    return rules;
}

const std::vector<std::unique_ptr<Rule>> &RuleRegistry::rules()
{
    return storage();
}

bool RuleRegistry::add(std::unique_ptr<Rule> rule)
{
    storage().push_back(std::move(rule));

    return true;
}

}
