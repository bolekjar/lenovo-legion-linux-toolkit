// SPDX-License-Identifier: GPL-2.0
// Card of a CPU thread (CPU Control, CPU Frequency Control): colors of the theme, the kind of the thread by a stripe
// on the left (P, E, disabled), "CPU n" with a control on the right (headerContent), a line under it (subtitle) and
// optional content below; the details of the thread in the tool tip of the card
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: card

    property int    cpu: 0
    property string kind: "P"          // P, E, D (disabled)
    property string subtitle: ""
    property string details: ""        // tool tip of the card
    property bool   modified: false    // a value of the thread changed, not applied yet

    default property alias content: body.data
    property alias  headerContent: header.data

    // Kind of the thread (the same colors in all themes, the stripe only)
    readonly property var kindColor: ({ "P": "#e8833a", "E": "#6f8fb0", "D": theme.disabledText })

    implicitHeight: column.implicitHeight + 16
    radius: theme.radius
    color: theme.listItemBackground
    border.width: 1
    border.color: theme.listItemBorder
    // Disabled threads dimmed, their controls stay usable
    opacity: kind === "D" ? 0.6 : 1.0

    // Details over the whole card (also over its controls)
    HoverHandler {
        id: cardHover
    }

    ThemedToolTip {
        visible: cardHover.hovered && card.details.length > 0
        delay: 700
        text: card.details
    }

    Rectangle {
        x: 0
        y: card.radius / 2
        width: 4
        height: card.height - card.radius
        radius: 2
        color: card.kindColor[card.kind]
    }

    ColumnLayout {
        id: column

        x: 14
        y: 8
        width: card.width - 24
        spacing: 2

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            // Mark of a changed value (besides the color) in a space reserved always
            Label {
                text: "●"
                color: theme.modified
                opacity: card.modified ? 1 : 0
            }

            Label {
                Layout.leftMargin: -4
                text: "CPU " + card.cpu
                font.bold: true
                color: card.modified ? theme.modified : theme.listText
            }

            Item {
                Layout.fillWidth: true
            }

            RowLayout {
                id: header

                spacing: 6
            }
        }

        Label {
            Layout.fillWidth: true
            visible: card.subtitle.length > 0
            text: card.subtitle
            color: theme.listText
            opacity: 0.75
            font.pixelSize: theme.fontPixelSize - 1
            elide: Text.ElideRight
        }

        ColumnLayout {
            id: body

            Layout.fillWidth: true
            visible: children.length > 0
        }
    }
}
