// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SourcesSnapshot.h"

#include "../DataSource.h"

#include <algorithm>

namespace LenovoLegionGui::Advisor {

SourcesSnapshot::SourcesSnapshot(Kind kind) :
    m_kind(kind)
{}

QList<DataSource *> SourcesSnapshot::sources(const QString &dataType) const
{
    QList<DataSource*> result;

    for(auto* source : DataSource::sources())
    {
        if(source->dataType() == dataType && source->available())
        {
            result.append(source);
        }
    }

    /*
     * The newest data first: a page loaded once (GPU page) would hide the periodic data of the assistant (the power
     * statistics of the NVIDIA GPU)
     */
    std::stable_sort(result.begin(),result.end(),[](const DataSource* a,const DataSource* b) { return a->receivedAt() > b->receivedAt(); });

    return result;
}

bool SourcesSnapshot::available(const QString &dataType) const
{
    return !sources(dataType).isEmpty();
}

bool SourcesSnapshot::present(const QString &dataType, const QString &path) const
{
    for(auto* source : sources(dataType))
    {
        if(source->present(path))
        {
            return true;
        }
    }

    return false;
}

QVariant SourcesSnapshot::value(const QString &dataType, const QString &path) const
{
    const QList<DataSource*> list = sources(dataType);

    if(m_kind == Kind::Pending)
    {
        for(auto* source : list)
        {
            if(source->modified(path))
            {
                return source->value(path);
            }
        }
    }

    for(auto* source : list)
    {
        if(source->present(path))
        {
            return source->daemonValue(path);
        }
    }

    return {};
}

bool SourcesSnapshot::changed(const QString &dataType, const QString &path) const
{
    if(m_kind == Kind::Applied)
    {
        return false;
    }

    for(auto* source : sources(dataType))
    {
        if(source->modified(path))
        {
            return true;
        }
    }

    return false;
}

QVariantList SourcesSnapshot::repeatedValues(const QString &dataType, const QString &path) const
{
    for(auto* source : sources(dataType))
    {
        if(const QVariantList values = source->repeatedValues(path); !values.isEmpty())
        {
            return values;
        }
    }

    return {};
}

int SourcesSnapshot::count(const QString &dataType, const QString &path) const
{
    for(auto* source : sources(dataType))
    {
        if(const int count = source->count(path); count > 0)
        {
            return count;
        }
    }

    return 0;
}

}
