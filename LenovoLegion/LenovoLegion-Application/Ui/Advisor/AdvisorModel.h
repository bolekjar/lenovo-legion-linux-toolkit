// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "Finding.h"

#include <QAbstractListModel>

namespace LenovoLegionGui::Advisor {

/*
 * Findings of the power assistant for QML, the worst first
 */
class AdvisorModel : public QAbstractListModel
{
    Q_OBJECT

public:

    /*
     * State of a finding by the two snapshots (UiDesign.md 9.1)
     */
    enum class State : int {
        Active   = 0,     // in the applied and in the pending snapshot
        Pending  = 1,     // only with the changes of the user (a change not applied yet causes it)
        Resolved = 2      // only in the applied snapshot (a change not applied yet fixes it)
    };
    Q_ENUM(State)

    enum Roles {
        IdRole = Qt::UserRole + 1,
        SeverityRole,
        StateRole,
        TitleRole,
        TextRole,
        RecommendationRole,
        TargetRole,
        FixTextRole,
        HasFixRole
    };

    struct Item {
        Finding finding;
        State   state = State::Active;
    };

    explicit AdvisorModel(QObject* parent = nullptr);

    int                    rowCount(const QModelIndex& parent = {}) const override;
    QVariant               data(const QModelIndex& index,int role) const override;
    QHash<int,QByteArray>  roleNames() const override;

    void                   setItems(QList<Item> items);
    const QList<Item>&     items() const { return m_items; }

    /*
     * Finding by its id, nullptr when it is not shown
     */
    const Finding*         finding(const QString& id) const;

private:

    QList<Item> m_items;
};

}
