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
        title: "GPU Control"
        source: DataSource {
            id: gpuSwitch

            dataType: "OTHER_GPU_SWITCH"
            autoApply: true
        }

        Field { source: gpuSwitch; path: "current"; radioColumns: 1; labelVisible: false }

        // The dGPU switched off in the BIOS (GPU Working Mode: Integrated): only dGPU only is offered
        Label {
            Layout.fillWidth: true
            Layout.topMargin: 4
            visible: gpuSwitch.value("dgpu_disabled", gpuSwitch.revision) === true
            wrapMode: Text.Wrap
            color: theme.disabledText
            text: "ⓘ The discrete GPU is switched off in the BIOS (GPU Working Mode: Integrated), it is not in the system. "
                + "Hybrid, Auto and iGPU only have no effect then; dGPU only can be selected (after a restart), "
                + "the hybrid modes come back through the BIOS setup (F2)."
        }

        // The mode set waits for a restart of the system (restart_required of the daemon): the banner at once, the
        // restart after a confirmation
        Rectangle {
            id: restartBanner

            property string error: ""

            Layout.fillWidth: true
            Layout.topMargin: 6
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
    }

    ConfirmDialog {
        id: restartConfirm
    }
}
