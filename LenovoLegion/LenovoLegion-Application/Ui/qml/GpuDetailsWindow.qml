// SPDX-License-Identifier: GPL-2.0
// Detail window of the HW monitor (GPU Details, NVIDIA NVML):
//  - GPU information: state, memory, PCIe link (current and maximum), power limits, temperature thresholds,
//    clock ranges and offsets,
//  - live tiles: clocks, utilization, memory, temperature, power, PCIe throughput,
//  - charts of the last 100 values grouped by clocks, load and memory, thermal and power, PCIe, next to them
//    the specifications,
//  - the processes which hold the GPU with their video memory and details, an explanation of the list.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import LenovoLegion.Ui 1.0

DetailWindow {
    id: window

    required property DataSource nvmlSource

    title: "GPU Details"
    width: 1200
    height: 900
    minimumWidth: 900
    minimumHeight: 600

    function value(path) { return window.nvmlSource.value(path, window.nvmlSource.revision) }
    function hm(path)    { return value("hardware_monitor." + path) }

    readonly property bool suspended: value("gpu_suspended") === true

    // PCIe GB/s per lane by the generation, theoretical maximum of the link in MB/s
    readonly property var  pcieLane: [0, 0.25, 0.5, 0.984, 1.969, 3.938, 7.877]
    function pcieThroughput(generation, width) { return Math.floor((pcieLane[generation] ?? 0) * width * 1024) }

    readonly property real pcieMax:      pcieThroughput(hm("pcie.generation_max"), hm("pcie.width_max"))
    readonly property real memoryTotal:  hm("memory_use.total") / (1024 * 1024)            // MB
    // Reserve of the driver and the firmware (not in the used memory), 0 for a driver which does not tell it
    readonly property real memoryReserved: (hm("memory_use.reserved") ?? 0) / (1024 * 1024)
    readonly property real memoryUsable: memoryTotal - memoryReserved
    readonly property real powerLimit:   (hm("power.enforced_value") > 0 ? hm("power.enforced_value") : hm("power.max_value")) / 1000
    readonly property int  slowdown:     hm("temperature.slowdown")
    readonly property int  shutdown:     hm("temperature.shutdown")
    // Height of the charts: 150, lower (at least 110) when the window does not fit on the screen (DetailWindow)
    readonly property int  chartRows:    3
    readonly property int  chartHeightFull: 150
    property int           chartHeight:  chartHeightFull

    shrinkable: chartRows * (chartHeightFull - 110)
    shrunk:     chartRows * (chartHeightFull - chartHeight)

    onShrinkTo: pixels => chartHeight = chartHeightFull - Math.ceil(pixels / chartRows)
    readonly property int  infoWidth:    380      // specifications next to the charts

    // Live values of the tiles (sample())
    property real memoryUsedNow: 0

    function sample() {
        coreClock.push(hm("gpu_clock.value"))
        memoryClock.push(hm("memory_clock.value"))
        smClock.push(hm("sm_clock.value"))
        gpuUtilization.push(hm("gpu_utilization.value"))
        memoryUtilization.push(hm("memory_utilization.value"))
        memoryUsedNow = hm("memory_use.used") / (1024 * 1024)
        memoryUsed.push(memoryUsedNow)
        temperature.push(hm("temperature.value"))
        power.push(hm("power.value") / 1000)
        pcieRx.push(Math.floor(hm("pcie.rx_bytes") / 1024))
        pcieTx.push(Math.floor(hm("pcie.tx_bytes") / 1024))
    }

    function gb(megabytes) { return (megabytes / 1024).toFixed(1) }

    function temperatureLevel(value) {
        if (slowdown > 0 && value >= slowdown)
            return "critical"

        return slowdown > 0 && value >= slowdown - 10 ? "warning" : "normal"
    }

    function range(path, unit) {
        return hm(path + ".min_value") + " – " + hm(path + ".max_value") + " " + unit
    }

    function offset(path) {
        const offset = value(path + ".value")

        return offset === undefined ? "" : (offset > 0 ? "+" : "") + offset + " MHz"
    }

    // Processes which hold the GPU (their device files in /proc/<pid>/fd, read by the daemon without waking the GPU)
    // and their video memory (NVML: only while the GPU is awake and a process uses it, NVML of the daemon would keep it
    // awake otherwise), every 2 s while the window is shown
    Instantiator {
        id: processSource

        active: window.visible
        delegate: DataSource {
            dataType: "GPU_RUNTIME_PM"
            request: ({ "processes": true })
            interval: 2000
        }
    }

    // The applications first, then the system processes, each by the chosen order (sortKey); optionally the processes
    // of the same name in one card (grouped: e.g. the scripts of a shell which inherited a device file)
    property string sortKey: "memory"
    property bool   grouped: false

    readonly property var sortKeys: [
        { key: "memory",  text: "Memory",  tip: "Video memory, the largest first (NVML, while the GPU is awake)" },
        { key: "load",    text: "Load",    tip: "Utilization of the GPU by the process, the highest first (NVML, while the GPU is awake)" },
        { key: "name",    text: "Name",    tip: "Name of the process" },
        { key: "started", text: "Started", tip: "Start of the process, the newest first" },
        { key: "pid",     text: "PID",     tip: "Process ID" }
    ]

    // Sums of NVML over the processes of a card (undefined: NVML reports none of them)
    function nvmlSum(members, field) {
        let total = undefined

        for (const process of members) {
            const value = (processMemory[process.pid] ?? {})[field]

            if (value !== undefined)
                total = (total ?? 0) + Number(value)
        }

        return total
    }

    function compareEntries(a, b) {
        const byName  = () => String(a.name).localeCompare(String(b.name)) || a.pid - b.pid
        const memory  = entry => nvmlSum(entry.members, "used_memory") ?? -1
        const load    = entry => nvmlSum(entry.members, "sm_util") ?? -1
        const started = entry => Math.max(...entry.members.map(process => Number(process.start_time ?? 0)))

        switch (sortKey) {
        case "memory":  return memory(b) - memory(a) || byName()
        case "load":    return load(b) - load(a) || memory(b) - memory(a) || byName()
        case "name":    return byName()
        case "started": return started(b) - started(a) || a.pid - b.pid
        default:        return a.pid - b.pid
        }
    }

    // The list of the daemon (the NVML source follows it: the order by the memory reads NVML, no loop)
    readonly property var processList: {
        const source = processSource.object

        return source !== null && source.available ? (source.data("processes", source.revision) ?? []) : []
    }

    readonly property var processes: processList.slice().sort((a, b) => a.pid - b.pid)

    readonly property bool applications: processes.some(process => processKind(process.name) === "")

    // Applications holding the GPU: the different names (the processes of one application counted once)
    readonly property int applicationCount: new Set(processes.filter(process => processKind(process.name) === "").map(process => process.name)).size

    // The cards: a process, or the processes of one name (grouped); key, name, kind, the processes (by the PID), the
    // lowest PID; sorted, the applications first
    readonly property var entries: {
        const result = []
        const groups = {}

        for (const process of processes) {
            const kind = processKind(process.name)
            const key  = grouped ? kind + "|" + String(process.name) : String(process.pid)

            if (groups[key] === undefined) {
                groups[key] = { key: key, name: String(process.name ?? ""), kind: kind, members: [], pid: process.pid }
                result.push(groups[key])
            }

            groups[key].members.push(process)
        }

        return result.sort((a, b) => (a.kind !== "") - (b.kind !== "") || compareEntries(a, b))
    }

    readonly property var entryByKey: {
        const result = {}

        for (const entry of entries)
            result[entry.key] = entry

        return result
    }

    // The cards are made by the models of their keys, changed only by the cards which came or went (not with every
    // reload: a card keeps its selection and hover, short living processes which inherited a device file, e.g. the
    // scripts of a shell, do not make all cards again)

    // The device files of the GPU and its PCI address (the explanation of the list)
    readonly property var    deviceFiles: processSource.object !== null ? (processSource.object.data("device_files", processSource.object.revision) ?? []) : []
    readonly property string pciDevice: processSource.object !== null ? String(processSource.object.value("device", processSource.object.revision) ?? "") : ""

    function deviceFile(prefix) {
        return deviceFiles.find(file => file.startsWith(prefix)) ?? ""
    }

    property bool explanationOpen: false

    ListModel { id: applicationModel }
    ListModel { id: systemModel }

    // The model of the keys the same as the list (sorted): only the removed, moved and new keys are changed
    function syncKeys(model, keys) {
        for (let i = model.count - 1; i >= 0; --i) {
            if (!keys.includes(model.get(i).key))
                model.remove(i)
        }

        for (let i = 0; i < keys.length; ++i) {
            if (i < model.count && model.get(i).key === keys[i])
                continue

            let found = -1

            for (let j = i + 1; j < model.count; ++j) {
                if (model.get(j).key === keys[i]) {
                    found = j
                    break
                }
            }

            if (found >= 0)
                model.move(found, i, 1)
            else
                model.insert(i, { "key": keys[i] })
        }
    }

    onEntriesChanged: {
        syncKeys(applicationModel, entries.filter(entry => entry.kind === "").map(entry => entry.key))
        syncKeys(systemModel, entries.filter(entry => entry.kind !== "").map(entry => entry.key))
    }

    readonly property bool awake: processSource.object !== null
                                  && processSource.object.value("runtime_status", processSource.object.revision) === "active"

    Instantiator {
        id: processMemorySource

        active: window.visible && window.awake && window.processList.length > 0
        delegate: DataSource {
            dataType: "NVIDIA_NWML"
            request: ({ "processes": true })
            interval: 2000
        }
    }

    // Video memory of all processes (MB), NaN without the data of NVML
    readonly property real processMemoryTotal: {
        const source = processMemorySource.object

        if (source === null || !source.available)
            return NaN

        let total = 0

        for (const pid in processMemory)
            total += Number(processMemory[pid].used_memory ?? 0)

        return total / (1024 * 1024)
    }

    // NVML data of the processes by the PID (process_memory: the video memory, the contexts, the utilization)
    readonly property var processMemory: {
        const source = processMemorySource.object
        const result = {}

        if (source === null || !source.available)
            return result

        for (const process of (source.data("process_memory", source.revision) ?? []))
            result[process.pid] = process

        return result
    }

    // Expanded cards by their keys
    property var expandedKeys: ({})

    function toggleExpanded(key) {
        const expanded = Object.assign({}, expandedKeys)

        if (expanded[key])
            delete expanded[key]
        else
            expanded[key] = true

        expandedKeys = expanded
    }

    // "2 h 5 min" of seconds
    function duration(seconds) {
        const days    = Math.floor(seconds / 86400)
        const hours   = Math.floor(seconds % 86400 / 3600)
        const minutes = Math.floor(seconds % 3600 / 60)

        return days > 0 ? days + " d " + hours + " h" : hours > 0 ? hours + " h " + minutes + " min" : Math.max(minutes, 0) + " min"
    }

    // System processes which hold the GPU while a graphical session runs on it, shown grey under the applications:
    //  - compositors and X servers (the outputs of the GPU, the hybrid mode of the desktop),
    //  - systemd-logind opens the DRM devices for the compositor (TakeDevice) and keeps a copy of them in the store of
    //    systemd (PID 1),
    //  - the services of the NVIDIA driver,
    //  - the daemon of this application: NVML while the data of the GPU are read (closed 30 s after the last request,
    //    released in iGPU only).
    // The GPU can still power down when nothing renders on it.
    readonly property var systemProcesses: ({
        "hyprland": "display server", "kwin_wayland": "display server", "kwin_x11": "display server",
        "gnome-shell": "display server", "mutter": "display server", "xwayland": "display server", "xorg": "display server",
        "x": "display server", "sway": "display server", "niri": "display server", "labwc": "display server",
        "wayfire": "display server", "cosmic-comp": "display server", "river": "display server", "weston": "display server",
        "gamescope": "display server", "plasmashell": "display server",
        "systemd": "session devices", "systemd-logind": "session devices",
        "nvidia-powerd": "NVIDIA service", "nvidia-persistenced": "NVIDIA service",
        "lenovolegion-daemon": "this application (NVML)"
    })

    // "" for an application
    function processKind(name) {
        return systemProcesses[String(name).toLowerCase()] ?? ""
    }

    // Name and state of the GPU
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: heroLayout.implicitHeight + 24
        radius: theme.radius
        color: theme.groupBackground
        border.width: 1
        border.color: theme.groupBorder

        RowLayout {
            id: heroLayout

            anchors.fill: parent
            anchors.margins: 12
            spacing: 12

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                Label {
                    Layout.fillWidth: true
                    text: String(window.value("name") ?? "NVIDIA GPU")
                    font.pixelSize: theme.fontPixelSize + 8
                    font.bold: true
                    elide: Text.ElideRight
                }

                Label {
                    Layout.fillWidth: true
                    color: theme.disabledText
                    elide: Text.ElideRight
                    text: window.gb(window.memoryTotal) + " GB VRAM · PCIe Gen " + window.hm("pcie.generation_max") + " x" + window.hm("pcie.width_max")
                          + " · power limit " + Math.round(window.powerLimit) + " W"
                }
            }

            // State chip: active, or suspended (runtime power management, the values are not updated)
            Rectangle {
                implicitWidth: stateLabel.implicitWidth + 20
                implicitHeight: stateLabel.implicitHeight + 8
                radius: height / 2
                color: window.suspended ? theme.disabledBackground : theme.accent

                Label {
                    id: stateLabel

                    anchors.centerIn: parent
                    text: window.suspended ? "Suspended" : "Active"
                    font.bold: true
                    color: window.suspended ? theme.disabledText : theme.accentText
                }

                HoverHandler { id: stateHover }

                ThemedToolTip {
                    visible: stateHover.hovered
                    text: window.suspended ? "The GPU is suspended (runtime power management), the values are not updated"
                                           : "The GPU is active"
                }
            }
        }
    }

    // Live values
    Section {
        title: "Now"

        GridLayout {
            Layout.fillWidth: true
            columns: Math.max(1, Math.floor((width + columnSpacing) / (140 + columnSpacing)))
            columnSpacing: 8
            rowSpacing: 8

            StatTile {
                Layout.fillWidth: true
                active: !window.suspended
                label: "Core clock"
                value: Math.round(coreClock.value)
                unit: "MHz"
                detail: "of " + window.hm("gpu_clock.max_value") + " MHz"
                fraction: coreClock.value / Math.max(window.hm("gpu_clock.max_value"), 1)
            }

            StatTile {
                Layout.fillWidth: true
                active: !window.suspended
                label: "Memory clock"
                value: Math.round(memoryClock.value)
                unit: "MHz"
                detail: "of " + window.hm("memory_clock.max_value") + " MHz"
                fraction: memoryClock.value / Math.max(window.hm("memory_clock.max_value"), 1)
            }

            StatTile {
                Layout.fillWidth: true
                active: !window.suspended
                label: "GPU load"
                value: Math.round(gpuUtilization.value)
                unit: "%"
                detail: "memory controller " + Math.round(memoryUtilization.value) + " %"
                fraction: gpuUtilization.value / 100
            }

            StatTile {
                Layout.fillWidth: true
                active: !window.suspended
                label: "VRAM used"
                value: window.gb(window.memoryUsedNow)
                unit: "GB"
                detail: "of " + window.gb(window.memoryTotal) + " GB" + (window.memoryReserved > 0 ? " · " + window.gb(window.memoryReserved) + " GB reserved" : "")
                fraction: window.memoryTotal > 0 ? window.memoryUsedNow / window.memoryTotal : NaN
                level: window.memoryUsable > 0 && window.memoryUsedNow / window.memoryUsable > 0.9 ? "warning" : "normal"
                tooltip: "Used video memory " + Math.round(window.memoryUsedNow) + " MB of " + Math.round(window.memoryTotal) + " MB"
                         + (window.memoryReserved > 0 ? "\nReserved by the driver and the firmware: " + Math.round(window.memoryReserved) + " MB (not counted as used)" : "")
            }

            StatTile {
                Layout.fillWidth: true
                active: !window.suspended
                label: "Temperature"
                value: Math.round(temperature.value)
                unit: "°C"
                detail: window.slowdown > 0 ? "slowdown at " + window.slowdown + " °C" : ""
                fraction: window.shutdown > 0 ? temperature.value / window.shutdown : NaN
                level: window.temperatureLevel(temperature.value)
                tooltip: "Slowdown threshold " + window.slowdown + " °C, shutdown threshold " + window.shutdown + " °C"
            }

            StatTile {
                Layout.fillWidth: true
                active: !window.suspended
                label: "Power"
                value: Math.round(power.value)
                unit: "W"
                detail: "of " + Math.round(window.powerLimit) + " W limit"
                fraction: window.powerLimit > 0 ? power.value / window.powerLimit : NaN
                level: window.powerLimit > 0 && power.value >= window.powerLimit * 0.95 ? "warning" : "normal"
                tooltip: "Enforced power limit " + Math.round(window.hm("power.enforced_value") / 1000) + " W, default "
                         + Math.round(window.hm("power.default_value") / 1000) + " W"
            }

            StatTile {
                Layout.fillWidth: true
                active: !window.suspended
                label: "PCIe RX / TX"
                value: Math.round(pcieRx.value) + " / " + Math.round(pcieTx.value)
                unit: "MB/s"
                detail: "link Gen " + window.hm("pcie.generation") + " x" + window.hm("pcie.width")
                fraction: window.pcieMax > 0 ? (pcieRx.value + pcieTx.value) / window.pcieMax : NaN
                tooltip: "Current PCIe link Gen " + window.hm("pcie.generation") + " x" + window.hm("pcie.width") + " (the link slows down when idle),"
                         + " maximum Gen " + window.hm("pcie.generation_max") + " x" + window.hm("pcie.width_max") + " = " + window.pcieMax + " MB/s"
            }
        }
    }

    // Charts of one group in one row
    component ChartRow: RowLayout {
        Layout.fillWidth: true
        spacing: 6
    }

    // Charts and next to them the specifications
    RowLayout {
        Layout.fillWidth: true
        spacing: 12

        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignTop
            spacing: 12

            Section {
                title: "Clocks"

                ChartRow {
                    HistoryChart {
                        id: coreClock
                        Layout.preferredHeight: window.chartHeight
                        Layout.fillWidth: true
                        title: "Core [%1 MHz]"
                        maximum: window.hm("gpu_clock.max_value")
                        tooltip: "Core clock: " + Math.round(value) + " MHz\nRange: " + window.range("gpu_clock", "MHz")
                    }

                    HistoryChart {
                        id: smClock
                        Layout.preferredHeight: window.chartHeight
                        Layout.fillWidth: true
                        title: "SM [%1 MHz]"
                        maximum: window.hm("sm_clock.max_value")
                        tooltip: "Streaming multiprocessor clock: " + Math.round(value) + " MHz\nRange: " + window.range("sm_clock", "MHz")
                    }

                    HistoryChart {
                        id: memoryClock
                        Layout.preferredHeight: window.chartHeight
                        Layout.fillWidth: true
                        title: "Memory [%1 MHz]"
                        maximum: window.hm("memory_clock.max_value")
                        tooltip: "Memory clock: " + Math.round(value) + " MHz\nRange: " + window.range("memory_clock", "MHz")
                    }
                }
            }

            Section {
                title: "Load and memory"

                ChartRow {
                    HistoryChart {
                        id: gpuUtilization
                        Layout.preferredHeight: window.chartHeight
                        Layout.fillWidth: true
                        title: "GPU load [%1 %]"
                        maximum: 100
                        tooltip: "GPU utilization: " + Math.round(value) + " % (time a kernel was running)"
                    }

                    HistoryChart {
                        id: memoryUtilization
                        Layout.preferredHeight: window.chartHeight
                        Layout.fillWidth: true
                        title: "Memory controller [%1 %]"
                        maximum: 100
                        tooltip: "Memory utilization: " + Math.round(value) + " % (time the memory was read or written)"
                    }

                    HistoryChart {
                        id: memoryUsed
                        Layout.preferredHeight: window.chartHeight
                        Layout.fillWidth: true
                        title: "VRAM used [%1 MB]"
                        maximum: window.memoryTotal
                        warning: window.memoryUsable * 0.9
                        tooltip: "Memory used: " + Math.round(value) + " MB of " + Math.round(window.memoryTotal) + " MB"
                                 + (window.memoryReserved > 0 ? "\nReserved by the driver and the firmware: " + Math.round(window.memoryReserved) + " MB" : "")
                    }
                }
            }

            Section {
                title: "Thermal, power and PCIe"

                ChartRow {
                    HistoryChart {
                        id: temperature
                        Layout.preferredHeight: window.chartHeight
                        Layout.fillWidth: true
                        title: "Temperature [%1 °C]"
                        // Slowdown threshold of NVML: critical, 10 °C under it warning
                        warning: window.slowdown > 0 ? window.slowdown - 10 : NaN
                        critical: window.slowdown > 0 ? window.slowdown : NaN
                        maximum: window.shutdown > 0 ? window.shutdown : 100
                        tooltip: "Temperature: " + Math.round(value) + " °C\nSlowdown: " + window.slowdown + " °C\nShutdown: " + window.shutdown + " °C"
                    }

                    HistoryChart {
                        id: power
                        Layout.preferredHeight: window.chartHeight
                        Layout.fillWidth: true
                        title: "Power [%1 W]"
                        maximum: Math.floor(window.hm("power.max_value") / 1000)
                        warning: window.powerLimit * 0.95
                        tooltip: "Power: " + Math.round(value) + " W\nLimit: " + Math.round(window.powerLimit) + " W\nRange: "
                                 + Math.floor(window.hm("power.min_value") / 1000) + " – " + Math.floor(window.hm("power.max_value") / 1000) + " W"
                    }

                    HistoryChart {
                        id: pcieRx
                        Layout.preferredHeight: window.chartHeight
                        Layout.fillWidth: true
                        title: "PCIe RX [%1 MB/s]"
                        maximum: window.pcieMax
                        tooltip: "PCIe receive throughput: " + Math.round(value) + " MB/s of " + window.pcieMax + " MB/s"
                    }

                    HistoryChart {
                        id: pcieTx
                        Layout.preferredHeight: window.chartHeight
                        Layout.fillWidth: true
                        title: "PCIe TX [%1 MB/s]"
                        maximum: window.pcieMax
                        tooltip: "PCIe transmit throughput: " + Math.round(value) + " MB/s of " + window.pcieMax + " MB/s"
                    }
                }
            }
        }

        ColumnLayout {
            Layout.preferredWidth: window.infoWidth
            Layout.maximumWidth: window.infoWidth
            Layout.alignment: Qt.AlignTop
            spacing: 12

            InfoSection {
                Layout.fillWidth: true

                title: "Clocks and memory"
                onCopyRequested: (label, value) => window.copy(value)

                rows: [
                    { label: "Core clock",          value: window.range("gpu_clock", "MHz") },
                    { label: "SM clock",            value: window.range("sm_clock", "MHz") },
                    { label: "Memory clock",        value: window.range("memory_clock", "MHz") },
                    { label: "Core clock offset",   value: window.offset("gpu_offset"),    hint: "GPU page" },
                    { label: "Memory clock offset", value: window.offset("memory_offset"), hint: "GPU page" },
                    { label: "VRAM",                value: window.gb(window.memoryTotal) + " GB (" + Math.round(window.memoryTotal) + " MB)" },
                    { label: "VRAM reserved",       value: window.memoryReserved > 0 ? Math.round(window.memoryReserved) + " MB" : "",
                      hint: "Reserved by the driver and the firmware at the start, not used by the applications" }
                ]
            }

            InfoSection {
                Layout.fillWidth: true

                title: "Power, thermal and PCIe"
                onCopyRequested: (label, value) => window.copy(value)

                rows: [
                    { label: "Power limit",       value: Math.round(window.hm("power.enforced_value") / 1000) + " W (default " + Math.round(window.hm("power.default_value") / 1000) + " W)",
                      hint: "Enforced power limit of the driver and its default value" },
                    { label: "Power range",       value: Math.floor(window.hm("power.min_value") / 1000) + " – " + Math.floor(window.hm("power.max_value") / 1000) + " W" },
                    { label: "Slowdown at",       value: window.slowdown + " °C" },
                    { label: "Shutdown at",       value: window.shutdown + " °C" },
                    { label: "PCIe link",         value: "Gen " + window.hm("pcie.generation") + " x" + window.hm("pcie.width") + " (max Gen " + window.hm("pcie.generation_max") + " x" + window.hm("pcie.width_max") + ")",
                      hint: "The link slows down when the GPU is idle" },
                    { label: "PCIe max throughput", value: window.pcieMax + " MB/s" }
                ]
            }
        }
    }

    // A path in a monospace font on a dark chip (the explanation of the process list)
    component CodeChip: Rectangle {
        id: codeChip

        property alias text: codeLabel.text

        implicitWidth: codeLabel.implicitWidth + 14
        implicitHeight: codeLabel.implicitHeight + 6
        radius: 4
        color: theme.trackBackground
        border.width: 1
        border.color: theme.groupBorder

        Label {
            id: codeLabel

            anchors.centerIn: parent
            font.family: "monospace"
            font.pixelSize: theme.fontPixelSize - 1
            color: theme.text
        }
    }

    // A kind of device file: its chip, the path, what it is and who opens it
    component DeviceCard: Rectangle {
        id: deviceCard

        property string device
        property string path
        property string heading
        property string description
        property string users

        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.fillHeight: true
        implicitHeight: deviceColumn.implicitHeight + 24
        radius: theme.radius
        color: theme.base
        border.width: 1
        border.color: theme.groupBorder

        ColumnLayout {
            id: deviceColumn

            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 12
            spacing: 8

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                DeviceChip { device: deviceCard.device }

                CodeChip { text: deviceCard.path }

                Item { Layout.fillWidth: true }
            }

            Label {
                Layout.fillWidth: true
                text: deviceCard.heading
                font.bold: true
                wrapMode: Text.Wrap
            }

            Label {
                Layout.fillWidth: true
                text: deviceCard.description
                wrapMode: Text.Wrap
                color: theme.text
                font.pixelSize: theme.fontPixelSize - 1
            }

            Label {
                Layout.fillWidth: true
                text: "Opened by: " + deviceCard.users
                wrapMode: Text.Wrap
                color: theme.disabledText
                font.pixelSize: theme.fontPixelSize - 1
            }
        }
    }

    // A topic of the explanation: an accent stripe, the heading and its points
    component TopicTile: Rectangle {
        id: topic

        property string heading
        property var    points: []

        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.fillHeight: true
        implicitHeight: topicColumn.implicitHeight + 22
        radius: theme.radius
        color: theme.base
        border.width: 1
        border.color: theme.groupBorder
        clip: true

        Rectangle {
            width: 3
            height: parent.height
            color: theme.accent
        }

        ColumnLayout {
            id: topicColumn

            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.leftMargin: 16
            anchors.rightMargin: 12
            anchors.topMargin: 11
            spacing: 6

            Label {
                Layout.fillWidth: true
                text: topic.heading
                font.bold: true
            }

            Repeater {
                model: topic.points

                delegate: RowLayout {
                    required property var modelData

                    Layout.fillWidth: true
                    spacing: 8

                    Rectangle {
                        Layout.alignment: Qt.AlignTop
                        Layout.topMargin: 6
                        implicitWidth: 5
                        implicitHeight: 5
                        radius: 2.5
                        color: theme.accent
                    }

                    Label {
                        Layout.fillWidth: true
                        text: String(modelData)
                        wrapMode: Text.Wrap
                        color: theme.text
                        font.pixelSize: theme.fontPixelSize - 1
                    }
                }
            }
        }
    }

    // Device file chip of a process (NVIDIA filled with the accent: the driver itself, the DRM nodes outlined)
    component DeviceChip: Rectangle {
        id: chip

        required property string device

        readonly property bool   nvidia: device.startsWith("nvidia")
        readonly property string text: nvidia ? "NVIDIA" : device.startsWith("renderD") ? "render" : device.startsWith("card") ? "display" : device
        readonly property string tip: nvidia ? "/dev/" + device + ": the NVIDIA driver (CUDA, Vulkan, OpenGL, NVENC, NVML)"
                                    : device.startsWith("renderD") ? "/dev/dri/" + device + ": the DRM render node (Vulkan, OpenGL, VA-API)"
                                    : "/dev/dri/" + device + ": the DRM card, the outputs of the GPU (a compositor or an X server; systemd-logind opens it for the compositor)"

        implicitWidth: chipLabel.implicitWidth + 14
        implicitHeight: chipLabel.implicitHeight + 4
        radius: height / 2
        color: nvidia ? theme.accent : "transparent"
        border.width: nvidia ? 0 : 1
        border.color: theme.groupBorder

        Label {
            id: chipLabel

            anchors.centerIn: parent
            text: chip.text
            font.pixelSize: theme.fontPixelSize - 2
            font.bold: chip.nvidia
            color: chip.nvidia ? theme.accentText : theme.disabledText
        }

        HoverHandler { id: chipHover }

        ThemedToolTip {
            visible: chipHover.hovered
            delay: 500
            text: chip.tip
        }
    }

    // Details of one process: the process (from /proc) and its use of the GPU (NVML)
    component ProcessDetails: RowLayout {
        id: details

        property var process: ({})

        readonly property var nvml: window.processMemory[process.pid]
        readonly property var used: nvml !== undefined ? nvml.used_memory : undefined

        function contextText() {
            if (!window.awake)
                return "Not read: the GPU is powered down"

            if (isNaN(window.processMemoryTotal))
                return ""

            if (nvml === undefined)
                return "None: the process only holds the GPU open"

            return [nvml.graphics ? "graphics (OpenGL, Vulkan)" : "", nvml.compute ? "compute (CUDA, OpenCL)" : ""].filter(text => text.length > 0).join(", ")
        }

        function utilizationText() {
            if (nvml === undefined || nvml.sm_util === undefined)
                return ""

            return "SM " + nvml.sm_util + " % · memory " + (nvml.memory_util ?? 0) + " % · encoder " + (nvml.encoder_util ?? 0)
                   + " % · decoder " + (nvml.decoder_util ?? 0) + " %"
        }

        function startText() {
            const start = Number(process.start_time ?? 0)

            if (start <= 0)
                return ""

            return new Date(start * 1000).toLocaleString(Qt.locale(), Locale.ShortFormat) + " (running " + window.duration(Date.now() / 1000 - start) + ")"
        }

        spacing: 12

        InfoSection {
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.alignment: Qt.AlignTop

            title: "Process"
            onCopyRequested: (label, value) => window.copy(value)

            rows: [
                { label: "Executable", value: details.process.executable ?? "" },
                { label: "Started",    value: details.startText() },
                { label: "Parent",     value: details.process.parent_pid !== undefined ? (details.process.parent_name ?? "") + " (PID " + details.process.parent_pid + ")" : "" },
                { label: "User",       value: details.process.user ?? "" },
                { label: "Unit",       value: details.process.unit ?? "",
                  hint: "The systemd unit of the process (its cgroup): the launcher of the desktop starts every application in its own scope" },
                { label: "Flatpak",    value: details.process.flatpak_id ?? "", hint: "The application ID of the Flatpak" }
            ]
        }

        InfoSection {
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.alignment: Qt.AlignTop

            title: "GPU"
            onCopyRequested: (label, value) => window.copy(value)

            rows: [
                { label: "Device files", value: (details.process.devices ?? []).map(device => (device.startsWith("nvidia") ? "/dev/" : "/dev/dri/") + device).join(", ") },
                { label: "Context",      value: details.contextText(),
                  hint: "The contexts of the process on the GPU (NVML): a process without a context only opened the GPU (e.g. to find out what it can), it does not render on it" },
                { label: "Utilization",  value: details.utilizationText(), hint: "The use of the GPU by the process in the last seconds (NVML)" },
                { label: "Video memory", value: details.used !== undefined ? Math.round(Number(details.used) / (1024 * 1024)) + " MB" : "" },
                { label: "GPU choice",   value: (details.process.offload_env ?? []).length > 0 ? details.process.offload_env.join("\n")
                                                : "No variable of the GPU choice at the start: the application or the default of the driver chose the GPU",
                  hint: "The variables of the environment which choose the GPU (PRIME render offload: __NV_PRIME_RENDER_OFFLOAD, DRI_PRIME, ...), as the process was started" }
            ]
        }
    }

    // A process, or the processes of one name (grouped): the initial in a circle, the name with the PID and the user (the
    // number and the PIDs of a group), the device files, the video memory with a bar of its share of the used memory.
    // A system process is lower and dimmed.
    component ProcessCard: Rectangle {
        id: card

        required property string key

        // ({}) while the model is not synchronized yet (the processes ended)
        readonly property var    entry: window.entryByKey[key] ?? ({ name: "", kind: "", members: [] })
        readonly property var    members: entry.members
        readonly property bool   group: members.length > 1
        readonly property var    info: members.length > 0 ? members[0] : ({})
        readonly property string kind: entry.kind
        readonly property bool   system: kind !== ""
        readonly property var    nvml: group ? undefined : window.processMemory[info.pid]
        readonly property var    used: window.nvmlSum(members, "used_memory")
        readonly property bool   expanded: window.expandedKeys[key] === true

        // The device files of all its processes
        readonly property var    devices: {
            const result = new Set()

            for (const process of members)
                for (const device of (process.devices ?? []))
                    result.add(String(device))

            return Array.from(result).sort()
        }

        // "PID 3143 · bojar", a group: "10 processes · PIDs 3001, 3003, 3005, … · bojar"
        readonly property string subtitle: {
            const users = Array.from(new Set(members.map(process => process.user ?? ""))).join(", ")

            if (!group)
                return "PID " + (info.pid ?? "") + " · " + users

            const pids = members.slice(0, 4).map(process => process.pid).join(", ") + (members.length > 4 ? ", …" : "")

            return members.length + " processes · PIDs " + pids + " · " + users
        }

        readonly property var    avatarColors: ["#e8833a", "#4f9de8", "#4fbf86", "#b77be0", "#e0607e", "#d4b03f"]

        // The color of the initial by the name (the same application keeps its color)
        function nameColor(name) {
            let hash = 0

            for (let i = 0; i < name.length; ++i)
                hash = (hash * 31 + name.charCodeAt(i)) >>> 0

            return avatarColors[hash % avatarColors.length]
        }

        Layout.fillWidth: true
        implicitHeight: cardColumn.implicitHeight + (system && !expanded ? 10 : 16)
        radius: theme.radius
        color: theme.base
        border.width: 1
        border.color: cardHover.hovered || expanded ? theme.accent : theme.groupBorder
        opacity: system && !expanded ? 0.7 : 1

        HoverHandler {
            id: cardHover

            cursorShape: Qt.PointingHandCursor
        }

        ColumnLayout {
            id: cardColumn

            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.leftMargin: 10
            anchors.rightMargin: 12
            spacing: 10

        // The header: a click expands the details
        RowLayout {
            id: cardLayout

            Layout.fillWidth: true
            spacing: 12

            TapHandler {
                onTapped: window.toggleExpanded(card.key)
            }

            Rectangle {
                readonly property int size: card.system ? 26 : 34

                implicitWidth: size
                implicitHeight: size
                radius: size / 2
                color: card.system ? theme.disabledBackground : card.nameColor(card.entry.name)

                Label {
                    anchors.centerIn: parent
                    text: card.entry.name.charAt(0).toUpperCase()
                    font.bold: true
                    font.pixelSize: card.system ? theme.fontPixelSize : theme.fontPixelSize + 3
                    color: card.system ? theme.disabledText : "white"
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Label {
                        Layout.fillWidth: card.kind === "" && !card.group
                        text: card.entry.name
                        font.bold: !card.system
                        font.pixelSize: card.system ? theme.fontPixelSize : theme.fontPixelSize + 1
                        elide: Text.ElideRight
                    }

                    // Number of the processes of a group
                    Rectangle {
                        visible: card.group
                        implicitWidth: countLabel.implicitWidth + 12
                        implicitHeight: countLabel.implicitHeight + 2
                        radius: height / 2
                        color: card.system ? theme.disabledBackground : theme.trackBackground
                        border.width: 1
                        border.color: theme.groupBorder

                        Label {
                            id: countLabel

                            anchors.centerIn: parent
                            text: "×" + card.members.length
                            font.pixelSize: theme.fontPixelSize - 1
                            font.bold: true
                            color: card.system ? theme.disabledText : theme.text
                        }
                    }

                    Item {
                        Layout.fillWidth: true
                        visible: card.kind === "" && card.group
                    }

                    Label {
                        Layout.fillWidth: true
                        visible: card.system
                        text: card.kind
                        font.pixelSize: theme.fontPixelSize - 1
                        color: theme.disabledText
                        elide: Text.ElideRight
                    }
                }

                Label {
                    Layout.fillWidth: true
                    visible: !card.system
                    text: card.subtitle
                    font.pixelSize: theme.fontPixelSize - 1
                    color: theme.disabledText
                    elide: Text.ElideRight
                }
            }

            // PID and user of a system process on its line (one line card)
            Label {
                visible: card.system
                text: card.subtitle
                font.pixelSize: theme.fontPixelSize - 1
                color: theme.disabledText
            }

            Row {
                Layout.preferredWidth: 190
                layoutDirection: Qt.RightToLeft
                spacing: 4

                Repeater {
                    model: card.devices.slice().reverse()

                    delegate: DeviceChip {
                        required property var modelData

                        device: String(modelData)
                    }
                }
            }

            ColumnLayout {
                Layout.preferredWidth: 120
                Layout.maximumWidth: 120
                spacing: 3

                Label {
                    Layout.alignment: Qt.AlignRight
                    text: card.used === undefined ? "–" : Math.round(Number(card.used) / (1024 * 1024)) + " MB"
                    font.bold: card.used !== undefined && !card.system
                    color: card.used === undefined ? theme.disabledText : theme.text
                }

                Rectangle {
                    Layout.fillWidth: true
                    visible: !card.system
                    implicitHeight: 4
                    radius: 2
                    color: theme.trackBackground

                    Rectangle {
                        width: card.used === undefined || window.memoryUsedNow <= 0 ? 0
                             : parent.width * Math.min(1, Number(card.used) / (1024 * 1024) / window.memoryUsedNow)
                        height: parent.height
                        radius: parent.radius
                        color: theme.accent

                        Behavior on width { NumberAnimation { duration: 200 } }
                    }
                }

                HoverHandler { id: memoryHover }

                ThemedToolTip {
                    visible: memoryHover.hovered
                    delay: 500
                    text: card.used === undefined
                          ? (window.awake ? "NVML does not report the process: it has no context on the GPU (it only opened it)"
                                          : "The GPU is powered down, the video memory is not read")
                          : "Video memory of the " + (card.group ? "processes" : "process") + " (NVML); the bar is the share of the " + Math.round(window.memoryUsedNow) + " MB used"
                }
            }

            Label {
                text: card.expanded ? "▾" : "▸"
                color: cardHover.hovered || card.expanded ? theme.accent : theme.disabledText
                font.pixelSize: theme.fontPixelSize + 7
            }
        }

        // Details: the process (from /proc) and its use of the GPU (NVML), made only for an expanded card
        Loader {
            Layout.fillWidth: true
            Layout.bottomMargin: 2
            active: card.expanded
            visible: active

            sourceComponent: card.group ? groupDetails : processDetails
        }

        // The processes of a group: a line of each, a click shows its details; the lines follow a model of the PIDs (the
        // processes of a group come and go often, the other lines keep their state)
        Component {
            id: groupDetails

            ColumnLayout {
                id: memberList

                spacing: 4

                ListModel { id: memberModel }

                readonly property var memberByPid: {
                    const result = {}

                    for (const process of card.members)
                        result[process.pid] = process

                    return result
                }

                function syncMembers() {
                    window.syncKeys(memberModel, card.members.map(process => String(process.pid)))
                }

                Component.onCompleted: syncMembers()

                Connections {
                    target: card

                    function onMembersChanged() {
                        memberList.syncMembers()
                    }
                }

                Repeater {
                    model: memberModel

                    delegate: Rectangle {
                        id: memberRow

                        required property string key

                        readonly property var  process: memberList.memberByPid[key] ?? ({})
                        readonly property var  memory: (window.processMemory[process.pid] ?? {}).used_memory
                        readonly property bool expanded: window.expandedKeys["process:" + key] === true

                        Layout.fillWidth: true
                        implicitHeight: memberColumn.implicitHeight + 10
                        radius: 4
                        color: theme.trackBackground
                        border.width: memberHover.hovered || expanded ? 1 : 0
                        border.color: theme.accent

                        HoverHandler {
                            id: memberHover

                            cursorShape: Qt.PointingHandCursor
                        }

                        ColumnLayout {
                            id: memberColumn

                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.topMargin: 5
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 8

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 14

                                TapHandler {
                                    onTapped: window.toggleExpanded("process:" + memberRow.key)
                                }

                                Label {
                                    Layout.preferredWidth: 90
                                    text: "PID " + (memberRow.process.pid ?? memberRow.key)
                                    font.bold: true
                                    font.pixelSize: theme.fontPixelSize - 1
                                }

                                Label {
                                    Layout.preferredWidth: 80
                                    text: memberRow.process.user ?? ""
                                    font.pixelSize: theme.fontPixelSize - 1
                                    color: theme.disabledText
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: memberRow.process.parent_pid !== undefined
                                          ? "parent " + (memberRow.process.parent_name ?? "") + " (" + memberRow.process.parent_pid + ")" : ""
                                    font.pixelSize: theme.fontPixelSize - 1
                                    color: theme.disabledText
                                    elide: Text.ElideRight
                                }

                                Label {
                                    text: Number(memberRow.process.start_time ?? 0) > 0
                                          ? "running " + window.duration(Date.now() / 1000 - Number(memberRow.process.start_time)) : ""
                                    font.pixelSize: theme.fontPixelSize - 1
                                    color: theme.disabledText
                                }

                                Label {
                                    Layout.preferredWidth: 150
                                    horizontalAlignment: Text.AlignRight
                                    text: (memberRow.process.devices ?? []).join(", ")
                                    font.pixelSize: theme.fontPixelSize - 1
                                    color: theme.disabledText
                                    elide: Text.ElideLeft
                                }

                                Label {
                                    Layout.preferredWidth: 70
                                    horizontalAlignment: Text.AlignRight
                                    text: memberRow.memory !== undefined ? Math.round(Number(memberRow.memory) / (1024 * 1024)) + " MB" : "–"
                                    font.pixelSize: theme.fontPixelSize - 1
                                }

                                Label {
                                    text: memberRow.expanded ? "▾" : "▸"
                                    color: memberHover.hovered || memberRow.expanded ? theme.accent : theme.disabledText
                                    font.pixelSize: theme.fontPixelSize + 3
                                }
                            }

                            Loader {
                                Layout.fillWidth: true
                                Layout.bottomMargin: 4
                                active: memberRow.expanded
                                visible: active

                                sourceComponent: ProcessDetails { process: memberRow.process }
                            }
                        }
                    }
                }
            }
        }

        // Details of one process
        Component {
            id: processDetails

            ProcessDetails { process: card.info }
        }
        }
    }

    // Processes which hold the GPU: a summary, the applications, the system processes of the graphical session
    Section {
        id: processSection

        title: "Processes"


        Label {
            Layout.fillWidth: true
            visible: window.processes.length === 0
            wrapMode: Text.Wrap
            color: theme.disabledText
            text: "No process holds the GPU: it can power down."
        }

        // Summary: who holds the GPU and the video memory of the processes
        RowLayout {
            Layout.fillWidth: true
            visible: window.processes.length > 0
            spacing: 10

            Rectangle {
                implicitWidth: summaryLabel.implicitWidth + 20
                implicitHeight: summaryLabel.implicitHeight + 6
                radius: height / 2
                color: window.awake && window.applications ? theme.accent : theme.disabledBackground

                Label {
                    id: summaryLabel

                    anchors.centerIn: parent
                    font.bold: true
                    color: window.awake && window.applications ? theme.accentText : theme.disabledText
                    text: !window.awake ? "GPU powered down"
                        : window.applications ? (window.applicationCount === 1 ? "1 application holds the GPU"
                                                 : window.applicationCount + " applications hold the GPU")
                        : "Only the system processes"
                }
            }

            Label {
                Layout.fillWidth: true
                visible: window.awake && !isNaN(window.processMemoryTotal)
                color: theme.disabledText
                elide: Text.ElideRight
                text: "Processes " + Math.round(window.processMemoryTotal) + " MB of " + Math.round(window.memoryUsedNow)
                      + " MB used · the rest is memory of the driver (display buffers)"
            }

            Item {
                Layout.fillWidth: true
                visible: !window.awake || isNaN(window.processMemoryTotal)
            }

            // The processes of one name in one card
            AbstractButton {
                id: groupButton

                hoverEnabled: true
                implicitWidth: groupLabel.implicitWidth + 16
                implicitHeight: groupLabel.implicitHeight + 6
                onClicked: window.grouped = !window.grouped

                background: Rectangle {
                    radius: height / 2
                    color: window.grouped ? theme.accent : "transparent"
                    border.width: window.grouped ? 0 : 1
                    border.color: groupButton.hovered ? theme.accent : theme.groupBorder
                }

                contentItem: Label {
                    id: groupLabel

                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    text: "Group by name"
                    font.pixelSize: theme.fontPixelSize - 1
                    font.bold: window.grouped
                    color: window.grouped ? theme.accentText : groupButton.hovered ? theme.accent : theme.disabledText
                }

                ThemedToolTip {
                    visible: groupButton.hovered
                    delay: 500
                    text: "The processes of the same name in one card (e.g. the scripts of a shell which inherited a device file of the GPU); "
                          + "the card shows their number, the sum of their video memory and their list when it is expanded"
                }
            }

            Rectangle {
                implicitWidth: 1
                implicitHeight: groupButton.implicitHeight
                color: theme.groupBorder
            }

            // Order of the cards
            Label {
                text: "Sort by"
                color: theme.disabledText
                font.pixelSize: theme.fontPixelSize - 1
            }

            Row {
                spacing: 4

                Repeater {
                    model: window.sortKeys

                    delegate: AbstractButton {
                        id: sortButton

                        required property var modelData

                        readonly property bool current: window.sortKey === modelData.key

                        hoverEnabled: true
                        implicitWidth: sortLabel.implicitWidth + 16
                        implicitHeight: sortLabel.implicitHeight + 6
                        onClicked: window.sortKey = modelData.key

                        background: Rectangle {
                            radius: height / 2
                            color: sortButton.current ? theme.accent : "transparent"
                            border.width: sortButton.current ? 0 : 1
                            border.color: sortButton.hovered ? theme.accent : theme.groupBorder
                        }

                        contentItem: Label {
                            id: sortLabel

                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            text: sortButton.modelData.text
                            font.pixelSize: theme.fontPixelSize - 1
                            font.bold: sortButton.current
                            color: sortButton.current ? theme.accentText : sortButton.hovered ? theme.accent : theme.disabledText
                        }

                        ThemedToolTip {
                            visible: sortButton.hovered
                            delay: 500
                            text: sortButton.modelData.tip
                        }
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            Layout.topMargin: 4
            visible: applicationModel.count > 0
            text: "APPLICATIONS"
            font.pixelSize: theme.fontPixelSize - 2
            font.bold: true
            font.letterSpacing: 1
            color: theme.disabledText
        }

        Repeater {
            model: applicationModel

            delegate: ProcessCard {}
        }

        Label {
            Layout.fillWidth: true
            Layout.topMargin: 6
            visible: systemModel.count > 0
            text: "SYSTEM · THE GRAPHICAL SESSION"
            font.pixelSize: theme.fontPixelSize - 2
            font.bold: true
            font.letterSpacing: 1
            color: theme.disabledText

            HoverHandler { id: systemHover }

            ThemedToolTip {
                visible: systemHover.hovered
                delay: 500
                text: "They hold the GPU while a graphical session runs on it: the compositor and the X server (the outputs of the GPU), "
                      + "systemd-logind opens the DRM devices for the compositor and keeps a copy in systemd, the services of the NVIDIA driver, "
                      + "LenovoLegion-Daemon while it reads the data of the GPU for this window (NVML, closed 30 s after the last request, released in iGPU only). "
                      + "The GPU can still power down when nothing renders on it."
            }
        }

        Repeater {
            model: systemModel

            delegate: ProcessCard {}
        }

        Label {
            Layout.fillWidth: true
            Layout.topMargin: 4
            visible: window.awake && window.applications
            wrapMode: Text.Wrap
            color: theme.disabledText
            font.pixelSize: theme.fontPixelSize - 1
            text: "An application which renders or computes on the GPU keeps it powered: close it or start it on the integrated GPU to let the GPU power down."
        }

        // Explanation of the list, opened by its title
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            visible: window.processes.length > 0 || window.deviceFiles.length > 0
            spacing: 6

            Label {
                text: window.explanationOpen ? "▾" : "▸"
                color: explanationHover.hovered ? theme.accent : theme.disabledText
                font.pixelSize: theme.fontPixelSize + 5
            }

            Label {
                Layout.fillWidth: true
                text: "How to read the list"
                font.bold: true
                color: explanationHover.hovered ? theme.accent : theme.disabledText
            }

            HoverHandler {
                id: explanationHover

                cursorShape: Qt.PointingHandCursor
            }

            TapHandler {
                onTapped: window.explanationOpen = !window.explanationOpen
            }
        }

        // The explanation: this GPU with its device files, a card per kind of device file, tiles of the topics
        ColumnLayout {
            Layout.fillWidth: true
            visible: window.explanationOpen && (window.processes.length > 0 || window.deviceFiles.length > 0)
            spacing: 10

            // This GPU: the PCI address and the device files
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: gpuRow.implicitHeight + 20
                radius: theme.radius
                color: theme.base
                border.width: 1
                border.color: theme.groupBorder

                RowLayout {
                    id: gpuRow

                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 12

                    TintedIcon {
                        Layout.preferredWidth: 28
                        Layout.preferredHeight: 28
                        source: "qrc:/ui/icons/gpu.svg"
                        color: theme.accent
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        Label {
                            text: String(window.value("name") ?? "Discrete GPU") + (window.pciDevice.length > 0 ? "  ·  PCI " + window.pciDevice : "")
                            font.bold: true
                        }

                        Label {
                            Layout.fillWidth: true
                            text: "The list shows the processes which hold one of its device files open (read from /proc without waking the GPU)."
                            color: theme.disabledText
                            font.pixelSize: theme.fontPixelSize - 1
                            wrapMode: Text.Wrap
                        }
                    }

                    Repeater {
                        model: window.deviceFiles

                        delegate: CodeChip {
                            required property var modelData

                            text: String(modelData)
                        }
                    }
                }
            }

            // What the device files are
            GridLayout {
                Layout.fillWidth: true
                columns: width > 900 ? 3 : 1
                columnSpacing: 10
                rowSpacing: 10

                DeviceCard {
                    device: "nvidia0"
                    path: window.deviceFile("/dev/nvidia") || "/dev/nvidiaN"
                    heading: "NVIDIA driver"
                    description: "The device of the proprietary driver."
                    users: "CUDA, NVENC / NVDEC (video), NVML (nvidia-smi, monitoring), OpenGL and Vulkan of the NVIDIA driver"
                }

                DeviceCard {
                    device: "card"
                    path: window.deviceFile("/dev/dri/card") || "/dev/dri/cardN"
                    heading: "Outputs (DRM primary node)"
                    description: "The monitors of the GPU: modes, resolution, what is shown. HDMI (often also USB-C / DP) of many Legion notebooks is wired to the discrete GPU."
                    users: "the compositor or the X server; systemd-logind opens it for them and keeps a copy in systemd (PID 1)"
                }

                DeviceCard {
                    device: "renderD"
                    path: window.deviceFile("/dev/dri/renderD") || "/dev/dri/renderDN"
                    heading: "Rendering (DRM render node)"
                    description: "Drawing only, without the outputs and without special rights."
                    users: "the applications: OpenGL, Vulkan, VA-API"
                }
            }

            // The topics
            GridLayout {
                Layout.fillWidth: true
                columns: width > 700 ? 2 : 1
                columnSpacing: 10
                rowSpacing: 10

                TopicTile {
                    heading: "When the GPU is powered"
                    points: ["The driver powers the GPU down when it is idle, also while processes hold it open.",
                             "It stays powered while a process renders or computes on it (it has a context) or uses more video memory than the driver can move away.",
                             "Switched on the GPU page: Power down when idle."]
                }

                TopicTile {
                    heading: "Context"
                    points: ["Graphics (OpenGL, Vulkan) or compute (CUDA, OpenCL) work of a process on the GPU, reported by NVML.",
                             "Without a context the process only opened the GPU (e.g. a browser finding out what the GPUs can): it does not render on it."]
                }

                TopicTile {
                    heading: "Video memory"
                    points: ["The processes take only a part of the used memory: the rest belongs to the driver (e.g. the buffers of the display).",
                             "The reserve of the driver and the firmware (about 400 MB) is not counted as used."]
                }

                TopicTile {
                    heading: "GPU choice"
                    points: ["The variables which choose the GPU at the start of a process: __NV_PRIME_RENDER_OFFLOAD, __GLX_VENDOR_LIBRARY_NAME, DRI_PRIME, ...",
                             "Without them the application chose the GPU itself or uses the default of the driver."]
                }

                TopicTile {
                    Layout.columnSpan: parent.columns
                    heading: "Numbers of the device files"
                    points: ["card and renderD are numbered in the order the drivers were loaded at the boot and may change (e.g. after an update): the list follows the PCI device of the GPU, not the numbers. ls -l /dev/dri/by-path/ shows which node is which GPU.",
                             "The integrated GPU has its own nodes and is not listed here: almost every application uses it."]
                }
            }
        }
    }
}
