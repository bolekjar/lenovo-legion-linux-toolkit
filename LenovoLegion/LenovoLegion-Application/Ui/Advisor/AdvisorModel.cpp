// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "AdvisorModel.h"

#include <algorithm>

namespace LenovoLegionGui::Advisor {

AdvisorModel::AdvisorModel(QObject *parent) :
    QAbstractListModel(parent)
{}

int AdvisorModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_items.size());
}

QVariant AdvisorModel::data(const QModelIndex &index, int role) const
{
    if(!index.isValid() || index.row() >= m_items.size())
    {
        return {};
    }

    const Item& item = m_items.at(index.row());

    switch(role)
    {
    case IdRole:             return item.finding.id;
    case SeverityRole:       return static_cast<int>(item.finding.severity);
    case StateRole:          return static_cast<int>(item.state);
    case TitleRole:          return item.finding.title;
    case TextRole:           return item.finding.text;
    case RecommendationRole: return item.finding.recommendation;
    case TargetRole:         return item.finding.target;
    case FixTextRole:        return item.finding.fix.text;
    case HasFixRole:         return !item.finding.fix.empty();
    default:                 return {};
    }
}

QHash<int, QByteArray> AdvisorModel::roleNames() const
{
    return {
        { IdRole,             "findingId"      },
        { SeverityRole,       "severity"       },
        { StateRole,          "findingState"   },
        { TitleRole,          "title"          },
        { TextRole,           "text"           },
        { RecommendationRole, "recommendation" },
        { TargetRole,         "target"         },
        { FixTextRole,        "fixText"        },
        { HasFixRole,         "hasFix"         }
    };
}

const Finding *AdvisorModel::finding(const QString &id) const
{
    for(const Item& item : m_items)
    {
        if(item.finding.id == id)
        {
            return &item.finding;
        }
    }

    return nullptr;
}

void AdvisorModel::setItems(QList<Item> items)
{
    /*
     * The worst first, a change not applied yet before the others of the same severity
     */
    std::stable_sort(items.begin(),items.end(),[](const Item& a,const Item& b) {
        if(a.finding.severity != b.finding.severity)
        {
            return a.finding.severity > b.finding.severity;
        }

        return a.state == State::Pending && b.state != State::Pending;
    });

    /*
     * The same findings in the same order (the usual case, the advisor evaluates at every change of the data):
     * only the changed rows, the delegates stay (a reset recreated all cards, a click on a button of a card during it
     * was lost, e.g. Help Me)
     */
    const bool sameFindings = items.size() == m_items.size() &&
                              std::equal(items.cbegin(),items.cend(),m_items.cbegin(),[](const Item& a,const Item& b) {
                                  return a.finding.id == b.finding.id;
                              });

    if(!sameFindings)
    {
        beginResetModel();
        m_items = std::move(items);
        endResetModel();
        return;
    }

    for(int row = 0; row < items.size(); ++row)
    {
        const Item& item    = items.at(row);
        const Item& current = m_items.at(row);

        const bool changed = item.state != current.state ||
                             item.finding.severity != current.finding.severity ||
                             item.finding.title != current.finding.title ||
                             item.finding.text != current.finding.text ||
                             item.finding.recommendation != current.finding.recommendation ||
                             item.finding.target != current.finding.target ||
                             item.finding.fix.text != current.finding.fix.text ||
                             item.finding.fix.empty() != current.finding.fix.empty();

        // The fix changes are read by the fix dialog from the item (Advisor::fixChanges), always taken over
        m_items[row] = item;

        if(changed)
        {
            emit dataChanged(index(row),index(row));
        }
    }
}

}
