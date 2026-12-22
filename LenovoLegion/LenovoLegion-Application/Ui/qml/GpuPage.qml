// SPDX-License-Identifier: GPL-2.0
// Page of the generic GUI (standard interfaces): NVIDIA clock offsets, the same data as OffsetsControl of the widget pages (UiDesign.md),
// the frequency of the integrated GPU, the runtime power management of the discrete GPU and the processes which hold it
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import LenovoLegion.Ui 1.0

SettingsPage {
    id: page

    title: "GPU"

    // The page is the current tab of a shown window: the processes are read only then
    readonly property bool shown: visible && Window.window !== null && Window.window.visible

    // Presets the same as OffsetsControl::GPU_CLOCK_PRESETS
    Section {
        title: "GPU Clock"
        presetLabel: "Preset offsets configuration"
        applyBar: true
        source: DataSource {
            id: clock

            dataType: "NVIDIA_NWML"
        }

        Field { source: clock; path: "gpu_offset.value" }
        Field { source: clock; path: "memory_offset.value" }

        presets: [
            { text: "None",         apply: false, values: {} },
            { text: "Conservative", apply: false, values: { "gpu_offset.value": 100, "memory_offset.value": 200 } },
            { text: "Moderate",     apply: false, values: { "gpu_offset.value": 150, "memory_offset.value": 300 } },
            { text: "Aggressive",   apply: false, values: { "gpu_offset.value": 200, "memory_offset.value": 500 } },
            { text: "Reset",        apply: false, values: { "gpu_offset.value": 0,   "memory_offset.value": 0 } }
        ]
    }

    // Frequency of the integrated GPU (Intel i915 / xe, AMD amdgpu), hidden without it
    AutoSection {
        title: "Integrated GPU Frequency"
        dataType: "IGPU_FREQUENCY"
        applyBar: true
        hideWhenAbsent: true
    }

    // Runtime power management of the discrete GPU: the state read every 2 s, a warning when it is disabled
    Section {
        id: powerManagement

        title: "Power Management"
        hideWhenAbsent: true
        source: DataSource {
            id: runtimePM

            dataType: "GPU_RUNTIME_PM"
            autoApply: true
            interval: 2000
        }

        readonly property bool disabled: runtimePM.available && runtimePM.value("auto_suspend", runtimePM.revision) === false

        Field { source: runtimePM; path: "auto_suspend" }
        Field { source: runtimePM; path: "runtime_status" }
        Field { source: runtimePM; path: "device" }

        Label {
            Layout.fillWidth: true
            visible: powerManagement.disabled
            wrapMode: Text.Wrap
            color: theme.modified
            text: "⚠ The discrete GPU is never powered down: it uses power also when no application needs it. "
                + "The NVIDIA driver normally enables the power management itself; enable it above unless you debug the GPU."
        }
    }

    // Processes which hold the discrete GPU (their device files in /proc/<pid>/fd, read without waking the GPU) and
    // their video memory from NVML (only while the GPU is awake and a process uses it: NVML of the daemon would keep it
    // awake otherwise), every 2 s while the page is shown
    Section {
        id: processSection

        title: "Processes Using the Discrete GPU"
        hideWhenAbsent: true
        source: DataSource {
            id: processes

            dataType: "GPU_RUNTIME_PM"
            request: ({ "processes": true })
            interval: page.shown ? 2000 : 0
        }

        readonly property var list: processes.available ? (processes.data("processes", processes.revision) ?? []) : []
        readonly property bool awake: runtimePM.value("runtime_status", runtimePM.revision) === "active"

        // Video memory by the PID (NVML), the source exists only while it may be read
        Instantiator {
            id: nvmlProcesses

            active: page.shown && processSection.awake && processSection.list.length > 0
            delegate: DataSource {
                dataType: "NVIDIA_NWML"
                request: ({ "processes": true })
                interval: 2000
            }
        }

        readonly property var memoryByPid: {
            const source = nvmlProcesses.object
            const result = {}

            if (source === null || !source.available)
                return result

            for (const process of (source.data("process_memory", source.revision) ?? []))
                result[process.pid] = process.used_memory

            return result
        }

        // Compositors and X servers keep the GPU open while they run (the outputs of the dGPU, the hybrid mode of
        // the desktop); the GPU can still power down when nothing renders on it
        readonly property var displayServers: ["hyprland", "kwin_wayland", "kwin_x11", "gnome-shell", "mutter", "xwayland",
                                               "xorg", "x", "sway", "niri", "labwc", "wayfire", "cosmic-comp", "river",
                                               "weston", "gamescope", "plasmashell"]

        function displayServer(name) {
            return displayServers.indexOf(String(name).toLowerCase()) >= 0
        }

        function deviceText(devices) {
            return (devices ?? []).map(device => device.startsWith("nvidia")  ? "NVIDIA"
                                               : device.startsWith("renderD") ? "render"
                                               : device.startsWith("card")    ? "display" : device).join(", ")
        }

        function memoryText(pid) {
            const used = memoryByPid[pid]

            return used === undefined ? "–" : Math.round(Number(used) / (1024 * 1024)) + " MiB"
        }

        Label {
            Layout.fillWidth: true
            visible: processSection.list.length === 0
            wrapMode: Text.Wrap
            color: theme.disabledText
            text: "No process holds the discrete GPU: it can power down."
        }

        GridLayout {
            Layout.fillWidth: true
            visible: processSection.list.length > 0
            columns: 5
            columnSpacing: 16
            rowSpacing: 4

            Repeater {
                model: [
                    { text: "Process", tip: "The name of the executable" },
                    { text: "PID",     tip: "The process ID" },
                    { text: "User",    tip: "The owner of the process" },
                    { text: "Uses",    tip: "The device files of the GPU the process holds open:\nNVIDIA: the NVIDIA driver (CUDA, Vulkan, OpenGL, NVENC, NVML)\nrender: the DRM render node (Vulkan, OpenGL, VA-API)\ndisplay: the DRM card (a compositor or an X server: the outputs of the GPU)" },
                    { text: "Video memory", tip: "Used video memory (NVML), only while the GPU is awake; – when NVML does not report the process" }
                ]

                delegate: Label {
                    required property var modelData
                    required property int index

                    Layout.fillWidth: index === 0
                    font.bold: true
                    text: modelData.text

                    HoverHandler { id: headerHover }

                    ThemedToolTip {
                        visible: headerHover.hovered
                        delay: 500
                        text: modelData.tip
                    }
                }
            }

            Repeater {
                model: processSection.list

                delegate: Repeater {
                    id: row

                    required property var modelData

                    readonly property bool server: processSection.displayServer(modelData.name)

                    model: [
                        modelData.name + (server ? "  (display server)" : ""),
                        String(modelData.pid),
                        modelData.user ?? "",
                        processSection.deviceText(modelData.devices),
                        processSection.memoryText(modelData.pid)
                    ]

                    delegate: Label {
                        required property var modelData
                        required property int index

                        Layout.fillWidth: index === 0
                        elide: index === 0 ? Text.ElideRight : Text.ElideNone
                        color: row.server ? theme.disabledText : theme.text
                        text: modelData
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            visible: processSection.list.length > 0
            wrapMode: Text.Wrap
            color: theme.disabledText
            text: processSection.awake
                  ? "A process which holds the GPU open keeps it powered. Close the application (or start it on the integrated GPU) to let the GPU power down."
                  : "The GPU is powered down although processes hold it open: they do not render on it now."
        }
    }
}
