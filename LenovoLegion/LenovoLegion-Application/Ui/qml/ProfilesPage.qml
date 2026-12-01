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
                placeholderText: "Optional"
                maximumLength: 200
                onAccepted: if (page.enteredName.length > 0) page.save()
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

        GridLayout {
            id: cards

            Layout.fillWidth: true
            visible: page.list.length > 0
            columns: Math.max(1, Math.floor((width + columnSpacing) / (320 + columnSpacing)))
            columnSpacing: 10
            rowSpacing: 10

            Repeater {
                model: page.list

                delegate: Rectangle {
                    id: card

                    required property var modelData

                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredWidth: 320
                    implicitHeight: cardLayout.implicitHeight + 24
                    radius: theme.radius
                    color: theme.listItemBackground
                    border.width: 1
                    border.color: cardHover.hovered ? theme.accentHover : theme.listItemBorder

                    HoverHandler {
                        id: cardHover
                    }

                    // Stripe of the accent (the same as the thread cards)
                    Rectangle {
                        x: 0
                        y: card.radius / 2
                        width: 4
                        height: card.height - card.radius
                        radius: 2
                        color: theme.accent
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
                                gradient: Gradient {
                                    GradientStop { position: 0.0; color: theme.accentHover }
                                    GradientStop { position: 1.0; color: theme.accent }
                                }

                                Label {
                                    anchors.centerIn: parent
                                    text: card.modelData.name.charAt(0).toUpperCase()
                                    font.bold: true
                                    font.pixelSize: theme.fontPixelSize + 4
                                    color: theme.accentText
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2

                                Label {
                                    Layout.fillWidth: true
                                    text: card.modelData.name
                                    font.bold: true
                                    font.pixelSize: theme.fontPixelSize + 2
                                    color: theme.listText
                                    elide: Text.ElideRight
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: card.modelData.description.length > 0 ? card.modelData.description : "No description"
                                    font.italic: card.modelData.description.length === 0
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
                                opacity: cardHover.hovered ? 1 : 0

                                ToolButton {
                                    id: editButton

                                    text: "✎"
                                    font.pixelSize: theme.fontPixelSize + 2
                                    palette.buttonText: theme.listText
                                    onClicked: page.edit(card.modelData)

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
                                    onClicked: page.remove(card.modelData.name)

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
                            text: page.savedText(card.modelData.savedAt)
                            color: theme.listText
                            opacity: 0.6
                            font.pixelSize: theme.fontPixelSize - 1
                        }

                        // Modules saved in the profile
                        Flow {
                            Layout.fillWidth: true
                            visible: card.modelData.contents.length > 0
                            spacing: 4

                            Repeater {
                                model: page.contentsText(card.modelData.contents)

                                delegate: Rectangle {
                                    required property string modelData

                                    implicitWidth: chipText.implicitWidth + 14
                                    implicitHeight: chipText.implicitHeight + 6
                                    radius: height / 2
                                    color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.14)
                                    border.width: 1
                                    border.color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.45)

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
                                onClicked: page.load(card.modelData.name)
                            }
                        }
                    }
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
