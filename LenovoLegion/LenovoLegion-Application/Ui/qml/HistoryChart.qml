// SPDX-License-Identifier: GPL-2.0
// Rolling bar chart of the last 100 values the same as HWMonitor of the widget pages (or of a longer window: the history
// of a value per second, 100 bars of the maximum of their part, the peaks stay visible):
// the colors of the theme (chart*: background, bars, the warning / critical levels), grid with axis labels (values, time),
// title with the current value ("%1" in the title) and an optional badge (e.g. a temperature), tool tip
import QtQuick
import QtQuick.Controls

Rectangle {
    id: chart

    property string title           // e.g. "CPU Power [%1 W]"
    property real   minimum: 0
    property real   maximum: 100
    property string tooltip
    property int    fieldWidth: 0   // value padded with zeros to the width (frequencies: 4)
    property bool   twoLines: false // name and value ("[%1 ...]") on two lines, narrow charts in one row
    property int    sampleInterval: 500 // ms between the samples (time axis: samples * interval)

    // Extra value right in the title row (e.g. the temperature of the core "52 °C") in the color of its level; with it
    // the title is aligned left, both with digits of the same width (the text does not move when the values change)
    property string badge
    property string badgeLevel: "normal"

    // Thresholds of the values (NaN = none): bars and the value above warning orange, above critical red
    property real   warning: NaN
    property real   critical: NaN

    // Colors of the levels by the theme: the bars and the value text (readable on the background of the chart)
    readonly property var barColors:  ({ "normal": theme.chartBar, "warning": theme.chartWarningBar, "critical": theme.chartCriticalBar })
    readonly property var textColors: ({ "normal": theme.chartText, "warning": theme.chartWarningText, "critical": theme.chartCriticalText })

    function level(value) {
        if (!isNaN(critical) && value >= critical)
            return "critical"

        if (!isNaN(warning) && value >= warning)
            return "warning"

        return "normal"
    }

    readonly property string valueText: chart.fieldWidth > 0 ? String(Math.round(chart.value)).padStart(chart.fieldWidth,"0") : String(Math.round(chart.value))

    readonly property int samples: 100
    property var          history: []
    property real         value: minimum

    // Window of the chart: 0 = the last 100 live samples, otherwise seconds of the long history (600, 1800)
    property int          windowSeconds: 0

    // Long history: a value per second (the maximum of the live samples of the second), filled by seed() with the
    // history of the daemon when the page opens
    readonly property int longSamples: 1800
    property var          longHistory: []
    property real         pendingMax: NaN
    property int          pendingMs: 0

    // Seconds since the oldest value (also the dropped ones): the parts of a long window are fixed in this time, a bar
    // keeps its seconds and the chart moves by one bar per part (as the live chart by one sample)
    property int          totalSeconds: 0

    function seed(values) {
        longHistory = values.slice(-longSamples)
        totalSeconds = values.length
        canvas.requestPaint()
    }

    function push(newValue) {
        value = newValue

        const values = history.length === samples ? history.slice(1) : history.slice()

        values.push(newValue)
        history = values

        pendingMax = isNaN(pendingMax) ? newValue : Math.max(pendingMax, newValue)
        pendingMs += sampleInterval

        if (pendingMs >= 1000) {
            const seconds = longHistory.length >= longSamples ? longHistory.slice(longHistory.length - longSamples + 1) : longHistory.slice()

            seconds.push(pendingMax)
            longHistory = seconds
            totalSeconds += 1
            pendingMax = NaN
            pendingMs = 0
        }

        canvas.requestPaint()
    }

    // Bars of the window: the live samples, or the long history in 100 parts of a fixed time (the maximum of a part, NaN
    // without values), the newest part (still filling) on the right
    function bars() {
        if (windowSeconds <= 0)
            return history

        const part = Math.max(1, Math.round(windowSeconds / samples))
        const first = totalSeconds - longHistory.length         // seconds of longHistory[0]
        const lastPart = Math.floor((totalSeconds - 1) / part)
        const result = []

        for (let bar = lastPart - samples + 1; bar <= lastPart; ++bar) {
            let max = NaN

            for (let second = bar * part; second < (bar + 1) * part; ++second) {
                const index = second - first

                if (index >= 0 && index < longHistory.length && !isNaN(longHistory[index]))
                    max = isNaN(max) ? longHistory[index] : Math.max(max, longHistory[index])
            }

            result.push(max)
        }

        return result
    }

    onWindowSecondsChanged: canvas.requestPaint()

    // Narrow charts in one row of the HW monitor, a too long title is elided (the tool tip has the whole text)
    implicitWidth: 80
    implicitHeight: twoLines ? 130 : 110

    onWarningChanged: canvas.requestPaint()
    onCriticalChanged: canvas.requestPaint()

    // Painted again with the colors of another theme
    Connections {
        target: theme

        function onChanged() { canvas.requestPaint() }
    }

    onMinimumChanged: canvas.requestPaint()
    onMaximumChanged: canvas.requestPaint()

    // The background of the theme at 70 % (the group shows through), the bars and texts opaque
    readonly property real backgroundOpacity: 0.7

    color: Qt.rgba(theme.chartBackground.r, theme.chartBackground.g, theme.chartBackground.b, backgroundOpacity)
    radius: 4

    // Title: one line ("Core Clock [1565 MHz]"), or in narrow charts the name and below it the current value
    // in a larger bold font ("Avg" / "2326 MHz"), the value in the color of its level
    Column {
        id: titleText

        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 4

        Item {
            width: parent.width
            height: titleLine.implicitHeight
            visible: !chart.twoLines

            Text {
                id: titleLine

                anchors.left: parent.left
                anchors.right: badgeText.visible ? badgeText.left : parent.right
                anchors.rightMargin: badgeText.visible ? 4 : 0

                horizontalAlignment: badgeText.visible ? Text.AlignLeft : Text.AlignHCenter
                elide: Text.ElideRight

                text: chart.title.arg(chart.valueText)
                font.pixelSize: theme.fontPixelSize
                font.features: { "tnum": 1 }
                color: chart.textColors[chart.level(chart.value)]
            }

            Text {
                id: badgeText

                anchors.right: parent.right
                visible: chart.badge.length > 0

                text: chart.badge
                font.pixelSize: theme.fontPixelSize
                font.features: { "tnum": 1 }
                color: chart.textColors[chart.badgeLevel] ?? theme.chartText
            }
        }

        Text {
            width: parent.width
            visible: chart.twoLines

            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight

            text: chart.title.split(" [")[0]
            font.pixelSize: theme.fontPixelSize
            color: theme.chartText
        }

        Text {
            width: parent.width
            visible: chart.twoLines

            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight

            // "[%1 MHz]" -> "2326 MHz"
            text: chart.title.indexOf(" [") >= 0 ? chart.title.substring(chart.title.indexOf(" [") + 2).replace("]", "").arg(chart.valueText) : ""
            font.pixelSize: theme.fontPixelSize + 3
            font.bold: true
            color: chart.textColors[chart.level(chart.value)]
        }
    }

    Canvas {
        id: canvas

        anchors.top: titleText.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 5

        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()

        onPaint: {
            const context = getContext("2d")
            const range = Math.max(chart.maximum - chart.minimum, 1)

            context.clearRect(0,0,width,height)

            // Axis labels in a small font: values of the grid rows on the left, time under the plot
            const decimals = chart.maximum - chart.minimum < 4 ? 1 : 0
            const values = []

            for (let line = 0; line <= 4; ++line)
                values.push((chart.maximum - (chart.maximum - chart.minimum) * line / 4).toFixed(decimals))

            context.font = "9px sans-serif"
            context.fillStyle = theme.chartText

            let labelWidth = 0

            for (const text of values)
                labelWidth = Math.max(labelWidth, context.measureText(text).width)

            // Plot area right of the value labels and above the time labels
            const left = Math.ceil(labelWidth) + 3
            const top = 5
            const bottom = height - 11
            const plotWidth = Math.max(width - left, 1)
            const plotHeight = Math.max(bottom - top, 1)

            context.textAlign = "right"
            context.textBaseline = "middle"

            for (let line = 0; line <= 4; ++line)
                context.fillText(values[line], left - 3, top + plotHeight * line / 4)

            context.textBaseline = "top"
            context.textAlign = "left"
            context.fillText(chart.windowSeconds > 0 ? "-" + Math.round(chart.windowSeconds / 60) + " min"
                                                     : "-" + Math.round(chart.samples * chart.sampleInterval / 1000) + " s", left, bottom + 2)
            context.textAlign = "right"
            context.fillText("0 s", width, bottom + 2)

            // Grid: 4 rows of the value axis, columns of about the same size (square cells in narrow and wide charts)
            context.strokeStyle = theme.chartGrid
            context.lineWidth = 1
            context.beginPath()

            for (let line = 0; line <= 4; ++line) {
                const y = Math.round(top + plotHeight * line / 4) + 0.5
                context.moveTo(left,y)
                context.lineTo(left + plotWidth,y)
            }

            const columns = Math.max(1, Math.round(plotWidth / Math.max(plotHeight / 4, 1)))

            for (let line = 0; line <= columns; ++line) {
                const x = left + Math.min(Math.round(plotWidth * line / columns), plotWidth - 1) + 0.5
                context.moveTo(x,top)
                context.lineTo(x,top + plotHeight)
            }

            context.stroke()

            // Newest value on the right
            const bars = chart.bars()
            const barWidth = plotWidth / chart.samples
            const offset = chart.samples - bars.length

            // Bar of every sample in the color of its level (warning / critical history is visible), none without a value
            for (let i = 0; i < bars.length; ++i) {
                if (isNaN(bars[i]))
                    continue

                const level = Math.max(0, Math.min(1, (bars[i] - chart.minimum) / range))
                const barHeight = level * plotHeight

                context.fillStyle = chart.barColors[chart.level(bars[i])]
                context.fillRect(left + (offset + i) * barWidth, top + plotHeight - barHeight, Math.max(barWidth, 1), barHeight)
            }
        }
    }

    HoverHandler {
        id: hover
    }

    ThemedToolTip {
        visible: hover.hovered && text.length > 0
        text: chart.tooltip
    }
}
