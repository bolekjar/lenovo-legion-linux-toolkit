// SPDX-License-Identifier: GPL-2.0
// Group of a check of the configuration of the system (GPU_CONFIG: for the discrete GPU, POWER_CONFIG: for the power
// settings of the CPU): the problems (warning, conflict) with their explanation, the files and lines found, the advice
// and the fix of the daemon (its steps confirmed first), the checks which are OK folded. The messages of the checks have
// the same structure (checks: id, state, title, detail, advice, fix; the command apply_fixes). The changes of the system
// made by the fixes and still in effect (changes: id, title, undo; the command undo_changes) are listed with their undo.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import LenovoLegion.Ui 1.0

Section {
    id: root

    // The data type of the check (GPU_CONFIG, POWER_CONFIG), what it checks in the texts ("for the discrete GPU"),
    // read again every 10 s while active (the page shown)
    property string checkType
    property string subject
    property bool   active: true

    hideWhenAbsent: true
    source: DataSource {
        id: config

        dataType: root.checkType
        interval: root.active ? 10000 : 0
    }

    readonly property var checks: config.available ? (config.data("checks", config.revision) ?? []) : []
    readonly property var problems: checks.filter(check => (check.state ?? 0) > 0).sort((a, b) => (b.state ?? 0) - (a.state ?? 0))
    readonly property var passed: checks.filter(check => (check.state ?? 0) === 0)
    property bool showPassed: false

    readonly property var stateColors: ["#4fbf86", "#ffb347", "#ff5c5c"]

    // The problems the daemon can fix (the steps of the fix in check.fix)
    readonly property var fixable: problems.filter(check => (check.fix ?? []).length > 0)

    // The changes of the system made by the fixes, still in effect (the steps of the undo in change.undo)
    readonly property var changes: config.available ? (config.data("changes", config.revision) ?? []) : []

    // Confirmation of an undo: what it does step by step, then the command of the daemon
    function confirmUndo(change) {
        fixConfirm.ask("Undo: " + change.title,
                       "The daemon changes the configuration of the system back:\n\n" + (change.undo ?? []).map(step => "• " + step).join("\n"),
                       "Undo", false,
                       () => {
                           config.sendCommand({ "undo_changes": [change.id] }, () => config.reload())
                       })
    }

    // Confirmation of the fixes: what they do step by step, then the command of the daemon
    function confirmFixes(checks) {
        const steps = []

        for (const check of checks)
            for (const step of check.fix)
                steps.push("• " + step)

        fixConfirm.ask(checks.length === 1 ? "Fix: " + checks[0].title : "Fix " + checks.length + " problems",
                       "The daemon changes the configuration of the system:\n\n" + steps.join("\n"),
                       "Fix", true,
                       () => {
                           config.sendCommand({ "apply_fixes": checks.map(check => check.id) }, () => config.reload())
                       })
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 10

        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: root.problems.length > 0 ? theme.text : theme.disabledText
            text: root.problems.length === 0
                  ? "✓ The configuration of the system is fine " + root.subject + "."
                  : root.problems.length === 1 ? "1 problem of the configuration " + root.subject + ":"
                  : root.problems.length + " problems of the configuration " + root.subject + ":"
        }

        ThemedButton {
            visible: root.fixable.length > 1
            text: "Fix all (" + root.fixable.length + ")…"
            onClicked: root.confirmFixes(root.fixable)
        }
    }

    // A problem: its state, title, the details (files and lines found) and the advice
    Repeater {
        model: root.problems

        delegate: Rectangle {
            id: problem

            required property var modelData

            readonly property color stateColor: root.stateColors[modelData.state ?? 1]

            Layout.fillWidth: true
            implicitHeight: problemColumn.implicitHeight + 20
            radius: theme.radius
            color: theme.base
            border.width: 1
            border.color: stateColor
            clip: true

            Rectangle {
                width: 3
                height: parent.height
                color: problem.stateColor
            }

            ColumnLayout {
                id: problemColumn

                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.leftMargin: 14
                anchors.rightMargin: 10
                anchors.topMargin: 10
                spacing: 6

                Label {
                    Layout.fillWidth: true
                    text: ((problem.modelData.state ?? 1) >= 2 ? "✖ " : "⚠ ") + (problem.modelData.title ?? "")
                    font.bold: true
                    color: problem.stateColor
                    wrapMode: Text.Wrap
                }

                // The explanation and below it the files and lines found (after the first line break)
                Label {
                    readonly property string detail: String(problem.modelData.detail ?? "")

                    Layout.fillWidth: true
                    text: detail.split("\n")[0]
                    wrapMode: Text.Wrap
                    font.pixelSize: theme.fontPixelSize - 1
                }

                Rectangle {
                    readonly property var found: String(problem.modelData.detail ?? "").split("\n").slice(1)

                    Layout.fillWidth: true
                    visible: found.length > 0
                    implicitHeight: foundText.implicitHeight + 10
                    radius: 4
                    color: theme.trackBackground

                    TextEdit {
                        id: foundText

                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.margins: 8
                        readOnly: true
                        selectByMouse: true
                        wrapMode: TextEdit.WrapAnywhere
                        text: parent.found.join("\n")
                        font.family: "monospace"
                        font.pixelSize: theme.fontPixelSize - 2
                        color: theme.text
                        selectionColor: theme.accent
                        selectedTextColor: theme.accentText
                    }
                }

                Label {
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: problem.modelData.advice ? "→ " + problem.modelData.advice : ""
                    wrapMode: Text.Wrap
                    font.pixelSize: theme.fontPixelSize - 1
                    color: theme.disabledText
                }

                // The fix of the daemon: its steps shown in the confirmation
                ThemedButton {
                    visible: (problem.modelData.fix ?? []).length > 0
                    text: "Fix…"
                    onClicked: root.confirmFixes([problem.modelData])

                    ThemedToolTip {
                        visible: parent.hovered
                        delay: 500
                        text: (problem.modelData.fix ?? []).join("\n")
                    }
                }
            }
        }
    }

    // The changes made by the fixes with their undo
    Label {
        Layout.topMargin: 4
        visible: root.changes.length > 0
        text: "Changes made by the toolkit:"
        font.pixelSize: theme.fontPixelSize - 1
        color: theme.disabledText
    }

    Repeater {
        model: root.changes

        delegate: RowLayout {
            required property var modelData

            Layout.fillWidth: true
            spacing: 8

            Label {
                Layout.fillWidth: true
                text: "↺ " + (modelData.title ?? "")
                wrapMode: Text.Wrap
                font.pixelSize: theme.fontPixelSize - 1
            }

            ThemedButton {
                text: "Undo…"
                onClicked: root.confirmUndo(modelData)

                ThemedToolTip {
                    visible: parent.hovered
                    delay: 500
                    text: (modelData.undo ?? []).join("\n")
                }
            }
        }
    }

    // The checks which are OK, folded
    Label {
        visible: root.passed.length > 0
        text: (root.showPassed ? "▾ " : "▸ ") + root.passed.length + " checks OK"
        color: passedHover.hovered ? theme.accent : theme.disabledText
        font.pixelSize: theme.fontPixelSize - 1

        HoverHandler {
            id: passedHover

            cursorShape: Qt.PointingHandCursor
        }

        TapHandler {
            onTapped: root.showPassed = !root.showPassed
        }
    }

    Repeater {
        model: root.showPassed ? root.passed : []

        delegate: RowLayout {
            required property var modelData

            Layout.fillWidth: true
            spacing: 8

            Label {
                Layout.alignment: Qt.AlignTop
                text: "✓"
                color: root.stateColors[0]
                font.bold: true
            }

            Label {
                Layout.fillWidth: true
                text: "<b>" + (modelData.title ?? "") + "</b> – " + (modelData.detail ?? "")
                textFormat: Text.StyledText
                wrapMode: Text.Wrap
                font.pixelSize: theme.fontPixelSize - 1
                color: theme.disabledText
            }
        }
    }

    ConfirmDialog {
        id: fixConfirm
    }
}
