// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */

#include "SysFsDataProviderBattery.h"
#include <Drivers/SysFsDriverPowerSuplyBattery0.h>
#include <Drivers/SysFsDriverLegionGameZone.h>


#include <Battery.pb.h>


#include <KitLog.h>

#include <optional>


namespace LenovoLegionDaemon::Kit {

SysFsDataProviderBattery::SysFsDataProviderBattery(SysFsDriverManager* sysFsDriverManager) : SysFsDataProvider(sysFsDriverManager,dataType) {}



QByteArray SysFsDataProviderBattery::serializeAndGetData()
{
    legion::messages::Battery          battery;
    QByteArray                         byteArray;

    LOG_T(__PRETTY_FUNCTION__);

    try {
        const auto view = m_sysFsDriverManager->view<SysFsDriverPowerSuplyBattery0>();

        battery.set_baterry_status(view.status().toStdString());
        battery.set_supported(true);

        /*
         * Optional values (not every battery reports all of them, a value which can not be read is not set); the energy
         * and the power also from the charge and the current (the view of the driver)
         */
        if(const auto value = view.capacity())         battery.set_capacity(*value);
        if(const auto value = view.voltageNow())       battery.set_voltage_now(*value);
        if(const auto value = view.cycleCount())       battery.set_cycle_count(*value);
        if(const auto value = view.capacityLevel())    battery.set_capacity_level(value->toStdString());
        if(const auto value = view.technology())       battery.set_technology(value->toStdString());
        if(const auto value = view.manufacturer())     battery.set_manufacturer(value->toStdString());
        if(const auto value = view.modelName())        battery.set_model_name(value->toStdString());
        if(const auto value = view.acOnline())         battery.set_ac_online(*value);
        if(const auto value = view.energyNow())        battery.set_energy_now(*value);
        if(const auto value = view.energyFull())       battery.set_energy_full(*value);
        if(const auto value = view.energyFullDesign()) battery.set_energy_full_design(*value);
        if(const auto value = view.powerNow())         battery.set_power_now(*value);
    } catch(SysFsDriver::exception_T& ex)
    {
        if(ex.errcodeInfo().value() == SysFsDriver::ERROR_CODES::DRIVER_NOT_AVAILABLE)
        {
            LOG_D(QString(__PRETTY_FUNCTION__) + "- Driver not available");
            battery.Clear();
        }
        else
        {
            throw;
        }
    }

    /*
     * Charge mode: Lenovo Legion driver (the battery is shown also without it)
     */
    if(battery.supported())
    {
        /*
         * Without the Lenovo driver the descriptor is not available (an exception): no charge mode
         */
        std::optional<QString> chargeMode;

        if(m_sysFsDriverManager->isLoaded(SysFsDriverLegionGameZone::DRIVER_NAME))
        {
            const SysFsDriverLegionGameZone::GameZone::Other other(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionGameZone::DRIVER_NAME));
            chargeMode = other.get_power_charge_mode.empty() ? std::nullopt : getOptionalData(other.get_power_charge_mode);
        }

        if(chargeMode.has_value())
        {
            battery.set_current_charge_mode_value(static_cast<legion::messages::Battery::PowerChargeMode>(chargeMode->toUShort()));
            battery.set_charge_mode_supported(true);
        }
        else
        {
            LOG_D(QString(__PRETTY_FUNCTION__) + "- Lenovo Legion driver not available, no charge mode");
        }
    }

    /*
     * Power adapter: connected (power_supply Mains) and able to supply the full power (game zone IsACFitForOC, 0 for a
     * USB-C or a smaller adapter, the same as Lenovo Legion Toolkit)
     */
    if(battery.has_ac_online() && m_sysFsDriverManager->isLoaded(SysFsDriverLegionGameZone::DRIVER_NAME))
    {
        const SysFsDriverLegionGameZone::GameZone::Other other(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionGameZone::DRIVER_NAME));
        const std::optional<QString> fit = other.is_ac_fit_for_oc.empty() ? std::nullopt : getOptionalData(other.is_ac_fit_for_oc);

        if(!battery.ac_online())
        {
            battery.set_power_adapter(legion::messages::Battery::POWER_ADAPTER_DISCONNECTED);
        }
        else if(fit.has_value())
        {
            battery.set_power_adapter(fit->toUInt() != 0 ? legion::messages::Battery::POWER_ADAPTER_CONNECTED
                                                          : legion::messages::Battery::POWER_ADAPTER_CONNECTED_LOW_WATTAGE);
        }
        else
        {
            battery.set_power_adapter(legion::messages::Battery::POWER_ADAPTER_CONNECTED);
        }
    }

    byteArray.resize(battery.ByteSizeLong());
    if(!battery.SerializeToArray(byteArray.data(),byteArray.size()))
    {
        THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::SERIALIZE_ERROR,"Serialize of data message error !");
    }

    return byteArray;
}

QByteArray SysFsDataProviderBattery::deserializeAndSetData(const QByteArray &)
{
    return {};
}

legion::messages::Battery::PowerAdapter SysFsDataProviderBattery::powerAdapter()
{
    legion::messages::Battery battery;

    try {
        const QByteArray data = serializeAndGetData();

        if(battery.ParseFromArray(data.data(),data.size()))
        {
            return battery.power_adapter();
        }
    } catch(SysFsDriver::exception_T&)
    {
        /*
         * Without the battery or the driver the adapter is not known
         */
    } catch(exception_T&)
    {
    }

    return legion::messages::Battery::POWER_ADAPTER_UNKNOWN;
}


}
