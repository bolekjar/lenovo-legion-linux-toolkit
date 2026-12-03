// SPDX-License-Identifier: GPL-2.0
// Page of the generic GUI (toolbar page "Profiles"): named snapshots of the hardware configuration, saved and applied
// by the daemon (PROFILES, ProfileCommand SAVE / LOAD / DELETE). Save form in one row at the top, the saved profiles as
// cards under it, the newest first (time of the save, modules in the profile; Load, Edit = into the form, Delete).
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
                          contents: profiles.repeatedValues("profiles[" + i + "].contents", profiles.revision) })

        return result.sort((a, b) => b.savedAt - a.savedAt || a.name.localeCompare(b.name))
    }

    // Settings groups of the daemon modules -> labels of the contents, in the order of the pages
    readonly property var contentLabels: [
        ["PowerProfile", "Power profile"], ["CPUPower", "CPU power"], ["GPUPower", "GPU power"], ["FanCurve", "Fan curve"],
        ["FanOption", "Fan"], ["CPUOptions", "CPU threads"], ["CPUSMT", "SMT"], ["CPUFrequency", "CPU frequency"],
        ["CPUPState", "P-State"], ["CPUAmdPState", "AMD P-State"], ["CPUUncore", "Uncore"], ["CPUTcc", "TCC offset"],
        ["IntelMSRData", "CPU voltage"], ["NvidiaNvml", "NVIDIA GPU"], ["IGPUFrequency", "iGPU"], ["PCIeASPM", "PCIe ASPM"],
        ["Other", "Device"], ["RGB4Zone", "Keyboard"], ["PowerStatistics", "Statistics"]
    ]

    function contentsText(groups) {
        const known = contentLabels.filter(entry => groups.includes(entry[0])).map(entry => entry[1])
        const other = groups.filter(group => !contentLabels.some(entry => entry[0] === group))

        return known.concat(other)
    }

    // Data of the presets (other data types than the profiles of the daemon)
    DataSource { id: powerProfile; dataType: "POWER_PROFILE" }
    DataSource { id: pstate;       dataType: "CPU_PSTATE" }
    DataSource { id: amdPstate;    dataType: "CPU_AMD_PSTATE" }
    DataSource { id: uncore;       dataType: "CPU_UNCORE" }
    DataSource { id: tcc;          dataType: "CPU_TCC" }
    DataSource { id: msr;          dataType: "CPU_INTEL_MSR" }
    DataSource { id: cpuSmt;       dataType: "CPU_SMT" }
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

                // A power mode which needs the charger is not set on the battery
                if (source === powerProfile && values["current_value"] !== undefined
                    && source.repeatedValues("ac_required_profiles", source.revision).includes(values["current_value"])) {
                    delete values["current_value"]
                    skipped.push("the power mode needs the charger")
                }

                if (Object.keys(values).length > 0)
                    source.applyValues(values)
            }

            notifications.notify("Profiles", "Preset '" + preset.name + "' applied"
                                 + (skipped.length > 0 ? " (" + skipped.join(", ") + ")" : ""), "info")
            profiles.reloadAllSources()
        })
    }

    function savedText(savedAt) {
        return savedAt > 0 ? "Saved " + Qt.formatDateTime(new Date(savedAt * 1000), "d MMM yyyy, hh:mm") : ""
    }

    readonly property string enteredName: nameField.text.trim()
    readonly property bool   nameExists: list.some(profile => profile.name === enteredName)

    // Command to the daemon, the result in the notifications; true when done
    function command(action, name, description, done) {
        if (!profiles.sendCommand({ "action": action, "name": name, "description": description })) {
            notifications.notify("Profile '" + name + "'", profiles.lastError.length > 0 ? profiles.lastError : "The daemon did not accept the command")
            return false
        }

        notifications.notify("Profiles", done, "info")
        return true
    }

    function save() {
        const name = enteredName, description = descriptionField.text.trim()
        const run = () => {
            if (command("SAVE", name, description, "Profile '" + name + "' saved")) {
                nameField.text = ""
                descriptionField.text = ""
            }
        }

        if (nameExists)
            confirm.ask("Overwrite Profile", "Profile '" + name + "' already exists. Overwrite it with the current configuration?",
                        "Overwrite", true, run)
        else
            run()
    }

    function load(name) {
        confirm.ask("Load Profile", "Apply profile '" + name + "'? All its saved settings are applied to the hardware.", "Load", false, () => {
            if (command("LOAD", name, "", "Profile '" + name + "' applied"))
                profiles.reloadAllSources()
        })
    }

    function remove(name) {
        confirm.ask("Delete Profile", "Delete profile '" + name + "'? This cannot be undone.", "Delete", true, () => {
            command("DELETE", name, "", "Profile '" + name + "' deleted")
        })
    }

    function edit(profile) {
        nameField.text = profile.name
        descriptionField.text = profile.description
        nameField.forceActiveFocus()
    }

    // New profile from the current configuration (or overwrite / new description of an existing one) in one row
    Section {
        title: "Save Current Configuration"
        source: profiles

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Label {
                text: "Name"
            }

            ThemedTextField {
                id: nameField

                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.maximumWidth: 260
                placeholderText: "e.g. Gaming, Silent, Battery"
                maximumLength: 64
                onAccepted: if (page.enteredName.length > 0) page.save()

                // Name of an existing profile: its description (not lost by overwriting)
                onTextChanged: {
                    const profile = page.list.find(item => item.name === text.trim())
                    if (profile !== undefined && descriptionField.text.length === 0)
                        descriptionField.text = profile.description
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
                Layout.maximumWidth: 480
                placeholderText: "Optional"
                maximumLength: 200
                onAccepted: if (page.enteredName.length > 0) page.save()
            }

            // The fields keep their width on a wide page, the buttons stay next to them
            Item {
                Layout.fillWidth: true
                Layout.preferredWidth: 0
            }

            ThemedButton {
                text: "Clear"
                visible: nameField.text.length > 0 || descriptionField.text.length > 0
                onClicked: {
                    nameField.text = ""
                    descriptionField.text = ""
                }
            }

            ThemedButton {
                id: saveButton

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

        // Existing name: the profile is overwritten
        Label {
            Layout.fillWidth: true
            visible: page.nameExists
            text: "⚠ A profile with this name exists, it will be overwritten."
            color: theme.modified
            wrapMode: Text.Wrap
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
                    chips: page.contentsText(modelData.contents)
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

                    delegate: Rectangle {
                        required property string modelData

                        implicitWidth: chipText.implicitWidth + 14
                        implicitHeight: chipText.implicitHeight + 6
                        radius: height / 2
                        color: Qt.rgba(card.accent.r, card.accent.g, card.accent.b, 0.14)
                        border.width: 1
                        border.color: Qt.rgba(card.accent.r, card.accent.g, card.accent.b, 0.45)

                        Label {
                            id: chipText

                            anchors.centerIn: parent
                            text: parent.modelData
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
