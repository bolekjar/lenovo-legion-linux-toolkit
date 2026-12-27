// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once
/*
 * A list of CPUs of the kernel ("0-3,8,10-11": online, possible, the CPUs of cpu_core / cpu_atom, thread siblings)
 */
#include "DataProvider.h"

#include <QString>
#include <QStringList>

#include <vector>

namespace LenovoLegionDaemon::Kit::CpuList {

struct Range {
    quint32 first = 0;
    quint32 last  = 0;

    bool operator==(const Range&) const = default;
};

/*
 * The ranges of the list, none for an empty one; throws INVALID_DATA for another format
 */
inline std::vector<Range> parse(const QString& list)
{
    std::vector<Range> ranges;

    for(const QString& item : list.trimmed().split(',',Qt::SkipEmptyParts))
    {
        const QStringList range = item.split('-');

        if(range.size() != 1 && range.size() != 2)
        {
            THROW_EXCEPTION(DataProvider::exception_T,DataProvider::ERROR_CODES::INVALID_DATA,std::string("Invalid CPU list: ").append(list.toStdString()));
        }

        ranges.push_back({ range.front().toUInt(),range.back().toUInt() });
    }

    return ranges;
}

// Every CPU of the ranges
inline std::vector<int> cpus(const std::vector<Range>& ranges)
{
    std::vector<int> result;

    for(const auto& range : ranges)
    {
        for(quint32 cpu = range.first; cpu <= range.last; ++cpu)
        {
            result.push_back(static_cast<int>(cpu));
        }
    }

    return result;
}

}
