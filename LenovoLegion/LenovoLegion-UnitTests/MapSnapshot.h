// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <Snapshot.h>

#include <QHash>
#include <QSet>
#include <QVariantList>

/*
 * Snapshot of fixed values for the tests: set(type, path, value) as the data of the daemon, change(type, path, value)
 * as a change of the user not applied yet, setList(type, path, values) for a repeated field. Elements of a repeated
 * message ("cpus[3].online") are counted by their highest index.
 */
class MapSnapshot : public LenovoLegionGui::Advisor::Snapshot
{
public:

    MapSnapshot& set(const QString& dataType,const QString& path,const QVariant& value)
    {
        m_values[dataType].insert(path,value);
        return *this;
    }

    MapSnapshot& change(const QString& dataType,const QString& path,const QVariant& value)
    {
        m_values[dataType].insert(path,value);
        m_changed.insert(dataType + '/' + path);
        return *this;
    }

    MapSnapshot& setList(const QString& dataType,const QString& path,const QVariantList& values)
    {
        m_lists[dataType].insert(path,values);
        return *this;
    }

    bool available(const QString& dataType) const override
    {
        return m_values.contains(dataType) || m_lists.contains(dataType);
    }

    bool present(const QString& dataType,const QString& path) const override
    {
        return m_values.value(dataType).contains(path);
    }

    QVariant value(const QString& dataType,const QString& path) const override
    {
        return m_values.value(dataType).value(path);
    }

    bool changed(const QString& dataType,const QString& path) const override
    {
        return m_changed.contains(dataType + '/' + path);
    }

    int count(const QString& dataType,const QString& path) const override
    {
        int count = 0;

        for(const QString& key : m_values.value(dataType).keys())
        {
            if(key.startsWith(path + '['))
            {
                count = std::max(count,key.mid(path.size() + 1).section(']',0,0).toInt() + 1);
            }
        }

        return count;
    }

    QVariantList repeatedValues(const QString& dataType,const QString& path) const override
    {
        return m_lists.value(dataType).value(path);
    }

private:

    QHash<QString,QVariantMap>  m_values;
    QHash<QString,QHash<QString,QVariantList>> m_lists;
    QSet<QString>               m_changed;
};
