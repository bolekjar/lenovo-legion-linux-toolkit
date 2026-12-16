// SPDX-License-Identifier: GPL-2.0
// About the application (replaces AboutWindow): logo, name, version; sections What it does (the features), Tested on
// (the notebooks: tested, should work, experimental), Support the project (PayPal in the browser) and License; links to
// the project and its issues
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: dialog

    readonly property string projectUrl: "https://github.com/bolekjar/lenovo-legion-linux-toolkit"

    // PayPal.me of the author: an amount in EUR is filled in by the link, without it the donor enters it
    readonly property string donateUrl: "https://paypal.me/JaroslavBolek"

    parent: Overlay.overlay
    x: parent !== null ? Math.round((parent.width - width) / 2) : 0
    y: parent !== null ? Math.round((parent.height - height) / 2) : 0
    width: Math.min(560, parent !== null ? parent.width - 40 : 560)
    padding: 24
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    Overlay.modal: Rectangle {
        color: Qt.rgba(0, 0, 0, 0.45)
    }

    background: Rectangle {
        radius: theme.radius
        color: theme.groupBackground
        border.width: theme.styled ? 2 : 1
        border.color: theme.accent
        clip: true

        // Accent light from the top
        Rectangle {
            anchors.fill: parent
            anchors.margins: parent.border.width
            radius: parent.radius
            gradient: Gradient {
                GradientStop { position: 0.0; color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.22) }
                GradientStop { position: 0.45; color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.0) }
            }
        }
    }

    contentItem: ColumnLayout {
        spacing: 12

        LegionLogo {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: 84
            Layout.preferredHeight: 84
        }

        Label {
            Layout.alignment: Qt.AlignHCenter
            text: "Lenovo Legion Linux Toolkit"
            font.bold: true
            font.pixelSize: theme.fontPixelSize + 9
            color: theme.text
        }

        // Version
        Rectangle {
            Layout.alignment: Qt.AlignHCenter
            implicitWidth: versionLabel.implicitWidth + 24
            implicitHeight: versionLabel.implicitHeight + 8
            radius: height / 2
            color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.14)
            border.width: 1
            border.color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.55)

            Label {
                id: versionLabel

                anchors.centerIn: parent
                text: "Version " + appState.version
                font.bold: true
                color: theme.text
            }
        }

        Label {
            Layout.fillWidth: true
            text: "Unofficial control application for Lenovo Legion notebooks on Linux"
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            color: theme.disabledText
        }

        // What the application does: the main features as chips
        Separator {}

        SectionTitle {
            text: "What it does"
        }

        Flow {
            Layout.fillWidth: true
            spacing: 6

            Repeater {
                model: ["Power profiles", "Power limits", "Fan curve", "CPU control", "CPU and GPU frequencies",
                        "Undervolt", "NVIDIA GPU", "RGB keyboard", "Power assistant", "HW monitoring", "Battery",
                        "Profiles"]

                delegate: Label {
                    required property string modelData

                    text: modelData
                    font.pixelSize: theme.fontPixelSize - 1
                    color: theme.text
                    padding: 3
                    leftPadding: 10
                    rightPadding: 10

                    background: Rectangle {
                        radius: height / 2
                        color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.10)
                        border.width: 1
                        border.color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.40)
                    }
                }
            }
        }

        // Notebooks: tested, should work, experimental
        Separator {}

        SectionTitle {
            text: "Tested on"
        }

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 12
            rowSpacing: 4

            Repeater {
                model: [
                    { name: "Legion Pro 7 Gen 10 (16IAX10H, Intel)",   state: "Tested",       color: "#3fb950" },
                    { name: "Legion Pro 7 Gen 9 (Intel)",              state: "Tested",       color: "#3fb950" },
                    { name: "Legion Slim 5 Gen 8 (16APH8, AMD)",       state: "Tested",       color: "#3fb950" },
                    { name: "Legion Pro 5 Gen 8 (16ARX8, AMD)",        state: "Tested",       color: "#3fb950" },
                    { name: "Legion 5 Gen 7 (15IAH7H, Intel, older firmware)", state: "Tested", color: "#3fb950" },
                    { name: "Legion 5 Gen 6 (15ACH6H, AMD, older firmware)", state: "Tested", color: "#3fb950" },
                    { name: "Other Legion notebooks of Gen 8 and newer", state: "Should work", color: "#58a6ff" },
                    { name: "Other Gen 6 and 7 notebooks with the older firmware", state: "Experimental", color: "#ffb347" }
                ]

                delegate: RowLayout {
                    required property var modelData

                    Layout.columnSpan: 2
                    Layout.fillWidth: true
                    spacing: 8

                    Rectangle {
                        Layout.alignment: Qt.AlignVCenter
                        implicitWidth: 8
                        implicitHeight: 8
                        radius: 4
                        color: modelData.color
                    }

                    Label {
                        Layout.fillWidth: true
                        text: modelData.name
                        color: theme.text
                        wrapMode: Text.Wrap
                    }

                    Label {
                        text: modelData.state
                        font.pixelSize: theme.fontPixelSize - 1
                        color: modelData.color
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            text: "Feedback from other notebooks is welcome – please attach the diagnostics (below) to an issue."
            font.pixelSize: theme.fontPixelSize - 1
            wrapMode: Text.Wrap
            color: theme.disabledText
        }

        // Export of the diagnostics for a bug report
        Separator {}

        SectionTitle {
            text: "Diagnostics"
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            ThemedButton {
                text: diagnostics.running ? "Exporting…" : "Export Diagnostics…"
                enabled: !diagnostics.running
                onClicked: diagnostics.exportArchive(firmwareTables.checked)

                ThemedToolTip {
                    visible: parent.hovered
                    delay: 500
                    text: "Export Diagnostics\nOne archive (.tar.gz) to attach to a bug report: the logs of the application and of the daemon, the settings and the profiles, the state of all settings, the data the kernel module read from the firmware, dmesg, the journal, the kernel modules, the PCI devices and the CPU frequencies.\n\nThe serial numbers, the UUID, the host name and the user name are replaced by ***."
                }
            }

            ThemedCheckBox {
                id: firmwareTables

                text: "Include firmware tables (ACPI, WMI)"
                enabled: !diagnostics.running

                ThemedToolTip {
                    visible: parent.hovered
                    delay: 500
                    text: "Firmware tables\nThe ACPI tables (DSDT, SSDT, …) and the descriptions of the WMI interfaces of the BIOS: they show how the firmware of the notebook works, needed for a new model or an older firmware. The tables with the Windows license (MSDM, SLIC) are never included."
                }
            }

            Item {
                Layout.fillWidth: true
            }
        }

        Label {
            Layout.fillWidth: true
            visible: diagnostics.status.length > 0
            text: diagnostics.status
            font.pixelSize: theme.fontPixelSize - 1
            wrapMode: Text.WrapAnywhere
            color: theme.disabledText

            HoverHandler {
                id: statusHover

                enabled: !diagnostics.running && diagnostics.status.startsWith("Saved")
                cursorShape: Qt.PointingHandCursor
            }

            TapHandler {
                enabled: statusHover.enabled
                onTapped: diagnostics.openFolder()
            }

            ThemedToolTip {
                visible: statusHover.hovered
                delay: 300
                text: "Open the folder"
            }
        }

        // Donations by PayPal in the browser (the application does not contact PayPal itself)
        Separator {}

        SectionTitle {
            text: "Support the project"
        }

        Label {
            Layout.fillWidth: true
            text: "The toolkit is developed in my free time. If it helps you, a small donation helps me to test new notebooks "
                + "and keep it going. Thank you!"
            wrapMode: Text.Wrap
            color: theme.text
        }

        // The amount: a preset (highlighted when it is the amount) or any amount in whole euros
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 8

            Repeater {
                model: [5, 10, 15, 20]

                delegate: ThemedButton {
                    required property int modelData

                    implicitWidth: 64
                    text: modelData + " €"
                    checked: donationAmount.value === modelData
                    onClicked: donationAmount.value = modelData
                }
            }

            Item {
                Layout.fillWidth: true
            }

            ThemedSpinBox {
                id: donationAmount

                implicitWidth: 110
                from: 1
                to: 1000
                value: 10
                editable: true
                textFromValue: (value, locale) => value + " €"
                valueFromText: (text, locale) => parseInt(text) || 1
            }
        }

        // One action: PayPal in the browser with the amount (PayPal.me fills it in, without it the field is not shown at
        // once; the application does not contact PayPal itself)
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Label {
                Layout.fillWidth: true
                text: "Donations are voluntary, the toolkit stays free (GPL-2.0)."
                font.pixelSize: theme.fontPixelSize - 1
                wrapMode: Text.Wrap
                color: theme.disabledText
            }

            ThemedButton {
                primary: true
                leftPadding: 16
                rightPadding: 16
                text: "Donate " + donationAmount.value + " € with PayPal"
                onClicked: Qt.openUrlExternally(dialog.donateUrl + "/" + donationAmount.value + "EUR")

                ThemedToolTip {
                    visible: parent.hovered
                    delay: 500
                    text: "Opens PayPal in the browser with the amount"
                }
            }
        }

        // License and the disclaimer
        Separator {}

        SectionTitle {
            text: "License"
        }

        Label {
            Layout.fillWidth: true
            text: "© Jaroslav Bolek · GPL-2.0 · This program comes with absolutely no warranty.\n"
                + "This project is not affiliated with Lenovo in any way."
            wrapMode: Text.Wrap
            color: theme.disabledText
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 8
            spacing: 8

            ThemedButton {
                text: "GitHub"
                onClicked: Qt.openUrlExternally(dialog.projectUrl)
            }

            ThemedButton {
                text: "Report a Bug"
                onClicked: Qt.openUrlExternally(dialog.projectUrl + "/issues")
            }

            Item {
                Layout.fillWidth: true
            }

            ThemedButton {
                text: "Close"
                onClicked: dialog.close()
            }
        }
    }

    // Thin line between the sections
    component Separator: Rectangle {
        Layout.fillWidth: true
        Layout.topMargin: 4
        implicitHeight: 1
        color: theme.groupBorder
    }

    // Title of a section in small capitals of the accent
    component SectionTitle: Label {
        font.bold: true
        font.pixelSize: theme.fontPixelSize - 2
        font.letterSpacing: 1
        font.capitalization: Font.AllUppercase
        color: theme.accent
    }
}
