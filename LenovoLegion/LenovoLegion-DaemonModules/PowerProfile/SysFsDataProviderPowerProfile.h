// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <SysFsDataProvider.h>
#include <Drivers/SysFsDriverLegion.h>

#include <MessageRegistry.pb.h>
#include <PowerProfile.pb.h>

#include <optional>
#include <vector>

namespace LenovoLegionDaemon::Kit {

class SysFsDataProviderPowerProfile : public SysFsDataProvider
{
public:

    SysFsDataProviderPowerProfile(SysFsDriverManager* sysFsDriverManager);


    virtual QByteArray serializeAndGetData()                    override;
    virtual QByteArray deserializeAndSetData(const QByteArray&) override;

    QByteArray settableData(const QByteArray& data,Origin origin) override;

    // The power mode of the firmware (smart fan mode), empty without the Lenovo driver
    std::optional<ThermalMode> currentMode() const;

private:

    std::vector<legion::messages::PowerProfile::Profiles> supportedProfiles() const;

    std::vector<legion::messages::PowerProfile::Profiles> acRequiredProfiles() const;

    bool onBattery() const;

    void settable(legion::messages::PowerProfile& profile,Origin origin) const;

public:

    static constexpr quint8  dataType = legion::messages::DataType::POWER_PROFILE;
};

}
