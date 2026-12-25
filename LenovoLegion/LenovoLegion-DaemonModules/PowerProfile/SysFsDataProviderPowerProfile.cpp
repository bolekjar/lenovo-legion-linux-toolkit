// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */

#include "SysFsDataProviderPowerProfile.h"
#include <Drivers/SysFsDriverLegionGameZone.h>
#include <Drivers/SysFsDriverLegionOther.h>
#include <Drivers/SysFsDriverPowerSuplyBattery0.h>

#include <PowerProfile.pb.h>


#include <KitLog.h>

#include <algorithm>


namespace LenovoLegionDaemon::Kit {

SysFsDataProviderPowerProfile::SysFsDataProviderPowerProfile(SysFsDriverManager* sysFsDriverManager) : SysFsDataProvider(sysFsDriverManager,dataType) {}



QByteArray SysFsDataProviderPowerProfile::serializeAndGetData()
{
    legion::messages::PowerProfile     powerProfile;
    QByteArray                         byteArray;

    LOG_T(__PRETTY_FUNCTION__);

    try {
        SysFsDriverLegionGameZone::GameZone::SmartFan smartFan(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionGameZone::DRIVER_NAME));
        SysFsDriverLegionGameZone::GameZone::Other    other(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionGameZone::DRIVER_NAME));

        powerProfile.set_current_value(static_cast<legion::messages::PowerProfile::Profiles>(getData(smartFan.m_current_value).toUShort()));
        powerProfile.set_thermal_mode(static_cast<legion::messages::PowerProfile::Profiles>(getData(other.get_thermal_mode).toUShort()));

        /*
         * GetThermalMode of the older firmware (e.g. Legion 5 15IAH7H) reports the custom mode as performance (the
         * same as its thermal mode event), the smart fan mode (the effective one by the kernel driver) tells it
         */
        if(powerProfile.current_value() == legion::messages::PowerProfile::POWER_PROFILE_CUSTOM &&
           powerProfile.thermal_mode()  == legion::messages::PowerProfile::POWER_PROFILE_PERFORMANCE)
        {
            powerProfile.set_thermal_mode(legion::messages::PowerProfile::POWER_PROFILE_CUSTOM);
        }

        /*
         * Custom mode by Fn+Q: a feature of the other mode, which the older firmware does not have (e.g. Legion 5
         * 15IAH7H: no legion-wmi-other); not shown by the kernel driver when the firmware does not have it
         */
        if(!m_sysFsDriverManager->isLoaded(SysFsDriverLegionOther::DRIVER_NAME) ||
           SysFsDriverLegionOther::Other(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionOther::DRIVER_NAME)).m_god_mode_fnq_switchable.m_supported.empty())
        {
            powerProfile.mutable_custom_fnq_enabled()->set_supported(false);
        }
        else
        {
            SysFsDriverLegionOther::Other otherInOther(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionOther::DRIVER_NAME));

            powerProfile.mutable_custom_fnq_enabled()->set_supported(getData(otherInOther.m_god_mode_fnq_switchable.m_supported).toShort() > 0);
            powerProfile.mutable_custom_fnq_enabled()->set_current_value(getData(otherInOther.m_god_mode_fnq_switchable.m_current_value).toShort() == 1);
            powerProfile.mutable_custom_fnq_enabled()->set_default_value(getData(otherInOther.m_god_mode_fnq_switchable.m_default_value).toShort() == 1);
        }

        for(const auto profile : supportedProfiles())
        {
            powerProfile.add_supported_profiles(profile);
        }

        if(onBattery())
        {
            for(const auto profile : acRequiredProfiles())
            {
                powerProfile.add_ac_required_profiles(profile);
            }
        }

    } catch(SysFsDriver::exception_T& ex)
    {
        /*
         * Lenovo Legion kernel driver not loaded: an error, not an empty message. The GUI shows the data type as
         * not available (pages grayed, Help system check) and no empty settings are saved over the saved ones.
         */
        if(ex.errcodeInfo().value() == SysFsDriver::ERROR_CODES::DRIVER_NOT_AVAILABLE)
        {
            LOG_D(QString(__PRETTY_FUNCTION__) + "- Driver not available");
        }

        throw;
    }

    byteArray.resize(powerProfile.ByteSizeLong());
    if(!powerProfile.SerializeToArray(byteArray.data(),byteArray.size()))
    {
        THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::INVALID_DATA,"Serialize of data message error !");
    }

    return byteArray;
}

QByteArray SysFsDataProviderPowerProfile::deserializeAndSetData(const QByteArray &data)
{
    SysFsDriverLegionGameZone::GameZone::SmartFan smartFan(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionGameZone::DRIVER_NAME));
    legion::messages::PowerProfile                powerProfile;

    LOG_T(__PRETTY_FUNCTION__);

    if(!powerProfile.ParseFromArray(data.data(),data.size()))
    {
        THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::INVALID_DATA,"Parse of data message error !");
    }

    settable(powerProfile,Origin::REQUEST);

    if(powerProfile.has_current_value()) {
        setData(smartFan.m_current_value,static_cast<quint8>(powerProfile.current_value()));
        m_requested = static_cast<quint8>(powerProfile.current_value());
    }

    /*
     * Only with the other mode (settable() removes it otherwise)
     */
    if(powerProfile.has_custom_fnq_enabled())
    {
        SysFsDriverLegionOther::Other otherInOther(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionOther::DRIVER_NAME));

        setData(otherInOther.m_god_mode_fnq_switchable.m_current_value, powerProfile.custom_fnq_enabled().current_value());
    }

    return {};
}

std::optional<quint8> SysFsDataProviderPowerProfile::currentMode() const
{
    if(!m_sysFsDriverManager->isLoaded(SysFsDriverLegionGameZone::DRIVER_NAME))
    {
        return {};
    }

    const SysFsDriverLegionGameZone::GameZone::SmartFan smartFan(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionGameZone::DRIVER_NAME));
    const std::optional<QString> mode = getOptionalData(smartFan.m_current_value);

    return mode.has_value() ? std::optional<quint8>(static_cast<quint8>(mode->trimmed().toUInt())) : std::nullopt;
}

bool SysFsDataProviderPowerProfile::restoreRequested()
{
    if(!m_requested.has_value() || !m_sysFsDriverManager->isLoaded(SysFsDriverLegionGameZone::DRIVER_NAME))
    {
        return false;
    }

    SysFsDriverLegionGameZone::GameZone::SmartFan smartFan(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionGameZone::DRIVER_NAME));

    if(getData(smartFan.m_current_value).toUInt() == *m_requested)
    {
        return false;
    }

    setData(smartFan.m_current_value,*m_requested);
    return true;
}

QByteArray SysFsDataProviderPowerProfile::settableData(const QByteArray &data, Origin origin)
{
    return settableMessage<legion::messages::PowerProfile>(data,[this,origin](legion::messages::PowerProfile& profile) { settable(profile,origin); });
}

std::vector<legion::messages::PowerProfile::Profiles> SysFsDataProviderPowerProfile::supportedProfiles() const
{
    SysFsDriverLegionGameZone::GameZone::SmartFan smartFan(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionGameZone::DRIVER_NAME));

    std::vector<legion::messages::PowerProfile::Profiles> profiles {
        legion::messages::PowerProfile::POWER_PROFILE_QUIET,
        legion::messages::PowerProfile::POWER_PROFILE_BALANCED,
        legion::messages::PowerProfile::POWER_PROFILE_PERFORMANCE,
        legion::messages::PowerProfile::POWER_PROFILE_CUSTOM
    };

    if(getData(smartFan.m_extreme_supported).toUShort() == 1)
    {
        profiles.push_back(legion::messages::PowerProfile::POWER_PROFILE_EXTREME);
    }

    return profiles;
}

std::vector<legion::messages::PowerProfile::Profiles> SysFsDataProviderPowerProfile::acRequiredProfiles() const
{
    std::vector<legion::messages::PowerProfile::Profiles> profiles {
        legion::messages::PowerProfile::POWER_PROFILE_PERFORMANCE,
        legion::messages::PowerProfile::POWER_PROFILE_CUSTOM
    };

    const auto supported = supportedProfiles();

    if(std::find(supported.begin(),supported.end(),legion::messages::PowerProfile::POWER_PROFILE_EXTREME) != supported.end())
    {
        profiles.push_back(legion::messages::PowerProfile::POWER_PROFILE_EXTREME);
    }

    return profiles;
}

bool SysFsDataProviderPowerProfile::onBattery() const
{
    /*
     * Only a disconnected adapter (a low wattage one counts as connected, the same as Lenovo Legion Toolkit). Without
     * the AC power_supply (unknown state) nothing is blocked.
     */
    if(!m_sysFsDriverManager->isLoaded(SysFsDriverPowerSuplyBattery0::DRIVER_NAME))
    {
        return false;
    }

    const SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0 battery(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverPowerSuplyBattery0::DRIVER_NAME));

    if(battery.m_acOnline.empty())
    {
        return false;
    }

    const std::optional<QString> online = getOptionalData(battery.m_acOnline);

    return online.has_value() && online->trimmed() == "0";
}

void SysFsDataProviderPowerProfile::settable(legion::messages::PowerProfile &profile, Origin origin) const
{
    profile.clear_thermal_mode();
    profile.clear_supported_profiles();
    profile.clear_ac_required_profiles();

    if(profile.has_current_value())
    {
        const auto profiles = supportedProfiles();

        if(std::find(profiles.begin(),profiles.end(),profile.current_value()) == profiles.end())
        {
            skipField(origin,QString("power profile=").append(QString::number(profile.current_value())),"not supported");
            profile.clear_current_value();
        }
    }

    /*
     * Also checked for a profile (CHECK): on the battery it tells the same as its load
     */
    if(profile.has_current_value() && onBattery())
    {
        const auto profiles = acRequiredProfiles();

        if(std::find(profiles.begin(),profiles.end(),profile.current_value()) != profiles.end())
        {
            skipField(origin,QString("power profile=").append(QString::number(profile.current_value())),"requires the power adapter");
            profile.clear_current_value();
        }
    }

    if(profile.has_custom_fnq_enabled())
    {
        profile.mutable_custom_fnq_enabled()->clear_default_value();
        profile.mutable_custom_fnq_enabled()->clear_supported();

        if(!profile.custom_fnq_enabled().has_current_value())
        {
            profile.clear_custom_fnq_enabled();
        }
        else if(!m_sysFsDriverManager->isLoaded(SysFsDriverLegionOther::DRIVER_NAME) ||
                SysFsDriverLegionOther::Other(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionOther::DRIVER_NAME)).m_god_mode_fnq_switchable.m_supported.empty() ||
                getData(SysFsDriverLegionOther::Other(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionOther::DRIVER_NAME)).m_god_mode_fnq_switchable.m_supported).toShort() <= 0)
        {
            skipField(origin,QString("custom Fn+Q=").append(QString::number(profile.custom_fnq_enabled().current_value())),"not supported");
            profile.clear_custom_fnq_enabled();
        }
    }
}


}
