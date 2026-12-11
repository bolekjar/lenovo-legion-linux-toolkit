// SPDX-License-Identifier: GPL-2.0
// Page of the generic GUI (Lenovo driver): input devices and GPU mode, the same data as OtherControl of the widget pages (UiDesign.md)
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import LenovoLegion.Ui 1.0

SettingsPage {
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
                          tooltip: "On the charger the same as Default, on the battery the firmware switches the discrete GPU off." },
                        { value: 1, text: "iGPU – the discrete GPU off",
                          tooltip: "The firmware switches the discrete GPU off, applications use the integrated GPU only. On Linux the GPU stays in the system and sleeps (it is not ejected as on Windows)." }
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
    }

    ConfirmDialog {
        id: restartConfirm
    }
}
