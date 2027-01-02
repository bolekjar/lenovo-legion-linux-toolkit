// SPDX-License-Identifier: GPL-2.0
// Page of the generic GUI (toolbar page "Settings"): appearance (theme cards with a preview), the application
// (appSettings: tray, logging; saved at once to LenovoLegionGui.ini) and the daemon (DAEMON_SETTINGS: apply / save the
// settings, exclusive power mode control, the power profile of the desktop, logging; the daemon replaces its settings by the whole message, so all values
// are always sent), Save Current Configuration, Reconnect, Reset to Defaults. Questions in ConfirmDialog, results in
// Notifications.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import LenovoLegion.Ui 1.0

SettingsPage {
    id: page

    title: ""
    changeBar: false
    columnWidth: 560

    DataSource {
        id: daemon

        dataType: "DAEMON_SETTINGS"
    }

    function daemonValue(path) {
        return daemon.available && daemon.value(path, daemon.revision) === true
    }

    // All settings of the daemon with the changes (the daemon replaces its settings by the message)
    function sendDaemon(changes, done) {
        const values = {
            "apply_settings_on_start": daemonValue("apply_settings_on_start"),
            "save_settings_on_exit":   daemonValue("save_settings_on_exit"),
            "debug_logging":           daemonValue("debug_logging"),
            "trace_logging":           daemonValue("trace_logging"),
            "exclusive_power_mode":    daemonValue("exclusive_power_mode"),
            "desktop_power_profile":   daemonValue("desktop_power_profile")
        }

        for (const key in changes)
            values[key] = changes[key]

        const failed = () => {
            notifications.notify("Daemon", daemon.lastError.length > 0 ? daemon.lastError : "The daemon did not accept the settings")
            daemon.reload()
        }

        const sent = daemon.sendCommand(values, ok => {
            if (!ok)
                failed()
            else if (done !== undefined)
                notifications.notify("Daemon", done, "success")
        })

        if (!sent)
            failed()
    }

    // The categories of the desktop notifications are read again after a change of the application settings
    property int notificationsRevision: 0

    // What the notebook has: only its categories of the notifications are shown
    DataSource {
        id: powerProfile

        dataType: "POWER_PROFILE"
    }

    DataSource {
        id: other

        dataType: "OTHER"
    }

    DataSource {
        id: fourZone

        dataType: "KEYBOARD_FOUR_ZONE"
    }

    DataSource {
        id: rgbLogo

        dataType: "RGB_CONTROLLER"
        request: ({ "request_flags": 0x400 })   // REQUEST_LOGO_STATUS
    }

    DataSource {
        id: battery

        dataType: "BATTERY"
    }

    // A category of the notifications the notebook can send (all without the daemon: not known)
    function notificationSupported(category) {
        if (typeof appState === "undefined" || appState === null || !appState.connected)
            return true

        const otherSupported = path => other.available && other.value(path + ".supported", other.revision) === true

        switch (category) {
        case "power-mode":
        case "power-mode-external":
            return powerProfile.available
        case "keyboard":
            // RGB keyboards, the white keyboard backlight of the firmware (Fn+Space reports its levels)
            return fourZone.available || rgbLogo.available || otherSupported("keyboard_backlight")
        case "camera":
            return otherSupported("camera_power")
        case "fn-lock":
            return otherSupported("fn_lock")
        case "key-lock":
            return otherSupported("touch_pad") || otherSupported("win_key")
        case "logo":
            return rgbLogo.available && rgbLogo.value("logo_status.has_logo", rgbLogo.revision) === true
        case "adapter":
        case "charger":
            return battery.available
        default:
            return true
        }
    }

    Connections {
        target: appSettings

        function onChanged() {
            page.notificationsRevision++
        }
    }

    // Colors of the theme previews (Ui/Theme), No Theme: the system palette
    SystemPalette {
        id: system

        colorGroup: SystemPalette.Active
    }

    readonly property var themes: [
        { value: 0, name: "No Theme", hint: "Colors of the system",
          window: system.window, group: system.base, text: system.windowText, accent: system.highlight, accentText: system.highlightedText },
        { value: 1, name: "White", hint: "Bright with blue accents",
          window: "#ffffff", group: "#fafafa", text: "#2d2d30", accent: "#007acc", accentText: "#ffffff" },
        { value: 2, name: "Gray", hint: "Classic gray with green accents",
          window: "#808080", group: "#787878", text: "#e0e0e0", accent: "#3c6844", accentText: "#e0e0e0" },
        { value: 3, name: "Dark", hint: "Dark with orange accents",
          window: "#2d2d30", group: "#3a3a3d", text: "#e0e0e0", accent: "#ff8800", accentText: "#ffffff" }
    ]

    // Row with a choice: title, description and a combo box of [{text, value}] on the right
    component ChoiceRow: RowLayout {
        id: choiceRow

        property string title
        property string description
        property var    choices: []
        property var    value
        signal selected(var value)

        Layout.fillWidth: true
        Layout.leftMargin: 8
        Layout.rightMargin: 8
        spacing: 12

        ColumnLayout {
            Layout.fillWidth: true
            Layout.preferredWidth: 0
            Layout.minimumWidth: 0
            spacing: 2

            Label {
                Layout.fillWidth: true
                text: choiceRow.title
                font.bold: true
                color: theme.text
                wrapMode: Text.Wrap
            }

            Label {
                Layout.fillWidth: true
                text: choiceRow.description
                color: theme.disabledText
                wrapMode: Text.Wrap
            }
        }

        ThemedComboBox {
            implicitWidth: 150
            model: choiceRow.choices.map(choice => choice.text)
            currentIndex: choiceRow.choices.findIndex(choice => choice.value === choiceRow.value)
            onActivated: index => choiceRow.selected(choiceRow.choices[index].value)
        }
    }

    // Row with a switch: title, description, the whole row toggles
    component SwitchRow: Rectangle {
        id: row

        property string title
        property string description
        property bool   checked
        signal toggled(bool checked)

        Layout.fillWidth: true
        implicitHeight: rowLayout.implicitHeight + 12
        radius: theme.inputRadius
        color: rowHover.hovered && row.enabled ? theme.itemHoverBackground : "transparent"
        opacity: enabled ? 1 : 0.5

        HoverHandler {
            id: rowHover
        }

        // The whole row toggles (over the switch: one toggle per click)
        MouseArea {
            anchors.fill: parent
            z: 1
            enabled: row.enabled
            cursorShape: Qt.PointingHandCursor
            onClicked: row.toggled(!row.checked)
        }

        RowLayout {
            id: rowLayout

            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 8
            spacing: 12

            // The texts wrap, they do not widen the row (the switch stays inside of the group)
            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                Layout.minimumWidth: 0
                spacing: 2

                Label {
                    Layout.fillWidth: true
                    text: row.title
                    font.bold: true
                    color: rowHover.hovered && row.enabled ? theme.itemHoverText : theme.text
                    wrapMode: Text.Wrap
                }

                Label {
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: row.description
                    color: rowHover.hovered && row.enabled ? theme.itemHoverText : theme.disabledText
                    wrapMode: Text.Wrap
                }
            }

            ThemedSwitch {
                Layout.alignment: Qt.AlignVCenter
                checked: row.checked
            }
        }
    }

    // Title of the page
    Rectangle {
        id: hero

        Layout.fillWidth: true
        Layout.columnSpan: page.columns
        implicitHeight: heroLayout.implicitHeight + 36

        radius: theme.radius
        border.width: theme.styled ? 2 : 1
        border.color: theme.groupBorder
        gradient: Gradient {
            GradientStop { position: 0.0; color: theme.groupBackground }
            GradientStop { position: 1.0; color: theme.styled ? theme.window : theme.groupBackground }
        }
        clip: true

        Rectangle {
            anchors.fill: parent
            anchors.margins: parent.border.width
            radius: parent.radius
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.0; color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.22) }
                GradientStop { position: 0.6; color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.0) }
            }
        }

        Rectangle {
            x: parent.border.width
            y: parent.radius
            width: 4
            height: parent.height - 2 * parent.radius
            radius: 2
            gradient: Gradient {
                GradientStop { position: 0.0; color: theme.accentHover }
                GradientStop { position: 1.0; color: theme.accent }
            }
        }

        RowLayout {
            id: heroLayout

            anchors.fill: parent
            anchors.margins: 18
            anchors.leftMargin: 28
            spacing: 20

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4

                Label {
                    text: "Settings"
                    font.pixelSize: theme.fontPixelSize + 12
                    font.bold: true
                    color: theme.text
                }

                Label {
                    Layout.fillWidth: true
                    text: "Appearance and behavior of this application and the configuration of the daemon. Changes are saved at once."
                    color: theme.disabledText
                    wrapMode: Text.Wrap
                }
            }

            // Connection to the daemon
            Rectangle {
                id: connectionState

                readonly property color stateColor: daemon.available ? "#3fb950" : "#e5534b"

                implicitWidth: stateRow.implicitWidth + 24
                implicitHeight: stateRow.implicitHeight + 14
                radius: height / 2
                color: Qt.rgba(stateColor.r, stateColor.g, stateColor.b, 0.14)
                border.width: 1
                border.color: stateColor

                Row {
                    id: stateRow

                    anchors.centerIn: parent
                    spacing: 8

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 10
                        height: 10
                        radius: 5
                        color: connectionState.stateColor
                    }

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: daemon.available ? "Daemon connected" : "Daemon not connected"
                        font.bold: true
                        color: theme.text
                    }
                }
            }
        }
    }

    // Theme cards: a small window in the colors of the theme
    Section {
        Layout.fillWidth: true
        Layout.columnSpan: page.columns
        title: "Appearance"

        GridLayout {
            Layout.fillWidth: true
            columns: Math.max(1, Math.min(4, Math.floor((width + columnSpacing) / (180 + columnSpacing))))
            columnSpacing: 12
            rowSpacing: 12

            Repeater {
                model: page.themes

                delegate: AbstractButton {
                    id: themeCard

                    required property var modelData

                    readonly property bool current: appSettings.theme === modelData.value

                    // The same width of all cards
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    padding: 10
                    hoverEnabled: true
                    onClicked: appSettings.theme = modelData.value

                    background: Rectangle {
                        radius: theme.radius
                        color: themeCard.hovered ? theme.itemHoverBackground : theme.window
                        border.width: themeCard.current ? 3 : 1
                        border.color: themeCard.current ? theme.accentHover : themeCard.hovered ? theme.accent : theme.groupBorder
                    }

                    contentItem: ColumnLayout {
                        id: cardColumn

                        spacing: 8

                        // Preview: window, title tab, group with lines of text, a button
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: 86
                            radius: 6
                            color: themeCard.modelData.window
                            border.width: 1
                            border.color: Qt.rgba(0, 0, 0, 0.25)
                            clip: true

                            Rectangle {
                                x: 10
                                y: 10
                                width: 54
                                height: 12
                                radius: 3
                                color: themeCard.modelData.accent
                            }

                            Rectangle {
                                x: 10
                                y: 22
                                width: parent.width - 20
                                height: parent.height - 32
                                radius: 4
                                color: themeCard.modelData.group
                                border.width: 1
                                border.color: Qt.rgba(0, 0, 0, 0.15)

                                Column {
                                    x: 8
                                    y: 9
                                    spacing: 6

                                    Repeater {
                                        model: [0.7, 0.5, 0.6]

                                        delegate: Rectangle {
                                            required property real modelData

                                            width: (themeCard.availableWidth - 40) * modelData
                                            height: 4
                                            radius: 2
                                            color: themeCard.modelData.text
                                            opacity: 0.6
                                        }
                                    }
                                }

                                Rectangle {
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    anchors.margins: 8
                                    width: 36
                                    height: 14
                                    radius: 4
                                    color: themeCard.modelData.accent
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 0

                                Label {
                                    text: themeCard.modelData.name
                                    font.bold: true
                                    color: themeCard.hovered ? theme.itemHoverText : theme.text
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: themeCard.modelData.hint
                                    color: themeCard.hovered ? theme.itemHoverText : theme.disabledText
                                    elide: Text.ElideRight
                                }
                            }

                            // Selected theme
                            Rectangle {
                                Layout.alignment: Qt.AlignTop
                                implicitWidth: 20
                                implicitHeight: 20
                                radius: 10
                                visible: themeCard.current
                                color: theme.accent

                                Text {
                                    anchors.centerIn: parent
                                    text: "✓"
                                    font.pixelSize: 12
                                    font.bold: true
                                    color: theme.accentText
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // Application and Daemon: the same width of the columns, not by the length of the texts
    Section {
        Layout.fillWidth: true
        Layout.preferredWidth: 0
        Layout.alignment: Qt.AlignTop
        title: "Application"

        SwitchRow {
            title: "Start minimized"
            description: "Start in the system tray without showing the window."
            checked: appSettings.startMinimized
            onToggled: value => appSettings.startMinimized = value
        }

        SwitchRow {
            title: "Minimize to tray on close"
            description: "Closing the window keeps the application running in the system tray."
            checked: appSettings.minimizeToTray
            onToggled: value => appSettings.minimizeToTray = value
        }

        SwitchRow {
            title: "Debug logging"
            description: "More messages in the log of the application."
            checked: appSettings.debugLogging
            onToggled: value => appSettings.debugLogging = value
        }

        SwitchRow {
            title: "Trace logging"
            description: "All messages in the log of the application (large logs, for bug reports)."
            checked: appSettings.traceLogging
            onToggled: value => appSettings.traceLogging = value
        }
    }

    Section {
        Layout.fillWidth: true
        Layout.preferredWidth: 0
        Layout.alignment: Qt.AlignTop
        title: "Daemon"
        source: daemon
        // Reconnect stays usable without the connection, the switches are disabled
        showUnavailable: false

        SwitchRow {
            enabled: daemon.available
            title: "Apply saved settings on start"
            description: "The daemon applies the saved hardware configuration when it starts (after a reboot)."
            checked: page.daemonValue("apply_settings_on_start")
            onToggled: value => page.sendDaemon({ "apply_settings_on_start": value })
        }

        SwitchRow {
            enabled: daemon.available
            title: "Save settings on exit"
            description: "The daemon saves the current hardware configuration when it stops."
            checked: page.daemonValue("save_settings_on_exit")
            onToggled: value => page.sendDaemon({ "save_settings_on_exit": value })
        }

        SwitchRow {
            // EXCLUSIVE_POWER_MODE_OWNED = 1; switched on but not owned: why
            readonly property int    ownerState: Number(daemon.value("exclusive_power_mode_state", daemon.revision) ?? 0)
            readonly property string ownerError: String(daemon.value("exclusive_power_mode_error", daemon.revision) ?? "")

            enabled: daemon.available
            title: "Exclusive power mode control"
            description: "Only this application changes the power mode: other programs (power profiles of the desktop, "
                         + "power-profiles-daemon, tuned) are refused and told. Fn+Q and the firmware still change it."
                         + (checked && ownerState !== 1 && ownerError.length > 0 ? "\nNot active: " + ownerError : "")
            checked: page.daemonValue("exclusive_power_mode")
            // Switching off asked first (the switch shows the state of the daemon: nothing changes on Cancel)
            onToggled: value => {
                if (value) {
                    page.sendDaemon({ "exclusive_power_mode": true })
                    return
                }

                confirm.ask("Switch Off Exclusive Power Mode Control",
                            "Other programs (power-profiles-daemon, tuned, the power profiles of the desktop) will be able to "
                            + "change the power mode: they may replace the mode set here or by Fn+Q, with tuned the light of the "
                            + "mode may show a wrong mode. Their changes are told with the name of the program.",
                            "Switch Off", true, () => page.sendDaemon({ "exclusive_power_mode": false }))
            }
        }

        SwitchRow {
            enabled: daemon.available
            title: "Follow the power profile of the desktop"
            description: "The power profile of the desktop (its widget, powerprofilesctl: power-profiles-daemon, tuned-ppd, "
                         + "tlp-pd) sets the power mode: power-saver Quiet, balanced Balanced, performance Performance; the "
                         + "desktop shows the power mode set here or by Fn+Q. A desktop which switches its profile itself (at "
                         + "the login, on the charger, on a low battery) changes the power mode then too."
            checked: page.daemonValue("desktop_power_profile")
            onToggled: value => page.sendDaemon({ "desktop_power_profile": value })
        }

        SwitchRow {
            enabled: daemon.available
            title: "Debug logging"
            description: "More messages in the log of the daemon (journalctl -u lenovo-legion-daemon.service)."
            checked: page.daemonValue("debug_logging")
            onToggled: value => page.sendDaemon({ "debug_logging": value })
        }

        SwitchRow {
            enabled: daemon.available
            title: "Trace logging"
            description: "All messages in the log of the daemon."
            checked: page.daemonValue("trace_logging")
            onToggled: value => page.sendDaemon({ "trace_logging": value })
        }

        // Buttons: next to each other, under each other in a narrow group
        Flow {
            Layout.fillWidth: true
            Layout.topMargin: 6
            spacing: 8

            ThemedButton {
                text: "Save Current Configuration"
                enabled: daemon.available
                onClicked: confirm.ask("Save Configuration",
                                       "Save the current hardware configuration (power profile, power limits, fan curve, CPU and GPU settings) to the configuration of the daemon?",
                                       "Save", false, () => page.sendDaemon({ "save_now": true }, "Current configuration saved"))
            }

            ThemedButton {
                text: "Reconnect"
                onClicked: {
                    notifications.notify("Daemon", "Connecting to the daemon again", "info")
                    appSettings.reconnectDaemon()
                }
            }
        }
    }

    // Notification agent of the session (LenovoLegion-Agent): its own program, it runs also without the application
    Section {
        Layout.fillWidth: true
        Layout.columnSpan: page.columns
        title: "Notification Agent"

        SwitchRow {
            title: "Desktop notifications"
            description: "The agent of your session shows notifications of the desktop, also when the application is not running. Changes made in the application or by a profile are not told."
            checked: appSettings.desktopNotifications
            onToggled: value => appSettings.desktopNotifications = value
        }

        // Categories of the notifications (the Event of the daemon), saved for the agent
        GridLayout {
            Layout.fillWidth: true
            columns: Math.max(1, Math.min(3, Math.floor((width + columnSpacing) / (320 + columnSpacing))))
            columnSpacing: 12
            rowSpacing: 4

            Repeater {
                model: [
                    { category: "power-mode", title: "Power mode",                description: "Fn+Q or the firmware (e.g. the power adapter) changed the power mode." },
                    { category: "power-mode-external", title: "Power mode set by another program", description: "Not this application or Fn+Q (e.g. power profiles of the desktop at the login): the profile it left or the previous mode one click away. With the exclusive power mode control: a program refused, once per program." },
                    { category: "keyboard",   title: "Keyboard lighting",         description: "Fn+Space and the backlight keys: the preset or the brightness." },
                    { category: "camera",     title: "Camera",                    description: "The camera switch turned the camera on or off." },
                    { category: "fn-lock",    title: "Fn lock",                   description: "Fn+Esc." },
                    { category: "key-lock",   title: "Touchpad and Windows key",  description: "Their keys enabled or disabled them." },
                    { category: "logo",       title: "Logo light",                description: "The key of the logo light." },
                    { category: "profile",    title: "Automatic profiles",        description: "A profile loaded by the automatic switching." },
                    { category: "profile-command", title: "Profile commands failed", description: "The command of a profile (Profiles, Command) did not start or ended with an error." },
                    { category: "adapter",    title: "Low wattage power adapter", description: "The performance of the notebook is limited." },
                    { category: "charger",    title: "Power adapter",             description: "Connected or disconnected (the desktop usually tells it itself)." }
                ]

                // The same width of all columns
                delegate: SwitchRow {
                    required property var modelData

                    Layout.preferredWidth: 1
                    Layout.alignment: Qt.AlignTop
                    visible: page.notificationSupported(modelData.category)
                    enabled: appSettings.desktopNotifications
                    title: modelData.title
                    description: modelData.description
                    checked: page.notificationsRevision >= 0 && appSettings.notificationEnabled(modelData.category)
                    onToggled: value => appSettings.setNotificationEnabled(modelData.category,value)
                }
            }
        }
    }

    // Power assistant (UiDesign.md 9): settings of the GUI
    Section {
        Layout.fillWidth: true
        Layout.columnSpan: page.columns
        title: "Power Assistant"

        SwitchRow {
            title: "Show the power assistant"
            description: "The bar under the pages of the home page tells what the settings really give and warns of conflicts, also of changes not applied yet."
            checked: advisor.enabled
            onToggled: value => advisor.enabled = value
        }

        // Collected by the daemon (module PowerStatistics), saved with the settings of the daemon
        DataSource {
            id: statistics

            dataType: "POWER_STATISTICS"
            interval: 5000      // the number of the collected samples grows
        }

        SwitchRow {
            visible: statistics.available
            title: "Collect power statistics"
            description: "The daemon samples the CPU power, temperature and throttling (and the NVIDIA GPU power while the application runs) and keeps the last 10 minutes in memory. The assistant compares them with the settings, the HW monitor shows its history right when it opens. The default is on."
            checked: statistics.value("enabled", statistics.revision) === true
            onToggled: value => advisor.setStatisticsEnabled(value)
        }

        // How often the daemon samples (saved by the daemon, a change starts the collection again)
        ChoiceRow {
            visible: statistics.available && statistics.value("enabled", statistics.revision) === true
            title: "Sampling interval"
            description: "How often the daemon takes a sample. Shorter catches shorter peaks with a little more work of the daemon; a change starts the collection again."
            choices: [
                { text: "0.5 s", value: 500 },
                { text: "1 s (default)", value: 1000 },
                { text: "2 s", value: 2000 },
                { text: "5 s", value: 5000 }
            ]
            value: statistics.value("sample_interval_ms", statistics.revision)
            onSelected: value => statistics.applyValues({ "sample_interval_ms": value })
        }

        // Length of the history of the HW monitor (module HWMon, saved by the daemon)
        DataSource {
            id: hwMonitor

            dataType: "HW_MONITORING"
        }

        ChoiceRow {
            visible: statistics.available && statistics.value("enabled", statistics.revision) === true && hwMonitor.available
            title: "History of the HW monitor"
            description: "How long the daemon keeps the history of the charts of the HW monitor (a sample every second); the charts show it when the page opens."
            choices: [
                { text: "10 min (default)", value: 10 },
                { text: "30 min", value: 30 }
            ]
            value: hwMonitor.value("history_minutes", hwMonitor.revision)
            onSelected: value => hwMonitor.applyValues({ "history_minutes": value })
        }

        // How often the assistant reads the statistics (setting of the application)
        ChoiceRow {
            visible: statistics.available && statistics.value("enabled", statistics.revision) === true
            title: "Refresh of the measured values"
            description: "How often the power assistant reads the statistics of the daemon while the application runs."
            choices: [
                { text: "1 s", value: 1000 },
                { text: "2 s", value: 2000 },
                { text: "5 s (default)", value: 5000 },
                { text: "10 s", value: 10000 },
                { text: "30 s", value: 30000 }
            ]
            value: advisor.statisticsRefreshMs
            onSelected: value => advisor.statisticsRefreshMs = value
        }

        RowLayout {
            Layout.fillWidth: true
            visible: statistics.available && statistics.value("enabled", statistics.revision) === true
            spacing: 12

            Label {
                Layout.fillWidth: true
                text: "Collected " + Math.round(statistics.value("sample_count", statistics.revision) * (statistics.value("sample_interval_ms", statistics.revision) || 1000) / 1000) + " s of the last 10 minutes."
                color: theme.disabledText
                wrapMode: Text.Wrap
            }

            ThemedButton {
                text: "Reset Statistics"
                onClicked: {
                    statistics.applyValues({ "reset": "all" })
                    notifications.notify("Power Assistant", "The collected statistics were reset", "success")
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            Label {
                Layout.fillWidth: true
                text: advisor.ignoredCount > 0 ? advisor.ignoredCount + (advisor.ignoredCount === 1 ? " ignored finding is" : " ignored findings are") + " not shown."
                                               : "No ignored findings."
                color: theme.disabledText
                wrapMode: Text.Wrap
            }

            ThemedButton {
                text: "Show Ignored Again"
                enabled: advisor.ignoredCount > 0
                onClicked: advisor.restoreIgnored()
            }
        }
    }

    Section {
        Layout.fillWidth: true
        Layout.columnSpan: page.columns
        title: "Reset"

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            Label {
                Layout.fillWidth: true
                text: "Reset the settings of the application (theme, tray, logging), of the power assistant (on, no ignored findings, statistics collected every 1 s and read every 5 s) and of the daemon (apply the settings on start, save them on exit, exclusive power mode control, the power profile of the desktop not followed, no debug logging) to their defaults. The hardware settings and the saved profiles are not changed."
                color: theme.disabledText
                wrapMode: Text.Wrap
            }

            ThemedButton {
                text: "Reset to Defaults"
                onClicked: confirm.ask("Reset to Defaults", "Reset the settings of the application, of the power assistant and of the daemon to their default values?",
                                       "Reset", true, () => {
                    appSettings.resetToDefaults()
                    advisor.resetToDefaults()

                    // The daemon only while connected (the page opens also without it)
                    if (daemon.available)
                        page.sendDaemon({ "apply_settings_on_start": true, "save_settings_on_exit": true,
                                          "exclusive_power_mode": true, "desktop_power_profile": false,
                                          "debug_logging": false, "trace_logging": false })

                    notifications.notify("Settings", daemon.available ? "Settings reset to defaults"
                                                                      : "Settings of the application reset to defaults\nThe daemon is not connected, its settings were not reset.",
                                         daemon.available ? "success" : "warning")
                })
            }
        }
    }

    ConfirmDialog {
        id: confirm
    }

    // Bottom right over the page
    Notifications {
        id: notifications

        parent: page
        z: 100
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.rightMargin: 24
        anchors.bottomMargin: 24
        width: 380
        height: parent.height / 2
    }
}
