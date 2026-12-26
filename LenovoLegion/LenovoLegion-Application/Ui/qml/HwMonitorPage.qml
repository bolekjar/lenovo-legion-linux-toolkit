// SPDX-License-Identifier: GPL-2.0
// Page of the generic GUI: hardware monitor, the same data and calculations as HWMonitoring of the widget pages (UiDesign.md):
//  - CPU frequency averages (all, P-cores, E-cores) of cpu_scaling_cur_freq,
//  - CPU power from the RAPL energy difference per time, GPU power from NVML (0 when the GPU is suspended),
//  - load of the integrated GPU (Intel: 100 % - the growth of the RC6 time per time, AMD: gpu_busy_percent), the
//    frequency in the tool tip, the chart hidden without an iGPU,
//  - temperatures (30..110 °C) and fan speeds (min..max + 100 RPM) of the Legion sensors,
//  - data reloaded every 500 ms in a worker thread (DataSource.interval),
//  - groups of the devices: CPU (frequencies, power) and GPU (NVIDIA power, iGPU load), a chart only with its data, the
//    GPU group only with a GPU; their check boxes open the detail windows (frequency per thread, NVIDIA GPU), the
//    windows take the data of the page and add samples only while shown,
//  - the history of the daemon (a sample per second, while the power statistics are collected) fills the charts when the
//    page opens; the time window 1 / 10 / 30 min of all charts (a longer one: 100 bars of the maximum of their part).
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import LenovoLegion.Ui 1.0

SettingsPage {
    id: page

    title: "HW Monitoring"

    readonly property int refreshInterval: 500

    DataSource {
        id: hw

        dataType: "HW_MONITORING"
        interval: page.refreshInterval
    }

    DataSource {
        id: nvml

        dataType: "NVIDIA_NWML"
        interval: page.refreshInterval
    }

    // Integrated GPU: the current frequency (0 when it is idle), not available without an iGPU with a frequency control
    DataSource {
        id: igpu

        dataType: "IGPU_FREQUENCY"
        interval: page.refreshInterval
    }

    readonly property bool igpuShown: igpu.available

    // NVIDIA GPU with NVML: not in the iGPU only mode (the GPU is switched off) or without the driver, the chart and the
    // details window hidden then
    readonly property bool dgpuShown: nvml.available

    // CPU power from the RAPL energy (powercap), the chart hidden without it
    readonly property bool cpuPowerShown: hw.present("intel_power.power_cap_cpu_energy", hw.revision)

    onDgpuShownChanged: if (!dgpuShown) gpuWindow.open = false

    // Load of the iGPU (%): AMD reports it, Intel from the RC6 time of the render engine between two samples
    property real previousIdle: -1
    property real previousIdleTime: 0
    property real igpuBusy: 0
    property int  igpuRevision: -1

    function igpuLoad() {
        // value() of a field not sent is its default (0): present() tells which one the driver has
        if (igpu.present("busy_percent", igpu.revision))
            return igpu.value("busy_percent", igpu.revision)

        if (!igpu.present("idle_residency_ms", igpu.revision))
            return 0

        // The time the daemon read the sleep time (not the time of the sample of the page or of the arrival of the data:
        // their delays would read as work, up to 10 % of a sleeping GPU); an older daemon without it: the arrival
        const idle = Number(igpu.value("idle_residency_ms", igpu.revision))
        const now  = igpu.present("idle_read_at_ms", igpu.revision) ? Number(igpu.value("idle_read_at_ms", igpu.revision)) : igpu.receivedAt

        // The iGPU data come by their own timer: the same data again would read as no sleep (100 %)
        if (igpu.revision === igpuRevision)
            return igpuBusy

        igpuRevision = igpu.revision

        if (previousIdle >= 0 && idle >= previousIdle && now > previousIdleTime)
            igpuBusy = Math.max(0, Math.min(100, 100 - 100 * (idle - previousIdle) / (now - previousIdleTime)))

        previousIdle = idle
        previousIdleTime = now

        return igpuBusy
    }

    DataSource {
        id: topology

        dataType: "CPU_TOPOLOGY"
    }

    DataSource {
        id: cpuInfo

        dataType: "CPU_INFO"
    }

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

    // Without the hybrid topology (no P- and E-cores) all active threads are P-threads
    readonly property var performance: (topology.count("active_cpus_core", topology.revision) > 0 ? ranges("active_cpus_core") : ranges("active_cpus"))
    readonly property var efficient:   (ranges("active_cpus_atom"))
    // P- and E-cores (hybrid Intel CPU), otherwise only the average of all threads is shown (AMD, older Intel CPUs)
    readonly property bool hybrid:     efficient.length > 0

    // Range of the frequency charts (MHz): info min/max and scaling min/max of the threads
    function frequencyRange(cpus) {
        const range = { min: Number.MAX_VALUE, max: 0, scaleMin: Number.MAX_VALUE, scaleMax: 0 }

        for (const cpu of cpus) {
            const prefix = "cpux_freq[" + cpu + "]."
            range.min      = Math.min(range.min,      hw.value(prefix + "cpu_info_min_freq", hw.revision) / 1000)
            range.max      = Math.max(range.max,      hw.value(prefix + "cpu_info_max_freq", hw.revision) / 1000)
            range.scaleMin = Math.min(range.scaleMin, hw.value(prefix + "cpu_scaling_min_freq", hw.revision) / 1000)
            range.scaleMax = Math.max(range.scaleMax, hw.value(prefix + "cpu_scaling_max_freq", hw.revision) / 1000)
        }

        return cpus.length > 0 ? range : { min: 0, max: 0, scaleMin: 0, scaleMax: 0 }
    }

    function averageFrequency(cpus) {
        let sum = 0

        for (const cpu of cpus)
            sum += hw.value("cpux_freq[" + cpu + "].cpu_scaling_cur_freq", hw.revision)

        return cpus.length > 0 ? Math.floor(sum / cpus.length / 1000) : 0
    }

    function frequencyText(name, value, range) {
        return name + " Average Frequency: " + value + " MHz\n"
             + name + " Min Frequency: " + range.min + " MHz\n"
             + name + " Max Frequency: " + range.max + " MHz\n"
             + name + " Scale Min Frequency: " + range.scaleMin + " MHz\n"
             + name + " Scale Max Frequency: " + range.scaleMax + " MHz\n\n"
             + "On the battery the firmware keeps its power limit by switching the frequency quickly between the lowest and the highest one (measured on Legion Pro 7: about 70 W, 400 <-> 4000 MHz, about 1.9 GHz on average), the charts show the drops. A maximum at the base frequency (CPU Freq Control, preset Base frequency) keeps the frequency even."
    }

    readonly property var performanceRange: (frequencyRange(performance))
    readonly property var efficientRange:   (frequencyRange(efficient))
    readonly property var allRange:         efficient.length > 0 ? { min: Math.min(performanceRange.min, efficientRange.min), max: Math.max(performanceRange.max, efficientRange.max),
                                                                     scaleMin: Math.min(performanceRange.scaleMin, efficientRange.scaleMin), scaleMax: Math.max(performanceRange.scaleMax, efficientRange.scaleMax) }
                                                                 : performanceRange

    // CPU power: energy difference (uJ) per the difference of the times the daemon read it (ms; not the time the data
    // came: the delays of the delivery would read as power); an older daemon without it: the time the data came
    property real previousEnergy: -1
    property real previousTime: 0
    property real cpuPower: 0

    function sample() {
        const energy = Number(hw.value("intel_power.power_cap_cpu_energy", hw.revision))
        const now = hw.present("intel_power.energy_read_at_ms", hw.revision) ? Number(hw.value("intel_power.energy_read_at_ms", hw.revision)) : hw.receivedAt
        const elapsed = (now - previousTime) * 1000

        // The energy counter wraps around (or is reset): no difference of that sample
        if (previousEnergy >= 0 && energy >= previousEnergy && elapsed > 0)
            cpuPower = Math.floor((energy - previousEnergy) / elapsed)

        previousEnergy = energy
        previousTime = now

        cpuAverage.push(averageFrequency(performance.concat(efficient)))
        pAverage.push(averageFrequency(performance))
        eAverage.push(averageFrequency(efficient))
        cpuPowerChart.push(cpuPower)
        gpuPowerChart.push(nvml.value("gpu_suspended", nvml.revision) ? 0 : nvml.value("hardware_monitor.power.value", nvml.revision) / 1000)

        if (page.igpuShown)
            igpuChart.push(page.igpuLoad())

        for (let i = 0; i < temps.count; ++i)
            temps.itemAt(i).push(hw.value("legion.temps[" + i + "].temp_value", hw.revision) / 1000)

        for (let i = 0; i < fans.count; ++i)
            fans.itemAt(i).push(hw.value("legion.fans[" + i + "].fan_speed", hw.revision))

        if (cpuWindow.open)
            cpuWindow.sample()
    }

    Connections {
        target: hw

        function onMessageChanged() {
            page.sample()

            if (!page.historySeeded)
                Qt.callLater(page.seedHistory)
        }
    }

    Connections {
        target: nvml

        function onMessageChanged() {
            if (gpuWindow.open)
                gpuWindow.sample()
        }
    }

    CpuFrequencyWindow {
        id: cpuWindow

        // Assignments in both directions, closing the window unchecks the section
        onOpenChanged: cpuSection.checked = open
        hwSource: hw
        infoSource: cpuInfo
        topologySource: topology
        performance: page.performance
        efficient: page.efficient
        range: page.allRange
        cpuPower: page.cpuPower
    }

    GpuDetailsWindow {
        id: gpuWindow

        onOpenChanged: gpuSection.checked = open
        nvmlSource: nvml
    }

    // History of the charts kept by the daemon (HWMon): read once, it fills the charts when the page opens
    DataSource {
        id: hwHistory

        dataType: "HW_MONITORING"
        request: ({ "history": true })
    }

    property bool historySeeded: false

    // Once, with the history (the first load of the source is without the request: the data type is set before the
    // request) and with all charts created (the temperatures and fans are made by repeaters from the data)
    function seedHistory() {
        const count = hwHistory.count("history.series", hwHistory.revision)

        if (historySeeded || !hwHistory.available || count === 0)
            return

        const charts = { "cpu_power": cpuPowerChart, "cpu_freq": cpuAverage, "cpu_freq_p": pAverage, "cpu_freq_e": eAverage,
                         "igpu_load": igpuChart }
        const found  = []

        for (let i = 0; i < count; ++i) {
            const name  = String(hwHistory.value("history.series[" + i + "].name", hwHistory.revision))
            const chart = charts[name] ?? (name.startsWith("temp") ? temps.itemAt(Number(name.slice(4)))
                                        : name.startsWith("fan") ? fans.itemAt(Number(name.slice(3))) : null)

            if (chart === null || chart === undefined)
                return      // not created yet: again with the next data

            found.push({ chart: chart, values: hwHistory.repeatedValues("history.series[" + i + "].values", hwHistory.revision) })
        }

        for (const item of found)
            item.chart.seed(item.values)

        historySeeded = true
    }

    Connections {
        target: hwHistory

        function onMessageChanged() { Qt.callLater(page.seedHistory) }
    }

    // History of the power of the NVIDIA GPU kept by the daemon (NvidiaNvml, while NVML is open): read once
    DataSource {
        id: nvmlHistory

        dataType: "NVIDIA_NWML"
        request: ({ "power_history": true })
    }

    property bool gpuHistorySeeded: false

    function seedGpuHistory() {
        const values = nvmlHistory.repeatedValues("power_history", nvmlHistory.revision)

        if (gpuHistorySeeded || !nvmlHistory.available || values.length === 0)
            return

        gpuPowerChart.seed(values)
        gpuHistorySeeded = true
    }

    Connections {
        target: nvmlHistory

        function onMessageChanged() { Qt.callLater(page.seedGpuHistory) }
    }

    Component.onCompleted: {
        Qt.callLater(page.seedHistory)
        Qt.callLater(page.seedGpuHistory)
    }

    // Time window of all charts (seconds, 0 = the last 100 live samples); 30 min only when the daemon keeps 30 minutes
    property int historyWindow: 0

    readonly property int historyMinutes: Number(hw.value("history_minutes", hw.revision) ?? 10)

    onHistoryMinutesChanged: if (historyWindow > historyMinutes * 60) historyWindow = historyMinutes * 60

    RowLayout {
        Layout.fillWidth: true

        Item {
            Layout.fillWidth: true
        }

        Label {
            text: "Time window"
            color: theme.text
        }

        ThemedComboBox {
            id: windowCombo

            readonly property var windows: page.historyMinutes >= 30 ? [0, 600, 1800] : [0, 600]

            implicitWidth: 140
            model: page.historyMinutes >= 30 ? ["1 min (live)", "10 min", "30 min"] : ["1 min (live)", "10 min"]
            currentIndex: windows.indexOf(page.historyWindow)
            onModelChanged: currentIndex = Qt.binding(() => windowCombo.windows.indexOf(page.historyWindow))
            onActivated: index => page.historyWindow = windows[index]

            ThemedToolTip {
                visible: parent.hovered
                delay: 500
                text: "Time window of the charts: 1 min shows every live sample, 10 min (and 30 min when the daemon keeps 30 minutes, Settings → History of the HW monitor) the history of the daemon (a sample every second while the power statistics are collected) – every bar is the maximum of its part, the peaks stay visible."
            }
        }
    }

    // All groups in one row, the width is divided by the number of the charts (charts of the same width):
    // tiny preferred widths, the whole width is distributed by the stretch factors
    RowLayout {
        Layout.fillWidth: true
        spacing: 12

        // Groups of the devices: the CPU (frequencies and power) and the GPU (NVIDIA power, iGPU load), every chart
        // only when its data are there (RAPL, NVIDIA driver, integrated GPU); the check box opens the details window
        Section {
            id: cpuSection

            readonly property int charts: (page.hybrid ? 3 : 1) + (page.cpuPowerShown ? 1 : 0)

            title: "CPU"
            Layout.horizontalStretchFactor: charts
            Layout.preferredWidth: charts
            checkable: true
            checkableTip: "CPU Details: the frequency and the core temperature of every thread, the processor and its caches"
            onCheckedChanged: cpuWindow.open = checked
            Layout.fillWidth: true

            RowLayout {
                HistoryChart {
                    id: cpuAverage
                    windowSeconds: page.historyWindow
                    Layout.fillWidth: true
                    twoLines: true
                    title: "Avg [%1 MHz]"
                    fieldWidth: 4
                    minimum: page.allRange.min
                    maximum: page.allRange.max
                    tooltip: page.frequencyText("CPU", Math.round(value), page.allRange)
                }

                HistoryChart {
                    id: pAverage
                    windowSeconds: page.historyWindow
                    visible: page.hybrid
                    Layout.fillWidth: true
                    twoLines: true
                    title: "P-Core [%1 MHz]"
                    fieldWidth: 4
                    minimum: page.performanceRange.min
                    maximum: page.performanceRange.max
                    tooltip: page.frequencyText("P-Core", Math.round(value), page.performanceRange)
                }

                HistoryChart {
                    id: eAverage
                    windowSeconds: page.historyWindow
                    visible: page.hybrid
                    Layout.fillWidth: true
                    twoLines: true
                    title: "E-Core [%1 MHz]"
                    fieldWidth: 4
                    minimum: page.efficientRange.min
                    maximum: page.efficientRange.max
                    tooltip: page.frequencyText("E-Core", Math.round(value), page.efficientRange)
                }

                HistoryChart {
                    id: cpuPowerChart
                    windowSeconds: page.historyWindow
                    visible: page.cpuPowerShown
                    Layout.fillWidth: true
                    twoLines: true
                    title: "Power [%1 W]"
                    minimum: 0
                    maximum: 250
                    tooltip: (cpuInfo.value("cpu_model", cpuInfo.revision)) + "\nPower : " + Math.round(value) + " W\nPower min: 0 W\nPower max: 250 W"
                }
            }
        }

        Section {
            id: gpuSection

            readonly property int charts: (page.dgpuShown ? 1 : 0) + (page.igpuShown ? 1 : 0)

            title: "GPU"
            visible: charts > 0
            Layout.horizontalStretchFactor: Math.max(charts, 1)
            Layout.preferredWidth: Math.max(charts, 1)
            checkable: page.dgpuShown
            checkableTip: "GPU Details: the clocks, load, memory, temperature, power and PCIe of the NVIDIA GPU"
            onCheckedChanged: gpuWindow.open = checked
            Layout.fillWidth: true

            RowLayout {
                HistoryChart {
                    id: gpuPowerChart
                    windowSeconds: page.historyWindow
                    visible: page.dgpuShown
                    Layout.fillWidth: true
                    twoLines: true
                    title: "dGPU Power [%1 W]"
                    minimum: 0
                    maximum: (nvml.value("hardware_monitor.power.max_value", nvml.revision) / 1000)
                    tooltip: (nvml.value("gpu_suspended", nvml.revision)) ? nvml.value("name", nvml.revision) + "\nGPU is suspended (power saving)"
                           : nvml.value("name", nvml.revision) + "\nPower: " + Math.round(value) + " W\nPower min: " + Math.round(nvml.value("hardware_monitor.power.min_value", nvml.revision) / 1000)
                             + " W\nPower max: " + Math.round(nvml.value("hardware_monitor.power.max_value", nvml.revision) / 1000) + " W"
                }

                // Load of the integrated GPU: the time its render engine works (it sleeps between the frames, the display
                // is shown also while it sleeps)
                HistoryChart {
                    id: igpuChart
                    windowSeconds: page.historyWindow
                    visible: page.igpuShown
                    Layout.fillWidth: true
                    twoLines: true
                    title: "iGPU [%1 %]"
                    minimum: 0
                    maximum: 100
                    tooltip: "Integrated GPU (" + (igpu.value("driver", igpu.revision) ?? "") + ")\nLoad: " + Math.round(value) + " %"
                             + "\nFrequency: " + (igpu.value("current_freq", igpu.revision) ?? 0) + " MHz"
                             + "\nLimits set: " + (igpu.value("min_freq", igpu.revision) ?? 0) + " – " + (igpu.value("max_freq", igpu.revision) ?? 0) + " MHz"
                             + "\nHardware range: " + (igpu.value("min_limit", igpu.revision) ?? 0) + " – " + (igpu.value("max_limit", igpu.revision) ?? 0) + " MHz"
                             + "\n\nLoad: the share of the time the render engine works; between the frames it sleeps (the display is shown also then)."
                             + (igpu.value("driver", igpu.revision) === "amdgpu" ? "" : " A frequency of 0 MHz: it sleeps right now.")
                }
            }
        }

        Section {
            title: "Temperatures"
            visible: temps.count > 0
            Layout.horizontalStretchFactor: Math.max(temps.count, 1)
            Layout.preferredWidth: Math.max(temps.count, 1)
            Layout.fillWidth: true

            RowLayout {
                Repeater {
                    id: temps

                    model: (hw.count("legion.temps", hw.revision))

                    delegate: HistoryChart {
                        required property int index

                        windowSeconds: page.historyWindow

                        readonly property string label: hw.value("legion.temps[" + index + "].temp_label", hw.revision)

                        Layout.fillWidth: true

                        twoLines: true
                        title: label + " [%1 °C]"
                        minimum: 30
                        maximum: 110
                        warning: 75
                        critical: 90
                        // The firmware reports 0 °C for the discrete GPU switched off
                        tooltip: label + ": " + Math.round(value) + " °C\n" + label + " min: 30 °C\n" + label + " max: 100 °C"
                                 + (label.startsWith("GPU") ? "\n0 °C: the discrete GPU is off (iGPU only, Auto on the battery, BIOS Integrated), the firmware reports no temperature" : "")
                    }
                }
            }
        }

        Section {
            title: "Fans"
            visible: fans.count > 0
            Layout.horizontalStretchFactor: Math.max(fans.count, 1)
            Layout.preferredWidth: Math.max(fans.count, 1)
            Layout.fillWidth: true

            RowLayout {
                Repeater {
                    id: fans

                    model: (hw.count("legion.fans", hw.revision))

                    delegate: HistoryChart {
                        required property int index

                        windowSeconds: page.historyWindow

                        readonly property string label: hw.value("legion.fans[" + index + "].fan_label", hw.revision)
                        readonly property int    speedMin: hw.value("legion.fans[" + index + "].fan_speed_min", hw.revision)
                        readonly property int    speedMax: hw.value("legion.fans[" + index + "].fan_speed_max", hw.revision) + 100

                        Layout.fillWidth: true

                        twoLines: true
                        title: label + " [%1 RPM]"
                        minimum: speedMin
                        maximum: speedMax
                        // High speed is only loud, not a failure: warning only
                        warning: speedMin + (speedMax - 100 - speedMin) * 0.85
                        tooltip: "Fan " + label + " Speed: " + Math.round(value) + " RPM\nFan " + label + " Speed min: " + speedMin + " RPM\nFan " + label + " Speed max: " + speedMax + " RPM"
                    }
                }
            }
        }
    }
}
