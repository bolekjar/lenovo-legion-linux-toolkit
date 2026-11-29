// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "Snapshot.h"

#include <QList>

namespace LenovoLegionGui {
class DataSource;
}

namespace LenovoLegionGui::Advisor {

/*
 * Snapshot of the data sources of the GUI (all instances of a data type: the pages and the own sources of the
 * assistant). "applied": the values of the daemon; "pending": a change of the user not applied yet first (from any
 * instance, e.g. the Power page), otherwise the value of the daemon.
 */
class SourcesSnapshot : public Snapshot
{
public:

    enum class Kind { Applied, Pending };

    explicit SourcesSnapshot(Kind kind);

    bool     available(const QString& dataType) const override;
    bool     present(const QString& dataType,const QString& path) const override;
    QVariant value(const QString& dataType,const QString& path) const override;
    bool     changed(const QString& dataType,const QString& path) const override;
    int      count(const QString& dataType,const QString& path) const override;
    QVariantList repeatedValues(const QString& dataType,const QString& path) const override;

private:

    /*
     * Data sources of the data type with data of the daemon
     */
    QList<DataSource*> sources(const QString& dataType) const;

    Kind m_kind;
};

}
