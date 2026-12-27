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

    /*
     * The power mode set by the daemon written again when the firmware has another one (power-profiles-daemon set its
     * profile at its start after the daemon), false when nothing was set or it is the same
     */
    bool restoreRequested();

    // The power mode changed by another way (Fn+Q): it is the one to keep
    void forgetRequested() { m_requested.reset(); }

    // The power mode written last by the daemon (a client, a profile, the saved settings), empty after forgetRequested
    std::optional<ThermalMode> requested() const { return m_requested; }

    // The power mode of the firmware (smart fan mode), empty without the Lenovo driver
    std::optional<ThermalMode> currentMode() const;

private:

    std::vector<legion::messages::PowerProfile::Profiles> supportedProfiles() const;

    std::vector<legion::messages::PowerProfile::Profiles> acRequiredProfiles() const;

    bool onBattery() const;

    void settable(legion::messages::PowerProfile& profile,Origin origin) const;

    std::optional<ThermalMode> m_requested;     // the power mode written last by the daemon

public:

    static constexpr quint8  dataType = legion::messages::DataType::POWER_PROFILE;
};

}
