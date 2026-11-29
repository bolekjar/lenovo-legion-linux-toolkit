// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <QString>
#include <QVariant>

#include <optional>

namespace LenovoLegionGui::Advisor {

/*
 * Read only view of the data for the rules of the power assistant (UiDesign.md 9): data type by its name
 * ("POWER_PROFILE"), field by its path ("cpu_ltp_limit.current_value"). The rules see no DataSource, so they can be
 * tested with fixed values.
 */
class Snapshot
{
public:

    virtual ~Snapshot() = default;

    /*
     * The daemon provides the data type
     */
    virtual bool     available(const QString& dataType) const = 0;

    /*
     * The daemon sent the field (not sent = not supported)
     */
    virtual bool     present(const QString& dataType,const QString& path) const = 0;

    /*
     * Value of the field: the value of the daemon, in the "pending" snapshot a change of the user not applied yet
     * first; invalid when the field is not present
     */
    virtual QVariant value(const QString& dataType,const QString& path) const = 0;

    /*
     * The user changed the field and did not apply it yet
     */
    virtual bool     changed(const QString& dataType,const QString& path) const = 0;

    /*
     * Number of elements of a repeated field
     */
    virtual int      count(const QString& dataType,const QString& path) const = 0;

    /*
     * Values of a repeated number field of the daemon (limits of the fan curve points)
     */
    virtual QVariantList repeatedValues(const QString& dataType,const QString& path) const = 0;

    /*
     * Number value of a present field
     */
    std::optional<double> number(const QString& dataType,const QString& path) const
    {
        if(!present(dataType,path))
        {
            return std::nullopt;
        }

        bool         ok    = false;
        const double value = this->value(dataType,path).toDouble(&ok);

        return ok ? std::optional<double>(value) : std::nullopt;
    }
};

}
