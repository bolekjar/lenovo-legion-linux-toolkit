// SPDX-License-Identifier: GPL-2.0
// Tool tip of the theme: a card of the popup colors with an accent stripe, at most maxWidth wide, the plain text
// formatted for reading (format()):
//  - a short first line over more lines is the title (bold),
//  - "Key: value" lines have the key dimmed, a term explained by a sentence ("Term: a long text") is bold,
//  - empty lines separate the paragraphs;
// a caller with its own layout gives the styled text (styled: true).
import QtQuick
import QtQuick.Controls

ToolTip {
    id: control

    property int  maxWidth: 440
    property bool styled: false    // the text is styled already (StyledText of the caller), not formatted

    leftPadding: 16
    rightPadding: 14
    topPadding: 10
    bottomPadding: 10

    // Plain text -> styled text (escaped, so "<" or "&" in a value stays as it is)
    function format(text) {
        const escape = value => value.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
        // Text of the theme dimmed (the disabled text has too little contrast on some popup backgrounds)
        const dim    = String(Qt.rgba(theme.text.r, theme.text.g, theme.text.b, 0.65))
        const lines  = text.split("\n")
        const result = []

        for (let i = 0; i < lines.length; ++i) {
            const line = lines[i]

            if (line.trim().length === 0) {
                // Paragraph gap: a small empty line
                result.push("<font size=\"1\">&nbsp;</font>")
                continue
            }

            if (i === 0 && lines.length > 1 && line.length <= 50 && !line.trim().endsWith(".")) {
                result.push("<b>" + escape(line) + "</b>")
                continue
            }

            const pair = line.match(/^([A-Za-z●][\w ()\/.\-–+]{0,30}):\s+(.+)$/)

            // A short value: the key dimmed, the value stands out ("Governor: powersave"); a sentence: the explained term
            // in bold ("Thermal Control Circuit offset: the processor starts to throttle …")
            if (pair !== null) {
                result.push(pair[2].length < 40 ? "<font color=\"" + dim + "\">" + escape(pair[1]) + ":</font> " + escape(pair[2])
                                                : "<b>" + escape(pair[1]) + ":</b> " + escape(pair[2]))
                continue
            }

            result.push(escape(line))
        }

        return result.join("<br>")
    }

    contentItem: Item {
        implicitWidth: Math.min(label.implicitWidth, control.maxWidth)
        implicitHeight: label.implicitHeight

        Text {
            id: label

            width: parent.width
            text: control.styled ? control.text : control.format(control.text)
            textFormat: Text.StyledText
            font.pixelSize: theme.fontPixelSize
            color: theme.text
            wrapMode: Text.Wrap
            lineHeight: 1.1
        }
    }

    background: Item {
        // Soft shadow under the card
        Rectangle {
            anchors.fill: parent
            anchors.topMargin: 3
            anchors.leftMargin: 2
            anchors.rightMargin: -2
            anchors.bottomMargin: -3
            radius: theme.radius
            color: "#000000"
            opacity: 0.25
        }

        Rectangle {
            anchors.fill: parent
            radius: theme.radius
            color: theme.popupBackground
            border.width: 1
            border.color: theme.groupBorder
        }

        // Accent stripe (the same as the cards)
        Rectangle {
            x: 1
            y: theme.radius / 2 + 1
            width: 3
            height: parent.height - theme.radius - 2
            radius: 1.5
            color: theme.accent
        }
    }
}
