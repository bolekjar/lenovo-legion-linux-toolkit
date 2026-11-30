// SPDX-License-Identifier: GPL-2.0
// Power assistant (UiDesign.md 9): "Good for", the effective settings and the measured values as tiles of the same
// size, then the findings: a card per finding with the severity stripe, the title, a mark of a
// change not applied yet, why, the recommendation, "Show" (the page with the settings) and "Ignore"
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: panel

    property var  severityColors: []
    property var  fixDialog: null      // FixDialog of the host (outside of the panel, which closes)
    property real maximumHeight: 400

    readonly property var severityNames: ["Note", "Warning", "Conflict"]

    // Effective values of the settings and the values measured by the daemon (a metric with a reset part)
    readonly property var settingMetrics:  advisor.metrics.filter(metric => metric.resetPart.length === 0)
    readonly property var measuredMetrics: advisor.metrics.filter(metric => metric.resetPart.length > 0)

    padding: 8
    height: Math.min(maximumHeight, column.implicitHeight + topPadding + bottomPadding)
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent

    background: Rectangle {
        radius: theme.radius
        color: theme.popupBackground
        border.width: 1
        border.color: theme.groupBorder
    }

    contentItem: Flickable {
        clip: true
        contentWidth: width
        contentHeight: column.implicitHeight
        boundsBehavior: Flickable.StopAtBounds

        ScrollBar.vertical: ThemedScrollBar {}

        ColumnLayout {
            id: column

            width: parent.width - 12
            spacing: 6

            // What the settings are good for (Assessment): the levels of the CPU and the GPU by the modes of the
            // firmware, the use and what lowers the result
            Rectangle {
                Layout.fillWidth: true
                visible: advisor.assessment.useCase !== undefined
                implicitHeight: assessmentContent.implicitHeight + 16
                radius: theme.radius
                color: theme.groupBackground
                border.width: 1
                border.color: advisor.assessment.changed === true ? theme.modified : theme.accent

                ColumnLayout {
                    id: assessmentContent

                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 8
                    anchors.leftMargin: 12
                    spacing: 3

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Label {
                            text: "Good for"
                            font.bold: true
                            color: theme.text
                        }

                        Label {
                            Layout.fillWidth: true
                            text: "CPU like " + (advisor.assessment.cpuLevel ?? "")
                                  + ((advisor.assessment.gpuLevel ?? "").length > 0 ? " · GPU like " + advisor.assessment.gpuLevel : "")
                            color: theme.disabledText
                            elide: Text.ElideRight

                            ThemedToolTip {
                                visible: levelHover.hovered
                                delay: 500
                                text: "The effective power limits compared with the default values of the modes of the firmware of this notebook"
                            }

                            HoverHandler {
                                id: levelHover
                            }
                        }

                        Label {
                            visible: advisor.assessment.changed === true
                            text: "After Apply"
                            font.pixelSize: theme.fontPixelSize - 2
                            color: theme.modified
                            padding: 2
                            leftPadding: 6
                            rightPadding: 6

                            background: Rectangle {
                                radius: height / 2
                                color: "transparent"
                                border.width: 1
                                border.color: theme.modified
                            }
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: advisor.assessment.useCase ?? ""
                        font.pixelSize: theme.fontPixelSize + 1
                        color: theme.text
                        wrapMode: Text.Wrap
                    }

                    Repeater {
                        model: advisor.assessment.notes ?? []

                        delegate: Label {
                            required property var modelData

                            Layout.fillWidth: true
                            text: "• " + modelData
                            font.pixelSize: theme.fontPixelSize - 1
                            color: theme.disabledText
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }

            // Effective values of the settings (Metric without a reset part): value, a change not applied yet as
            // "old → new", what limits the value and more about it
            Label {
                visible: panel.settingMetrics.length > 0
                text: "Effective settings"
                font.bold: true
                color: theme.text
            }

            // Tiles of the same size: the same width in a row and the same height in the grid (the highest tile),
            // whatever the texts and the width of the panel
            GridLayout {
                Layout.fillWidth: true
                visible: panel.settingMetrics.length > 0
                columns: Math.max(1, Math.floor(width / 260))
                columnSpacing: 6
                rowSpacing: 6
                uniformCellWidths: true
                uniformCellHeights: true

                Repeater {
                    model: panel.settingMetrics

                    delegate: MetricTile { host: panel }
                }
            }

            // Measured by the daemon (Metric with a reset part): separated from the settings, with the reset of all
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 6
                visible: panel.measuredMetrics.length > 0
                spacing: 8

                Label {
                    Layout.fillWidth: true
                    text: "Measured"
                    font.bold: true
                    color: theme.text

                    ThemedToolTip {
                        visible: measuredHover.hovered
                        delay: 500
                        text: "What really happened, collected by the daemon every second (the last 10 minutes)"
                    }

                    HoverHandler {
                        id: measuredHover
                    }
                }

                ThemedButton {
                    text: "Reset All Measured"
                    onClicked: advisor.resetStatistics("all")

                    ThemedToolTip {
                        visible: parent.hovered
                        delay: 500
                        text: "The daemon drops the collected statistics and starts again, e.g. before a new test"
                    }
                }
            }

            GridLayout {
                Layout.fillWidth: true
                visible: panel.measuredMetrics.length > 0
                columns: Math.max(1, Math.floor(width / 260))
                columnSpacing: 6
                rowSpacing: 6
                uniformCellWidths: true
                uniformCellHeights: true

                Repeater {
                    model: panel.measuredMetrics

                    delegate: MetricTile { host: panel }
                }
            }

            Label {
                Layout.topMargin: 4
                text: "Findings"
                font.bold: true
                color: theme.text
            }

            Label {
                Layout.fillWidth: true
                visible: findings.count === 0
                text: "No problems found in the settings."
                color: theme.disabledText
                padding: 6
            }

            Repeater {
                id: findings

                model: advisor.model

                delegate: Rectangle {
                    id: card

                    required property string findingId
                    required property int    severity
                    required property int    findingState
                    required property string title
                    required property string text
                    required property string recommendation
                    required property string target
                    required property bool   hasFix
                    required property string fixText

                    // AdvisorModel::State: 0 active, 1 caused by a change not applied yet, 2 fixed by a change not applied yet
                    readonly property bool pendingChange: findingState === 1
                    readonly property bool resolved: findingState === 2

                    Layout.fillWidth: true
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
                                visible: card.hasFix && panel.fixDialog !== null
                                text: "Help Me"
                                onClicked: {
                                    panel.close()
                                    panel.fixDialog.show(card.findingId, card.title, card.fixText)
                                }

                                ThemedToolTip {
                                    visible: parent.hovered
                                    delay: 500
                                    text: "Shows what would be changed, nothing is changed without your confirmation"
                                }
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
    }

    // Tile of an effective value
    component MetricTile: Rectangle {
        id: tile

        required property var modelData

        // The panel (an inline component does not see the ids of the file): colors, details of a metric
        property var host: null

        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.preferredWidth: 1
        // The wrapped texts need their whole height: the grid takes the highest tile for all of them
        Layout.minimumHeight: implicitHeight
        implicitHeight: tileContent.implicitHeight + 12
        radius: theme.radius
        color: theme.groupBackground
        border.width: 1
        border.color: tile.modelData.changed ? theme.modified : theme.groupBorder

        ColumnLayout {
            id: tileContent

            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 6
            anchors.leftMargin: 10
            spacing: 1

            RowLayout {
                Layout.fillWidth: true
                spacing: 4

                Label {
                    Layout.fillWidth: true
                    text: tile.modelData.group + " · " + tile.modelData.label
                    font.pixelSize: theme.fontPixelSize - 1
                    color: theme.disabledText
                    elide: Text.ElideRight
                }

                // Measured value: reset of its part of the statistics of the daemon
                Label {
                    visible: tile.modelData.resetPart.length > 0
                    text: "↺"
                    font.bold: true
                    font.pixelSize: theme.fontPixelSize + 2
                    color: resetHover.hovered ? theme.accent : theme.disabledText

                    HoverHandler {
                        id: resetHover

                        cursorShape: Qt.PointingHandCursor
                    }

                    TapHandler {
                        onTapped: advisor.resetStatistics(tile.modelData.resetPart)
                    }

                    ThemedToolTip {
                        visible: resetHover.hovered
                        delay: 500
                        text: "Reset this measurement: the daemon starts to collect it again"
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                text: tile.modelData.changed && tile.modelData.appliedText.length > 0
                      ? tile.modelData.appliedText + "  →  " + tile.modelData.text
                      : tile.modelData.text
                font.bold: true
                font.pixelSize: theme.fontPixelSize + 3
                color: tile.modelData.changed ? theme.modified : theme.text
                // A long value ("avg 45 W, max 90 W", "old → new") wraps inside of the tile
                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
            }

            Label {
                Layout.fillWidth: true
                visible: tile.modelData.limitedBy.length > 0
                text: "Limited by " + tile.modelData.limitedBy
                font.pixelSize: theme.fontPixelSize - 1
                color: tile.host.severityColors[1]
                wrapMode: Text.Wrap
            }

            Label {
                Layout.fillWidth: true
                visible: tile.modelData.detail.length > 0
                text: tile.modelData.detail
                font.pixelSize: theme.fontPixelSize - 1
                color: theme.disabledText
                wrapMode: Text.Wrap
            }

            // Table of details of the metric (e.g. every core): opened in a window over the panel
            Label {
                visible: tile.modelData.rows.length > 0
                Layout.topMargin: 2
                text: "Details ▸"
                font.pixelSize: theme.fontPixelSize - 1
                font.underline: detailsHover.hovered
                color: theme.accent

                HoverHandler {
                    id: detailsHover

                    cursorShape: Qt.PointingHandCursor
                }

                TapHandler {
                    onTapped: tile.host.showDetails(tile.modelData.id)
                }
            }
        }
    }

    // Details of a metric: its columns and rows (the cores of the thermal throttling, ...)
    function showDetails(metricId) {
        metricDetails.metricId = metricId
        metricDetails.open()
    }

    Popup {
        id: metricDetails

        // The live metric (the statistics are read again every few seconds)
        property string metricId
        readonly property var metric: advisor.metrics.find(item => item.id === metricId) ?? null

        parent: Overlay.overlay
        x: parent !== null ? Math.round((parent.width - width) / 2) : 0
        y: parent !== null ? Math.round((parent.height - height) / 2) : 0
        width: Math.min(720, parent !== null ? parent.width - 40 : 720)
        height: Math.min(detailsColumn.implicitHeight + topPadding + bottomPadding, parent !== null ? parent.height - 40 : 600)
        padding: 16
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

        contentItem: Flickable {
            clip: true
            contentWidth: width
            contentHeight: detailsColumn.implicitHeight
            boundsBehavior: Flickable.StopAtBounds

            ScrollBar.vertical: ThemedScrollBar {}

            ColumnLayout {
                id: detailsColumn

                width: parent.width - 12
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true

                    Label {
                        Layout.fillWidth: true
                        text: metricDetails.metric !== null ? metricDetails.metric.group + " · " + metricDetails.metric.label : ""
                        font.bold: true
                        font.pixelSize: theme.fontPixelSize + 2
                        color: theme.text
                    }

                    ThemedButton {
                        text: "Close"
                        onClicked: metricDetails.close()
                    }
                }

                Label {
                    Layout.fillWidth: true
                    visible: metricDetails.metric !== null && metricDetails.metric.detail.length > 0
                    text: metricDetails.metric !== null ? metricDetails.metric.detail : ""
                    color: theme.disabledText
                    wrapMode: Text.Wrap
                }

                // Columns of the same width, the header in bold, the rows with a separator
                GridLayout {
                    id: detailsTable

                    readonly property var columnNames: metricDetails.metric !== null ? metricDetails.metric.columns : []
                    readonly property var cells: {
                        const cells = []

                        if (metricDetails.metric === null)
                            return cells

                        for (const name of columnNames)
                            cells.push({ text: name, header: true, row: -1 })

                        metricDetails.metric.rows.forEach((row, index) => {
                            for (const text of row)
                                cells.push({ text: text, header: false, row: index })
                        })

                        return cells
                    }

                    Layout.fillWidth: true
                    columns: Math.max(1, columnNames.length)
                    columnSpacing: 0
                    rowSpacing: 0
                    uniformCellWidths: true

                    Repeater {
                        model: detailsTable.cells

                        delegate: Rectangle {
                            required property var modelData

                            Layout.fillWidth: true
                            implicitHeight: cellText.implicitHeight + 10
                            color: modelData.header ? theme.tabBackground
                                 : modelData.row % 2 === 1 ? Qt.rgba(theme.text.r, theme.text.g, theme.text.b, 0.04) : "transparent"

                            Label {
                                id: cellText

                                anchors.verticalCenter: parent.verticalCenter
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                text: modelData.text
                                font.bold: modelData.header
                                font.pixelSize: modelData.header ? theme.fontPixelSize - 1 : theme.fontPixelSize
                                color: modelData.header ? theme.disabledText : theme.text
                                elide: Text.ElideRight
                            }
                        }
                    }
                }
            }
        }
    }
}
