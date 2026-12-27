// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once
/*
 * The settings of the Custom power mode (the CPU and GPU limits, the fan curve): the kernel takes them in the Custom
 * mode only (-EBUSY otherwise). Another program, the keys (Fn+Q) or power-profiles-daemon may change the mode while
 * the settings of a profile are applied: why they are not set, told to the user instead of the error of the kernel.
 * The module using it adds the driver SysFsDriverLegionGameZone.
 */
#include "SysFsDataProvider.h"
#include "SysFsDriverManager.h"
#include "Drivers/SysFsDriverLegionGameZone.h"

#include <PowerProfile.pb.h>
#include <UiOptions.pb.h>

#include <QString>

namespace LenovoLegionDaemon::Kit::CustomMode {

/*
 * Why the settings of the Custom mode can not be set now ("the power mode is Quiet, not Custom ..."), empty when the
 * mode is Custom or not known (without the game zone: written, the kernel tells it)
 */
inline QString notActiveReason(SysFsDriverManager& drivers)
{
    constexpr int CUSTOM = legion::messages::PowerProfile::POWER_PROFILE_CUSTOM;

    if(!drivers.isLoaded(SysFsDriverLegionGameZone::DRIVER_NAME))
    {
        return {};
    }

    const SysFsDriverLegionGameZone::GameZone gameZone(drivers.getDriverDesriptor(SysFsDriverLegionGameZone::DRIVER_NAME));

    bool       ok   = false;
    const int  mode = SysFsDataProvider::getOptionalData(gameZone.m_smartFan.m_current_value).value_or(QString()).trimmed().toInt(&ok);

    if(!ok || mode == CUSTOM)
    {
        return {};
    }

    /*
     * The name of the mode as the GUI shows it (the label of PowerProfile.Profiles: "QUIET" -> "Quiet")
     */
    QString name = QString::number(mode);

    if(const auto* value = legion::messages::PowerProfile::Profiles_descriptor()->FindValueByNumber(mode);
       value != nullptr && value->options().HasExtension(legion::ui::value_label))
    {
        const QString label = QString::fromStdString(std::string(value->options().GetExtension(legion::ui::value_label))).toLower();

        name = label.left(1).toUpper() + label.mid(1);
    }

    return QString("the power mode is ").append(name).append(", not Custom (the firmware takes them in the Custom mode only: changed by the keys, "
                                                                "another program or power-profiles-daemon at its start)");
}

/*
 * The settings of a request not written while the mode is not Custom: one failed value of the batch with the reason
 * (the summary of a profile, the error of a client), true then
 */
inline bool skipOutOfCustom(SysFsDataProvider& provider,SysFsDriverManager& drivers,const QString& field)
{
    const QString reason = notActiveReason(drivers);

    if(reason.isEmpty())
    {
        return false;
    }

    SysFsDataProvider::WriteBatch batch(provider);

    batch.run(field,[&reason] { throw std::runtime_error(reason.toStdString()); });
    batch.finish();

    return true;
}

}
