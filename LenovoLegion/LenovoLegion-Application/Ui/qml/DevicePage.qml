// SPDX-License-Identifier: GPL-2.0
// Page of the generic GUI (Lenovo driver): input devices and GPU mode, the same data as OtherControl of the widget pages (UiDesign.md)
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import LenovoLegion.Ui 1.0

SettingsPage {
    id: page

    title: "Device"

    // Groups next to each other on a wide page
    columnWidth: 540

    // The GPU mode set waits for a restart of the system (restart_required of the daemon): the banner at once at the
    // top of the page over its whole width (the groups next to each other keep their height), the restart after a
    // confirmation
    Rectangle {
        id: restartBanner

        property string error: ""

        Layout.fillWidth: true
        Layout.columnSpan: parent.columns
        visible: gpuSwitch.value("restart_required", gpuSwitch.revision) === true
        implicitHeight: bannerLayout.implicitHeight + 20
        radius: theme.radius
        color: Qt.rgba(theme.modified.r, theme.modified.g, theme.modified.b, 0.12)
        border.width: 1
        border.color: theme.modified

        ColumnLayout {
            id: bannerLayout

            anchors.fill: parent
            anchors.margins: 10
            spacing: 8

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Label {
                    Layout.alignment: Qt.AlignTop
                    text: "⚠"
                    font.pixelSize: theme.fontPixelSize + 6
                    color: theme.modified
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Label {
                        Layout.fillWidth: true
                        text: "Restart required"
                        font.bold: true
                        color: theme.text
                    }

                    Label {
                        Layout.fillWidth: true
                        text: "The new GPU mode takes effect only after a restart of the system, until then the current mode stays active. The firmware may dim the display until the restart (the brightness keys do not change it). Save your work in other applications first."
                        color: theme.text
                        wrapMode: Text.Wrap
                    }

                    Label {
                        Layout.fillWidth: true
                        visible: restartBanner.error.length > 0
                        text: "The restart failed: " + restartBanner.error
                        color: "#e5534b"
                        wrapMode: Text.Wrap
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true

                Item {
                    Layout.fillWidth: true
                }

                ThemedButton {
                    primary: true
                    text: "Restart Now"
                    onClicked: restartConfirm.ask("Restart the System",
                                                  "Restart the system now to switch the GPU mode? Unsaved work in other applications is lost.",
                                                  "Restart", true, () => {
                        restartBanner.error = ""
                        appState.restartSystem()
                    })
                }
            }
        }

        Connections {
            target: appState

            function onRestartFailed(error) {
                restartBanner.error = error
            }
        }
    }

    // Selected fields, written immediately
    Section {
        title: "Hardware Control"
        source: DataSource {
            id: other

            dataType: "OTHER"
            autoApply: true
        }

        Field { source: other; path: "touch_pad.current" }
        Field { source: other; path: "win_key.current" }
        // ACPI device VPC2004 (hidden by supported_from when the model or the driver does not provide them)
        Field { source: other; path: "fn_lock.current" }
        Field { source: other; path: "camera_power.current" }
        // Legion WMI other mode (hidden when the firmware does not provide it)
        Field { source: other; path: "over_drive.current" }
        // Lights of the firmware (hidden when the firmware does not control them, e.g. the lights by USB)
        Field { source: other; path: "logo_light.current" }
        Field { source: other; path: "ports_light.current" }
        Field { source: other; path: "keyboard_backlight.current" }
    }

    // Turning the notebook on (Legion WMI other mode, the firmware keeps the settings)
    Section {
        title: "Power On"
        source: other
        visible: other.value("instant_boot_ac.supported", other.revision) === true
                 || other.value("instant_boot_usb_pd.supported", other.revision) === true
                 || other.value("flip_to_start.supported", other.revision) === true

        Field { source: other; path: "instant_boot_ac.current" }
        Field { source: other; path: "instant_boot_usb_pd.current" }
        Field { source: other; path: "flip_to_start.current" }
    }

    // Charging of the battery and of the USB devices (ACPI device VPC2004)
    Section {
        title: "Charging"
        source: other
        visible: other.value("conservation_mode.supported", other.revision) === true
                 || other.value("rapid_charge.supported", other.revision) === true
                 || other.value("usb_charging.supported", other.revision) === true

        Field { source: other; path: "conservation_mode.current" }
        Field { source: other; path: "rapid_charge.current" }
        Field { source: other; path: "usb_charging.current" }
    }

    // Radio buttons below each other with the tool tips of the modes, the same as OtherControl
    Section {
        id: gpuControl

        title: "GPU Control"
        source: DataSource {
            id: gpuSwitch

            dataType: "OTHER_GPU_SWITCH"
            autoApply: true
        }

        // The GPU mode the same as GPU Working Mode of the BIOS (GpuSwitchValue.current):
        //  - Dynamic (G-Sync off, Hybrid): the iGPU drives the display, its modes Default / Auto / iGPU only (the iGPU
        //    mode of the firmware, set at once) shown only then,
        //  - Dedicated (G-Sync on, dGPU only): set from the application, after a restart,
        //  - Integrated (the dGPU switched off in the BIOS): read only, shown only when it is set, Dedicated can be set.
        readonly property int  mode:      gpuSwitch.value("current", gpuSwitch.revision) ?? -1
        readonly property var  settable:  gpuSwitch.repeatedValues("settable_modes", gpuSwitch.revision)
        readonly property bool supported: gpuSwitch.value("supported", gpuSwitch.revision) === true
        readonly property bool dynamic:   mode === 0 || mode === 1 || mode === 2
        readonly property bool released:  gpuSwitch.value("dgpu_released", gpuSwitch.revision) === true
        readonly property bool notBack:   gpuSwitch.value("dgpu_not_back", gpuSwitch.revision) === true
        readonly property bool biosIntegrated: mode === 4

        function setMode(value) {
            const field = gpuSwitch.field("current", gpuSwitch.revision)

            if (field !== null && value !== mode)
                field.value = value
        }

        GridLayout {
            id: gpuModes

            Layout.fillWidth: true
            visible: gpuControl.supported
            columns: 2
            columnSpacing: 16
            rowSpacing: 4

            readonly property Item section: gpuControl

            Label {
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: 6
                text: "GPU Working Mode"
                font.bold: true
            }

            ColumnLayout {
                spacing: 0

                ThemedRadioButton {
                    visible: !gpuModes.section.biosIntegrated
                    text: "Dynamic – both GPUs, the integrated one drives the display"
                    checked: gpuModes.section.dynamic
                    enabled: gpuModes.section.settable.includes(0)
                    onClicked: {
                        if (!gpuModes.section.dynamic)
                            gpuModes.section.setMode(0)
                        // The click replaced the binding: the state of the daemon again
                        checked = Qt.binding(() => gpuModes.section.dynamic)
                    }

                    ThemedToolTip {
                        visible: parent.hovered
                        delay: 500
                        text: "The display is connected to the integrated GPU, the discrete GPU renders on demand (games, PRIME offload). How the discrete GPU is used is set below. Takes effect after a restart when switching from Dedicated."
                    }
                }

                ThemedRadioButton {
                    text: "Dedicated – the discrete GPU only (G-Sync)"
                    checked: gpuModes.section.mode === 3
                    enabled: gpuModes.section.settable.includes(3)
                    onClicked: {
                        gpuModes.section.setMode(3)
                        checked = Qt.binding(() => gpuModes.section.mode === 3)
                    }

                    ThemedToolTip {
                        visible: parent.hovered
                        delay: 500
                        text: "The display is connected to the discrete GPU through the MUX: G-Sync, the lowest latency, the highest power. Takes effect after a restart of the system."
                    }
                }

                // Integrated of the BIOS: shown only when it is set, not settable from the application
                ThemedRadioButton {
                    visible: gpuModes.section.biosIntegrated
                    text: "Integrated – the integrated GPU only (set in the BIOS)"
                    checked: gpuModes.section.biosIntegrated
                    enabled: false
                }

                Label {
                    Layout.leftMargin: 28
                    text: gpuModes.section.biosIntegrated ? "The discrete GPU is switched off in the BIOS. Dedicated takes effect after a restart, Dynamic is set back in the BIOS setup (F2)."
                                                          : "A change of the working mode takes effect after a restart."
                    color: theme.disabledText
                    font.pixelSize: theme.fontPixelSize - 1
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
            }

            // Modes of Dynamic: the iGPU mode of the firmware, only in Dynamic
            Label {
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: 6
                visible: gpuModes.section.dynamic
                text: "Dynamic Mode"
                font.bold: true
            }

            ColumnLayout {
                visible: gpuModes.section.dynamic
                spacing: 0

                Repeater {
                    model: [
                        { value: 0, text: "Default – the discrete GPU used on demand",
                          tooltip: "The discrete GPU is powered down when no application uses it and wakes up for games and other applications which need it." },
                        { value: 2, text: "Auto – the discrete GPU off on the battery",
                          tooltip: "On the battery the discrete GPU is switched off: the daemon removes it from the system as soon as no program holds it, the charger brings it back. On the charger it is used on demand, but it stays powered also when no application uses it (the firmware would remove a powered down GPU when the charger is disconnected, which the NVIDIA driver blocks); Default powers it down when idle." },
                        { value: 1, text: "iGPU – the discrete GPU off",
                          tooltip: "The discrete GPU is switched off: the daemon removes it from the system as soon as no program holds it, at the latest at the next start of the system (before the graphical session opens it). Applications use the integrated GPU only; Default or Auto brings it back at once. Disconnect the displays from the outputs of the discrete GPU (HDMI, on many notebooks also USB-C / DisplayPort) before switching back to Default: the firmware does not switch the discrete GPU on in Default while a display is connected there." }
                    ]

                    delegate: ThemedRadioButton {
                        required property var modelData

                        text: modelData.text
                        checked: gpuModes.section.mode === modelData.value
                        enabled: gpuModes.section.settable.includes(modelData.value)
                        onClicked: {
                            gpuModes.section.setMode(modelData.value)
                            checked = Qt.binding(() => gpuModes.section.mode === modelData.value)
                        }

                        ThemedToolTip {
                            visible: parent.hovered
                            delay: 500
                            text: parent.modelData.tooltip
                        }
                    }
                }

                Label {
                    Layout.leftMargin: 28
                    text: "Set at once, no restart."
                    color: theme.disabledText
                    font.pixelSize: theme.fontPixelSize - 1
                }
            }
        }

        // The discrete GPU came back (Default / Auto after iGPU only) after the graphical session started: Xwayland opens the
        // GPUs at its start only, games on the discrete GPU show a white window; log in again (and restart Steam). Only
        // while the dGPU is used (not released: Auto on the battery and iGPU only release it, the holders card then)
        Rectangle {
            id: sessionWithoutDgpu

            readonly property real plugged: Number(gpuSwitch.value("dgpu_plugged_time", gpuSwitch.revision) ?? 0)

            Layout.fillWidth: true
            Layout.topMargin: 8
            visible: gpuControl.supported && (gpuControl.mode === 0 || gpuControl.mode === 2) && !gpuControl.released
                     && plugged > 0 && appState.sessionStarted > 0 && appState.sessionStarted < plugged
            implicitHeight: sessionColumn.implicitHeight + 24
            radius: theme.radius
            color: theme.base
            border.width: 1
            border.color: "#ffb347"

            ColumnLayout {
                id: sessionColumn

                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 12
                spacing: 6

                Label {
                    Layout.fillWidth: true
                    text: "⚠ Log out and log in again to use the discrete GPU"
                    font.bold: true
                    color: "#ffb347"
                    wrapMode: Text.Wrap
                }

                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: "The discrete GPU came back after the graphical session started. The session (Xwayland, the "
                        + "compositor) uses only the GPUs it found at its start: games on the discrete GPU show a white or "
                        + "black window. Log out and log in again, and restart Steam (it found only the integrated GPU too)."
                }
            }
        }

        // The discrete GPU did not come back to the PCI bus although it is expected there (dgpu_not_back: Default, Auto on
        // the charger; the daemon scanned the bus again): the firmware does not switch it on in Default while a display is
        // connected to an output wired to the discrete GPU (HDMI, often also USB-C / DisplayPort); disconnected, the
        // firmware brings it back at once
        Rectangle {
            id: dgpuNotBack

            Layout.fillWidth: true
            Layout.topMargin: 8
            visible: gpuControl.supported && gpuControl.notBack
            implicitHeight: notBackColumn.implicitHeight + 24
            radius: theme.radius
            color: theme.base
            border.width: 1
            border.color: "#ffb347"

            ColumnLayout {
                id: notBackColumn

                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 12
                spacing: 6

                Label {
                    Layout.fillWidth: true
                    text: "⚠ The discrete GPU did not come back"
                    font.bold: true
                    color: "#ffb347"
                    wrapMode: Text.Wrap
                }

                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: "If a display is connected to an output of the discrete GPU (HDMI, on many notebooks also "
                        + "USB-C / DisplayPort), disconnect it: the firmware does not switch the discrete GPU on in Default "
                        + "while a display is connected there (also not after a restart). Once it is disconnected the GPU "
                        + "comes back at once; then connect the display again."
                }
            }
        }

        // The released discrete GPU still in the system (iGPU only, Auto on the battery: dgpu_released of the daemon, not
        // the name of the mode): the daemon removes it when nothing uses it, the processes which hold it (the daemon
        // itself releases NVML and stops the NVIDIA services); a compositor holds it while it runs: how to keep it on
        // the integrated GPU
        Instantiator {
            id: holdersSource

            active: page.visible && gpuControl.released
            delegate: DataSource {
                dataType: "GPU_RUNTIME_PM"
                request: ({ "processes": true })
                interval: 3000
            }
        }

        // Folded to one line (the title, who holds it): the groups next to each other keep their height; a click shows the
        // details
        Rectangle {
            id: holders

            property bool open: false

            readonly property var source: holdersSource.object
            readonly property bool present: source !== null && source.available && source.value("present", source.revision) === true
            readonly property var processes: present ? (source.data("processes", source.revision) ?? []) : []

            // The names, once each with the number of their processes
            readonly property var names: {
                const counts = {}

                for (const process of processes)
                    counts[process.name] = (counts[process.name] ?? 0) + 1

                return Object.keys(counts).sort().map(name => counts[name] > 1 ? name + " ×" + counts[name] : name)
            }

            readonly property var lowerNames: processes.map(process => String(process.name).toLowerCase())

            // The advice for the compositor which holds the discrete GPU
            readonly property string compositorAdvice: {
                const card = "the card of the integrated GPU (ls -l /dev/dri/by-path/)"

                if (lowerNames.includes("hyprland"))
                    return "Hyprland opens every GPU: set env = AQ_DRM_DEVICES," + card + " in hyprland.conf."
                if (lowerNames.includes("kwin_wayland"))
                    return "KWin opens every GPU: set KWIN_DRM_DEVICES=" + card + " in /etc/environment."
                if (["sway", "labwc", "wayfire", "river"].some(name => lowerNames.includes(name)))
                    return "The compositor (wlroots) opens every GPU: set WLR_DRM_DEVICES=" + card + "."
                return ""
            }

            Layout.fillWidth: true
            Layout.topMargin: 8
            visible: gpuControl.released && present
            implicitHeight: holdersColumn.implicitHeight + 24
            radius: theme.radius
            color: theme.base
            border.width: 1
            border.color: "#ffb347"

            ColumnLayout {
                id: holdersColumn

                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 12
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Label {
                        text: holders.open ? "▾" : "▸"
                        color: "#ffb347"
                        font.pixelSize: theme.fontPixelSize + 3
                    }

                    Label {
                        Layout.fillWidth: true
                        text: "⚠ The discrete GPU is still in the system" + (holders.names.length > 0 ? " – held by " + holders.names.join(", ") : "")
                        font.bold: true
                        color: "#ffb347"
                        elide: Text.ElideRight
                    }

                    HoverHandler { cursorShape: Qt.PointingHandCursor }

                    TapHandler {
                        onTapped: holders.open = !holders.open
                    }
                }

                Label {
                    Layout.fillWidth: true
                    visible: holders.open
                    wrapMode: Text.Wrap
                    text: holders.names.length > 0
                          ? "The daemon removes it from the system as soon as no program holds it, at the latest at the next start of the system in this mode (before the graphical session opens it). These programs hold it now:"
                          : "No program holds it now: the daemon removes it in a few seconds."
                }

                Flow {
                    Layout.fillWidth: true
                    visible: holders.open && holders.names.length > 0
                    spacing: 6

                    Repeater {
                        model: holders.names

                        delegate: Rectangle {
                            required property var modelData

                            implicitWidth: nameLabel.implicitWidth + 16
                            implicitHeight: nameLabel.implicitHeight + 6
                            radius: height / 2
                            color: theme.trackBackground
                            border.width: 1
                            border.color: theme.groupBorder

                            Label {
                                id: nameLabel

                                anchors.centerIn: parent
                                text: String(parent.modelData)
                                font.pixelSize: theme.fontPixelSize - 1
                            }
                        }
                    }
                }

                Label {
                    Layout.fillWidth: true
                    visible: holders.open && holders.compositorAdvice.length > 0
                    wrapMode: Text.Wrap
                    font.pixelSize: theme.fontPixelSize - 1
                    text: "→ A restart of the system is the simple way. Without it: " + holders.compositorAdvice + " The outputs of the discrete GPU (e.g. HDMI) then do not work."
                }

                Label {
                    Layout.fillWidth: true
                    visible: holders.open
                    wrapMode: Text.Wrap
                    font.pixelSize: theme.fontPixelSize - 1
                    color: theme.disabledText
                    text: "Close the other programs or start them on the integrated GPU; no program is closed by the daemon. It releases the GPU itself (NVML) and stops nvidia-powerd and nvidia-persistenced in this mode; the details are in GPU Details of the HW monitor."
                }
            }
        }
    }

    // Check of the configuration of the system for the discrete GPU (another GPU manager, the driver blacklisted, Vulkan
    // off, ...): the problems with their advice, the checks which are OK folded; read again every 10 s while shown
    Section {
        id: gpuConfigSection

        title: "GPU Configuration"
        hideWhenAbsent: true
        source: DataSource {
            id: gpuConfig

            dataType: "GPU_CONFIG"
            interval: page.visible ? 10000 : 0
        }

        readonly property var checks: gpuConfig.available ? (gpuConfig.data("checks", gpuConfig.revision) ?? []) : []
        readonly property var problems: checks.filter(check => (check.state ?? 0) > 0).sort((a, b) => (b.state ?? 0) - (a.state ?? 0))
        readonly property var passed: checks.filter(check => (check.state ?? 0) === 0)
        property bool showPassed: false

        readonly property var stateColors: ["#4fbf86", "#ffb347", "#ff5c5c"]

        // The problems the daemon can fix (the steps of the fix in check.fix)
        readonly property var fixable: problems.filter(check => (check.fix ?? []).length > 0)

        // Confirmation of the fixes: what they do step by step, then the command of the daemon
        function confirmFixes(checks) {
            const steps = []

            for (const check of checks)
                for (const step of check.fix)
                    steps.push("• " + step)

            fixConfirm.ask(checks.length === 1 ? "Fix: " + checks[0].title : "Fix " + checks.length + " problems",
                           "The daemon changes the configuration of the system:\n\n" + steps.join("\n"),
                           "Fix", true,
                           () => {
                               gpuConfig.sendCommand({ "apply_fixes": checks.map(check => check.id) })
                               gpuConfig.reload()
                           })
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: gpuConfigSection.problems.length > 0 ? theme.text : theme.disabledText
                text: gpuConfigSection.problems.length === 0
                      ? "✓ The configuration of the system is fine for the discrete GPU."
                      : gpuConfigSection.problems.length === 1 ? "1 problem of the configuration for the discrete GPU:"
                      : gpuConfigSection.problems.length + " problems of the configuration for the discrete GPU:"
            }

            ThemedButton {
                visible: gpuConfigSection.fixable.length > 1
                text: "Fix all (" + gpuConfigSection.fixable.length + ")…"
                onClicked: gpuConfigSection.confirmFixes(gpuConfigSection.fixable)
            }
        }

        // A problem: its state, title, the details (files and lines found) and the advice
        Repeater {
            model: gpuConfigSection.problems

            delegate: Rectangle {
                id: problem

                required property var modelData

                readonly property color stateColor: gpuConfigSection.stateColors[modelData.state ?? 1]

                Layout.fillWidth: true
                implicitHeight: problemColumn.implicitHeight + 20
                radius: theme.radius
                color: theme.base
                border.width: 1
                border.color: stateColor
                clip: true

                Rectangle {
                    width: 3
                    height: parent.height
                    color: problem.stateColor
                }

                ColumnLayout {
                    id: problemColumn

                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.leftMargin: 14
                    anchors.rightMargin: 10
                    anchors.topMargin: 10
                    spacing: 6

                    Label {
                        Layout.fillWidth: true
                        text: ((problem.modelData.state ?? 1) >= 2 ? "✖ " : "⚠ ") + (problem.modelData.title ?? "")
                        font.bold: true
                        color: problem.stateColor
                        wrapMode: Text.Wrap
                    }

                    // The explanation and below it the files and lines found (after the first line break)
                    Label {
                        readonly property string detail: String(problem.modelData.detail ?? "")

                        Layout.fillWidth: true
                        text: detail.split("\n")[0]
                        wrapMode: Text.Wrap
                        font.pixelSize: theme.fontPixelSize - 1
                    }

                    Rectangle {
                        readonly property var found: String(problem.modelData.detail ?? "").split("\n").slice(1)

                        Layout.fillWidth: true
                        visible: found.length > 0
                        implicitHeight: foundText.implicitHeight + 10
                        radius: 4
                        color: theme.trackBackground

                        TextEdit {
                            id: foundText

                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.margins: 8
                            readOnly: true
                            selectByMouse: true
                            wrapMode: TextEdit.WrapAnywhere
                            text: parent.found.join("\n")
                            font.family: "monospace"
                            font.pixelSize: theme.fontPixelSize - 2
                            color: theme.text
                            selectionColor: theme.accent
                            selectedTextColor: theme.accentText
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        visible: text.length > 0
                        text: problem.modelData.advice ? "→ " + problem.modelData.advice : ""
                        wrapMode: Text.Wrap
                        font.pixelSize: theme.fontPixelSize - 1
                        color: theme.disabledText
                    }

                    // The fix of the daemon: its steps shown in the confirmation
                    ThemedButton {
                        visible: (problem.modelData.fix ?? []).length > 0
                        text: "Fix…"
                        onClicked: gpuConfigSection.confirmFixes([problem.modelData])

                        ThemedToolTip {
                            visible: parent.hovered
                            delay: 500
                            text: (problem.modelData.fix ?? []).join("\n")
                        }
                    }
                }
            }
        }

        // The checks which are OK, folded
        Label {
            visible: gpuConfigSection.passed.length > 0
            text: (gpuConfigSection.showPassed ? "▾ " : "▸ ") + gpuConfigSection.passed.length + " checks OK"
            color: passedHover.hovered ? theme.accent : theme.disabledText
            font.pixelSize: theme.fontPixelSize - 1

            HoverHandler {
                id: passedHover

                cursorShape: Qt.PointingHandCursor
            }

            TapHandler {
                onTapped: gpuConfigSection.showPassed = !gpuConfigSection.showPassed
            }
        }

        Repeater {
            model: gpuConfigSection.showPassed ? gpuConfigSection.passed : []

            delegate: RowLayout {
                required property var modelData

                Layout.fillWidth: true
                spacing: 8

                Label {
                    Layout.alignment: Qt.AlignTop
                    text: "✓"
                    color: gpuConfigSection.stateColors[0]
                    font.bold: true
                }

                Label {
                    Layout.fillWidth: true
                    text: "<b>" + (modelData.title ?? "") + "</b> – " + (modelData.detail ?? "")
                    textFormat: Text.StyledText
                    wrapMode: Text.Wrap
                    font.pixelSize: theme.fontPixelSize - 1
                    color: theme.disabledText
                }
            }
        }
    }

    ConfirmDialog {
        id: fixConfirm
    }

    ConfirmDialog {
        id: restartConfirm
    }
}
