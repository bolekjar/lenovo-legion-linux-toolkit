// SPDX-License-Identifier: GPL-2.0
// Top level window of the generic GUI with the theme of the application (detail windows of the HW monitor),
// shown while "open" is true, closing the window sets "open" to false (checkable section of the page).
// The window takes the height of its content, at most the available height of the screen: no scroll bar when the
// content fits. Estimated before the window is shown (a compositor takes the size of a new window) and following the
// content in the first moments after it (the real layout); a size of the user is kept while it is open.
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

    // After it is shown the window follows the height of its content for a moment: the texts wrapped by the width and
    // the layouts above them get their real heights only in the first frames (before the show the height is only
    // estimated, too high). Not after the user resized the window.
    property real fittedHeight: -1

    onOpenChanged: {
        if (open) {
            fitHeight()
            following.restart()
        } else {
            following.stop()
        }

        shown = open
    }

    onHeightChanged: {
        if (following.running && fittedHeight >= 0 && Math.abs(height - fittedHeight) > 2)
            following.stop()
    }

    Timer {
        id: following

        interval: 2000
    }

    Connections {
        target: page

        function onFullHeightChanged() {
            if (following.running && window.shown)
                Qt.callLater(window.fitHeight)
        }
    }

    // Lays the content out by the width of the window before it is shown: the layouts get their width only when they
    // are polished (drawn), before the first show a grid with its columns by its width (the thread charts) would have one
    // column and the texts would wrap at the width 0, the window would be too high
    function polishTree(item) {
        item.ensurePolished()

        for (let i = 0; i < item.children.length; ++i)
            polishTree(item.children[i])
    }

    // Pixels the content may give up on a low screen (e.g. lower charts) and the pixels given up now: the window gives
    // them up by shrinkTo() before it is shown (the layout is measured only when it is shown, the height is computed)
    property real shrinkable: 0
    property real shrunk: 0

    signal shrinkTo(real pixels)

    // Height of the content (the page and its margins), at most the available height of the screen without the frame;
    // on a low screen the content gives up what is missing (at most shrinkable)
    function fitHeight() {
        contentItem.width = width
        contentItem.height = height

        // The first pass gives the widths, the next one the heights of the texts wrapped by them to the layouts above:
        // until the height is stable (at least two passes)
        for (let pass = 0; pass < 6; ++pass) {
            const before = page.fullHeight

            polishTree(contentItem)

            if (pass > 0 && page.fullHeight === before)
                break
        }

        const full = Math.ceil(page.fullHeight) + shrunk + 2 * page.anchors.margins
        const available = Screen.desktopAvailableHeight > 0 ? Screen.desktopAvailableHeight - 60 : full
        const given = Math.min(shrinkable, Math.max(0, full - available))

        shrinkTo(given)
        fittedHeight = Math.max(minimumHeight, Math.min(full - given, available))
        height = fittedHeight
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
