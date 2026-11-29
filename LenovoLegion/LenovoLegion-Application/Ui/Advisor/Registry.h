// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <memory>
#include <vector>

namespace LenovoLegionGui::Advisor {

/*
 * Rules and metrics of the power assistant, registered by ADVISOR_RULE / ADVISOR_METRIC during the static
 * initialization of the application (a function static: any order of the files)
 */
template<class T>
class Registry
{
public:

    static const std::vector<std::unique_ptr<T>>& items()
    {
        return storage();
    }

    static bool add(std::unique_ptr<T> item)
    {
        storage().push_back(std::move(item));

        return true;
    }

private:

    static std::vector<std::unique_ptr<T>>& storage()
    {
        static std::vector<std::unique_ptr<T>> items;

        return items;
    }
};

}
