// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDriverPowerSuplyBattery0.h"
#include "../FileIO.h"

#include "../KitLog.h"

#include <SysFs.h>

#include <algorithm>
#include <vector>

namespace LenovoLegionDaemon::Kit {


SysFsDriverPowerSuplyBattery0::SysFsDriverPowerSuplyBattery0() : SysFsDriver(DRIVER_NAME,"/sys/class/power_supply/",{"power_supply",{}}) {}

void SysFsDriverPowerSuplyBattery0::init()
{
    LOG_T(__PRETTY_FUNCTION__);

    clean();

    /*
     * Battery of the notebook: the first power supply of type Battery which is not a battery of a device (scope Device:
     * mouse, headset, ...), BAT0 on Intel, often BAT1 on AMD; the name in the order of the names (BAT0 before BAT1)
     */
    m_batteryName.clear();

    std::error_code                    error;
    std::vector<std::filesystem::path> supplies;

    for(const auto& entry : std::filesystem::directory_iterator(m_path,error))
    {
        supplies.push_back(entry.path());
    }

    std::sort(supplies.begin(),supplies.end());

    for(const auto& supply : supplies)
    {
        if(Module::SysFs::readOptional(supply / "type") == QString("Battery") && Module::SysFs::readOptional(supply / "scope") != QString("Device") && std::filesystem::exists(supply / "status"))
        {
            m_batteryName = QString::fromStdString(supply.filename().string());
            break;
        }
    }

    const std::filesystem::path battery = std::filesystem::path(m_path) / m_batteryName.toStdString();

    if(!m_batteryName.isEmpty())
    {
        LOG_D(QString("Found Power supply battery driver in path: ") + battery.c_str());

        m_descriptor["powerSuplyBattery0"] = std::filesystem::path(battery).append("status");

        /*
         * Optional values: only the files the battery has (validate checks all paths of the descriptor)
         */
        for(const char* file : {"capacity","capacity_level","energy_now","energy_full","energy_full_design","charge_now","charge_full",
                                "charge_full_design","power_now","current_now","voltage_now","voltage_min_design","cycle_count",
                                "technology","manufacturer","model_name"})
        {
            const std::filesystem::path path = std::filesystem::path(battery).append(file);

            if(std::filesystem::exists(path))
            {
                m_descriptor[file] = path;
            }
        }
    }
    else
    {
        LOG_T(QString("Power supply battery driver not found in path: ") + m_path.c_str());
    }

    /*
     * AC adapter: the first power supply of type Mains (ADP0, AC, ACAD, ...)
     */
    m_adapterName.clear();

    if(!m_descriptor.isEmpty())
    {
        for(const auto& supply : supplies)
        {
            if(Module::SysFs::readOptional(supply / "type") == QString("Mains") && std::filesystem::exists(supply / "online"))
            {
                m_adapterName = QString::fromStdString(supply.filename().string());
                m_descriptor["ac_online"] = supply / "online";
                LOG_D(QString("Found AC adapter: ") + m_adapterName);
                break;
            }
        }
    }

    /*
     * USB-C chargers: the power supplies of type USB of the system (not the battery of a device, scope Device)
     */
    m_usbNames.clear();

    if(!m_descriptor.isEmpty())
    {
        for(const auto& supply : supplies)
        {
            if(Module::SysFs::readOptional(supply / "type") == QString("USB") && Module::SysFs::readOptional(supply / "scope") != QString("Device") &&
               std::filesystem::exists(supply / "online"))
            {
                const QString name = QString::fromStdString(supply.filename().string());

                m_usbNames.append(name);
                m_descriptor[QString(PowerSuplyBattery0::USB_ONLINE).append(name)] = supply / "online";
                LOG_D(QString("Found USB-C charger: ") + name);
            }
        }
    }
}

void SysFsDriverPowerSuplyBattery0::handleKernelEvent(const KernelEvent::Event &event)
{
    LOG_D(__PRETTY_FUNCTION__ + QString(": Kernel event received ACTION=") + event.m_action + ", DRIVER=" + event.m_driver + ", SYSNAME=" + event.m_sysName + ", SUBSYSTEM=" + event.m_subSystem + ", DEVPATH=" + event.m_devPath);

    if(m_blockKernelEvent)
    {
        LOG_T(QString("Kernel event blocked for driver: ") + m_name);
        return;
    }

    /*
     * AC adapter plugged / unplugged: the same notification as a change of the battery
     */
    if(((!m_adapterName.isEmpty() && event.m_sysName == m_adapterName) || m_usbNames.contains(event.m_sysName)) && event.m_action == "change")
    {
        emit kernelEvent({
            .m_driverName = DRIVER_NAME,
            .m_action = SubsystemEvent::Action::CHANGED,
            .m_DriverSpecificEventType = "changed",
            .m_DriverSpecificEventValue = {}
        });
        return;
    }

    /*
     * A USB-C charger added or removed, or an event of one not known yet: found again. The kernel registers the power
     * supplies of UCSI during the start of the daemon (16IAX10H: up to 2 s after the init of the drivers), their add
     * events may come before the filter of the module (the module scans them again after its start); changed, the
     * automation evaluates its rules again
     */
    const auto usbCharger = [this](const QString& name) {
        const std::filesystem::path supply = std::filesystem::path(m_path) / name.toStdString();

        return Module::SysFs::readOptional(supply / "type") == QString("USB") && Module::SysFs::readOptional(supply / "scope") != QString("Device");
    };

    if(((event.m_action == "add" || event.m_action == "change") && !m_usbNames.contains(event.m_sysName) && usbCharger(event.m_sysName)) ||
       (event.m_action == "remove" && m_usbNames.contains(event.m_sysName)))
    {
        init();
        validate();

        emit kernelEvent({
            .m_driverName = DRIVER_NAME,
            .m_action = SubsystemEvent::Action::CHANGED,
            .m_DriverSpecificEventType = "changed",
            .m_DriverSpecificEventValue = {}
        });
        return;
    }

    /*
     * The battery (removed, added: found again), the first battery when none was found yet
     */
    if(event.m_sysName == m_batteryName || (m_batteryName.isEmpty() && event.m_sysName.startsWith("BAT")))
    {
        if(event.m_action == "change")
        {
            emit kernelEvent({
                .m_driverName = DRIVER_NAME,
                .m_action = SubsystemEvent::Action::CHANGED,
                .m_DriverSpecificEventType = "changed",
                .m_DriverSpecificEventValue = {}
            });
        }
        else
        {
            init();
            validate();

            emit kernelEvent({
                .m_driverName = DRIVER_NAME,
                .m_action = SubsystemEvent::Action::RELOADED,
                .m_DriverSpecificEventType = "reloaded",
                .m_DriverSpecificEventValue = {}
            });
        }
    }
}


namespace {

/*
 * A number of the battery without its sign (the current and the power are negative on some batteries while
 * discharging), empty without the file or when it is not a number
 */
std::optional<quint64> batteryNumber(const std::filesystem::path& path)
{
    if(path.empty())
    {
        return std::nullopt;
    }

    const std::optional<QString> text = FileIO::readOptional(path);
    bool                         ok   = false;
    const qlonglong              value = text.has_value() ? text->toLongLong(&ok) : 0;

    return ok ? std::optional<quint64>(static_cast<quint64>(value < 0 ? -value : value)) : std::nullopt;
}

std::optional<QString> batteryText(const std::filesystem::path& path)
{
    return path.empty() ? std::nullopt : FileIO::readOptional(path);
}

std::optional<quint32> narrow(std::optional<quint64> value)
{
    return value ? std::optional<quint32>(static_cast<quint32>(*value)) : std::nullopt;
}

}

QString SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0::status() const
{
    return FileIO::read(m_status);
}

std::optional<quint32> SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0::capacity() const      { return narrow(batteryNumber(m_capacity)); }
std::optional<QString> SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0::capacityLevel() const { return batteryText(m_capacityLevel); }
std::optional<quint32> SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0::voltageNow() const    { return narrow(batteryNumber(m_voltageNow)); }
std::optional<quint32> SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0::cycleCount() const    { return narrow(batteryNumber(m_cycleCount)); }
std::optional<QString> SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0::technology() const    { return batteryText(m_technology); }
std::optional<QString> SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0::manufacturer() const  { return batteryText(m_manufacturer); }
std::optional<QString> SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0::modelName() const     { return batteryText(m_modelName); }

std::optional<quint64> SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0::energy(const std::filesystem::path& energy,const std::filesystem::path& charge) const
{
    if(const auto value = batteryNumber(energy))
    {
        return value;
    }

    const auto chargeValue   = batteryNumber(charge);
    const auto voltageDesign = batteryNumber(m_voltageMinDesign);

    return chargeValue && voltageDesign ? std::optional<quint64>(*chargeValue * *voltageDesign / 1000000) : std::nullopt;
}

std::optional<quint64> SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0::energyNow() const        { return energy(m_energyNow,m_chargeNow); }
std::optional<quint64> SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0::energyFull() const       { return energy(m_energyFull,m_chargeFull); }
std::optional<quint64> SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0::energyFullDesign() const { return energy(m_energyFullDesign,m_chargeFullDesign); }

std::optional<quint32> SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0::powerNow() const
{
    if(const auto value = batteryNumber(m_powerNow))
    {
        return narrow(value);
    }

    const auto current = batteryNumber(m_currentNow);
    const auto voltage = batteryNumber(m_voltageNow);

    return current && voltage ? narrow(*current * *voltage / 1000000) : std::nullopt;
}

std::optional<bool> SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0::acOnline() const
{
    const auto online = batteryNumber(m_acOnline);

    return online ? std::optional<bool>(*online != 0) : std::nullopt;
}

std::optional<bool> SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0::usbChargerOnline() const
{
    std::optional<bool> result;

    for(const auto& path : m_usbOnline)
    {
        if(const auto online = batteryNumber(path))
        {
            result = result.value_or(false) || *online != 0;
        }
    }

    return result;
}

}
