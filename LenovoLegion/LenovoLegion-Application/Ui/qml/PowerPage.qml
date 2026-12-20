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

    // The base TGP of the card: the maximal power limit of NVML without the maxima of the configurable TGP and of
    // Dynamic Boost of the firmware (Legion 5 15ACH6H: 130 - 10 - 15 = 105 W, Legion 5 15IAH7H: 140 - 35 - 25 = 80 W),
    // 0 not known. Not the enforced limit: it includes Dynamic Boost while nvidia-powerd gives it (130 W on 15ACH6H),
    // not the default limit: it includes the configurable TGP on some cards (115 W = 105 + 10 W on 15ACH6H).
    readonly property real maxTgp: nvmlPower("max_value")
    readonly property real baseTgp: {
        const firmwareMax = limit => Number(gpuPower.value(limit + ".mode_descriptor_map[255].max_value", gpuPower.revision) ?? 0)
        const base        = maxTgp - firmwareMax("gpu_configurable_tgp") - firmwareMax("gpu_power_boost")

        return maxTgp > 0 && base > 0 ? base : 0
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

        const total = baseTgp + ctgp + boost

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

        // Only in the custom mode: the presets fill the values of the custom mode, other modes show their own defaults
        // (LimitField), the combo box would compare the values of the custom mode and show a wrong mode
        presets: customMode ? profilePresets(cpuPower,cpuSection.limits) : []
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

        // Only in the custom mode, the same as the CPU
        presets: customMode ? profilePresets(gpuPower,gpuSection.limits) : []
    }
}
