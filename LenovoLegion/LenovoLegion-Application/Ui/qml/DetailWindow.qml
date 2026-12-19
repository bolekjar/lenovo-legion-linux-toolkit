// SPDX-License-Identifier: GPL-2.0
// Top level window of the generic GUI with the theme of the application (detail windows of the HW monitor),
// shown while "open" is true, closing the window sets "open" to false (checkable section of the page).
// Before it is shown the window takes the height of its content (fixed layout, the data change only the texts), at
// most the available height of the screen: no scroll bar when the content fits. The height is set before the window
// is shown, a compositor (Wayland) takes the size of a new window; a size of the user is kept while it is open.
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
    visible: shown

    onClosing: open = false

    // Shown after the height is fitted
    property bool shown: false

    onOpenChanged: {
        if (open)
            fitHeight()

        shown = open
    }

    // Height of the content (the page and its margins), at most the available height of the screen without the frame
    function fitHeight() {
        const wanted = Math.ceil(page.fullHeight) + 2 * page.anchors.margins
        const available = Screen.desktopAvailableHeight > 0 ? Screen.desktopAvailableHeight - 60 : wanted

        height = Math.max(minimumHeight, Math.min(wanted, available))
    }

    // Clipboard: a hidden text edit (QML has no clipboard API)
    TextEdit {
        id: clipboard

        visible: false
    }

    // Nothing is set in the detail windows: no change bar (its space would stay empty at the bottom)
    SettingsPage {
        id: page

        anchors.fill: parent
        anchors.margins: 9
        changeBar: false
    }
}
