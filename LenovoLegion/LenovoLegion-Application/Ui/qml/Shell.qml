// SPDX-License-Identifier: GPL-2.0
// Window of the generic GUI (MainWindow, UiDesign.md): header with the logo (About) and the navigation of the pages,
// the current page, status bar with the daemon (Reconnect), the power profile and the battery. Pages which need the
// daemon are shown only when it is connected (created again after a reconnection, they read the data again); Settings
// and Help work also without it.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import LenovoLegion.Ui 1.0

// Control: palette and font of the theme for all pages
Control {
    id: shell

    padding: 0

    background: Rectangle {
        color: theme.window
    }

    // Pages of the navigation: main pages on the left, the others on the right
    readonly property var pages: [
        { name: "Home",        icon: "home",        url: "qrc:/ui/HomePage.qml",        daemon: true,  right: false },
        { name: "Profiles",    icon: "profiles",    url: "qrc:/ui/ProfilesPage.qml",    daemon: true,  right: false },
        { name: "Keyboard",    icon: "keyboard",    url: "qrc:/ui/KeyboardPage.qml",    daemon: true,  right: false },
        { name: "Settings",    icon: "settings",    url: "qrc:/ui/PreferencesPage.qml", daemon: false, right: true },
        { name: "Information", icon: "information", url: "qrc:/ui/InformationPage.qml", daemon: true,  right: true },
        { name: "Help",        icon: "help",        url: "qrc:/ui/HelpPage.qml",        daemon: false, right: true }
    ]

    property int currentPage: 0

    readonly property var  current: pages[currentPage]
    readonly property bool pageShown: !current.daemon || appState.connected

    // Theme of the controls (the same as SettingsPage)
    palette.window:          theme.window
    palette.windowText:      theme.text
    palette.text:            theme.text
    palette.base:            theme.base
    palette.button:          theme.base
    palette.buttonText:      theme.text
    palette.highlight:       theme.accent
    palette.highlightedText: theme.accentText
    font.pixelSize:          theme.fontPixelSize

    Connections {
        target: appState

        function onAboutRequested() {
            about.open()
        }

        // Camera shutter (Legion WMI utility event): the firmware reports only its changes, its state can not be read;
        // a low wattage power adapter connected (the daemon tells it once, the battery indicator shows it as well)
        function onDaemonNotification(notification) {
            if (notification.action === "POWER_ADAPTER_LOW_WATTAGE") {
                hardwareNotifications.notify("Power adapter", "Low wattage power adapter connected\nThe performance of the notebook is limited.",
                                             "warning", "power-adapter")
                return
            }

            // The daemon loaded a profile by a rule of the automatic switching (the data are read again)
            if (notification.action === "PROFILE_LOADED_AUTOMATICALLY") {
                hardwareNotifications.notify("Profiles", "Profile '" + notification.profile + "' loaded automatically\n" + shell.capitalized(notification.reason) + ".",
                                             "info", "automation")
                return
            }

            if (notification.action !== "SPECIAL_KEY_PRESSED")
                return

            if (notification.special_key === "CAMERAON")
                hardwareNotifications.notify("Camera", "Camera shutter is open", "info", "camera-shutter")
            else if (notification.special_key === "CAMERAOFF")
                hardwareNotifications.notify("Camera", "Camera shutter is closed", "info", "camera-shutter")
        }
    }

    // State of the RGB keyboard for the navigation (the same test as KeyboardPage: the module answers also without a
    // keyboard, the brightness range is 0 then), only the brightness range is requested
    DataSource {
        id: keyboardState

        dataType: "RGB_CONTROLLER"
        request: ({ "request_flags": 0x020 })
    }

    // 4-zone RGB keyboard (another protocol than the per-key keyboards): the page Keyboard shows Keyboard4ZonePage
    DataSource {
        id: keyboard4Zone

        dataType: "KEYBOARD_FOUR_ZONE"
    }

    // The releases of the application, the daemon and the kernel modules (status bar: restart needed)
    VersionCheck {
        id: versionCheck
    }

    readonly property bool perKeyKeyboard: keyboardState.available && keyboardState.value("britness.max", keyboardState.revision) > 0

    // Page of a navigation entry: the 4-zone keyboard page instead of the per-key one when only a 4-zone keyboard is found
    function capitalized(text) {
        const value = String(text ?? "")
        return value.length > 0 ? value.charAt(0).toUpperCase() + value.slice(1) : value
    }

    function pageUrl(page) {
        return page.name === "Keyboard" && !shell.perKeyKeyboard && keyboard4Zone.available ? "qrc:/ui/Keyboard4ZonePage.qml" : page.url
    }

    // Navigation of a page without data: grayed with the reason in the tool tip (the same as the tabs of HomePage),
    // without the connection the pages show the card "Not connected" instead
    function pageAvailable(name) {
        if (name !== "Keyboard" || !appState.connected)
            return true

        return shell.perKeyKeyboard || keyboard4Zone.available
    }

    function pageReason(name) {
        if (name !== "Keyboard")
            return ""

        if (keyboardState.moduleError.length > 0)
            return keyboardState.moduleError

        return keyboardState.available ? "No supported RGB keyboard (per-key USB 048d:c1xx, c6xx, c9xx or 4-zone) was found" : keyboardState.lastError
    }

    // Button of the navigation: icon and name, the current page with the light bar of the accent (like the view
    // switcher of the keyboard)
    component NavButton: AbstractButton {
        id: navButton

        property string iconName
        property bool   current: false

        // Page without data: grayed, but selectable (the page shows the reason), the reason in the tool tip
        property bool   available: true
        property string reason
        readonly property bool grayed: !available && !current

        implicitHeight: 40
        implicitWidth: navRow.implicitWidth + 28
        hoverEnabled: true

        background: Rectangle {
            radius: theme.radius
            color: navButton.current ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16)
                 : navButton.hovered ? theme.itemHoverBackground : "transparent"
            border.width: navButton.current ? 1 : 0
            border.color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.5)

            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 3
                width: parent.width - 2 * parent.radius
                height: 3
                radius: 1.5
                visible: navButton.current
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0.0; color: theme.accent }
                    GradientStop { position: 1.0; color: theme.accentHover }
                }
            }
        }

        contentItem: Item {
            implicitWidth: navRow.implicitWidth
            implicitHeight: navRow.implicitHeight

            Row {
                id: navRow

                anchors.centerIn: parent
                spacing: 8

                TintedIcon {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 18
                    height: 18
                    source: "qrc:/ui/icons/" + navButton.iconName + ".svg"
                    color: navButton.current ? theme.accentHover : navButton.grayed ? theme.disabledText
                         : navButton.hovered ? theme.itemHoverText : theme.text
                }

                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: navButton.text
                    font.bold: navButton.current
                    color: navButton.grayed ? theme.disabledText : navButton.hovered && !navButton.current ? theme.itemHoverText : theme.text
                }
            }
        }

        ThemedToolTip {
            visible: navButton.hovered && !navButton.available && navButton.reason.length > 0
            delay: 500
            text: navButton.reason
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Header: logo (About), name, navigation
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 60

            gradient: Gradient {
                GradientStop { position: 0.0; color: theme.groupBackground }
                GradientStop { position: 1.0; color: theme.window }
            }

            // Light line of the accent at the bottom
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 2
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0.0; color: theme.accent }
                    GradientStop { position: 0.5; color: theme.accentHover }
                    GradientStop { position: 1.0; color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.0) }
                }
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 10
                anchors.bottomMargin: 2
                spacing: 6

                // Logo and name: About
                AbstractButton {
                    id: brand

                    Layout.rightMargin: 18
                    implicitHeight: 48
                    implicitWidth: brandRow.implicitWidth + 12
                    hoverEnabled: true
                    onClicked: about.open()

                    background: Rectangle {
                        radius: theme.radius
                        color: brand.hovered ? theme.itemHoverBackground : "transparent"
                    }

                    contentItem: Item {
                        implicitWidth: brandRow.implicitWidth
                        implicitHeight: brandRow.implicitHeight

                        Row {
                            id: brandRow

                            anchors.verticalCenter: parent.verticalCenter
                            x: 6
                            spacing: 10

                            LegionLogo {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 36
                                height: 36
                            }

                            Column {
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 0

                                Label {
                                    text: "Lenovo Legion"
                                    font.bold: true
                                    font.pixelSize: theme.fontPixelSize + 3
                                    color: brand.hovered ? theme.itemHoverText : theme.text
                                }

                                Label {
                                    text: "Linux Toolkit"
                                    color: brand.hovered ? theme.itemHoverText : theme.disabledText
                                }
                            }
                        }
                    }

                    ThemedToolTip {
                        visible: brand.hovered
                        delay: 600
                        text: "About Lenovo Legion Linux Toolkit"
                    }
                }

                Repeater {
                    model: shell.pages.filter(page => !page.right)

                    delegate: NavButton {
                        required property var modelData

                        text: modelData.name
                        iconName: modelData.icon
                        current: shell.current.name === modelData.name
                        available: shell.pageAvailable(modelData.name)
                        reason: shell.pageReason(modelData.name)
                        onClicked: shell.currentPage = shell.pages.findIndex(page => page.name === modelData.name)
                    }
                }

                Item {
                    Layout.fillWidth: true
                }

                Repeater {
                    model: shell.pages.filter(page => page.right)

                    delegate: NavButton {
                        required property var modelData

                        text: modelData.name
                        iconName: modelData.icon
                        current: shell.current.name === modelData.name
                        available: shell.pageAvailable(modelData.name)
                        reason: shell.pageReason(modelData.name)
                        onClicked: shell.currentPage = shell.pages.findIndex(page => page.name === modelData.name)
                    }
                }

                // Separator and Exit
                Rectangle {
                    Layout.leftMargin: 4
                    Layout.rightMargin: 4
                    implicitWidth: 1
                    implicitHeight: 26
                    color: theme.groupBorder
                }

                NavButton {
                    id: exitButton

                    text: "Exit"
                    iconName: "exit"
                    onClicked: appState.quit()
                }
            }
        }

        // Current page
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            Loader {
                id: pageLoader

                anchors.fill: parent
                source: shell.pageShown ? shell.pageUrl(shell.current) : ""
            }

            // Information about the hardware (camera shutter, onDaemonNotification) over every page
            Notifications {
                id: hardwareNotifications

                z: 100
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.rightMargin: 24
                anchors.bottomMargin: 80
                width: 420
                height: parent.height / 2
            }

            // Page which needs the daemon without the connection
            Item {
                anchors.fill: parent
                visible: !shell.pageShown

                UnavailableCard {
                    icon: "qrc:/ui/icons/plug.svg"
                    iconColor: "#e5534b"
                    title: "Not connected to the daemon"
                    text: "The page " + shell.current.name + " needs LenovoLegion-Daemon. Check that the service runs "
                        + "(systemctl status lenovo-legion-daemon.service) and that your user is in the group legion."

                    ThemedButton {
                        text: "Reconnect"
                        onClicked: appState.reconnect()
                    }

                    ThemedButton {
                        text: "Open Help"
                        onClicked: shell.currentPage = shell.pages.findIndex(page => page.name === "Help")
                    }
                }
            }
        }

        // Status bar: daemon, power profile, battery, version
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 34
            color: theme.groupBackground

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                height: 1
                color: theme.groupBorder
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 16

                // Connection to the daemon
                Row {
                    Layout.alignment: Qt.AlignVCenter
                    spacing: 8

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 10
                        height: 10
                        radius: 5
                        color: appState.connected ? "#3fb950" : "#e5534b"
                    }

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: appState.connected ? "Daemon connected" : "Daemon disconnected"
                        color: theme.text
                    }

                    Label {
                        id: reconnectLink

                        anchors.verticalCenter: parent.verticalCenter
                        visible: !appState.connected
                        text: "Reconnect"
                        font.bold: true
                        font.underline: reconnectHover.hovered
                        color: theme.accentHover

                        HoverHandler {
                            id: reconnectHover

                            cursorShape: Qt.PointingHandCursor
                        }

                        TapHandler {
                            onTapped: appState.reconnect()
                        }
                    }
                }

                // A write to the daemon (Apply, a switch, a profile) runs in a worker thread, the GUI does not wait for
                // it: told when it takes longer than 300 ms (the short ones would only flash)
                Row {
                    id: writeIndicator

                    property bool shown: false

                    Layout.alignment: Qt.AlignVCenter
                    spacing: 6
                    visible: shown

                    Timer {
                        id: writeDelay

                        interval: 300
                        onTriggered: writeIndicator.shown = dataSources.writes > 0
                    }

                    Connections {
                        target: dataSources

                        function onWritesChanged() {
                            if (dataSources.writes === 0) {
                                writeDelay.stop()
                                writeIndicator.shown = false
                            } else if (!writeIndicator.shown && !writeDelay.running) {
                                writeDelay.start()
                            }
                        }
                    }

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "⟳"
                        color: theme.accentHover
                        font.bold: true

                        RotationAnimation on rotation {
                            running: writeIndicator.shown
                            from: 0
                            to: 360
                            duration: 1000
                            loops: Animation.Infinite
                        }
                    }

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: dataSources.writeType === "PROFILES" ? "Applying the profile…" : "Applying changes…"
                        color: theme.text
                    }
                }

                // The agent of the user (desktop notifications, the commands of the profiles): optional, so gray when it
                // does not run; Start when it is on but not running, Settings when the user switched it off
                Row {
                    Layout.alignment: Qt.AlignVCenter
                    spacing: 8

                    readonly property bool switchedOff: !appSettings.desktopNotifications

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 10
                        height: 10
                        radius: 5
                        color: appSettings.agentRunning ? "#3fb950" : theme.disabledText
                    }

                    Label {
                        id: agentLabel

                        anchors.verticalCenter: parent.verticalCenter
                        text: appSettings.agentRunning ? "Agent running" : parent.switchedOff ? "Agent off" : "Agent not running"
                        color: theme.text

                        HoverHandler { id: agentHover }

                        ThemedToolTip {
                            visible: agentHover.hovered
                            delay: 500
                            text: "The agent shows the desktop notifications and runs the commands of the profiles in your session."
                                  + (appSettings.agentRunning ? "" : parent.parent.switchedOff ? "\nSwitched off in Settings (desktop notifications)."
                                                                                              : "\nIt starts at the login; Start runs it now.")
                        }
                    }

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !appSettings.agentRunning
                        text: parent.switchedOff ? "Settings" : "Start"
                        font.bold: true
                        font.underline: agentLinkHover.hovered
                        color: theme.accentHover

                        HoverHandler {
                            id: agentLinkHover

                            cursorShape: Qt.PointingHandCursor
                        }

                        TapHandler {
                            onTapped: {
                                if (parent.parent.switchedOff)
                                    shell.currentPage = shell.pages.findIndex(page => page.name === "Settings")
                                else
                                    appSettings.startAgent()
                            }
                        }
                    }
                }

                // Another release of the daemon or of a kernel module: the system was not restarted after an update
                Row {
                    Layout.alignment: Qt.AlignVCenter
                    visible: versionCheck.mismatch
                    spacing: 6

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "⚠"
                        color: "#ffb347"
                    }

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "Restart needed"
                        font.bold: true
                        color: "#ffb347"

                        HoverHandler {
                            id: versionHover
                        }

                        ThemedToolTip {
                            visible: versionHover.hovered
                            delay: 300
                            text: versionCheck.text
                        }
                    }
                }

                /*
                 * The power mode not owned by the daemon (DAEMON_SETTINGS exclusive_power_mode_state, OWNED = 1):
                 * switched off in Settings (orange) or not working (red: no device, held by another process, an
                 * error); hidden with the control, without the daemon and with an older daemon (no state)
                 */
                Row {
                    id: exclusiveState

                    readonly property bool   reported: appState.connected && daemonSettings.available &&
                                                       daemonSettings.present("exclusive_power_mode_state", daemonSettings.revision)
                    readonly property bool   switchedOn: daemonSettings.value("exclusive_power_mode", daemonSettings.revision) === true
                    readonly property int    ownerState: Number(daemonSettings.value("exclusive_power_mode_state", daemonSettings.revision) ?? 0)
                    readonly property string ownerError: String(daemonSettings.value("exclusive_power_mode_error", daemonSettings.revision) ?? "")
                    readonly property bool   failed: switchedOn && ownerState !== 1
                    readonly property color  stateColor: failed ? "#e5534b" : "#ffb347"

                    Layout.alignment: Qt.AlignVCenter
                    visible: reported && (!switchedOn || failed)
                    spacing: 6

                    DataSource {
                        id: daemonSettings

                        dataType: "DAEMON_SETTINGS"
                    }

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "⚠"
                        color: exclusiveState.stateColor
                    }

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        // EXCLUSIVE_POWER_MODE_BUSY = 3: held by another process (the error names it)
                        text: exclusiveState.failed && exclusiveState.ownerState === 3 ? "Power mode held by another process" : "Power mode not protected"
                        font.bold: true
                        font.underline: exclusiveHover.hovered
                        color: exclusiveState.stateColor

                        HoverHandler {
                            id: exclusiveHover

                            cursorShape: Qt.PointingHandCursor
                        }

                        TapHandler {
                            onTapped: shell.currentPage = shell.pages.findIndex(page => page.name === "Settings")
                        }

                        ThemedToolTip {
                            visible: exclusiveHover.hovered
                            delay: 300
                            text: (exclusiveState.failed
                                   ? "Exclusive power mode control is not active: " + exclusiveState.ownerError
                                     + (exclusiveState.ownerState === 3 ? "\nThe application can not change the power mode until that program ends."
                                                                   : "\nRestart the computer after an update.")
                                   : "Exclusive power mode control is switched off: other programs (power-profiles-daemon, tuned, "
                                     + "the power profiles of the desktop) may change the power mode; with tuned the light of the "
                                     + "mode may show a wrong mode.")
                                  + "\nClick to open Settings."
                        }
                    }
                }

                // Power profile (Lenovo Legion driver)
                Row {
                    id: profileState

                    Layout.alignment: Qt.AlignVCenter
                    visible: appState.connected && powerProfile.available && active !== null
                    spacing: 8

                    DataSource {
                        id: powerProfile

                        dataType: "POWER_PROFILE"
                    }

                    readonly property FieldModel profile: powerProfile.field("current_value", powerProfile.revision)
                    readonly property var active: {
                        if (profile === null)
                            return null

                        for (const choice of profile.choices)
                            if (profile.value === choice.value)
                                return choice

                        return null
                    }

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 1
                        height: 16
                        color: theme.groupBorder
                    }

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 10
                        height: 10
                        radius: 3
                        color: profileState.active !== null && profileState.active.color !== undefined ? profileState.active.color : theme.accent
                    }

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "Power profile: " + (profileState.active !== null ? profileState.active.text : "")
                        color: theme.text
                    }
                }

                // The active saved profile (the daemon clears it after a manual change which does not match it)
                Row {
                    id: activeProfile

                    readonly property string name: String(profiles.value("active", profiles.revision) ?? "")

                    Layout.alignment: Qt.AlignVCenter
                    visible: appState.connected && name.length > 0
                    spacing: 8

                    DataSource {
                        id: profiles

                        dataType: "PROFILES"
                    }

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 1
                        height: 16
                        color: theme.groupBorder
                    }

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "Profile: <b>" + activeProfile.name.replace(/&/g, "&amp;").replace(/</g, "&lt;") + "</b>"
                        textFormat: Text.StyledText
                        color: theme.text

                        HoverHandler {
                            id: activeProfileHover
                        }

                        ThemedToolTip {
                            visible: activeProfileHover.hovered
                            delay: 500
                            text: "Active profile\nThe saved profile loaded last; all its settings are still set. A manual change which does not match it (or Fn+Q to another power mode) clears it."
                        }
                    }
                }

                Item {
                    Layout.fillWidth: true
                }

                BatteryIndicator {
                    Layout.alignment: Qt.AlignVCenter
                    visible: appState.connected
                }

                Label {
                    Layout.alignment: Qt.AlignVCenter
                    text: "v" + appState.version
                    color: theme.disabledText
                }
            }
        }
    }

    AboutDialog {
        id: about
    }
}
