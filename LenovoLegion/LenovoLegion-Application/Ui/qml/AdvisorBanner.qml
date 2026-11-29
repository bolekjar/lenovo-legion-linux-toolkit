// SPDX-License-Identifier: GPL-2.0
// Power assistant (UiDesign.md 9): one line with the summary of the findings in the color of the worst one, a click
// opens the list of the findings (AdvisorPanel) above the banner. Independent of the pages, data from "advisor".
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: banner

    // Colors of the severities (Advisor::Severity: 0 info, 1 warning, 2 conflict), also used by AdvisorPanel
    readonly property var severityColors: ["#58a6ff", "#ffb347", "#e5534b"]
    readonly property color stateColor: advisor.worst >= 0 ? severityColors[advisor.worst] : "#3fb950"

    visible: advisor.enabled
    implicitHeight: 34
    radius: theme.radius
    color: hover.hovered ? theme.itemHoverBackground : theme.groupBackground
    border.width: 1
    border.color: panel.opened ? theme.accent : theme.groupBorder

    HoverHandler {
        id: hover
    }

    TapHandler {
        onTapped: panel.opened ? panel.close() : panel.open()
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 0
        anchors.rightMargin: 10
        spacing: 8

        // Stripe in the color of the worst finding (green: nothing found)
        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: 5
            radius: 2
            color: banner.stateColor
        }

        TintedIcon {
            Layout.preferredWidth: 16
            Layout.preferredHeight: 16
            source: "qrc:/ui/icons/information.svg"
            color: banner.stateColor
        }

        Label {
            text: "Power assistant"
            font.bold: true
            color: hover.hovered ? theme.itemHoverText : theme.text
        }

        Label {
            Layout.fillWidth: true
            text: advisor.summary
            elide: Text.ElideRight
            color: theme.disabledText
        }

        Label {
            text: panel.opened ? "▾" : "▴"
            color: theme.disabledText
        }
    }

    AdvisorPanel {
        id: panel

        severityColors: banner.severityColors
        // Above the banner over the whole width, at most half of the window high
        width: banner.width
        y: -height - 6
        maximumHeight: banner.Window.height > 0 ? banner.Window.height * 0.5 : 400
    }
}
