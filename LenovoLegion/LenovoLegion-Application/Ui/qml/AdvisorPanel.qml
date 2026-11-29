// SPDX-License-Identifier: GPL-2.0
// Findings of the power assistant (UiDesign.md 9): a card per finding with the severity stripe, the title, a mark of a
// change not applied yet, why, the recommendation, "Show" (the page with the settings) and "Ignore"
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: panel

    property var  severityColors: []
    property real maximumHeight: 400

    readonly property var severityNames: ["Note", "Warning", "Conflict"]

    padding: 8
    height: Math.min(maximumHeight, list.contentHeight + topPadding + bottomPadding + (empty.visible ? empty.implicitHeight : 0))
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent

    background: Rectangle {
        radius: theme.radius
        color: theme.popupBackground
        border.width: 1
        border.color: theme.groupBorder
    }

    Label {
        id: empty

        width: parent.width
        visible: list.count === 0
        text: "No problems found in the settings."
        color: theme.disabledText
        horizontalAlignment: Text.AlignHCenter
        padding: 12
    }

    ListView {
        id: list

        anchors.fill: parent
        clip: true
        spacing: 6
        model: advisor.model

        ScrollBar.vertical: ThemedScrollBar {}

        delegate: Rectangle {
            id: card

            required property string findingId
            required property int    severity
            required property int    findingState
            required property string title
            required property string text
            required property string recommendation
            required property string target

            // AdvisorModel::State: 0 active, 1 caused by a change not applied yet, 2 fixed by a change not applied yet
            readonly property bool pendingChange: findingState === 1
            readonly property bool resolved: findingState === 2

            width: ListView.view.width - 12
            implicitHeight: content.implicitHeight + 16
            radius: theme.radius
            color: theme.groupBackground
            border.width: 1
            border.color: theme.groupBorder
            opacity: resolved ? 0.65 : 1

            Rectangle {
                width: 5
                height: parent.height
                radius: 2
                color: card.resolved ? "#3fb950" : panel.severityColors[card.severity]
            }

            ColumnLayout {
                id: content

                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.leftMargin: 16
                anchors.rightMargin: 10
                anchors.topMargin: 8
                spacing: 4

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Label {
                        text: panel.severityNames[card.severity]
                        font.bold: true
                        font.pixelSize: theme.fontPixelSize - 1
                        color: card.resolved ? "#3fb950" : panel.severityColors[card.severity]
                    }

                    Label {
                        Layout.fillWidth: true
                        text: card.title
                        font.bold: true
                        font.strikeout: card.resolved
                        color: theme.text
                        wrapMode: Text.Wrap
                    }

                    // The finding depends on changes not applied yet
                    Label {
                        visible: card.pendingChange || card.resolved
                        text: card.resolved ? "Fixed by your changes" : "After Apply"
                        font.pixelSize: theme.fontPixelSize - 2
                        color: card.resolved ? "#3fb950" : theme.modified
                        padding: 2
                        leftPadding: 6
                        rightPadding: 6

                        background: Rectangle {
                            radius: height / 2
                            color: "transparent"
                            border.width: 1
                            border.color: card.resolved ? "#3fb950" : theme.modified
                        }
                    }
                }

                Label {
                    Layout.fillWidth: true
                    text: card.text
                    color: theme.text
                    wrapMode: Text.Wrap
                }

                Label {
                    Layout.fillWidth: true
                    visible: !card.resolved && card.recommendation.length > 0
                    text: "Recommendation: " + card.recommendation
                    color: theme.disabledText
                    wrapMode: Text.Wrap
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 2
                    visible: !card.resolved
                    spacing: 8

                    Item {
                        Layout.fillWidth: true
                    }

                    ThemedButton {
                        visible: card.target.length > 0
                        text: "Show"
                        onClicked: {
                            advisor.navigate(card.target)
                            panel.close()
                        }
                    }

                    ThemedButton {
                        text: "Ignore"
                        onClicked: advisor.ignore(card.findingId)

                        ThemedToolTip {
                            visible: parent.hovered
                            delay: 500
                            text: "Do not show this finding any more (Settings: Power assistant)"
                        }
                    }
                }
            }
        }
    }
}
