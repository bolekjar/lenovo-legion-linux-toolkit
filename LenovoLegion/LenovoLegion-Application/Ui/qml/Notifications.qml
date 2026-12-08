// SPDX-License-Identifier: GPL-2.0
// Notifications at the bottom right over the page, one format for all of them:
//  - the kind: "error" (default, failed requests of the groups), "warning" (done in part, a limited state), "info"
//    (a state, e.g. the camera shutter) and "success" (a command done, e.g. "Profile saved"): the color, the symbol and
//    the time shown (15 s, 10 s, 3 s, 3 s; the mouse over a notification stops the time, it starts again when the mouse
//    leaves),
//  - the title: the area (the group, "Profiles", "Settings", "Daemon", ...),
//  - the message: the headline (what happened, bold), the items (one per value, lines "- ") and the explanation (why,
//    what to do; the next lines). A text of the daemon is split the same way (parse()).
// The same message again only restarts its time. A notification of a state (key, e.g. the camera shutter) replaces the
// previous one of the same key: always a new notification of the current state.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: host

    readonly property var timeouts: ({ "error": 15000, "warning": 10000, "info": 3000, "success": 3000 })
    readonly property var colors:   ({ "error": "#e5534b", "warning": "#ffb347", "info": "#58a6ff", "success": "#3fb950" })
    readonly property var symbols:  ({ "error": "✕", "warning": "!", "info": "i", "success": "✓" })

    function notify(title, message, kind, key) {
        const type     = timeouts[kind] !== undefined ? kind : "error"
        const stateKey = key ?? ""
        const text     = String(message ?? "")

        for (let i = messages.count - 1; i >= 0; --i) {
            if (stateKey.length > 0) {
                if (messages.get(i).key === stateKey)
                    messages.remove(i)
            } else if (messages.get(i).title === title && messages.get(i).text === text) {
                messages.setProperty(i, "stamp", Date.now())
                return
            }
        }

        const parts = parse(text)

        messages.append({ title: title, text: text, headline: parts.headline, items: parts.items.join("\n"),
                          detail: parts.detail, kind: type, stamp: Date.now(), key: stateKey, paused: false })
    }

    /*
     * A message as the headline, the items and the explanation:
     *  - the lines of the text: the first one is the headline, the lines "- " the items, the others the explanation
     *    (the format of the errors of the daemon, e.g. "Not set\n- GPU configurable TGP: ...\nThe firmware ..."),
     *  - one line: the first sentence is the headline, the rest the explanation,
     *  - the name of a daemon module before the text ("IntelMSR: ...") is removed,
     *  - a technical error of the daemon ("... error !") is shown as the explanation of a general headline.
     */
    function parse(text) {
        let value = text.trim().replace(/^[A-Z][A-Za-z0-9]*:\s+/, "")
        const technical = /\s!$/.test(value)

        value = value.replace(/\s*!$/, "")

        const lines = value.split("\n").map(line => line.trim()).filter(line => line.length > 0)
        let headline = lines.length > 0 ? lines[0] : ""
        const items = []
        const detail = []

        for (const line of lines.slice(1)) {
            if (line.startsWith("- "))
                items.push(line.slice(2))
            else
                detail.push(line)
        }

        if (technical && lines.length === 1)
            return { headline: "The daemon could not process the request", items: [], detail: capitalize(headline) }

        // One line: the first sentence (". " before a capital letter) is the headline
        if (lines.length === 1) {
            const sentence = headline.search(/\.\s+[A-Z]/)

            if (sentence > 0) {
                detail.push(headline.slice(sentence + 1).trim())
                headline = headline.slice(0, sentence + 1)
            }
        }

        return { headline: capitalize(headline), items: items, detail: detail.join(" ") }
    }

    function capitalize(text) {
        return text.length > 0 ? text.charAt(0).toUpperCase() + text.slice(1) : text
    }

    ListModel {
        id: messages
    }

    // Removes the expired notifications (not the one under the mouse)
    Timer {
        interval: 250
        repeat: true
        running: messages.count > 0
        onTriggered: {
            for (let i = messages.count - 1; i >= 0; --i) {
                const message = messages.get(i)

                if (!message.paused && Date.now() - message.stamp >= host.timeouts[message.kind])
                    messages.remove(i)
            }
        }
    }

    Column {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        spacing: 8

        Repeater {
            model: messages

            delegate: Rectangle {
                id: notification

                required property int    index
                required property string title
                required property string headline
                required property string items
                required property string detail
                required property string kind

                readonly property color kindColor: host.colors[kind]

                width: Math.min(440, host.width)
                height: content.implicitHeight + 20

                radius: theme.radius
                color: theme.groupBackground
                border.width: 2
                border.color: kindColor

                // The mouse over the notification stops its time, it starts again when the mouse leaves
                HoverHandler {
                    onHoveredChanged: {
                        messages.setProperty(notification.index, "paused", hovered)

                        if (!hovered)
                            messages.setProperty(notification.index, "stamp", Date.now())
                    }
                }

                RowLayout {
                    id: content

                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 10

                    // The symbol of the kind
                    Rectangle {
                        Layout.alignment: Qt.AlignTop
                        Layout.preferredWidth: 22
                        Layout.preferredHeight: 22
                        radius: 11
                        color: notification.kindColor

                        Label {
                            anchors.centerIn: parent
                            text: host.symbols[notification.kind]
                            font.bold: true
                            font.pixelSize: theme.fontPixelSize
                            color: "#ffffff"
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3

                        // The area
                        Label {
                            Layout.fillWidth: true
                            visible: notification.title.length > 0
                            text: notification.title
                            font.pixelSize: theme.fontPixelSize - 1
                            color: notification.kindColor
                            elide: Text.ElideRight
                        }

                        // What happened
                        Label {
                            Layout.fillWidth: true
                            visible: notification.headline.length > 0
                            text: notification.headline
                            font.bold: true
                            font.pixelSize: theme.fontPixelSize
                            color: theme.text
                            wrapMode: Text.Wrap
                        }

                        // One line per value
                        Repeater {
                            model: notification.items.length > 0 ? notification.items.split("\n") : []

                            delegate: RowLayout {
                                required property string modelData

                                Layout.fillWidth: true
                                Layout.leftMargin: 4
                                spacing: 6

                                Label {
                                    Layout.alignment: Qt.AlignTop
                                    text: "•"
                                    font.pixelSize: theme.fontPixelSize
                                    color: theme.text
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: modelData
                                    font.pixelSize: theme.fontPixelSize
                                    color: theme.text
                                    wrapMode: Text.Wrap
                                }
                            }
                        }

                        // Why, what to do
                        Label {
                            Layout.fillWidth: true
                            Layout.topMargin: 2
                            visible: notification.detail.length > 0
                            text: notification.detail
                            font.pixelSize: theme.fontPixelSize - 1
                            color: theme.text
                            opacity: 0.75
                            wrapMode: Text.Wrap
                        }
                    }

                    ToolButton {
                        Layout.alignment: Qt.AlignTop
                        text: "✕"
                        font.pixelSize: theme.fontPixelSize
                        palette.buttonText: theme.text
                        onClicked: messages.remove(notification.index)
                    }
                }
            }
        }
    }
}
