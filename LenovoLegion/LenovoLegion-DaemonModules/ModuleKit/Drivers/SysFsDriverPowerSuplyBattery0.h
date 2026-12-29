// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <optional>
#include <vector>

#include "../SysFsDriver.h"

namespace LenovoLegionDaemon::Kit {


class SysFsDriverPowerSuplyBattery0 : public SysFsDriver
{

public:

    /*
     * The view of the driver (ModulesDesign.md 2.7): the battery (BAT0, BAT1, ...: its status always, the other values
     * only when the battery reports them), the AC adapter (power_supply of type Mains) and the USB-C chargers (power
     * supplies of type USB of the system: ucsi-source-psy-*, the USB-C ports by UCSI). A value which the battery does
     * not report or which can not be read is empty.
     */
    class PowerSuplyBattery0 {
    public:

        explicit PowerSuplyBattery0(const SysFsDriver::DescriptorType& descriptor) :
            m_status(descriptor.value("powerSuplyBattery0")),
            m_capacity(descriptor.value("capacity")),
            m_capacityLevel(descriptor.value("capacity_level")),
            m_energyNow(descriptor.value("energy_now")),
            m_energyFull(descriptor.value("energy_full")),
            m_energyFullDesign(descriptor.value("energy_full_design")),
            m_chargeNow(descriptor.value("charge_now")),
            m_chargeFull(descriptor.value("charge_full")),
            m_chargeFullDesign(descriptor.value("charge_full_design")),
            m_powerNow(descriptor.value("power_now")),
            m_currentNow(descriptor.value("current_now")),
            m_voltageNow(descriptor.value("voltage_now")),
            m_voltageMinDesign(descriptor.value("voltage_min_design")),
            m_cycleCount(descriptor.value("cycle_count")),
            m_technology(descriptor.value("technology")),
            m_manufacturer(descriptor.value("manufacturer")),
            m_modelName(descriptor.value("model_name")),
            m_acOnline(descriptor.value("ac_online"))
        {
            for(auto it = descriptor.cbegin(); it != descriptor.cend(); ++it)
            {
                if(it.key().startsWith(USB_ONLINE))
                {
                    m_usbOnline.push_back(it.value());
                }
            }
        }

        // Prefix of the keys of the USB-C chargers in the descriptor (one per power supply)
        static constexpr const char* USB_ONLINE = "usb_online/";

        // "Charging", "Discharging", "Full", "Not charging", ...; throws when it can not be read
        QString status() const;

        std::optional<quint32> capacity() const;     // %
        std::optional<QString> capacityLevel() const;
        std::optional<quint32> voltageNow() const;   // uV
        std::optional<quint32> cycleCount() const;
        std::optional<QString> technology() const;
        std::optional<QString> manufacturer() const;
        std::optional<QString> modelName() const;

        /*
         * Energy (uWh): reported, or the charge (uAh) by the design voltage for the batteries reporting the charge
         */
        std::optional<quint64> energyNow() const;
        std::optional<quint64> energyFull() const;
        std::optional<quint64> energyFullDesign() const;

        /*
         * Power (uW, without its sign): reported, or the current (uA) by the voltage now
         */
        std::optional<quint32> powerNow() const;

        // The power adapter is connected, empty without an adapter of type Mains or when it can not be read
        std::optional<bool> acOnline() const;

        /*
         * A USB-C charger is connected (any of them online), empty without one. Measured on 16IAX10H with a USB-C PD
         * charger: the adapter of type Mains is offline and the firmware is in the battery mode (POWER_CHARGE_MODE_BATTERY)
         */
        std::optional<bool> usbChargerOnline() const;

    private:

        std::optional<quint64> energy(const std::filesystem::path& energy,const std::filesystem::path& charge) const;

        const std::filesystem::path m_status;
        const std::filesystem::path m_capacity;
        const std::filesystem::path m_capacityLevel;
        const std::filesystem::path m_energyNow;
        const std::filesystem::path m_energyFull;
        const std::filesystem::path m_energyFullDesign;
        const std::filesystem::path m_chargeNow;
        const std::filesystem::path m_chargeFull;
        const std::filesystem::path m_chargeFullDesign;
        const std::filesystem::path m_powerNow;
        const std::filesystem::path m_currentNow;
        const std::filesystem::path m_voltageNow;
        const std::filesystem::path m_voltageMinDesign;
        const std::filesystem::path m_cycleCount;
        const std::filesystem::path m_technology;
        const std::filesystem::path m_manufacturer;
        const std::filesystem::path m_modelName;
        const std::filesystem::path m_acOnline;
        std::vector<std::filesystem::path> m_usbOnline;
    };

    using View = PowerSuplyBattery0;

public:

    SysFsDriverPowerSuplyBattery0();


    ~SysFsDriverPowerSuplyBattery0() override = default;


    /*
     * Init Driver
     */
    virtual void init() override;


    /*
     *
     */
    virtual void handleKernelEvent(const KernelEvent::Event&) override;


    /*
     * Driver name, system driver __ prefix is used to mark  system driver no modprobe loadable
     */
    static constexpr const char* DRIVER_NAME =  "power_supply";

private:

    /*
     * Name of the AC adapter (power_supply of type Mains), empty without one
     */
    QString m_adapterName;

    /*
     * Names of the USB-C chargers (power supplies of type USB, not of a device)
     */
    QStringList m_usbNames;

    /*
     * Name of the battery of the notebook (power_supply of type Battery, BAT0, BAT1, ...), empty without one
     */
    QString m_batteryName;
};

}
