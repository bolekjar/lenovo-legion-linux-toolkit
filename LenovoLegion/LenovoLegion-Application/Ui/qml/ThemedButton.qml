// SPDX-License-Identifier: GPL-2.0
// Button of the theme (QPushButton, QPushButton:hover, QPushButton:disabled of the stylesheet)
import QtQuick
import QtQuick.Controls

Button {
    id: button

    // Hover also when the platform does not enable it by default (the GUI in a QQuickWidget): the highlight and the tool
    // tips shown by hovered
    hoverEnabled: true

    // Main action of a group (Load of a profile): filled with the accent color
    property bool primary: false

    background: Rectangle {
        implicitWidth: 90
        implicitHeight: 32

        radius: theme.radius
        // QPushButton:pressed, :checked, :hover of the stylesheet
        color: !button.enabled ? theme.disabledBackground
             : button.down ? theme.accentPressed
             : button.checked ? theme.buttonChecked
             : button.primary ? (button.hovered ? theme.accentHover : theme.accent)
             : button.hovered ? theme.accent : theme.buttonBackground
        border.width: theme.styled ? 2 : 1
        border.color: !button.enabled ? theme.disabledBackground
                    : button.checked ? theme.buttonChecked : theme.accent
    }

    contentItem: Text {
        text: button.text
        font.bold: theme.styled
        font.pixelSize: theme.fontPixelSize
        color: !button.enabled ? theme.disabledText
             : (button.hovered || button.down || button.checked || button.primary) ? theme.accentText : theme.buttonText
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
}
