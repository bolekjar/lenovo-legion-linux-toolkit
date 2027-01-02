// SPDX-License-Identifier: GPL-2.0
// Page of the generic GUI (toolbar page "Profiles"): named snapshots of the hardware configuration, saved and applied
// by the daemon (PROFILES, ProfileCommand SAVE / LOAD / DELETE). Save form at the top (name, description, command, keep
// its settings), the saved profiles as cards under it, the newest first (time of the save, modules in the profile; Load,
// Edit = into the form, Delete).
// Questions in ConfirmDialog, results and errors in Notifications.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import LenovoLegion.Ui 1.0

SettingsPage {
    id: page

    title: ""
    changeBar: false

    DataSource {
        id: profiles

        dataType: "PROFILES"
    }

    // Saved profiles, the newest first (profiles of an older version without the time by the name at the end)
    readonly property var list: {
        const result = []

        for (let i = 0; i < profiles.count("profiles", profiles.revision); ++i)
            result.push({ name: String(profiles.value("profiles[" + i + "].name", profiles.revision) ?? ""),
                          description: String(profiles.value("profiles[" + i + "].description", profiles.revision) ?? ""),
                          savedAt: Number(profiles.value("profiles[" + i + "].saved_at", profiles.revision) ?? 0),
                          powerProfile: Number(profiles.value("profiles[" + i + "].power_profile", profiles.revision) ?? 0),
                          keep: profiles.value("profiles[" + i + "].keep", profiles.revision) === true,
                          skipped: profiles.repeatedValues("profiles[" + i + "].skipped", profiles.revision),
                          incompatible: profiles.repeatedValues("profiles[" + i + "].incompatible", profiles.revision),
                          saved: profiles.describeSaved("profiles[" + i + "].saved", profiles.revision),
                          contents: profiles.repeatedValues("profiles[" + i + "].contents", profiles.revision) })

        return result.sort((a, b) => b.savedAt - a.savedAt || a.name.localeCompare(b.name))
    }

    // Settings groups of the daemon modules (Profile.contents, the settings group of the module) -> labels of the
    // contents, in the order of the pages
    readonly property var contentLabels: [
        ["PowerProfileData", "Power profile"], ["CPUPowerData", "CPU power"], ["GPUPowerData", "GPU power"], ["FanCurveData", "Fan curve"],
        ["FanOptionData", "Fan"], ["CPUsControlData", "CPU threads"], ["CPUSMTData", "SMT"], ["CPUFrequencyData", "CPU frequency"],
        ["CPUPStateData", "P-State"], ["CPUAmdPStateData", "AMD P-State"], ["CPUUncoreData", "Uncore"], ["CPUTccData", "TCC offset"],
        ["IntelMSRData", "CPU voltage"], ["NvidiaNvmlData", "NVIDIA GPU"], ["IGPUFrequencyData", "iGPU"], ["PCIeASPMData", "PCIe ASPM"],
        ["OtherData", "Device"], ["RGB4ZoneData", "Keyboard"], ["RGBControllerData", "RGB keyboard"], ["PowerStatisticsData", "Statistics"], ["HWMonData", "HW monitor"]
    ]

    // Chips of a saved profile: the label of the group and the saved values in the tool tip (title, "Label: value" lines);
    // a group without a saved value to show (nothing of it is applied) has no chip
    function contentChips(groups, saved) {
        const ordered = contentLabels.filter(entry => groups.includes(entry[0]))
                        .concat(groups.filter(group => !contentLabels.some(entry => entry[0] === group)).map(group => [group, group]))

        return ordered.filter(entry => (saved[entry[0]] ?? []).length > 0)
                      .map(entry => ({ text: entry[1], details: entry[1] + "\n" + saved[entry[0]].join("\n") }))
    }

    // Data of the presets (other data types than the profiles of the daemon)
    DataSource { id: powerProfile; dataType: "POWER_PROFILE" }
    DataSource { id: pstate;       dataType: "CPU_PSTATE" }
    DataSource { id: amdPstate;    dataType: "CPU_AMD_PSTATE" }
    DataSource { id: uncore;       dataType: "CPU_UNCORE" }
    DataSource { id: tcc;          dataType: "CPU_TCC" }
    DataSource { id: msr;          dataType: "CPU_INTEL_MSR" }
    DataSource { id: cpuSmt;       dataType: "CPU_SMT" }

    // Automatic switching of the profiles by the daemon (AUTOMATION), written at once
    DataSource {
        id: automation

        dataType: "AUTOMATION"
        autoApply: true
    }

    readonly property bool automationOn: automation.value("enabled", automation.revision) === true

    // The notebook takes power by USB-C (the daemon reports usb_c_online only with a USB-C power port): the rule of USB-C
    // is shown always, without it with a note
    DataSource { id: battery; dataType: "BATTERY" }

    readonly property bool hasUsbC: battery.value("usb_c_online", battery.revision) !== undefined

    // The rule which applies now (Automation.active_rule: "ac", "usb_c", "battery", "low_battery", "app:<index>")
    readonly property string activeRule: String(automation.value("active_rule", automation.revision) ?? "")

    function nowMark(rule) {
        return automationOn && activeRule === rule ? "  ● now" : ""
    }

    // Level of the low battery rule, 0 (not set) is the default 20 % of the daemon
    readonly property int lowBatteryPercent: (automation.value("low_battery_percent", automation.revision) ?? 0) > 0
                                             ? automation.value("low_battery_percent", automation.revision) : 20

    function automationProfile(rule) {
        return String(automation.value(rule, automation.revision) ?? "")
    }

    // Power modes which need the full power adapter (Performance, Extreme, Custom, the same as the daemon): without it
    // (the battery, USB-C, a low wattage adapter: the firmware sets Balanced) they are skipped together with the custom
    // settings (power limits, fan curve)
    readonly property var chargerModes: ({ 3: "Performance", 224: "Extreme", 255: "Custom" })

    // Profiles usable without the full power adapter: their power mode does not need it (the daemon refuses the others)
    readonly property var batteryNames: list.filter(profile => chargerModes[profile.powerProfile] === undefined).map(profile => profile.name)

    // Warning for a rule without the full adapter whose profile needs it (saved again with such a mode later), "" otherwise
    function batteryWarning(rule) {
        const name    = automationProfile(rule)
        const profile = list.find(item => item.name === name)

        if (profile === undefined || chargerModes[profile.powerProfile] === undefined)
            return ""

        return "⚠ '" + name + "' uses the " + chargerModes[profile.powerProfile] + " mode, which needs the full power adapter: it is not loaded without it. "
             + "Choose another profile."
    }

    // Rules of a saved profile, shown on its card
    // Modules of the daemon -> labels of the settings (the groups of the contents and the modules without a group)
    readonly property var moduleLabels: {
        const labels = { "CPUOptions": "CPU threads", "OtherGpuSwitch": "GPU switch", "GPURuntimePM": "dGPU power management" }

        // The name of a module is its settings group without "Data" (CPUOptions: CPUsControlData above)
        for (const [group, label] of contentLabels)
            if (labels[group.replace(/Data$/, "")] === undefined)
                labels[group.replace(/Data$/, "")] = label

        return labels
    }

    /*
     * Tool tip of the settings not settable ("Module: field (reason)" of the daemon), styled: a title, what happened, the
     * settings grouped by the module with the reason once ("CPU frequency · 21 settings – CPU is offline") and the
     * recommendation in the accent color
     */
    function settingsTip(items, title, intro, advice) {
        const modules = new Map()

        for (const item of items) {
            const colon  = item.indexOf(": ")
            const module = colon > 0 ? item.slice(0, colon) : ""
            let   rest   = colon > 0 ? item.slice(colon + 2) : item
            let   reason = ""

            // The reason is the last parenthesis, it may have its own ("… (GPU Working Mode: Integrated))")
            if (rest.endsWith(")")) {
                let depth = 0

                for (let i = rest.length - 1; i >= 0; --i) {
                    depth += rest[i] === ")" ? 1 : rest[i] === "(" ? -1 : 0

                    if (depth === 0) {
                        reason = rest.slice(i + 1, -1)
                        rest   = rest.slice(0, i).trim()
                        break
                    }
                }
            }

            const field   = rest.replace(/_/g, " ").replace(/=/g, " ")
            const reasons = modules.get(module) ?? new Map()

            reasons.set(reason, (reasons.get(reason) ?? []).concat([field]))
            modules.set(module, reasons)
        }

        const escape = value => String(value).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
        const dim    = String(Qt.rgba(theme.text.r, theme.text.g, theme.text.b, 0.65))
        const gap    = "<font size=\"1\">&nbsp;</font><br>"
        const indent = "&nbsp;&nbsp;&nbsp;&nbsp;"
        const result = ["<b>" + escape(title) + "</b><br>",
                        "<font color=\"" + dim + "\">" + escape(intro) + "</font><br>", gap]

        for (const [module, reasons] of modules) {
            let count = 0

            for (const fields of reasons.values())
                count += fields.length

            result.push("<font color=\"" + theme.modified + "\">●</font> <b>" + escape(moduleLabels[module] ?? module) + "</b>"
                        + (count > 1 ? " <font color=\"" + dim + "\">· " + count + " settings</font>" : "") + "<br>")

            // More settings with one reason: the count is in the title already, only the reason
            for (const [reason, fields] of reasons) {
                const what = fields.length <= 3 ? fields.join(", ") : reasons.size > 1 ? fields.length + " settings" : ""

                result.push(indent + escape(what)
                            + (reason.length > 0 ? " <font color=\"" + dim + "\">" + (what.length > 0 ? "– " : "") + "<i>" + escape(reason) + "</i></font>" : "") + "<br>")
            }
        }

        result.push(gap, "<font color=\"" + theme.accent + "\"><b>💡 Recommended</b></font><br>", escape(advice))

        return result.join("")
    }

    // Settings of a saved profile which can not be set on this hardware now (checked by the daemon without loading)
    function incompatibleOf(name) {
        const profile = list.find(saved => saved.name === name)

        return profile !== undefined ? profile.incompatible : []
    }

    // The same check as a load of the profile now: the hardware, the BIOS or the power source (on the battery)
    function incompatibleTip(items) {
        const charger = items.some(item => item.includes("charger") || item.includes("power adapter"))
        const other   = items.some(item => !item.includes("charger") && !item.includes("power adapter"))

        return settingsTip(items, "⚠ Not settable now",
                           (charger && !other ? "These settings need the full power adapter."
                            : charger ? "Some settings need the full power adapter, the others are not supported by the hardware or the BIOS now."
                            : "The hardware or the BIOS changed since the profile was saved.") + " The rest of the profile is applied.",
                           charger && !other ? "Connect the full power adapter to apply the whole profile."
                           : charger ? "Connect the full power adapter; for the rest save the profile again (✎, then Save) to keep only what this hardware supports now."
                           : "Save the profile again (✎, then Save) to keep only what this hardware supports now.")
    }

    // The commands of the user changed (Set, Save, Delete: AppSettings.changed): the chips of the cards again
    property int commandsRevision: 0

    Connections {
        target: appSettings

        function onChanged() { page.commandsRevision++ }
        function onAgentRunningChanged() { page.commandsRevision++ }
    }

    // Chip of the command of the user (not a part of the profile of the daemon: another user has his own), grayed
    // while the agent does not run
    // What a profile which keeps its settings sets back (Profiles.Profile.keep, the same as the daemon: KEPT_SETTINGS)
    readonly property string keptText: "Changes by other programs of the CPU governor, the CPU power state (energy performance "
                                       + "preference, turbo), the CPU frequency limits and the voltage offsets are set back to the profile while it is active "
                                       + "(not the power limits and the fans, which the firmware sets with the power mode, not your own "
                                       + "changes). A program which changes them again and again leaves the profile."

    // Chip of a profile which keeps its settings
    function keepChips(profile) {
        return profile.keep === true ? [{ text: "🔒 Keeps its settings", own: false, dim: false, details: page.keptText }] : []
    }

    function commandChips(name, revision) {
        const command = appSettings.profileCommand(name).trim()

        if (command.length === 0)
            return []

        return [{ text: "▶ My command", own: true, dim: !appSettings.agentRunning,
                  details: "Run in my session after loading (by the agent):\n" + command
                           + "\n\nYour command, kept in your settings, not in the profile of the daemon."
                           + (appSettings.agentRunning ? "" : "\n\n⚠ The agent is not running, the command does not run.") }]
    }

    function automationBadges(name) {
        if (!automationOn)
            return []

        const badges = []

        if (automationProfile("on_ac") === name)
            badges.push("⚡ On the adapter")
        if (automationProfile("on_usb_c") === name)
            badges.push("🔌 On USB-C")
        if (automationProfile("on_battery") === name)
            badges.push("🔋 On the battery")
        if (automationProfile("on_low_battery") === name)
            badges.push("🪫 At " + lowBatteryPercent + " %")

        for (const rule of appRules)
            if (rule.profile === name)
                badges.push(appKinds[rule.kind].icon + " " + (rule.kind === 0 ? (rule.process.length > 0 ? rule.process : "application") : appKinds[rule.kind].short))

        return badges
    }

    // Rules of the applications (Automation.apps, the order is the priority): kind (AppRule.Kind), process, profile
    readonly property var appKinds: [
        { icon: "📄", short: "application",  text: "Application by name" },
        { icon: "🎮", short: "Steam game",   text: "Any Steam game" },
        { icon: "🍷", short: "Wine / Proton", text: "Any Wine / Proton application" },
        { icon: "⚡", short: "GameMode game", text: "Any game with GameMode" }
    ]

    readonly property var appRules: {
        const rules = []

        for (let i = 0; i < automation.count("apps", automation.revision); ++i)
            rules.push({ kind:    Number(automation.value("apps[" + i + "].kind", automation.revision) ?? 0),
                         process: String(automation.value("apps[" + i + "].process", automation.revision) ?? ""),
                         profile: String(automation.value("apps[" + i + "].profile", automation.revision) ?? "") })

        return rules
    }

    // The whole list to the daemon (replace_apps): adding, removing and moving a rule
    function sendApps(rules) {
        const values = { "replace_apps": true }

        for (let i = 0; i < rules.length; ++i) {
            values["apps[" + i + "].kind"]    = rules[i].kind
            values["apps[" + i + "].process"] = rules[i].process
            values["apps[" + i + "].profile"] = rules[i].profile
        }

        automation.applyValues(values)
    }

    function changeApp(index, changes) {
        const rules = appRules.map(rule => Object.assign({}, rule))

        Object.assign(rules[index], changes)
        sendApps(rules)
    }

    function moveApp(index, offset) {
        const rules = appRules.slice()
        const rule  = rules.splice(index, 1)[0]

        rules.splice(index + offset, 0, rule)
        sendApps(rules)
    }

    function removeApp(index) {
        const rules = appRules.slice()

        rules.splice(index, 1)
        sendApps(rules)
    }

    function addApp(kind, process) {
        sendApps(appRules.concat([{ kind: kind, process: process, profile: "" }]))
    }

    DataSource { id: cpuOptions;   dataType: "CPU_OPTIONS" }
    DataSource { id: cpuFrequency; dataType: "CPU_FREQUENCY" }
    DataSource { id: igpu;         dataType: "IGPU_FREQUENCY" }
    DataSource { id: nvml;         dataType: "NVIDIA_NWML" }
    DataSource { id: gpuPm;        dataType: "GPU_RUNTIME_PM" }
    DataSource { id: aspm;         dataType: "PCIE_ASPM" }
    DataSource { id: gpuSwitch;    dataType: "OTHER_GPU_SWITCH" }
    DataSource { id: other;        dataType: "OTHER" }

    /*
     * Built-in presets: values per data source in displayed units, "@max" / "@min" = limit of the field, "@<path>" = value
     * of another field of the source (iGPU: the most efficient frequency); a field the hardware does not have or a value
     * it does not offer is skipped. defaults: every field with default_value, threads: these fields of every thread
     * (cpu_online enabled, the others by default_value) (Defaults); when: a condition of the change.
     * Power limits, the fan curve and the voltage offsets are not touched (except Defaults).
     */
    readonly property var presets: [
        { name: "Battery Saver", color: "#3fb950", description: "The longest time on the battery: quiet mode, no turbo, power saving CPU, GPU and PCIe.",
          chips: ["Quiet mode", "EPP power", "No turbo", "iGPU efficient", "dGPU power down", "PCIe ASPM"],
          changes: [
              { source: powerProfile, values: { "current_value": 1 } },
              { source: pstate,       values: { "energy_performance_preference": "power", "no_turbo": true } },
              { source: amdPstate,    values: { "energy_performance_preference": "power", "boost": false } },
              { source: igpu,         values: { "max_freq": "@efficient_freq" } },
              { source: gpuPm,        values: { "auto_suspend": true } },
              { source: aspm,         values: { "policy": "powersave" } } ] },
        { name: "Quiet", color: "#55aaff", description: "Low noise for the office and the evening: quiet mode, power saving preference, turbo kept.",
          chips: ["Quiet mode", "EPP balance_power", "Turbo", "dGPU power down"],
          changes: [
              { source: powerProfile, values: { "current_value": 1 } },
              { source: pstate,       values: { "energy_performance_preference": "balance_power", "no_turbo": false } },
              { source: amdPstate,    values: { "energy_performance_preference": "balance_power", "boost": true } },
              { source: gpuPm,        values: { "auto_suspend": true } } ] },
        { name: "Balanced", color: "#919191", description: "Everyday use: balanced mode and the default balance of the processor.",
          chips: ["Balanced mode", "EPP balance_performance", "Turbo"],
          changes: [
              { source: powerProfile, values: { "current_value": 2 } },
              { source: pstate,       values: { "energy_performance_preference": "balance_performance", "no_turbo": false } },
              { source: amdPstate,    values: { "energy_performance_preference": "balance_performance", "boost": true } } ] },
        { name: "Performance", color: "#ff4d4d", description: "The most power for work: performance mode, the fastest response, the whole frequency range.",
          chips: ["Performance mode", "EPP performance", "Turbo", "Uncore max", "iGPU max"],
          changes: [
              { source: powerProfile, values: { "current_value": 3 } },
              { source: pstate,       values: { "energy_performance_preference": "performance", "no_turbo": false } },
              { source: amdPstate,    values: { "energy_performance_preference": "performance", "boost": true } },
              { source: uncore,       values: { "max_freq": "@max" } },
              { source: igpu,         values: { "max_freq": "@max" } } ] },
        { name: "Gaming", color: "#aa55ff", description: "Performance with the GPU Working Mode Dedicated: the discrete GPU drives the display (G-Sync, lower latency), after a restart.",
          chips: ["Performance mode", "EPP performance", "Turbo", "Uncore max", "Dedicated GPU (restart)"],
          changes: [
              { source: powerProfile, values: { "current_value": 3 } },
              { source: pstate,       values: { "energy_performance_preference": "performance", "no_turbo": false } },
              { source: amdPstate,    values: { "energy_performance_preference": "performance", "boost": true } },
              { source: uncore,       values: { "max_freq": "@max" } },
              { source: gpuSwitch,    values: { "current": 3 } } ] },
        { name: "Defaults", color: theme.disabledText, description: "Everything back to the defaults: balanced mode, CPU, GPU, voltage offsets and device settings, all threads enabled.",
          chips: ["Balanced mode", "All defaults", "SMT", "All threads"],
          changes: [
              { source: powerProfile, values: { "current_value": 2 } },
              { source: pstate,       defaults: true },
              { source: amdPstate,    defaults: true },
              { source: uncore,       defaults: true },
              { source: tcc,          defaults: true },
              { source: msr,          defaults: true },
              { source: igpu,         defaults: true },
              { source: nvml,         defaults: true },
              { source: gpuPm,        defaults: true },
              { source: aspm,         defaults: true },
              { source: other,        defaults: true },
              // SMT on first (its default): the kernel enables the sibling threads, then all threads can be enabled
              { source: cpuSmt,       values: { "control": "on" },
                when: () => cpuSmt.count("settable_controls", cpuSmt.revision) > 0 },   // not on a CPU without SMT
              { source: cpuOptions,   threads: ["cpu_online", "governor"] },
              { source: cpuFrequency, threads: ["scaling_min_freq", "scaling_max_freq"] } ] }
    ]

    // Value of a preset for a field: limits and references resolved, undefined = not set (the hardware does not offer it)
    function presetValue(source, path, value) {
        const field = source.field(path, source.revision)

        if (field === null || !field.visible || field.readonly)
            return undefined

        if (typeof value === "string" && value.startsWith("@")) {
            const reference = value.slice(1)
            value = reference === "max" ? field.max
                  : reference === "min" ? field.min
                  : source.field(reference, source.revision) !== null ? source.field(reference, source.revision).value : undefined

            if (value === undefined || value === 0)
                return undefined
        }

        const choices = field.choices

        if (choices.length > 0 && !choices.some(choice => choice.value === value))
            return undefined

        return value
    }

    // Values of a change of a preset for its data source
    function presetValues(change) {
        const source = change.source
        const values = {}

        if (change.defaults) {
            for (const path of source.fieldPaths) {
                const field = source.field(path, source.revision)

                if (field !== null && field.visible && !field.readonly && field.defaultValue !== undefined)
                    values[path] = field.defaultValue
            }
        } else if (change.threads) {
            // All threads enabled (CPU0 can not be switched off), the defaults of the enabled ones (governor, limits)
            for (let cpu = 0; cpu < source.count("cpus", source.revision); ++cpu) {
                for (const name of change.threads) {
                    const path  = "cpus[" + cpu + "]." + name
                    const field = source.field(path, source.revision)

                    if (name === "cpu_online") {
                        if (cpu > 0 && field !== null && field.visible)
                            values[path] = true
                    } else if (field !== null && field.visible && !field.readonly && field.defaultValue !== undefined) {
                        values[path] = field.defaultValue
                    }
                }
            }
        } else {
            for (const path in change.values) {
                const value = presetValue(source, path, change.values[path])

                if (value !== undefined)
                    values[path] = value
            }
        }

        return values
    }

    function applyPreset(preset) {
        const restart = preset.changes.some(change => change.source === gpuSwitch && gpuSwitch.available
                                            && presetValues(change)["current"] !== undefined
                                            && gpuSwitch.value("current", gpuSwitch.revision) !== presetValues(change)["current"])

        confirm.ask("Apply Preset", "Apply the preset '" + preset.name + "'? " + preset.description
                    + (restart ? "\n\nThe GPU mode changes after a restart of the system." : ""), "Apply", false, () => {
            const skipped = []

            for (const change of preset.changes) {
                const source = change.source

                if (!source.available || (change.when !== undefined && !change.when()))
                    continue

                const values = presetValues(change)

                // A power mode which needs the full power adapter is not set without it
                if (source === powerProfile && values["current_value"] !== undefined
                    && source.repeatedValues("ac_required_profiles", source.revision).includes(values["current_value"])) {
                    delete values["current_value"]
                    skipped.push("the power mode needs the full power adapter")
                }

                if (Object.keys(values).length > 0)
                    source.applyValues(values)
            }

            notifications.notify("Profiles", "Preset '" + preset.name + "' applied"
                                 + (skipped.length > 0 ? " in part\n" + skipped.map(reason => "- " + reason).join("\n") : ""),
                                 skipped.length > 0 ? "warning" : "success")
            profiles.reloadAllSources()
        })
    }

    function savedText(savedAt) {
        return savedAt > 0 ? "Saved " + Qt.formatDateTime(new Date(savedAt * 1000), "d MMM yyyy, hh:mm") : ""
    }

    readonly property string enteredName: nameField.text.trim()
    readonly property bool   nameExists: list.some(profile => profile.name === enteredName)

    // Command to the daemon (in a worker thread, the GUI does not wait), the result in the notifications; then(): done
    function command(action, name, description, done, then, keep) {
        const failed = () => notifications.notify("Profiles", "Profile '" + name + "': " + (profiles.lastError.length > 0 ? profiles.lastError : "the daemon did not accept the command"))
        const values = { "action": action, "name": name, "description": description }

        // SAVE: keep its settings
        if (keep !== undefined)
            values["keep"] = keep

        const sent = profiles.sendCommand(values, ok => {
            if (!ok) {
                failed()
                return
            }

            notifications.notify("Profiles", done, "success")

            if (then !== undefined)
                then()
        })

        if (!sent)
            failed()
    }

    function save() {
        const name = enteredName, description = descriptionField.text.trim(), commandText = commandField.text, keep = keepBox.checked
        const run = () => {
            command("SAVE", name, description, "Profile '" + name + "' saved", () => {
                appSettings.setProfileCommand(name, commandText)

                // The form not changed meanwhile: emptied for the next profile
                if (nameField.text.trim() === name) {
                    nameField.text = ""
                    descriptionField.text = ""
                    commandField.text = ""
                    keepBox.checked = false
                }
            }, keep)
        }

        if (nameExists)
            confirm.ask("Overwrite Profile", "Profile '" + name + "' already exists. Overwrite it with the current configuration?",
                        "Overwrite", true, run)
        else
            run()
    }

    // Profile loaded by the user: told when the list comes back whether all its settings were applied
    property string loadedProfile: ""

    function load(name) {
        confirm.ask("Load Profile", "Apply profile '" + name + "'? All its saved settings are applied to the hardware.", "Load", false, () => {
            const failed = () => notifications.notify("Profiles", "Profile '" + name + "' not loaded: " + (profiles.lastError.length > 0 ? profiles.lastError : "the daemon did not accept the command"))

            // The response of the daemon is the list already: told after the data read again
            const sent = profiles.sendCommand({ "action": "LOAD", "name": name, "description": "" }, ok => {
                if (ok) {
                    loadedProfile = name
                    profiles.reloadAllSources()
                } else {
                    failed()
                }
            })

            if (!sent)
                failed()
        })
    }

    Connections {
        target: profiles

        function onMessageChanged() {
            // The list of the daemon: the commands of the profiles which do not exist any more removed
            if (profiles.available && profiles.revision >= 0)
                appSettings.pruneProfileCommands(page.list.map(profile => profile.name))

            if (page.loadedProfile.length === 0)
                return

            const profile = page.list.find(item => item.name === page.loadedProfile)
            const skipped = profile !== undefined ? profile.skipped.length : 0

            notifications.notify("Profiles", skipped === 0 ? "Profile '" + page.loadedProfile + "' applied"
                                 : "Profile '" + page.loadedProfile + "' applied in part: " + skipped + (skipped === 1 ? " setting" : " settings")
                                   + " not applied now\nThe warning on the card of the profile lists them.",
                                 skipped === 0 ? "success" : "warning")
            page.loadedProfile = ""
        }
    }

    function remove(name) {
        confirm.ask("Delete Profile", "Delete profile '" + name + "'? This cannot be undone.", "Delete", true, () => {
            // The daemon removes the profile from the rules of the automatic switching too
            command("DELETE", name, "", "Profile '" + name + "' deleted", () => {
                automation.reload()
                appSettings.setProfileCommand(name, "")   // the command of the user goes with it
            })
        })
    }

    function edit(profile) {
        nameField.text = profile.name
        descriptionField.text = profile.description
        commandField.text = appSettings.profileCommand(profile.name)
        keepBox.checked = profile.keep === true
        nameField.forceActiveFocus()
    }

    // New profile from the current configuration (or overwrite / new description of an existing one): a grid of the
    // labels, the fields (they end at one edge) and the buttons next to them (the same width in both rows), at most
    // formWidth wide on a wide page
    readonly property int formWidth: 1200
    readonly property int formButtonWidth: 92

    Section {
        title: "Save Current Configuration"
        source: profiles

        GridLayout {
            Layout.fillWidth: true
            Layout.maximumWidth: page.formWidth
            columns: 3
            columnSpacing: 8
            rowSpacing: 8

            Label {
                Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                text: "Name"
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                ThemedTextField {
                    id: nameField

                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    placeholderText: "e.g. Gaming, Silent, Battery"
                    maximumLength: 64
                    onAccepted: if (page.enteredName.length > 0) page.save()

                    // Name of an existing profile: its description and command (not lost by overwriting)
                    onTextChanged: {
                        const profile = page.list.find(item => item.name === text.trim())
                        if (profile !== undefined && descriptionField.text.length === 0)
                            descriptionField.text = profile.description
                        if (profile !== undefined && commandField.text.length === 0)
                            commandField.text = appSettings.profileCommand(profile.name)
                        if (profile !== undefined)
                            keepBox.checked = profile.keep === true
                    }
                }

                Label {
                    Layout.leftMargin: 8
                    text: "Description"
                }

                ThemedTextField {
                    id: descriptionField

                    Layout.fillWidth: true
                    Layout.preferredWidth: 2
                    placeholderText: "Optional"
                    maximumLength: 200
                    onAccepted: if (page.enteredName.length > 0) page.save()
                }
            }

            RowLayout {
                spacing: 8

                // Always shown (enabled with a text): the buttons do not move
                ThemedButton {
                    Layout.preferredWidth: page.formButtonWidth
                    text: "Clear"
                    enabled: nameField.text.length > 0 || descriptionField.text.length > 0 || commandField.text.length > 0
                    onClicked: {
                        nameField.text = ""
                        descriptionField.text = ""
                        commandField.text = ""
                        keepBox.checked = false
                    }
                }

                ThemedButton {
                    id: saveButton

                    Layout.preferredWidth: page.formButtonWidth
                    primary: enabled
                    text: page.nameExists ? "Overwrite" : "Save"
                    enabled: page.enteredName.length > 0 && profiles.available
                    onClicked: page.save()

                    ThemedToolTip {
                        visible: saveButton.hovered
                        delay: 500
                        text: "Saves the current settings of the hardware: power profile, power limits, fan curve, CPU and GPU settings.\nThe daemon applies the profiles, they work without this application too."
                    }
                }
            }

            // A command of the user after the profile is loaded (the agent runs it in the session, e.g. the refresh rate
            // of the display); kept by the GUI in the settings of the user, not in the profile of the daemon. Set changes
            // only the command of the named profile (the saved settings stay), Save sets it with the profile.
            Label {
                id: commandLabel

                Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                text: "Command"

                HoverHandler {
                    id: commandHover
                }

                ThemedToolTip {
                    visible: commandHover.hovered
                    delay: 500
                    text: "Run in my session after the profile is loaded (by the automation, this page, D-Bus or the command line tool), also once after the login for the active profile. "
                          + "It runs as you by /bin/sh -c; LEGION_PROFILE and LEGION_REASON tell the profile and why. Kept in your settings, not in the profile of the daemon.\n\n"
                          + "Examples, the refresh rate of the display:\n"
                          + "KDE: kscreen-doctor output.eDP-1.mode.2560x1600@60\n"
                          + "Hyprland: hyprctl keyword monitor eDP-1,2560x1600@60,auto,1\n"
                          + "GNOME: gnome-randr modify eDP-1 --rate 60 (an extra tool)"
                }
            }

            ThemedTextField {
                id: commandField

                Layout.fillWidth: true
                placeholderText: "Optional, run in my session after loading, e.g. kscreen-doctor output.eDP-1.mode.2560x1600@60"
                maximumLength: 1000
            }

            RowLayout {
                spacing: 8

                // Only for a saved profile (a new one gets its command with Save)
                ThemedButton {
                    Layout.preferredWidth: page.formButtonWidth
                    text: "Set"
                    enabled: page.nameExists && commandField.text.trim() !== appSettings.profileCommand(page.enteredName).trim()
                    onClicked: {
                        appSettings.setProfileCommand(page.enteredName, commandField.text)
                        notifications.notify("Profiles", commandField.text.trim().length > 0 ? "Command of '" + page.enteredName + "' set"
                                                                                              : "Command of '" + page.enteredName + "' removed", "success")
                    }

                    ThemedToolTip {
                        visible: parent.hovered
                        delay: 500
                        text: "Sets only the command of the named saved profile, its saved settings stay. An empty command removes it. A new profile gets its command with Save."
                    }
                }

                // Run by the agent: the same code and environment as after a load of the profile
                ThemedButton {
                    Layout.preferredWidth: page.formButtonWidth
                    text: "Run now"
                    enabled: commandField.text.trim().length > 0 && appSettings.agentRunning
                    onClicked: appSettings.runProfileCommand(page.enteredName, commandField.text)

                    ThemedToolTip {
                        visible: parent.hovered
                        delay: 500
                        text: "The agent runs the command now, the same as after a load of the profile; a failure is a desktop notification."
                    }
                }
            }
        }

        Connections {
            target: appSettings

            function onProfileCommandStarted(profile, error) {
                notifications.notify("Profiles", error.length === 0 ? "Command started by the agent" : "Command not started: " + error,
                                     error.length === 0 ? "success" : "warning")
            }
        }

        // Keep its settings (Profiles.Profile.keep, off by default): off, the warning that other programs may change it
        ColumnLayout {
            Layout.fillWidth: true
            Layout.maximumWidth: page.formWidth
            spacing: 2

            ThemedCheckBox {
                id: keepBox

                text: "Keep its settings"

                ThemedToolTip {
                    visible: parent.hovered
                    delay: 500
                    text: page.keptText
                }
            }

            Label {
                Layout.fillWidth: true
                Layout.leftMargin: 28
                text: keepBox.checked
                      ? page.keptText
                      : "⚠ Other programs (e.g. power-profiles-daemon, tuned, TLP) may change the settings of this profile without you "
                        + "noticing (e.g. the energy performance preference): the profile is then left. Check CPU Power → Power "
                        + "Configuration, or keep its settings."
                color: keepBox.checked ? theme.disabledText : theme.modified
                wrapMode: Text.Wrap
                font.pixelSize: theme.fontPixelSize - 1
            }
        }

        // The agent runs the commands: not running, they do not run
        Label {
            Layout.fillWidth: true
            visible: commandField.text.trim().length > 0 && !appSettings.agentRunning
            text: "⚠ The agent is not running" + (appSettings.desktopNotifications ? "" : " (switched off: Settings, desktop notifications)")
                  + ": the commands do not run after a profile is loaded."
            color: theme.modified
            wrapMode: Text.Wrap
        }

        // Existing name: the profile is overwritten
        Label {
            Layout.fillWidth: true
            visible: page.nameExists
            text: "⚠ A profile with this name exists, it will be overwritten."
            color: theme.modified
            wrapMode: Text.Wrap
        }
    }

    // Automatic switching: a saved profile for the full power adapter, USB-C power, the battery and the low battery,
    // applied by the daemon; all rules shown always (they can be set in any state), the one which applies now marked
    Section {
        title: "Automatic Switching"
        source: automation
        visible: automation.available

        RowLayout {
            Layout.fillWidth: true

            Label {
                Layout.fillWidth: true
                text: "Load a saved profile when the power source changes. The daemon does it also without this application and when the notebook starts; a profile you load yourself stays until the next change."
                color: theme.disabledText
                wrapMode: Text.Wrap
            }

            ThemedSwitch {
                checked: page.automationOn
                onToggled: {
                    automation.applyValues({ "enabled": checked })
                    checked = Qt.binding(() => page.automationOn)
                }
            }
        }

        GridLayout {
            Layout.fillWidth: true
            enabled: page.automationOn
            columns: 3
            columnSpacing: 12
            rowSpacing: 6

            Label {
                text: "⚡ On the power adapter" + page.nowMark("ac")

                HoverHandler {
                    id: acRuleHover
                }

                ThemedToolTip {
                    visible: acRuleHover.hovered
                    delay: 500
                    text: "The full power adapter: the firmware allows Performance, Extreme and Custom. A low wattage adapter uses the battery rules (the firmware runs in the battery mode then)."
                }
            }
            RuleCombo { rule: "on_ac"; emptyText: "— nothing —"; source: automation; names: page.list.map(profile => profile.name) }
            IncompatibleMark { Layout.fillWidth: true; items: page.incompatibleOf(String(automation.value("on_ac", automation.revision) ?? "")); tip: page.incompatibleTip(items) }

            // USB-C power without the full adapter: the firmware runs in the battery mode, so a profile usable on the battery
            Label {
                text: "🔌 On USB-C power" + page.nowMark("usb_c") + (page.hasUsbC ? "" : "  (no USB-C power found)")
                color: page.hasUsbC ? theme.text : theme.disabledText

                HoverHandler {
                    id: usbCRuleHover
                }

                ThemedToolTip {
                    visible: usbCRuleHover.hovered
                    delay: 500
                    text: "A USB-C charger, dock or monitor with USB-C power, without the full power adapter. The firmware runs in the battery mode then (the performance is limited, no Performance, Extreme or Custom), so only the profiles usable on the battery. Without a profile the battery rules apply."
                          + (page.hasUsbC ? "" : "\n\nThis notebook does not report USB-C power now (no USB-C power port found), the rule may never apply.")
                }
            }
            RuleCombo { rule: "on_usb_c"; emptyText: "— the battery rules —"; source: automation; names: page.batteryNames; allNames: page.list.map(profile => profile.name) }
            IncompatibleMark { Layout.fillWidth: true; items: page.incompatibleOf(String(automation.value("on_usb_c", automation.revision) ?? "")); tip: page.incompatibleTip(items) }

            Label {
                text: "🔋 On the battery" + page.nowMark("battery")

                HoverHandler {
                    id: batteryRuleHover
                }

                ThemedToolTip {
                    visible: batteryRuleHover.hovered
                    delay: 500
                    text: "On the battery and on a low wattage adapter (the firmware runs in the battery mode); also on USB-C power without its own profile."
                }
            }
            RuleCombo { rule: "on_battery"; emptyText: "— nothing —"; source: automation; names: page.batteryNames; allNames: page.list.map(profile => profile.name) }
            IncompatibleMark { Layout.fillWidth: true; items: page.incompatibleOf(String(automation.value("on_battery", automation.revision) ?? "")); tip: page.incompatibleTip(items) }

            RowLayout {
                Label { text: "🪫 Battery at or below" }

                ThemedSpinBox {
                    from: 5
                    to: 50
                    stepSize: 5
                    editable: true
                    value: page.lowBatteryPercent
                    onValueModified: automation.applyValues({ "low_battery_percent": value })

                    ThemedToolTip {
                        visible: parent.hovered
                        delay: 500
                        text: "Level of the low battery, 5 - 50 %. The rule works only with its own profile, without it the battery profile stays. It applies on the battery and, while the battery discharges, on USB-C power and a low wattage adapter, never on the full power adapter; it takes precedence over the applications."
                    }
                }

                Label { text: "%" + page.nowMark("low_battery") }
            }
            RuleCombo { rule: "on_low_battery"; emptyText: "— nothing —"; source: automation; names: page.batteryNames; allNames: page.list.map(profile => profile.name) }
            IncompatibleMark { Layout.fillWidth: true; items: page.incompatibleOf(String(automation.value("on_low_battery", automation.revision) ?? "")); tip: page.incompatibleTip(items) }
        }

        // Rules of the applications: they take precedence over the power source, not over the low battery
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 10
            enabled: page.automationOn

            Label {
                text: "Applications"
                font.bold: true
            }

            Label {
                Layout.fillWidth: true
                text: "take precedence over the power source while they run (not over the low battery); afterwards the power rule (or the state before) applies again"
                color: theme.disabledText
                font.pixelSize: theme.fontPixelSize - 1
                elide: Text.ElideRight
            }
        }

        Repeater {
            model: page.appRules

            delegate: RowLayout {
                id: appRow

                required property var modelData
                required property int index

                Layout.fillWidth: true
                enabled: page.automationOn
                spacing: 6

                ToolButton {
                    text: "▲"
                    enabled: appRow.index > 0
                    palette.buttonText: theme.text
                    onClicked: page.moveApp(appRow.index, -1)
                }

                ToolButton {
                    text: "▼"
                    enabled: appRow.index < page.appRules.length - 1
                    palette.buttonText: theme.text
                    onClicked: page.moveApp(appRow.index, 1)
                }

                Label {
                    Layout.preferredWidth: 28
                    text: page.appKinds[appRow.modelData.kind].icon
                    font.pixelSize: theme.fontPixelSize + 2
                }

                // The name of the application, or the kind of the rule
                ThemedTextField {
                    Layout.preferredWidth: 260
                    visible: appRow.modelData.kind === 0
                    text: appRow.modelData.process
                    placeholderText: "Executable name, * allowed (cs2, *.exe)"
                    onEditingFinished: if (text.trim() !== appRow.modelData.process) page.changeApp(appRow.index, { process: text.trim() })
                }

                Label {
                    Layout.preferredWidth: 260
                    visible: appRow.modelData.kind !== 0
                    text: page.appKinds[appRow.modelData.kind].text
                }

                ThemedComboBox {
                    id: appProfile

                    readonly property var names: page.list.map(profile => profile.name)

                    implicitWidth: 220
                    model: names
                    currentIndex: names.indexOf(appRow.modelData.profile)
                    displayText: appRow.modelData.profile.length === 0 ? "— choose a profile —"
                               : names.includes(appRow.modelData.profile) ? appRow.modelData.profile
                               : appRow.modelData.profile + " (missing)"
                    onModelChanged: currentIndex = Qt.binding(() => appProfile.names.indexOf(appRow.modelData.profile))
                    onActivated: index => page.changeApp(appRow.index, { profile: textAt(index) })

                    ThemedToolTip {
                        visible: parent.hovered
                        delay: 500
                        text: "A profile with the Performance, Extreme or Custom mode is used only on the charger, on the battery the power rule applies."
                    }
                }

                IncompatibleMark {
                    items: page.incompatibleOf(appRow.modelData.profile)
                    tip: page.incompatibleTip(items)
                }

                ToolButton {
                    text: "✕"
                    palette.buttonText: theme.text
                    onClicked: page.removeApp(appRow.index)
                }

                Item {
                    Layout.fillWidth: true
                }
            }
        }

        // Adding a rule: a kind, or a running application (its name)
        ThemedComboBox {
            id: addRule

            readonly property var kinds: page.appKinds.slice(1).map(kind => kind.icon + " " + kind.text).concat([page.appKinds[0].icon + " Application by name…"])
            readonly property var running: (automation.repeatedValues("running", automation.revision))

            implicitWidth: 320
            enabled: page.automationOn
            model: kinds.concat(running.map(name => "▶ " + name))
            currentIndex: -1
            displayText: "+ Add a rule (a kind or a running application)"
            onActivated: index => {
                if (index < 3)
                    page.addApp(index + 1, "")
                else if (index === 3)
                    page.addApp(0, "")
                else
                    page.addApp(0, running[index - kinds.length])

                currentIndex = -1
            }
            // The running applications at the moment the list is opened
            onActiveFocusChanged: if (activeFocus) automation.reload()
        }

        // Profiles of the battery rules which need the charger
        Repeater {
            model: page.automationOn ? ["on_usb_c", "on_battery", "on_low_battery"].map(rule => page.batteryWarning(rule)).filter(text => text.length > 0) : []

            delegate: Label {
                required property string modelData

                Layout.fillWidth: true
                text: modelData
                color: theme.modified
                wrapMode: Text.Wrap
            }
        }

        Label {
            Layout.fillWidth: true
            visible: page.list.length === 0
            text: "Save a profile first (a preset can be saved as a profile after loading it)."
            color: theme.modified
            wrapMode: Text.Wrap
        }

        Label {
            Layout.fillWidth: true
            visible: page.list.length > page.batteryNames.length
            text: "On the battery only profiles with the Quiet or Balanced mode are offered: Performance, Extreme and Custom need the charger."
            color: theme.disabledText
            font.pixelSize: theme.fontPixelSize - 1
            wrapMode: Text.Wrap
        }
    }

    // Profile of a rule of the automatic switching: the saved profiles, a missing (deleted) one is shown as missing.
    // Inline component: no access to the ids of the file, the data source and the names are given.
    component RuleCombo: ThemedComboBox {
        id: ruleCombo

        required property string     rule
        required property string     emptyText
        required property DataSource source
        required property var        names
        property var                 allNames: names   // all saved profiles: a profile not offered is "needs the charger", not "missing"

        readonly property string profile: String(source.value(rule, source.revision) ?? "")

        // Index in the model ([emptyText] + names) from the names (tracked, find() is not): the rule stays shown when
        // the list of the profiles changes (a profile saved or deleted)
        readonly property int profileIndex: profile.length > 0 ? names.indexOf(profile) + 1 : 0

        implicitWidth: 260
        model: [emptyText].concat(names)
        currentIndex: profileIndex
        displayText: profile.length === 0 ? emptyText
                   : names.includes(profile) ? profile
                   : profile + (allNames.includes(profile) ? " (needs the charger)" : " (missing)")

        // A new model resets the current index of the combo box: the binding again
        onModelChanged: currentIndex = Qt.binding(() => ruleCombo.profileIndex)

        onActivated: index => {
            const values = {}
            values[rule] = index === 0 ? "" : textAt(index)
            source.applyValues(values)
            currentIndex = Qt.binding(() => ruleCombo.profileIndex)
        }
    }

    // Warning by a rule: its profile has settings which can not be set on this hardware now, the list in the tooltip
    component IncompatibleMark: Label {
        id: mark

        property var    items: []
        property string tip: ""

        // Always visible: a hidden item would move the next cells of the grid of the rules
        text: items.length > 0 ? "⚠" : ""
        color: theme.modified

        HoverHandler {
            id: markHover

            enabled: mark.items.length > 0
        }

        ThemedToolTip {
            visible: markHover.hovered
            delay: 300
            text: mark.tip
            styled: true
            maxWidth: 480
        }
    }

    // Built-in presets as cards (applied at once, not editable)
    Section {
        Layout.alignment: Qt.AlignTop
        title: "Presets"
        source: profiles

        Label {
            Layout.fillWidth: true
            text: "Typical settings of the power mode, the CPU and the GPU. Only what the hardware supports is set; power limits, the fan curve and the voltage offsets stay as they are. Save the result as your own profile to tune it."
            color: theme.disabledText
            wrapMode: Text.Wrap
        }

        CardFlow {
            Layout.fillWidth: true

            Repeater {
                model: page.presets

                delegate: ProfileCard {
                    required property var modelData


                    name: modelData.name
                    description: modelData.description
                    chips: modelData.chips
                    accent: modelData.color
                    editable: false
                    onLoadClicked: page.applyPreset(modelData)
                }
            }
        }
    }

    // Saved profiles as cards
    Section {
        Layout.alignment: Qt.AlignTop
        title: "Saved Profiles (" + page.list.length + ")"
        source: profiles

        // No profiles yet
        ColumnLayout {
            Layout.fillWidth: true
            Layout.topMargin: 24
            Layout.bottomMargin: 24
            visible: page.list.length === 0
            spacing: 6

            Label {
                Layout.alignment: Qt.AlignHCenter
                text: "No saved profiles"
                font.bold: true
                font.pixelSize: theme.fontPixelSize + 2
                color: theme.text
            }

            Label {
                Layout.alignment: Qt.AlignHCenter
                text: "Set the hardware as you like it and save it above."
                color: theme.disabledText
            }
        }

        CardFlow {
            Layout.fillWidth: true
            visible: page.list.length > 0

            Repeater {
                model: page.list

                delegate: ProfileCard {
                    required property var modelData


                    name: modelData.name
                    description: modelData.description
                    saved: page.savedText(modelData.savedAt)
                    badges: page.automationBadges(modelData.name)
                    skipped: modelData.skipped
                    incompatible: modelData.incompatible
                    incompatibleTip: page.incompatibleTip(modelData.incompatible)
                    skippedTip: page.settingsTip(modelData.skipped, "⚠ Partly applied at the last load",
                                                 "These settings could not be set at that moment (e.g. on the battery or with some threads switched off). The rest of the profile was applied.",
                                                 "Load the profile again when the condition is gone, or save it again (✎, then Save) to keep the current settings.")
                    chips: page.keepChips(modelData).concat(page.contentChips(modelData.contents, modelData.saved)).concat(page.commandChips(modelData.name, page.commandsRevision))
                    accent: theme.accent
                    onLoadClicked: page.load(modelData.name)
                    onEditClicked: page.edit(modelData)
                    onRemoveClicked: page.remove(modelData.name)
                }
            }
        }
    }

    // Cards of the same width next to each other from the left (not stretched over a wide page), wrapped when they do
    // not fit, all of the height of the highest one
    component CardFlow: Flow {
        id: flow

        readonly property int  cardWidth: 340
        readonly property real cardHeight: {
            let height = 0

            for (const child of children)
                if (child.isProfileCard === true)
                    height = Math.max(height, child.implicitHeight)

            return height
        }

        spacing: 10
    }

    // Card of a profile or a preset: stripe and initial in the accent color, name, description, time of the save,
    // chips (contents or changes), Edit / Delete on hover (editable), Load as the main action
    component ProfileCard: Rectangle {
        id: card

        property string name
        property string description
        property string saved: ""
        property var    chips: []
        property color  accent
        property bool   editable: true
        property var    badges: []        // rules of the automatic switching which load the profile
        property var    skipped: []       // settings not applied at the last load (not settable now)
        property var    incompatible: []  // settings which can not be set on this hardware now (checked without loading)
        property string incompatibleTip: ""
        property string skippedTip: ""

        readonly property bool isProfileCard: true

        // Size given by the CardFlow
        width: parent !== null && parent.cardWidth !== undefined ? parent.cardWidth : 340
        height: parent !== null && parent.cardHeight !== undefined ? parent.cardHeight : implicitHeight

        signal loadClicked()
        signal editClicked()
        signal removeClicked()

        implicitHeight: cardLayout.implicitHeight + 24
        radius: theme.radius
        color: theme.listItemBackground
        border.width: 1
        border.color: cardHover.hovered ? card.accent : theme.listItemBorder

        HoverHandler {
            id: cardHover
        }

        Rectangle {
            x: 0
            y: card.radius / 2
            width: 4
            height: card.height - card.radius
            radius: 2
            color: card.accent
        }

        ColumnLayout {
            id: cardLayout

            anchors.fill: parent
            anchors.margins: 12
            anchors.leftMargin: 16
            spacing: 8

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                // Initial of the profile
                Rectangle {
                    Layout.alignment: Qt.AlignTop
                    implicitWidth: 36
                    implicitHeight: 36
                    radius: 18
                    color: card.accent

                    Label {
                        anchors.centerIn: parent
                        text: card.name.charAt(0).toUpperCase()
                        font.bold: true
                        font.pixelSize: theme.fontPixelSize + 4
                        color: "white"
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Label {
                        Layout.fillWidth: true
                        text: card.name
                        font.bold: true
                        font.pixelSize: theme.fontPixelSize + 2
                        color: theme.listText
                        elide: Text.ElideRight
                    }

                    Label {
                        Layout.fillWidth: true
                        text: card.description.length > 0 ? card.description : "No description"
                        font.italic: card.description.length === 0
                        color: theme.listText
                        opacity: 0.75
                        wrapMode: Text.Wrap
                        maximumLineCount: 3
                        elide: Text.ElideRight
                    }
                }

                // Edit and Delete, shown over the card
                Row {
                    Layout.alignment: Qt.AlignTop
                    visible: card.editable
                    opacity: cardHover.hovered ? 1 : 0

                    ToolButton {
                        id: editButton

                        text: "✎"
                        font.pixelSize: theme.fontPixelSize + 2
                        palette.buttonText: theme.listText
                        onClicked: card.editClicked()

                        ThemedToolTip {
                            visible: editButton.hovered
                            delay: 500
                            text: "Into the form: save the current configuration under this name or change the description"
                        }
                    }

                    ToolButton {
                        id: deleteButton

                        text: "✕"
                        font.pixelSize: theme.fontPixelSize + 2
                        palette.buttonText: theme.listText
                        onClicked: card.removeClicked()

                        ThemedToolTip {
                            visible: deleteButton.hovered
                            delay: 500
                            text: "Delete the profile"
                        }
                    }
                }
            }

            // Settings which can not be set on this hardware now (checked by the daemon without loading): the hardware
            // changed since the save (no NVIDIA GPU, BIOS settings, ...)
            Label {
                Layout.fillWidth: true
                visible: card.incompatible.length > 0
                text: "⚠ Not fully compatible: " + card.incompatible.length + " settings can not be set now"
                color: theme.modified
                font.pixelSize: theme.fontPixelSize - 1
                wrapMode: Text.Wrap

                HoverHandler {
                    id: incompatibleHover
                }

                ThemedToolTip {
                    visible: incompatibleHover.hovered
                    delay: 300
                    text: card.incompatibleTip
                    styled: true
                    maxWidth: 480
                }
            }

            // Settings not applied at the last load (a CPU offline, ...), not shown with the check above (it tells more)
            Label {
                id: skippedLabel

                Layout.fillWidth: true
                visible: card.skipped.length > 0 && card.incompatible.length === 0
                text: "⚠ Partly applied: " + card.skipped.length + " settings not settable now"
                color: theme.modified
                font.pixelSize: theme.fontPixelSize - 1
                wrapMode: Text.Wrap

                HoverHandler {
                    id: skippedHover
                }

                ThemedToolTip {
                    visible: skippedHover.hovered
                    delay: 300
                    text: card.skippedTip
                    styled: true
                    maxWidth: 480
                }
            }

            // Rules of the automatic switching
            Flow {
                Layout.fillWidth: true
                visible: card.badges.length > 0
                spacing: 4

                Repeater {
                    model: card.badges

                    delegate: Rectangle {
                        required property string modelData

                        implicitWidth: badgeText.implicitWidth + 14
                        implicitHeight: badgeText.implicitHeight + 6
                        radius: height / 2
                        color: card.accent

                        Label {
                            id: badgeText

                            anchors.centerIn: parent
                            text: parent.modelData
                            font.pixelSize: theme.fontPixelSize - 2
                            font.bold: true
                            color: "white"
                        }
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                visible: text.length > 0
                text: card.saved
                color: theme.listText
                opacity: 0.6
                font.pixelSize: theme.fontPixelSize - 1
            }

            Flow {
                Layout.fillWidth: true
                visible: card.chips.length > 0
                spacing: 4

                Repeater {
                    model: card.chips

                    // A chip is a text (presets) or { text, details } (saved profiles: the saved values in the tool tip); the
                    // command of the user (own) in a color of its own, grayed (dim) while the agent does not run
                    delegate: Rectangle {
                        id: chip

                        required property var modelData

                        readonly property string text:    typeof modelData === "string" ? modelData : modelData.text
                        readonly property string details: typeof modelData === "string" ? "" : modelData.details
                        readonly property bool   own:     typeof modelData !== "string" && modelData.own === true
                        readonly property color  tint:    own ? "#58a6ff" : card.accent

                        implicitWidth: chipText.implicitWidth + 14
                        implicitHeight: chipText.implicitHeight + 6
                        radius: height / 2
                        opacity: typeof modelData !== "string" && modelData.dim === true ? 0.5 : 1
                        color: Qt.rgba(chip.tint.r, chip.tint.g, chip.tint.b, 0.14)
                        border.width: 1
                        border.color: Qt.rgba(chip.tint.r, chip.tint.g, chip.tint.b, 0.45)

                        HoverHandler {
                            id: chipHover

                            enabled: chip.details.length > 0
                        }

                        ThemedToolTip {
                            visible: chipHover.hovered
                            delay: 400
                            maxWidth: 520
                            text: chip.details
                        }

                        Label {
                            id: chipText

                            anchors.centerIn: parent
                            text: chip.text
                            font.pixelSize: theme.fontPixelSize - 2
                            color: theme.listText
                        }
                    }
                }
            }

            Item {
                Layout.fillHeight: true
            }

            RowLayout {
                Layout.fillWidth: true

                Item {
                    Layout.fillWidth: true
                }

                ThemedButton {
                    primary: true
                    text: "Load"
                    onClicked: card.loadClicked()
                }
            }
        }
    }

    ConfirmDialog {
        id: confirm
    }

    // Bottom right over the page
    Notifications {
        id: notifications

        parent: page
        z: 100
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.rightMargin: 24
        anchors.bottomMargin: 24
        width: 380
        height: parent.height / 2
    }
}
