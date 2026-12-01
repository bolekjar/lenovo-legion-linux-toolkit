// SPDX-License-Identifier: GPL-2.0
// CPU threads the same as CPUControl of the widget pages:
//  - grid of the threads (8 rows), P-threads, E-threads (CPU topology) and disabled threads (offline in the data),
//  - "Show threads" filters the grid, Threads (Enabled / Disabled) and the governor are applied to the shown threads,
//  - per thread: Enabled (CPU0 can not be switched off), governor of the thread,
//  - SMT switch (written immediately, "on" switches all sibling threads on, see the CPUSMT daemon module),
//  - Apply sends the changed threads only (elements of cpus by index, the daemon skips empty ones).
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import LenovoLegion.Ui 1.0
import "CellLayout.js" as CellLayout

Section {
    id: grid

    property DataSource topology    // CPU_TOPOLOGY
    property DataSource smt         // CPU_SMT

    title: "CPU Control"
    applyBar: true
    stretchContent: true   // the cells scroll in ScrollArea, the controls stay visible

    source: DataSource {
        id: options

        dataType: "CPU_OPTIONS"
    }

    // Colors of the widget page (ThreadControl, not part of the themes)
    readonly property var  kindBackground: ({ "P": "#3D2B1F", "E": "#393939", "D": "transparent" })
    readonly property var  kindName:       ({ "P": "P-Thread", "E": "E-Thread", "D": "D-Thread" })

    readonly property int  cpuCount:    (options.count("cpus", options.revision))
    readonly property var  performance: (ranges("active_cpus_core"))
    readonly property var  efficient:   (ranges("active_cpus_atom"))
    readonly property bool hybrid:      performance.length > 0 && efficient.length > 0

    // Only filters which show some thread: Enabled / Disabled when the threads differ, P / E on a hybrid CPU
    readonly property bool anyDisabled: kinds.includes("D")
    readonly property var  filters: (anyDisabled ? ["ALL", "Enabled", "Disabled"] : ["ALL"]).concat(hybrid ? ["Performance", "Efficiency"] : [])
    property string        filter:  "ALL"

    readonly property var  kinds:       (threadKinds())
    readonly property var  titleColors: (threadTitleColors())

    function ranges(field) {
        const cpus = []

        for (let range = 0; range < topology.count(field, topology.revision); ++range) {
            const min = topology.value(field + "[" + range + "].cpu_min", topology.revision)
            const max = topology.value(field + "[" + range + "].cpu_max", topology.revision)

            for (let cpu = min; cpu <= max; ++cpu)
                cpus.push(cpu)
        }

        return cpus
    }

    /*
     * Kind of the threads by the data from the daemon: D = offline, P/E = CPU topology
     */
    function threadKinds() {
        const result = []

        for (let cpu = 0; cpu < cpuCount; ++cpu) {
            if (!options.daemonValue("cpus[" + cpu + "].cpu_online", options.revision))
                result.push("D")
            else if (efficient.includes(cpu))
                result.push("E")
            else
                result.push("P")
        }

        return result
    }

    /*
     * Title color changes with the core (white/black), threads in the order P, E, D (the same as CPUControl)
     */
    function threadTitleColors() {
        const colors = []
        const order = []
        let color = 0
        let core = 0

        for (const kind of ["P", "E", "D"])
            for (let cpu = 0; cpu < cpuCount; ++cpu)
                if (kinds[cpu] === kind)
                    order.push(cpu)

        for (const cpu of order) {
            const coreId = options.daemonValue("cpus[" + cpu + "].cpu_core_id", options.revision)

            if (coreId !== core) {
                color = (color + 1) % 2
                core = coreId
            }

            colors[cpu] = kinds[cpu] === "D" ? "#333066" : (color === 0 ? "white" : "black")
        }

        return colors
    }

    function shownKinds() {
        switch (filter) {
        case "Enabled":     return ["P", "E"]
        case "Disabled":    return ["D"]
        case "Performance": return ["P"]
        case "Efficiency":  return ["E"]
        default:            return ["P", "E", "D"]
        }
    }

    function shown(cpu) {
        return shownKinds().includes(kinds[cpu])
    }

    /*
     * After new data (Apply of Disable/Enable, daemon notification) the filter can show nothing: "Efficiency"
     * after the E-threads were disabled (the topology has no active E-threads, the filter is not offered),
     * "Disabled" after all threads were enabled. Back to ALL the same as the widget page (refresh starts with ALL).
     */
    function checkFilter() {
        if (filter === "ALL")
            return

        if (!filters.includes(filter)) {
            filter = "ALL"
            return
        }

        for (let cpu = 0; cpu < cpuCount; ++cpu)
            if (shown(cpu))
                return

        filter = "ALL"
    }

    onKindsChanged: checkFilter()
    onFiltersChanged: checkFilter()

    function setOnline(enabled) {
        options.beginChanges()   // one notification for all threads
        for (let cpu = 1; cpu < cpuCount; ++cpu)
            if (shown(cpu))
                options.field("cpus[" + cpu + "].cpu_online", options.revision).value = enabled
        options.endChanges()
    }

    // Governor of the shown online threads as set (with a change not applied yet), "" when they differ
    readonly property string shownGovernor: {
        let governor = null

        for (let cpu = 0; cpu < cpuCount; ++cpu) {
            if (!shown(cpu) || kinds[cpu] === "D")
                continue

            const value = options.value("cpus[" + cpu + "].governor", options.revision)

            if (value === undefined || value === "")
                continue

            if (governor !== null && governor !== value)
                return ""

            governor = value
        }

        return governor !== null ? governor : ""
    }

    // Field of the governor of the first thread: the tool tip and the default (the same for all threads)
    readonly property FieldModel governorField: options.field("cpus[0].governor", options.revision)
    readonly property var        defaultGovernor: governorField !== null ? governorField.defaultValue : undefined

    // Reset of the group (the controls are not Fields), all threads regardless of the filter: every thread enabled,
    // the default governor of the mode on the enabled ones (a thread enabled by the reset keeps the governor of the kernel)
    extraDefaults: cpuCount > 0
    extraAtDefault: {
        for (let cpu = 0; cpu < cpuCount; ++cpu) {
            if (options.value("cpus[" + cpu + "].cpu_online", options.revision) === false)
                return false

            if (defaultGovernor !== undefined && kinds[cpu] !== "D"
                && options.value("cpus[" + cpu + "].governor", options.revision) !== defaultGovernor)
                return false
        }

        return true
    }
    onResetExtraDefaults: {
        options.beginChanges()

        for (let cpu = 1; cpu < cpuCount; ++cpu)
            options.field("cpus[" + cpu + "].cpu_online", options.revision).value = true

        if (defaultGovernor !== undefined)
            for (let cpu = 0; cpu < cpuCount; ++cpu)
                if (kinds[cpu] !== "D")
                    options.field("cpus[" + cpu + "].governor", options.revision).value = defaultGovernor

        options.endChanges()
    }

    // Governor of the shown online threads (not of the disabled threads)
    function setGovernor(governor) {
        options.beginChanges()
        for (let cpu = 0; cpu < cpuCount; ++cpu)
            if (shown(cpu) && kinds[cpu] !== "D")
                options.field("cpus[" + cpu + "].governor", options.revision).value = governor
        options.endChanges()
    }

    // State of the shown threads (with the changes not applied yet), CPU0 can not be switched off:
    // "Enabled", "Disabled", "" when they differ (Mixed), "None" when no thread is shown (Disabled without disabled threads)
    readonly property string shownOnline: {
        let online = null

        for (let cpu = 1; cpu < cpuCount; ++cpu) {
            if (!shown(cpu))
                continue

            const value = options.value("cpus[" + cpu + "].cpu_online", options.revision) === true

            if (online !== null && online !== value)
                return ""

            online = value
        }

        return online === null ? "None" : online ? "Enabled" : "Disabled"
    }

    // Width of the longest label of the combo boxes (they are aligned below each other)
    TextMetrics {
        id: selectorLabel

        font.pixelSize: theme.fontPixelSize
        text: "Show threads"
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 12

        // SMT on the left, written immediately
        RowLayout {
            Layout.alignment: Qt.AlignTop
            visible: grid.smt !== null && (grid.smt.count("settable_controls", grid.smt.revision)) > 0
            spacing: 8

            Label {
                text: "SMT (Hyper-Threading)"

                HoverHandler {
                    id: smtHover
                }

                ThemedToolTip {
                    readonly property FieldModel control: grid.smt !== null ? grid.smt.field("control", grid.smt.revision) : null

                    visible: smtHover.hovered && text.length > 0
                    delay: 500
                    text: control !== null ? control.tooltip : ""
                }
            }

            ThemedSwitch {
                checked: grid.smt !== null && (grid.smt.value("active", grid.smt.revision)) !== false
                // "on"/"off" always written (applyValues): "on" switches the sibling threads on also when the control is already "on"
                onToggled: {
                    grid.smt.applyValues({ "control": checked ? "on" : "off" })
                    // The toggle of the user replaced the binding: the state of the daemon again
                    checked = Qt.binding(() => grid.smt !== null && (grid.smt.value("active", grid.smt.revision)) !== false)
                }
            }
        }

        Item {
            Layout.fillWidth: true
        }

        // Selection of the threads and what is set on them, below each other
        GridLayout {
            Layout.alignment: Qt.AlignTop
            columns: 2
            columnSpacing: 12

            Label {
                Layout.preferredWidth: selectorLabel.advanceWidth
                text: "Show threads"
            }

            ThemedComboBox {
                implicitWidth: 220
                model: grid.filters
                currentIndex: grid.filters.indexOf(grid.filter)
                onActivated: index => grid.filter = grid.filters[index]
            }

            Label {
                Layout.preferredWidth: selectorLabel.advanceWidth
                text: "Threads"
            }

            ThemedComboBox {
                id: onlineCombo

                implicitWidth: 220
                model: ["Enabled", "Disabled"]
                // count: evaluated again when the items are created (find() is not tracked)
                currentIndex: count > 0 ? find(grid.shownOnline) : -1
                displayText: currentIndex >= 0 ? currentText : grid.shownOnline === "None" ? "No threads" : "Mixed"
                enabled: grid.shownOnline !== "None"
                onActivated: index => {
                    grid.setOnline(index === 0)
                    // The selection of the user replaced the binding
                    currentIndex = Qt.binding(() => onlineCombo.count > 0 ? onlineCombo.find(grid.shownOnline) : -1)
                }

                ThemedToolTip {
                    visible: parent.hovered
                    delay: 500
                    text: "Switches the shown threads on or off (CPU0 always stays on), applied by Apply.\nMixed: some of the shown threads are enabled, some disabled."
                }
            }

            Label {
                Layout.preferredWidth: selectorLabel.advanceWidth
                text: "Governor"
            }

            ThemedComboBox {
                id: governorCombo

                implicitWidth: 220
                model: (options.repeatedValues("cpus[0].available_governors", options.revision))
                currentIndex: count > 0 ? find(grid.shownGovernor) : -1
                displayText: currentIndex >= 0 ? currentText : grid.shownGovernor === "" && count > 0 ? "Mixed" : ""
                onActivated: index => {
                    grid.setGovernor(textAt(index))
                    // The selection of the user replaced the binding
                    currentIndex = Qt.binding(() => governorCombo.count > 0 ? governorCombo.find(grid.shownGovernor) : -1)
                }

                ThemedToolTip {
                    visible: parent.hovered && text.length > 0
                    delay: 500
                    text: grid.governorField !== null ? grid.governorField.tooltip : ""
                }
            }
        }
    }

    // Shown threads in the order of the CPU numbers
    readonly property var shownThreads: {
        const result = []

        for (let cpu = 0; cpu < cpuCount; ++cpu)
            if (shown(cpu))
                result.push(cpu)

        return result
    }

    // Width of a thread cell (the whole title "P-Thread: 15, CoreId: 11, DieId: 0" fits)
    readonly property int cellWidth: 290

    // Shown cells column by column, the kinds of the threads in their own columns, columns by the width (up to 4)
    ScrollArea {
        GridLayout {
            id: cells

            readonly property int cellColumns: Math.max(1, Math.min(4, Math.floor((width + columnSpacing) / (grid.cellWidth + columnSpacing))))

            // P, E and disabled threads strictly in their own columns
            readonly property var placement: CellLayout.place(["P", "E", "D"].map(kind => grid.shownThreads.filter(cpu => grid.kinds[cpu] === kind)), cellColumns)

            Layout.fillWidth: true

            rowSpacing: 6
            columnSpacing: 6

            Repeater {
                model: grid.cpuCount

                // Cell of a thread: group with the title tab like ThreadControl (QGroupBox, title color by the core,
                // background by the kind of the thread)
                delegate: Section {
                    id: thread

                    required property int index

                    readonly property FieldModel onlineField:   (options.field("cpus[" + index + "].cpu_online", options.revision))
                    readonly property FieldModel governorField: (options.field("cpus[" + index + "].governor", options.revision))

                    // Fixed dark background of P/E-threads: light text in all themes, disabled threads use the theme
                    readonly property color textColor: grid.kinds[index] === "D" ? theme.text : "#e0e0e0"

                    readonly property var position: cells.placement.positions[index] !== undefined ? cells.placement.positions[index] : [0, 0]

                    Layout.row: position[0]
                    Layout.column: position[1]
                    Layout.fillWidth: true
                    Layout.preferredWidth: grid.cellWidth

                    visible: grid.shown(index)

                    title: grid.kindName[grid.kinds[index]] + ": " + index
                           + ", CoreId: " + (options.daemonValue("cpus[" + index + "].cpu_core_id", options.revision))
                           + ", DieId: " + options.daemonValue("cpus[" + index + "].die_id", options.revision)
                    titleColor: grid.titleColors[index]
                    backgroundColor: grid.kindBackground[grid.kinds[index]]

                    // Enabled and the governor in one row
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        // Marks of changed values in a space reserved always (the row does not move when a value is changed)
                        Label {
                            text: "●"
                            color: theme.modified
                            opacity: thread.onlineField !== null && thread.onlineField.modified ? 1 : 0
                        }

                        ThemedCheckBox {
                            Layout.leftMargin: -10
                            text: "Enabled"
                            checked: thread.onlineField !== null && thread.onlineField.value === true
                            enabled: thread.index !== 0
                            onToggled: thread.onlineField.value = checked
                            textColor: thread.onlineField !== null && thread.onlineField.modified ? theme.modified
                                     : enabled ? thread.textColor : theme.disabledText
                        }

                        Item {
                            Layout.fillWidth: true
                        }

                        Label {
                            visible: thread.governorField !== null && thread.governorField.visible
                            text: "●"
                            color: theme.modified
                            opacity: thread.governorField !== null && thread.governorField.modified ? 1 : 0
                        }

                        Label {
                            Layout.leftMargin: -8
                            visible: thread.governorField !== null && thread.governorField.visible
                            text: "Governor: " + (thread.governorField !== null ? thread.governorField.value : "")
                            color: thread.governorField !== null && thread.governorField.modified ? theme.modified : thread.textColor
                        }
                    }
                }
            }
        }
    }
}
