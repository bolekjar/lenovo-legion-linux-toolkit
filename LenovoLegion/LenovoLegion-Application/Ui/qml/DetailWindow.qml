// SPDX-License-Identifier: GPL-2.0
// Top level window of the generic GUI with the theme of the application (detail windows of the HW monitor),
// shown while "open" is true, closing the window sets "open" to false (checkable section of the page).
// The window grows to the height of its content, at most to the available height of the screen: no scroll bar when the
// content fits, a size of the user is kept
import QtQuick
import QtQuick.Controls
import QtQuick.Window

Window {
    id: window

    property bool open: false

    default property alias content: page.content

    // Copy of a value (copy buttons of the InfoSection rows)
    function copy(value) {
        clipboard.text = value
        clipboard.selectAll()
        clipboard.copy()
        clipboard.text = ""
    }

    // Not transient for the main window, the same as the widget windows (parent nullptr)
    transientParent: null
    color: theme.window
    visible: open

    onClosing: open = false

    // Height of the content (the page and its margins), at most the available height of the screen without the frame;
    // the window grows with the content (the data come after opening, the NVIDIA GPU after the NVML is opened) until
    // the user changes its size
    property real fittedHeight: -1
    property bool userSized: false

    function fitHeight() {
        if (!visible || userSized)
            return

        const wanted = Math.ceil(page.fullHeight) + 2 * page.anchors.margins
        const available = Screen.desktopAvailableHeight - 60

        if (wanted > height) {
            fittedHeight = Math.min(wanted, Math.max(available, minimumHeight))
            height = fittedHeight
        }
    }

    onVisibleChanged: {
        if (visible) {
            userSized = false
            fittedHeight = -1
            fitHeight()
        }
    }

    onHeightChanged: if (visible && fittedHeight >= 0 && Math.abs(height - fittedHeight) > 1) userSized = true

    Connections {
        target: page

        function onFullHeightChanged() { window.fitHeight() }
    }

    // Clipboard: a hidden text edit (QML has no clipboard API)
    TextEdit {
        id: clipboard

        visible: false
    }

    SettingsPage {
        id: page

        anchors.fill: parent
        anchors.margins: 9
    }
}
