// SPDX-License-Identifier: GPL-2.0
// CPU threads the same as CPUControl of the widget pages:
//  - cards of the threads (ThreadCard) in columns under the headers of their groups: P-threads, E-threads (CPU topology)
//    and disabled threads (offline in the data),
//  - "Show threads" filters the grid, Threads (Enabled / Disabled) and the governor are applied to the shown threads,
//  - per thread: Enabled switch (CPU0 can not be switched off), core and governor of the thread,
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

    readonly property int  cpuCount:    (options.count("cpus", options.revision))
    readonly property var  performance: (ranges("active_cpus_core"))
    readonly property var  efficient:   (ranges("active_cpus_atom"))
    readonly property bool hybrid:      performance.length > 0 && efficient.length > 0

    // Only filters which show some thread: Enabled / Disabled when the threads differ, P / E on a hybrid CPU
    readonly property bool anyDisabled: kinds.includes("D")
    readonly property var  filters: (anyDisabled ? ["ALL", "Enabled", "Disabled"] : ["ALL"]).concat(hybrid ? ["Performance", "Efficiency"] : [])
    property string        filter:  "ALL"

    readonly property var  kinds:       (threadKinds())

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
    // SMT switched off keeps the sibling threads offline (the kernel does not allow to enable them, the topology of an
    // offline thread is not known): the reset keeps the offline threads then, SMT is its own switch
    readonly property bool smtOff: smt !== null && smt.value("active", smt.revision) === false

    extraAtDefault: {
        for (let cpu = 0; cpu < cpuCount; ++cpu) {
            if (!smtOff && options.value("cpus[" + cpu + "].cpu_online", options.revision) === false)
                return false

            if (defaultGovernor !== undefined && kinds[cpu] !== "D"
                && options.value("cpus[" + cpu + "].governor", options.revision) !== defaultGovernor)
                return false
        }

        return true
    }
    onResetExtraDefaults: {
        options.beginChanges()

        if (!smtOff)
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

    readonly property bool smtSettable: smt !== null && (smt.count("settable_controls", smt.revision)) > 0

    // Controls in two rows on the left, which threads and what is set on them (the grid aligns the labels)
    GridLayout {
        Layout.alignment: Qt.AlignLeft
        columns: 4
        columnSpacing: 12

        Label {
            text: "Show threads"
        }

        ThemedComboBox {
            implicitWidth: 220
            model: grid.filters
            currentIndex: grid.filters.indexOf(grid.filter)
            onActivated: index => grid.filter = grid.filters[index]
        }

        Label {
            Layout.leftMargin: 24   // gap between the pairs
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
            text: "Governor"
        }

        ThemedComboBox {
            id: governorCombo

            // Governors of CPU0 (always online); the index from the list (tracked, find() is not): the governor stays
            // right when the list changes (intel_pstate passive <-> active offers other governors)
            readonly property var governors: (options.repeatedValues("cpus[0].available_governors", options.revision))

            implicitWidth: 220
            model: governors
            currentIndex: governors.indexOf(grid.shownGovernor)
            displayText: grid.shownGovernor !== "" ? grid.shownGovernor : governors.length > 0 ? "Mixed" : ""

            // A new model resets the current index of the combo box: the binding again
            onModelChanged: currentIndex = Qt.binding(() => governorCombo.governors.indexOf(grid.shownGovernor))

            onActivated: index => {
                grid.setGovernor(textAt(index))
                // The selection of the user replaced the binding
                currentIndex = Qt.binding(() => governorCombo.governors.indexOf(grid.shownGovernor))
            }

            ThemedToolTip {
                visible: parent.hovered && text.length > 0
                delay: 500
                text: grid.governorField !== null ? grid.governorField.tooltip : ""
            }
        }

        // SMT written immediately
        Label {
            Layout.leftMargin: 24   // gap between the pairs
            visible: grid.smtSettable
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
            visible: grid.smtSettable
            checked: grid.smt !== null && (grid.smt.value("active", grid.smt.revision)) !== false
            // "on"/"off" always written (applyValues): "on" switches the sibling threads on also when the control is already "on"
            onToggled: {
                grid.smt.applyValues({ "control": checked ? "on" : "off" })
                // The toggle of the user replaced the binding: the state of the daemon again
                checked = Qt.binding(() => grid.smt !== null && (grid.smt.value("active", grid.smt.revision)) !== false)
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

    // Tool tip of a thread card
    function threadDetails(cpu) {
        const field = { "core": "cpu_core_id", "cluster": "cluster_id", "die": "die_id", "package": "physical_package_id" }
        // An offline thread has no topology (the default 0 of the message would match the core of CPU0)
        const id    = (thread, name) => kinds[thread] === "D" ? undefined : options.daemonValue("cpus[" + thread + "]." + field[name], options.revision)
        const kind  = kinds[cpu]
        const lines = ["CPU " + cpu + " · " + ({ "P": hybrid ? "Performance thread" : "Thread", "E": "Efficiency thread", "D": "Disabled thread" })[kind]]

        if (kind !== "D")
            lines.push(CellLayout.topologyText(cpu, cpuCount, id))

        if (kind !== "D") {
            const governor  = options.value("cpus[" + cpu + "].governor", options.revision)
            const available = options.value("cpus[" + cpu + "].available_governors", options.revision)

            lines.push("")
            lines.push("Governor: " + (governor !== undefined && governor !== "" ? governor : "—"))

            if (available !== undefined && available !== "")
                lines.push("Available governors: " + available.trim().split(/\s+/).join(", "))
        } else {
            lines.push("")
            lines.push("Offline: the thread runs no tasks and saves power")
        }

        if (cpu === 0)
            lines.push("CPU0 can not be switched off")

        const online   = options.field("cpus[" + cpu + "].cpu_online", options.revision)
        const governor = options.field("cpus[" + cpu + "].governor", options.revision)

        if ((online !== null && online.modified) || (governor !== null && governor.modified))
            lines.push("● Changed, applied by Apply")

        return lines.join("\n")
    }

    // Width of a thread card
    readonly property int cellWidth: 200

    // Header of a group of the cards (above its columns)
    function groupName(kind, count) {
        switch (kind) {
        case "P": return (hybrid ? "Performance" : "Enabled") + " (" + count + ")"
        case "E": return "Efficiency (" + count + ")"
        default:  return "Disabled (" + count + ")"
        }
    }

    // Shown cards column by column, the kinds of the threads in their own columns under their headers, columns by the
    // width (up to 6)
    ScrollArea {
        GridLayout {
            id: cells

            readonly property int cellColumns: Math.max(1, Math.min(6, Math.floor((width + columnSpacing) / (grid.cellWidth + columnSpacing))))

            // P, E and disabled threads strictly in their own columns
            readonly property var kindOrder: ["P", "E", "D"]
            readonly property var placement: CellLayout.place(kindOrder.map(kind => grid.shownThreads.filter(cpu => grid.kinds[cpu] === kind)), cellColumns)

            // The headers only when more groups are shown
            readonly property int firstRow: placement.groups.length > 1 ? 1 : 0

            Layout.fillWidth: true

            rowSpacing: 6
            columnSpacing: 6

            Repeater {
                model: cells.firstRow > 0 ? cells.placement.groups : []

                delegate: Label {
                    required property var modelData

                    Layout.row: 0
                    Layout.column: modelData.column
                    Layout.columnSpan: modelData.span
                    Layout.topMargin: 2
                    text: grid.groupName(cells.kindOrder[modelData.index], modelData.count)
                    font.bold: true
                    color: theme.text
                }
            }

            Repeater {
                model: grid.cpuCount

                delegate: ThreadCard {
                    id: thread

                    required property int index

                    readonly property FieldModel onlineField:   (options.field("cpus[" + index + "].cpu_online", options.revision))
                    readonly property FieldModel governorField: (options.field("cpus[" + index + "].governor", options.revision))
                    readonly property var        coreId:        options.daemonValue("cpus[" + index + "].cpu_core_id", options.revision)

                    readonly property var position: cells.placement.positions[index] !== undefined ? cells.placement.positions[index] : [0, 0]

                    Layout.row: position[0] + cells.firstRow
                    Layout.column: position[1]
                    Layout.fillWidth: true
                    Layout.preferredWidth: grid.cellWidth

                    visible: grid.shown(index)

                    cpu: index
                    kind: grid.kinds[index]
                    modified: (onlineField !== null && onlineField.modified) || (governorField !== null && governorField.modified)
                    // An offline thread has no topology and no governor
                    subtitle: kind === "D" ? "Disabled"
                                           : "Core " + coreId + " · " + (governorField !== null && governorField.visible ? governorField.value : "—")
                    details: grid.threadDetails(index)

                    // Enabled (CPU0 can not be switched off), applied by Apply
                    headerContent: ThemedSwitch {
                        checked: thread.onlineField !== null && thread.onlineField.value === true
                        enabled: thread.index !== 0
                        onToggled: {
                            thread.onlineField.value = checked
                            checked = Qt.binding(() => thread.onlineField !== null && thread.onlineField.value === true)
                        }
                    }
                }
            }
        }
    }
}
