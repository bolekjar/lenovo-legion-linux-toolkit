// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once
/*
 * The power source of the notebook, the same as the firmware decides it.
 *
 * The firmware allows Performance, Extreme and Custom (SetSmartFanMode sets Balanced otherwise) and keeps the dGPU in
 * Auto (HTPL) only on the full power adapter: ACTY() == 1, told by IsACFitForOC (ac_fit) and GetPowerChargeMode
 * (charge mode 1 AC, 2 battery), both from the same condition on 16IAX10H, 15ACH6H and 15IAH7H. The adapter of type
 * Mains (ADP0) does not tell it: on a USB-C charger it is 0 or 1 by the power of the charger (16IAX10H).
 *
 * The state, in this order:
 *  - FULL_ADAPTER: the firmware tells the full adapter (ac_fit, without it the charge mode); without both (no Lenovo
 *    driver) the adapter of type Mains, nothing known (no power supplies) is not a limit either,
 *  - USB_C: a power supply of type USB of the system is online (UCSI: a charger, a dock, a monitor with PD),
 *  - LOW_WATTAGE: the adapter of type Mains without the full adapter (a weaker barrel adapter),
 *  - BATTERY.
 * The firmware runs in the battery mode in all states but FULL_ADAPTER. The modules using it add the drivers
 * SysFsDriverLegionGameZone and SysFsDriverPowerSuplyBattery0.
 */
#include "SysFsDriverManager.h"
#include "KitLog.h"
#include "Drivers/SysFsDriverLegionGameZone.h"
#include "Drivers/SysFsDriverPowerSuplyBattery0.h"

#include <optional>
#include <utility>

namespace LenovoLegionDaemon::Kit::PowerSource {

enum class State {
    FULL_ADAPTER,
    USB_C,
    LOW_WATTAGE,
    BATTERY
};

constexpr int CHARGE_MODE_AC = 1;

/*
 * The full adapter by the firmware: ac_fit, without it the charge mode; empty without both. A contradiction (not on
 * the known firmware) takes ac_fit, the condition of the power modes, and is logged once.
 */
inline std::optional<bool> firmwareFullAdapter(std::optional<bool> acFit,std::optional<int> chargeMode)
{
    if(acFit.has_value() && chargeMode.has_value() && *acFit != (*chargeMode == CHARGE_MODE_AC))
    {
        static bool logged = false;

        if(!std::exchange(logged,true))
        {
            LOG_W(QString("Power source: the firmware contradicts itself (IsACFitForOC %1, GetPowerChargeMode %2), IsACFitForOC is taken")
                      .arg(*acFit ? 1 : 0).arg(*chargeMode));
        }
    }

    if(acFit.has_value())
    {
        return acFit;
    }

    return chargeMode.has_value() ? std::optional<bool>(*chargeMode == CHARGE_MODE_AC) : std::nullopt;
}

inline State state(std::optional<bool> acFit,std::optional<int> chargeMode,std::optional<bool> acOnline,std::optional<bool> usbC)
{
    const std::optional<bool> full = firmwareFullAdapter(acFit,chargeMode);

    if(full.value_or(false))
    {
        return State::FULL_ADAPTER;
    }

    if(usbC.value_or(false))
    {
        return State::USB_C;
    }

    if(acOnline.value_or(false))
    {
        return full.has_value() ? State::LOW_WATTAGE : State::FULL_ADAPTER;
    }

    // Nothing known (no power supplies, no firmware): not a limit
    if(!full.has_value() && !acOnline.has_value() && !usbC.has_value())
    {
        return State::FULL_ADAPTER;
    }

    return State::BATTERY;
}

/*
 * By the views of the game zone (the firmware) and of the power supplies
 */
inline State state(const SysFsDriverManager& drivers)
{
    std::optional<bool> acFit;
    std::optional<int>  chargeMode;
    std::optional<bool> acOnline;
    std::optional<bool> usbC;

    if(const auto gameZone = drivers.find<SysFsDriverLegionGameZone>())
    {
        acFit      = gameZone->other().acFitForOc();
        chargeMode = gameZone->other().powerChargeMode();
    }

    if(const auto supplies = drivers.find<SysFsDriverPowerSuplyBattery0>())
    {
        acOnline = supplies->acOnline();
        usbC     = supplies->usbChargerOnline();
    }

    return state(acFit,chargeMode,acOnline,usbC);
}

inline bool fullAdapter(const SysFsDriverManager& drivers)
{
    return state(drivers) == State::FULL_ADAPTER;
}

}
