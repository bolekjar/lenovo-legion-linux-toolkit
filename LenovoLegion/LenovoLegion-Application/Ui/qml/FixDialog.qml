// SPDX-License-Identifier: GPL-2.0
// Fix of a finding of the power assistant (UiDesign.md 9): what the fix does and every change "current → proposed",
// Apply Now (sent at once), Fill In (only filled in on the page, its Apply sends them) or Cancel. Not binding, the
// user decides.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: dialog

    property string findingId
    property string title
    property string fixText
    property var    changes: []
    property bool   canFill: false

    function show(findingId, title, fixText) {
        dialog.findingId = findingId
        dialog.title = title
        dialog.fixText = fixText
        dialog.changes = advisor.fixChanges(findingId)
        dialog.canFill = advisor.canFillFix(findingId)
        open()
    }

    parent: Overlay.overlay
    x: parent !== null ? Math.round((parent.width - width) / 2) : 0
    y: parent !== null ? Math.round((parent.height - height) / 2) : 0
    width: Math.min(520, parent !== null ? parent.width - 40 : 520)
    padding: 20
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
    }

    contentItem: ColumnLayout {
        spacing: 12

        Label {
            Layout.fillWidth: true
            text: dialog.title
            font.bold: true
            font.pixelSize: theme.fontPixelSize + 3
            color: theme.text
            wrapMode: Text.Wrap
        }

        Label {
            Layout.fillWidth: true
            text: dialog.fixText + ":"
            color: theme.text
            wrapMode: Text.Wrap
        }

        // The changes: field, current value, proposed value
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6

            Repeater {
                model: dialog.changes

                delegate: Label {
                    required property var modelData

                    Layout.fillWidth: true
                    text: "<b>" + modelData.label + "</b>: " + modelData.current + "  →  <b>" + modelData.proposed + "</b>"
                    textFormat: Text.StyledText
                    color: theme.text
                    wrapMode: Text.Wrap
                }
            }
        }

        Label {
            Layout.fillWidth: true
            text: dialog.canFill ? "Apply Now sends the values at once. Fill In only fills them in on the page, you can change them and send them by Apply."
                                 : "Apply Now sends the values at once."
            font.pixelSize: theme.fontPixelSize - 1
            color: theme.disabledText
            wrapMode: Text.Wrap
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Item {
                Layout.fillWidth: true
            }

            ThemedButton {
                text: "Cancel"
                onClicked: dialog.close()
            }

            ThemedButton {
                visible: dialog.canFill
                text: "Fill In"
                onClicked: {
                    advisor.applyFix(dialog.findingId, false)
                    dialog.close()
                }
            }

            ThemedButton {
                text: "Apply Now"
                onClicked: {
                    advisor.applyFix(dialog.findingId, true)
                    dialog.close()
                }
            }
        }
    }
}
