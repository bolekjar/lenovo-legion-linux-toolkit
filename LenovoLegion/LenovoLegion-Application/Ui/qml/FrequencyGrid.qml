// SPDX-License-Identifier: GPL-2.0
// CPU frequency limits of the threads the same as CPUFrequencyControl of the widget pages:
//  - grid of the active threads (8 rows), P-threads (active_cpus_core, all active threads without it) and E-threads,
//  - per thread: Min and Max in MHz in the range of the thread (annotations of CPUFrequency.proto), Min <= Max,
//  - global Min/Max in the range of all threads, applied to the threads of "Show threads" (clamped to their range),
//  - Preset combo box (generated from the range of the shown threads): Full range, Base frequency, Up to X, Fixed X,
//    set as changes of every shown thread (applied by Apply), the reset of the group (Section) the range of every thread,
//  - Apply sends the changed threads only.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import LenovoLegion.Ui 1.0
import "CellLayout.js" as CellLayout

Section {
    id: grid

    property DataSource topology    // CPU_TOPOLOGY

    title: "CPU Frequency Control"
    applyBar: true
    stretchContent: true   // the cells scroll in ScrollArea, the controls stay visible

    source: DataSource {
        id: frequency

        dataType: "CPU_FREQUENCY"
    }

    // Colors of the widget page (ThreadFrequencyControl, not part of the themes)
    readonly property var  kindBackground: ({ "P": "#3D2B1F", "E": "#393939" })
    readonly property var  kindName:       ({ "P": "P-Thread", "E": "E-Thread" })

    readonly property var  performance: (topology.count("active_cpus_core", topology.revision) > 0 ? ranges("active_cpus_core") : ranges("active_cpus"))
    readonly property var  efficient:   (ranges("active_cpus_atom"))
    readonly property var  threads:     performance.concat(efficient)
    readonly property bool hybrid:      topology.count("active_cpus_core", topology.revision) > 0 && efficient.length > 0

    readonly property var  filters: hybrid ? ["All", "Performance", "Efficiency"] : ["All"]
    property string        filter:  "All"

    // The filter is not offered any more (E-threads disabled, no hybrid topology): back to All
    onFiltersChanged: if (!filters.includes(filter)) filter = "All"

    // Range of the threads of the filter (MHz), the global values are clamped to it
    readonly property int  rangeMin: (threadsRange(targets(), true))
    readonly property int  rangeMax: (threadsRange(targets(), false))

    // Global Min/Max, initial values from the first active thread
    property int globalMin: 0
    property int globalMax: 0

    // Presets of the shown threads, generated from their range: {text, kind, level}
    //  full:  the whole range of every thread (the default),
    //  base:  maximum at the base frequency of every thread (no boost), only when all threads report it,
    //  upTo:  maximum at the level (at most the maximum of the thread), minimum the lowest,
    //  fixed: minimum and maximum at the level, levels up to the highest maximum of the threads only
    readonly property int  presetStep: 500
    readonly property var  presets: {
        const result = [{ text: "Full range", kind: "full", level: 0 }]
        const cpus   = targets()

        if (cpus.length > 0 && cpus.every(cpu => baseFrequency(cpu) > 0))
            result.push({ text: "Base frequency (no boost)", kind: "base", level: 0 })

        const first = Math.ceil((rangeMin + 1) / presetStep) * presetStep
        const levels = []

        for (let level = first; level < rangeMax; level += presetStep)
            levels.push(level)

        for (const level of levels)
            result.push({ text: "Up to " + (level / 1000).toFixed(1) + " GHz", kind: "upTo", level: level })

        for (const level of levels)
            result.push({ text: "Fixed " + (level / 1000).toFixed(1) + " GHz", kind: "fixed", level: level })

        return result
    }

    // Width of a thread cell (the whole title "P-Thread: 15, CoreId: 11, DieId: 0" fits)
    readonly property int cellWidth: 290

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

    function minField(cpu) { return frequency.field("cpus[" + cpu + "].scaling_min_freq", frequency.revision) }
    function maxField(cpu) { return frequency.field("cpus[" + cpu + "].scaling_max_freq", frequency.revision) }

    function threadsRange(cpus, minimum) {
        let result = minimum ? Number.MAX_VALUE : 0

        for (const cpu of cpus) {
            const field = minField(cpu)

            if (field === null || field.min === undefined)
                continue

            result = minimum ? Math.min(result, field.min) : Math.max(result, field.max)
        }

        return result === Number.MAX_VALUE ? 0 : result
    }

    // Value inside the range of the threads of the filter, computed directly (the bindings of rangeMin/rangeMax
    // may not be updated yet in onFilterChanged)
    function clampToRange(value) {
        const cpus = targets()

        return Math.max(threadsRange(cpus, true), Math.min(threadsRange(cpus, false), value))
    }

    function kind(cpu) {
        return efficient.includes(cpu) ? "E" : "P"
    }

    function targets() {
        switch (filter) {
        case "Performance": return performance
        case "Efficiency":  return efficient
        default:            return threads
        }
    }

    // Min of a thread, clamped to its range, Max raised to Min (ThreadFrequencyControl)
    function setThreadMin(cpu, value) {
        const min = minField(cpu)
        const max = maxField(cpu)
        const level = Math.max(min.min, Math.min(min.max, value))

        frequency.beginChanges()
        min.value = level

        if (max.value < level)
            max.value = level
        frequency.endChanges()
    }

    // Max of a thread, clamped to its range, Min lowered to Max
    function setThreadMax(cpu, value) {
        const min = minField(cpu)
        const max = maxField(cpu)
        const level = Math.max(max.min, Math.min(max.max, value))

        frequency.beginChanges()
        max.value = level

        if (min.value > level)
            min.value = level
        frequency.endChanges()
    }

    // Changes of all threads in one batch: one notification instead of one per field (many threads, every
    // notification re-evaluates the whole grid)
    function setGlobalMin(value) {
        value = clampToRange(value)
        globalMin = value

        frequency.beginChanges()

        if (globalMax < value)
            setGlobalMax(value)

        for (const cpu of targets())
            setThreadMin(cpu, value)

        frequency.endChanges()
    }

    function setGlobalMax(value) {
        value = clampToRange(value)
        globalMax = value

        frequency.beginChanges()

        if (globalMin > value)
            setGlobalMin(value)

        for (const cpu of targets())
            setThreadMax(cpu, value)

        frequency.endChanges()
    }

    // Reset of the group: the whole range of every shown thread (default_value of CPUFrequency.proto), the global
    // values follow
    extraDefaults: targets().length > 0
    extraAtDefault: targets().every(cpu => minField(cpu) === null || (minField(cpu).isDefault && maxField(cpu).isDefault))
    onResetExtraDefaults: setPreset(presets[0])

    function baseFrequency(cpu) {
        const value = frequency.value("cpus[" + cpu + "].base_freq", frequency.revision)

        return value !== undefined ? Math.ceil(value / 1000) : 0   // shown rounded up as the limits (FieldModel)
    }

    // Min and Max of a thread by a preset, in the range of the thread
    function presetLimits(preset, cpu) {
        const min = minField(cpu)
        const max = maxField(cpu)
        const clamp = value => Math.max(min.min, Math.min(max.max, value))

        switch (preset.kind) {
        case "base":  return { min: min.min, max: clamp(baseFrequency(cpu)) }
        case "upTo":  return { min: min.min, max: clamp(preset.level) }
        case "fixed": return { min: clamp(preset.level), max: clamp(preset.level) }
        default:      return { min: min.min, max: max.max }
        }
    }

    // Index of the preset of the shown values, -1 = Custom
    readonly property int shownPreset: {
        const cpus = targets().filter(cpu => minField(cpu) !== null && maxField(cpu) !== null)

        if (cpus.length === 0)
            return -1

        for (let index = 0; index < presets.length; ++index) {
            if (cpus.every(cpu => {
                const limits = presetLimits(presets[index], cpu)
                return minField(cpu).value === limits.min && maxField(cpu).value === limits.max
            }))
                return index
        }

        return -1
    }

    // Preset as changes of the shown threads in one batch, the global values follow the first thread
    function setPreset(preset) {
        const cpus = targets().filter(cpu => minField(cpu) !== null && maxField(cpu) !== null)

        if (cpus.length === 0)
            return

        frequency.beginChanges()

        for (const cpu of cpus) {
            const limits = presetLimits(preset, cpu)

            minField(cpu).value = limits.min
            maxField(cpu).value = limits.max
        }

        frequency.endChanges()

        const limits = presetLimits(preset, cpus[0])

        globalMin = limits.min
        globalMax = limits.max
    }

    function resetGlobal() {
        if (frequency.dirty || threads.length === 0)
            return

        const min = minField(threads[0])
        const max = maxField(threads[0])

        if (min !== null && max !== null && min.value !== undefined && max.value !== undefined) {
            globalMin = min.value
            globalMax = max.value
        }
    }

    Component.onCompleted: resetGlobal()

    // The topology and the frequencies are loaded in any order (after the connection to the daemon, notifications):
    // the global values follow the first thread also when the threads come after the frequencies
    onThreadsChanged: resetGlobal()

    // Shown global values inside the range of the new filter, the threads are not changed
    onFilterChanged: {
        globalMin = clampToRange(globalMin)
        globalMax = clampToRange(globalMax)
    }

    Connections {
        target: frequency

        // New data from the daemon without changes of the user (after Apply, Cancel): the global values follow the first thread
        function onMessageChanged() {
            grid.resetGlobal()
        }
    }

    // Width of the longest global value ("5400 MHz")
    TextMetrics {
        id: valueWidth

        font.pixelSize: theme.fontPixelSize
        text: grid.rangeMax + " MHz"
    }

    // Width of the longer label of the combo boxes (they are aligned below each other)
    TextMetrics {
        id: selectorLabel

        font.pixelSize: theme.fontPixelSize
        text: "Show threads"
    }

    GridLayout {
        Layout.fillWidth: true

        columns: 4
        columnSpacing: 12

        Label { text: "Min" }

        ThemedSlider {
            Layout.fillWidth: true
            from: grid.rangeMin
            to: grid.rangeMax
            stepSize: 1
            // Depends on the range too (a value before its range is clamped, set again when the range changes)
            value: Math.max(from, Math.min(to, grid.globalMin))
            onMoved: grid.setGlobalMin(Math.round(value))
        }

        Label {
            Layout.preferredWidth: valueWidth.advanceWidth + 8   // the longest value, the text does not run into the slider
            text: grid.globalMin + " MHz"
            horizontalAlignment: Text.AlignRight
        }

        RowLayout {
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
        }

        Label { text: "Max" }

        ThemedSlider {
            Layout.fillWidth: true
            from: grid.rangeMin
            to: grid.rangeMax
            stepSize: 1
            // Depends on the range too (a value before its range is clamped, set again when the range changes)
            value: Math.max(from, Math.min(to, grid.globalMax))
            onMoved: grid.setGlobalMax(Math.round(value))
        }

        Label {
            Layout.preferredWidth: valueWidth.advanceWidth + 8   // the longest value, the text does not run into the slider
            text: grid.globalMax + " MHz"
            horizontalAlignment: Text.AlignRight
        }

        RowLayout {
            Label {
                Layout.preferredWidth: selectorLabel.advanceWidth
                text: "Preset"
            }

            ThemedComboBox {
                id: presetCombo

                implicitWidth: 220
                model: grid.presets
                textRole: "text"
                currentIndex: grid.shownPreset
                displayText: currentIndex >= 0 ? currentText : "Custom"
                onActivated: index => {
                    grid.setPreset(grid.presets[index])
                    // The selection of the user replaced the binding
                    currentIndex = Qt.binding(() => grid.shownPreset)
                }
            }
        }
    }

    // Cells column by column, P and E threads in their own columns, columns by the width (up to 4)
    ScrollArea {
        GridLayout {
            id: cells

            readonly property int cellColumns: Math.max(1, Math.min(4, Math.floor((width + columnSpacing) / (grid.cellWidth + columnSpacing))))

            // P and E threads strictly in their own columns
            readonly property var placement: CellLayout.place([grid.performance, grid.efficient], cellColumns)

            Layout.fillWidth: true

            rowSpacing: 6
            columnSpacing: 6

            Repeater {
                model: grid.threads

                // Cell of a thread: group with the title tab like ThreadFrequencyControl (QGroupBox, background by the kind)
                delegate: Section {
                    id: thread

                    required property int modelData

                    readonly property int        cpu:      modelData
                    readonly property FieldModel minModel: (grid.minField(cpu))
                    readonly property FieldModel maxModel: (grid.maxField(cpu))

                    readonly property var position: cells.placement.positions[cpu] !== undefined ? cells.placement.positions[cpu] : [0, 0]

                    Layout.row: position[0]
                    Layout.column: position[1]
                    Layout.fillWidth: true
                    Layout.preferredWidth: grid.cellWidth

                    title: grid.kindName[grid.kind(cpu)] + ": " + cpu
                           + ", CoreId: " + (frequency.daemonValue("cpus[" + cpu + "].core_id", frequency.revision))
                           + ", DieId: " + frequency.daemonValue("cpus[" + cpu + "].die_id", frequency.revision)
                    backgroundColor: grid.kindBackground[grid.kind(cpu)]

                    // Min and Max of the thread in one range slider (Min raises Max, Max lowers Min: setThreadMin/Max)
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        ThemedRangeSlider {
                            id: range

                            Layout.fillWidth: true
                            enabled: thread.minModel !== null && thread.maxModel !== null
                            from: thread.minModel !== null ? thread.minModel.min : 0
                            to: thread.maxModel !== null ? thread.maxModel.max : 1
                            stepSize: 1
                            snapMode: RangeSlider.SnapAlways
                            // The values depend on the range too: a value which comes before its range (e.g. 5018 MHz
                            // before cpuinfo_max_freq when boost is enabled again) is clamped by the slider, it is set
                            // again when the range changes
                            first.value: thread.minModel !== null ? range.inRange(thread.minModel.value) : 0
                            second.value: thread.maxModel !== null ? range.inRange(thread.maxModel.value) : 1

                            function inRange(value) {
                                return Math.max(from, Math.min(to, value))
                            }

                            // The model values are shown again after the limits and the coupling (the binding is restored)
                            first.onMoved: {
                                grid.setThreadMin(thread.cpu, Math.round(first.value))
                                first.value = Qt.binding(() => thread.minModel !== null ? range.inRange(thread.minModel.value) : 0)
                            }
                            second.onMoved: {
                                grid.setThreadMax(thread.cpu, Math.round(second.value))
                                second.value = Qt.binding(() => thread.maxModel !== null ? range.inRange(thread.maxModel.value) : 1)
                            }
                        }

                        // "Min – Max MHz", a changed value not applied yet in the change color; the width of the longest
                        // text and the mark reserved always: the slider does not change its width with the values
                        Row {
                            Layout.preferredWidth: rangeText.advanceWidth

                            TextMetrics {
                                id: rangeText

                                font.pixelSize: theme.fontPixelSize
                                text: "● " + grid.rangeMax + " – " + grid.rangeMax + " MHz"
                            }

                            // Mark of a changed value (besides the color)
                            Label {
                                text: "● "
                                color: theme.modified
                                opacity: (thread.minModel !== null && thread.minModel.modified) || (thread.maxModel !== null && thread.maxModel.modified) ? 1 : 0
                            }

                            Label {
                                text: thread.minModel !== null ? thread.minModel.value : ""
                                color: thread.minModel !== null && thread.minModel.modified ? theme.modified : "#e0e0e0"
                            }

                            Label {
                                text: " – "
                                color: "#e0e0e0"
                            }

                            Label {
                                text: thread.maxModel !== null ? thread.maxModel.value + " MHz" : ""
                                color: thread.maxModel !== null && thread.maxModel.modified ? theme.modified : "#e0e0e0"
                            }
                        }
                    }
                }
            }
        }
    }
}
