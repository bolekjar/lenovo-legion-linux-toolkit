// SPDX-License-Identifier: GPL-2.0
// Page of the generic GUI (Lenovo driver): CPU and GPU power limits, the same data as PowerControl of the widget pages
// (UiDesign.md), power profiles are in PowerProfilesPanel, the fan curve in FanCurvePage
import QtQuick
import LenovoLegion.Ui 1.0

SettingsPage {
    id: page

    title: "Power"

    // Groups next to each other on a wide page
    columnWidth: 540

    // Power profile (custom mode, presets), changed in PowerProfilesPanel next to the tabs
    DataSource {
        id: power

        dataType: "POWER_PROFILE"
    }

    /*
     * Presets with the default values of the supported power profiles (the same as the preset combo box of PowerControl)
     */
    function profilePresets(source,limits) {
        const profile = power.field("current_value", power.revision)
        const presets = [{ text: "NONE", apply: false, values: {} }]

        if (source === null || profile === null)
            return presets

        for (const choice of profile.choices) {
            if (choice.value === 255)
                continue

            const values = {}

            // Only the defaults the hardware has (the older firmware: from LENOVO_DEFAULT_VALUE_IN_DIFFERENT_MODE_DATA)
            for (const limit of limits) {
                const path = limit + ".mode_descriptor_map[" + choice.value + "].default_value"

                if (source.present(path, source.revision))
                    values[limit + ".current_value"] = source.value(path, source.revision)
            }

            if (Object.keys(values).length > 0)
                presets.push({ text: choice.text, apply: false, values: values })
        }

        return presets
    }

    readonly property bool customMode: power.revision >= 0 && power.value("thermal_mode", power.revision) === 255

    // The power limits of NVML (W), 0 not known (no NVIDIA driver, the GPU was not awake since the start of the daemon)
    DataSource {
        id: nvml

        dataType: "NVIDIA_NWML"
    }

    function nvmlPower(name) {
        return nvml.available ? Number(nvml.value("hardware_monitor.power." + name, nvml.revision) ?? 0) / 1000 : 0
    }

    // The base TGP of the card: the enforced power limit without the applied configurable TGP (the default limit of NVML
    // includes the configurable TGP on some cards: 115 W = base 105 W + cTGP 10 W on Legion 5 15ACH6H), 0 not known
    readonly property real enforcedTgp: nvmlPower("enforced_value")
    readonly property real maxTgp:      nvmlPower("max_value")
    readonly property real baseTgp: {
        const applied = Number(gpuPower.daemonValue("gpu_configurable_tgp.current_value", gpuPower.revision) ?? 0)

        return enforcedTgp > applied ? enforcedTgp - applied : 0
    }

    // A limit as shown: edited in the custom mode, the default of the power profile otherwise (the same as LimitField)
    function shownLimit(source,path) {
        if (customMode) {
            const field = source.field(path + ".current_value", source.revision)
            return field !== null ? Number(field.value) : 0
        }

        return Number(source.value(path + ".mode_descriptor_map[" + power.value("current_value", power.revision) + "].default_value", source.revision) ?? 0)
    }

    // Older firmware: the configurable TGP is added to the base TGP of the card (the NVIDIA power limit = base + cTGP)
    function tgpNote(offset) {
        if (gpuPower.value("ctgp_offset", gpuPower.revision) !== true || offset === undefined)
            return ""

        const ctgp  = Number(offset)
        const boost = shownLimit(gpuPower, "gpu_power_boost")

        if (baseTgp <= 0)
            return "+" + ctgp + " W on top of the base TGP of the card (the base is shown when the NVIDIA GPU was awake)"

        // The card does not go over the maximal power limit of NVML (Legion 5 15ACH6H: 105 + 10 + 15 W = 130 W)
        const total = maxTgp > 0 ? Math.min(baseTgp + ctgp + boost, maxTgp) : baseTgp + ctgp + boost

        return "Base TGP " + Math.round(baseTgp) + " W + " + ctgp + " W = " + Math.round(baseTgp + ctgp) + " W"
             + (boost > 0 ? ", up to " + Math.round(total) + " W with Dynamic Boost (+" + boost + " W)" : "")
    }

    // Limits can be changed only in the custom thermal mode, order the same as PowerControl
    Section {
        id: cpuSection

        title: "CPU Power Control"
        presetLabel: "Preset default Configuration"
        applyBar: true
        enabled: customMode
        source: DataSource {
            id: cpuPower

            dataType: "CPU_POWER"
        }

        // cpu_pp_limit, apus_pptp_limit: only when the firmware has them (e.g. AMD, not sent by the daemon otherwise, so not shown)
        readonly property var limits: ["cpu_tmp_limit", "cpu_clp_limit", "cpu_stp_limit", "cpu_ltp_limit", "cpu_pp_limit", "apus_pptp_limit", "gpu_total_onac", "cpu_pl1_tau", "gpu_to_cpu_dynamic_boost"]

        Repeater {
            model: cpuSection.limits

            delegate: LimitField { source: cpuPower; profileSource: power; limitPath: modelData }
        }

        presets: (profilePresets(cpuPower,cpuSection.limits))
    }

    Section {
        id: gpuSection

        title: "GPU Power Control"
        presetLabel: "Preset default Configuration"
        applyBar: true
        enabled: customMode
        source: DataSource {
            id: gpuPower

            dataType: "GPU_POWER"
        }

        readonly property var limits: ["gpu_temperature_limit", "gpu_power_boost", "gpu_configurable_tgp"]

        Repeater {
            model: gpuSection.limits

            delegate: LimitField {
                id: gpuLimit

                source: gpuPower
                profileSource: power
                limitPath: modelData
                note: modelData === "gpu_configurable_tgp" ? page.tgpNote(gpuLimit.shownValue) : ""
            }
        }

        presets: (profilePresets(gpuPower,gpuSection.limits))
    }
}
