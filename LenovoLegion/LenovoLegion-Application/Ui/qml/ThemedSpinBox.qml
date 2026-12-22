// SPDX-License-Identifier: GPL-2.0
// Spin box of the theme (QSpinBox, QSpinBox:hover/focus/disabled of the stylesheet)
import QtQuick
import QtQuick.Controls

SpinBox {
    id: spin

    // Hover also when the platform does not enable it by default (the GUI in a QQuickWidget): the highlight and the tool
    // tips shown by hovered
    hoverEnabled: true

    // The colors of the theme also outside of the pages (a popup in the overlay of the window does not inherit the
    // palette of Shell): the text, the selection and the arrows
    palette.text:            theme.text
    palette.base:            theme.base
    palette.button:          theme.base
    palette.buttonText:      theme.text
    palette.highlight:       theme.accent
    palette.highlightedText: theme.accentText
    palette.windowText:      theme.text

    background: Rectangle {
        implicitWidth: 120
        implicitHeight: 28

        radius: theme.inputRadius
        color: spin.enabled ? theme.base : theme.inputDisabledBackground
        border.width: theme.styled ? 2 : 1
        border.color: !spin.enabled ? theme.inputDisabledBorder
                    : (spin.hovered || spin.activeFocus) ? theme.accentHover
                    : (theme.styled ? theme.accent : theme.groupBorder)
    }
}
