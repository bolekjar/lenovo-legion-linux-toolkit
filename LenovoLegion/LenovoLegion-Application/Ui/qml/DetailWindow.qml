// SPDX-License-Identifier: GPL-2.0
// Top level window of the generic GUI with the theme of the application (detail windows of the HW monitor),
// shown while "open" is true, closing the window sets "open" to false (checkable section of the page).
// After opening the window grows to the height of its content (the data come in the first moments), at most to the
// available height of the screen: no scroll bar when the content fits, a later size of the user is kept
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

    // Height of the content (the page and its margins), at most the available height of the screen without the frame
    function fitHeight() {
        const wanted = Math.ceil(page.contentHeight) + 2 * page.anchors.margins + 2
        const available = Screen.desktopAvailableHeight - 60

        if (wanted > height)
            height = Math.min(wanted, Math.max(available, minimumHeight))
    }

    onVisibleChanged: if (visible) { fitHeight(); fitTimer.restart() }

    Connections {
        target: page

        function onContentHeightChanged() { if (fitTimer.running) window.fitHeight() }
    }

    // The content grows while the data come after opening; then the size is the user's
    Timer {
        id: fitTimer

        interval: 2000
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
