// SPDX-License-Identifier: GPL-2.0
// Page of the generic GUI (toolbar page "Help"): live system check (daemon, drivers, NVIDIA, RGB keyboard) and the help
// topics, a list of the topics on the left and the selected topic on the right (Markdown).
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import LenovoLegion.Ui 1.0

SettingsPage {
    id: page

    title: ""
    changeBar: false

    readonly property string projectUrl: "https://github.com/bolekjar/lenovo-legion-linux-toolkit"

    // Sources of the system check: a source is available when the daemon answers and its module has the data
    DataSource {
        id: daemonCheck

        dataType: "CPU_TOPOLOGY"
    }

    DataSource {
        id: lenovoCheck

        dataType: "POWER_PROFILE"
    }

    // Exclusive power mode control: switched on and the device held (EXCLUSIVE_POWER_MODE_OWNED = 1)
    DataSource {
        id: exclusiveCheck

        dataType: "DAEMON_SETTINGS"
    }

    readonly property bool   exclusiveOn: exclusiveCheck.available && exclusiveCheck.value("exclusive_power_mode", exclusiveCheck.revision) === true
    readonly property int    exclusiveState: Number(exclusiveCheck.value("exclusive_power_mode_state", exclusiveCheck.revision) ?? 0)
    readonly property bool   exclusiveOwned: exclusiveState === 1
    readonly property string exclusiveError: String(exclusiveCheck.value("exclusive_power_mode_error", exclusiveCheck.revision) ?? "")

    DataSource {
        id: msrCheck

        dataType: "CPU_INTEL_MSR"
    }

    // Vendor of the CPU (modalias: 0000 Intel, 0002 AMD): the voltage offsets (legion_intel_msr) are Intel only
    DataSource {
        id: cpuInfo

        dataType: "CPU_INFO"
    }

    readonly property var  cpuVendor: cpuInfo.value("vendor_code", cpuInfo.revision)
    readonly property bool intelCpu:  !cpuVendor || cpuVendor === "0000"

    DataSource {
        id: nvidiaCheck

        dataType: "NVIDIA_NWML"
    }

    // The same test of a keyboard as KeyboardPage: the module answers also without a keyboard (no brightness)
    DataSource {
        id: rgbCheck

        dataType: "RGB_CONTROLLER"
        request: ({ "request_flags": 0xFFF })
    }

    // 4-zone RGB keyboard (another module and protocol)
    DataSource {
        id: rgb4ZoneCheck

        dataType: "KEYBOARD_FOUR_ZONE"
    }

    readonly property bool perKeyKeyboardFound: rgbCheck.available && rgbCheck.value("britness.max", rgbCheck.revision) > 0
    readonly property bool keyboardFound: perKeyKeyboardFound || rgb4ZoneCheck.available

    // The releases of the application, the daemon and the kernel modules
    VersionCheck {
        id: versionCheck
    }

    // Data providers of the daemon: modules (state 0 running, 1 failed, 2 not loaded) and providers of the framework
    DataSource {
        id: modulesCheck

        dataType: "MODULES"
    }

    readonly property var modules: modulesCheck.data("modules", modulesCheck.revision) ?? []
    readonly property var brokenModules: modules.filter(module => module.state !== 0)

    // Connection of the GUI (a missing module of the data of daemonCheck is not a missing connection)
    readonly property bool daemonConnected: typeof appState !== "undefined" && appState !== null ? appState.connected : daemonCheck.available

    // Reason of a failed check: the daemon module of the source when it does not run, otherwise the hint of the check
    // The module error, otherwise the text with the error of the daemon (e.g. which kernel driver is missing)
    function failReason(source, text) {
        if (source.moduleError.length > 0)
            return source.moduleError

        return source.lastError.length > 0 ? text + "\nDaemon: " + source.lastError : text
    }

    readonly property var checks: [
        { name: "Daemon", ok: page.daemonConnected, required: true,
          okText: "Connected",
          failText: "Not connected. Start the service: sudo systemctl enable --now lenovo-legion-daemon.service. "
                  + "Your user must be in the group legion (log in again after adding it)." },
        { name: "Lenovo Legion driver", ok: lenovoCheck.available, required: true,
          okText: "lenovo_legion loaded",
          failText: page.daemonConnected ? page.failReason(lenovoCheck, "Kernel module lenovo_legion is not loaded or the notebook is not supported. "
                                                                    + "Check the output of: sudo dmesg | grep -i legion")
                                         : "Unknown, the daemon is not connected." },
        // Switched off: an optional part missing (gray cross), not working: the reason
        { name: "Exclusive power mode control", ok: page.daemonConnected && page.exclusiveOn && page.exclusiveOwned, required: false,
          okText: "Active: only the application, Fn+Q and the firmware change the power mode",
          failText: !page.daemonConnected ? "Unknown, the daemon is not connected."
                  : !page.exclusiveOn ? "Switched off in Settings: other programs (power-profiles-daemon, tuned, the power profiles "
                                        + "of the desktop) may change the power mode."
                  : "Not active: " + (page.exclusiveError.length > 0 ? page.exclusiveError : "the daemon does not report it (older version of the daemon)")
                    + (page.exclusiveState === 3
                       ? ".\nEnd that program (e.g. a second daemon started by hand): the daemon takes the control within a few seconds."
                       : ".\nAfter an update restart the computer, or reload the kernel module with the daemon stopped: "
                         + "sudo systemctl stop lenovo-legion-daemon.service; sudo modprobe -r lenovo_legion; sudo modprobe lenovo_legion; "
                         + "sudo systemctl start lenovo-legion-daemon.service") },
        { name: "Intel CPU voltage", ok: msrCheck.available, required: false,
          okText: "legion_intel_msr loaded",
          failText: !page.daemonConnected ? "Unknown, the daemon is not connected."
                  : !page.intelCpu ? "Not needed: the voltage offsets are for Intel CPUs only, this is fine on AMD."
                  : page.failReason(msrCheck, "Kernel module legion_intel_msr is not loaded (Intel CPUs only). "
                                              + "The kernel loads it on Intel CPUs, it refuses a CPU without the OC mailbox "
                                              + "(sudo dmesg | grep legion-intel-msr).") },
        { name: "NVIDIA GPU", ok: nvidiaCheck.available, required: false,
          // the module answers also without a GPU: available only with the GPU name ((legion.ui.available_from))
          okText: nvidiaCheck.value("name", nvidiaCheck.revision) + " (NVML)",
          failText: page.daemonConnected ? page.failReason(nvidiaCheck, "No NVIDIA GPU or the proprietary NVIDIA driver (NVML) is not installed.")
                                         : "Unknown, the daemon is not connected." },
        { name: "RGB keyboard", ok: page.keyboardFound, required: false,
          okText: page.perKeyKeyboardFound ? "Per-key keyboard found" : "4-zone keyboard found",
          failText: page.daemonConnected ? page.failReason(rgbCheck, "No supported RGB keyboard (per-key USB 048d:c1xx, c6xx, c9xx or 4-zone) was found.")
                                         : "Unknown, the daemon is not connected." },
        { name: "Daemon modules", ok: modulesCheck.available && page.brokenModules.length === 0, required: false,
          // list of the modules after a click on the row
          details: page.modules.map(module => ({
              name: module.name,
              state: module.state,
              text: (module.framework ? "daemon " : "") + (module.version.length > 0 ? "v" + module.version : "")
                    + (module.state === 1 ? " – failed: " + module.error : module.state === 2 ? "not loaded: " + module.error : "")
          })),
          okText: page.modules.filter(module => !module.framework).length + " modules running",
          failText: !page.daemonConnected ? "Unknown, the daemon is not connected."
                  : !modulesCheck.available ? "The daemon does not report its modules (older version of the daemon)."
                  : page.brokenModules.map(module => module.name + (module.state === 1 ? " failed: " : " not loaded: ") + module.error).join("\n")
                    + "\nDetails are in the log of the daemon." },
        { name: "Notification agent", ok: appSettings.agentRunning, required: false,
          okText: "Running: the desktop notifications and the commands of the profiles",
          failText: !appSettings.desktopNotifications ? "Switched off in Settings (desktop notifications): no desktop notifications, the commands of the profiles do not run."
                  : "Not running. Start it from the status bar or log in again (it starts at the login, /etc/xdg/autostart/lenovo-legion-agent.desktop)." },
        { name: "Versions", ok: page.daemonConnected && !versionCheck.mismatch, required: false,
          okText: "The application, the daemon and the kernel modules are of one release",
          failText: !page.daemonConnected ? "Unknown, the daemon is not connected." : versionCheck.text }
    ]

    // Topics of the help (Markdown)
    readonly property var topics: [
        { title: "Getting Started", icon: "device", text:
"## Getting Started

Lenovo Legion Linux Toolkit controls the features of Lenovo Legion notebooks on Linux: power profiles, power limits, \
fan curve, CPU and GPU settings, voltage offsets and the RGB keyboard. It is an unofficial replacement of Lenovo Vantage \
and Legion Space and it is **not affiliated with Lenovo**.

### Supported notebooks

Tested on Legion Pro 7 16IRX9H (Gen 9) and 16IAX10H (Gen 10) with Intel CPUs, on Legion Slim 5 16APH8 (Gen 8) with \
an AMD CPU and on Legion 5 15IAH7H (Gen 7, Intel) with the older firmware. Other notebooks of Gen 8 and newer (Intel \
and AMD) have the same firmware interface and should work as well; on AMD the Intel only features (voltage offsets, \
Intel P-State) are replaced by AMD P-State. Other notebooks of Gen 7 with the older firmware are supported \
**experimentally**. Feedback from other models is welcome – please open an issue on \
[GitHub](" + projectUrl + ") with the output of `cat /sys/class/dmi/id/product_family /sys/class/dmi/id/product_name`.

The toolbar at the top opens the pages:

- **Home** – hardware monitor, power profiles and all hardware settings in tabs
- **Profiles** – named profiles of the whole configuration, saved by the daemon (the per-key RGB keyboard with its \
active keyboard profile, brightness and logo: the effects stay in the profiles of the keyboard)
- **Keyboard** – RGB keyboard: effects, colors, brightness and logo
- **Settings** – the application and the daemon
- **Information** – the machine, processor, graphics and BIOS
- **Help** – this page

The status bar at the bottom shows the connection to the daemon (with **Reconnect**), the power profile, the active \
saved profile and the battery: the charge, charging or the time left; hover it for the details (energy, health, \
power, cycles). **⚠ Power mode not protected** warns when the exclusive power mode control is switched off (orange) \
or not working (red); a click opens Settings. Most pages \
need the daemon, without it they show what to check; Settings and Help work also without it. The logo at the top left \
opens **About**.

### Applying changes

Pages with several values show a bar **N changes not applied · Cancel · Apply** at the bottom. Nothing is written \
until you press **Apply**. Changed values are marked with the change color. Switches like the power profile, the \
touchpad or the keyboard brightness are written immediately.

**↺** in the title of a group sets its values back to the defaults (applied by Apply as well); it is dimmed while all \
values are the defaults. The tool tips of the values say their default." },

        { title: "Home", icon: "cpu", text:
"## Home

**HW Monitoring** at the top shows temperatures, frequencies, power and utilization of the CPU and the GPU and the fan \
speeds. The check box in the title of the CPU and GPU groups opens a window with the details (frequency of every CPU \
and the temperature of its core on Intel, \
GPU clocks and memory, and the processes which hold the discrete GPU open: a click on a process shows its details, \
*How to read the list* under it explains the device files – NVIDIA /dev/nvidiaN of the NVIDIA driver, display \
/dev/dri/cardN with the outputs of the GPU, held by the compositor, render /dev/dri/renderDN for drawing – and when the \
GPU stays powered: while a process renders or computes on it, the driver powers it down when it is idle also while \
processes hold it open). The load of the integrated GPU is the share of the time it works: it sleeps between the frames, \
the display is shown also then. The NVIDIA chart is hidden without the NVIDIA GPU (iGPU only). \
**Time window** (1 min live, 10 min, 30 min): the daemon keeps the history of the charts (a sample every second while \
the power statistics are collected, the length in Settings), so they show it right when the page opens; a bar of a \
longer window is the maximum of its part. The power of the NVIDIA GPU is known only while the application runs (it \
is not woken for it), 0 W while the GPU sleeps. \
On the battery the CPU frequency jumps between the lowest and the highest one under load: the firmware keeps its \
power limit (about 70 W on Legion Pro 7) by switching it quickly. A maximum at the base frequency (CPU Freq Control, \
preset *Base frequency*) keeps it even.

**Power Profiles** on the left switch the thermal mode of the notebook: *Quiet*, *Balanced*, *Performance*, *Extreme* \
and *Custom*. Fn+Q switches them too. The power limits and the fan curve belong to the profile. **Saved Profiles** \
below apply a profile saved on the Profiles page at once.

The tabs:

The **Power assistant** bar under the tabs tells what the settings really give and where they conflict (see Power \
Assistant).

- **CPU Control** – SMT (Hyper-Threading), cores on/off and the governor of every CPU; P-cores and E-cores are \
shown separately on hybrid Intel CPUs
- **CPU Freq Control** – minimum and maximum frequency of every CPU
- **CPU Power** – power state of the CPU (Intel P-State or AMD P-State: mode, turbo / boost, energy performance \
preference), **Power Configuration** (other programs which change the settings of the toolkit: power-profiles-daemon, \
tuned, TLP, thermald, throttled, legiond and more, with a fix for power-profiles-daemon), the Intel uncore frequency, the TCC offset (throttling \
temperature) and the CPU voltage offsets
- **GPU** – NVIDIA GPU and memory clock offsets with presets, the integrated GPU frequency and the power management of the \
discrete GPU (*Power down when idle* is grayed in the GPU modes iGPU and Auto: the daemon keeps the GPU powered, the \
firmware would eject a powered down GPU, which the NVIDIA driver blocks)
- **System** – power saving of the platform: PCIe ASPM policy
- **Power** – CPU and GPU power limits and temperature limits of the current power profile
- **Fan Curve** – fan curve with 10 points (drag the points, the curve stays rising and in the limits of the \
firmware), labeled by the sensor temperatures of the points; fan full speed
- **Device** – touchpad, Windows key, Fn lock, camera power, display overdrive, battery conservation mode (charging stops at about 80 %), rapid charge, USB charging when off, turning the notebook on (Instant Boot by the charger or USB-C, Flip to Start by opening the lid) and the GPU Working Mode as in the BIOS (Dynamic with its modes Default, Auto and iGPU set at once; Dedicated after a restart, a banner offers it; Integrated is set in the BIOS only, then only Dedicated can be chosen). In iGPU and in Auto on the battery the daemon removes the discrete GPU from the system once no program holds it (it never closes one): the page lists the programs which still hold it. When the GPU came back to a running session (iGPU → Default) the page asks to log in again: the session and Steam use only the GPUs they found at their start. A display on an output wired to the discrete GPU (HDMI, on many notebooks also USB-C / DisplayPort) keeps the GPU off in Default (the firmware does not switch it on, also not after a restart): disconnect it before iGPU → Default, the page tells it when the GPU did not come back. **GPU Configuration** checks the system for the discrete GPU (another GPU manager such as supergfxd and its leftovers, blacklists, the Vulkan and EGL drivers of NVIDIA, power management, Dynamic Boost, global GPU variables); **Fix** shows the steps and applies them after confirmation

Tabs with the Lenovo icon need the Lenovo Legion kernel driver; without it they are shown grayed with the reason." },

        { title: "Power Assistant", icon: "power", text:
"## Power Assistant

Many settings depend on each other: the power profile, the CPU and GPU power limits, the P-State and the energy \
preference, the frequencies, disabled threads, the TCC offset, the fan curve and the power adapter. The **Power \
assistant** bar under the tabs of the Home page tells what they really give, what they are good for and where they \
conflict. It reacts to every change at once, also to a change you did not apply yet.

The bar shows the main values (e.g. *CPU 90 W sustained · up to 5.4 GHz · GPU 175 W*) and the number of the findings \
in the color of the worst one. A click opens the panel:

- **Good for** – the CPU and GPU limits compared with the modes of the firmware of your notebook (*CPU like \
Performance · GPU like Balanced*) and what the settings suit (gaming, work on the CPU, quiet work)
- **Effective settings** – sustained and short term CPU power, highest frequency, throttling temperature, threads, \
GPU power and temperature limit, each with what limits it; a change not applied yet is shown as *old → new*
- **Measured** – what really happened (see below); ↺ resets one measurement, **Reset All Measured** all of them, \
**Details ▸** opens a table (e.g. the throttling of every core)
- **Findings** – conflicts, warnings and notes with the reason and a recommendation. **Help Me** shows the changes of \
a fix (current → proposed value) and applies them at once or only fills them in on the page; nothing is changed \
without your confirmation. **Show** opens the tab with the setting, **Ignore** hides the finding. *After Apply* marks \
a finding caused by a change not applied yet, *Fixed by your changes* one which your change removes.

**Measured values** are collected by the daemon all the time, also without the application, and kept in memory for \
the last 10 minutes (nothing is saved):

- CPU power (RAPL), the package temperature and the thermal throttling: *% at the limit* is the time at the \
throttling temperature (TjMax − TCC offset); short throttles of single cores (temperature peaks) and of the whole CPU \
(its temperature or the PROCHOT signal: the notebook tells the CPU to slow down, e.g. for a hot GPU or the power \
supply at its limit) are only informative
- throttling of the integrated GPU (only while it works) and the time the discrete GPU is awake (it is not woken)
- power and clock limits of the NVIDIA GPU only while the application runs: reading it otherwise would keep the GPU \
awake and drain the battery

What the machine does not have is not shown: AMD processors have no throttling counters (only the temperature), \
without an integrated or discrete GPU their values are missing.

**Settings → Power Assistant** switches the assistant off, shows the ignored findings again, switches the collection \
of the daemon off and sets the sampling interval of the daemon (default 1 s) and how often the application reads \
the measured values (default 5 s)." },

        { title: "Keyboard", icon: "device", text:
"## Keyboard

The drawing shows the notebook in three views: **Keyboard** (from above), **Front** (front light bar) and **Back** \
(rear light bar around the vents and the logo). The keys and the light bars show their current colors.

- **Click** selects a key or a light segment, **Ctrl+click** adds or removes it, **drag** selects all in the rectangle
- **Select all** selects the LEDs of all views, **Clear** nothing; the views show the number of their selected LEDs

**Effect** adds a new effect: choose the mode, its speed, direction and colors (per LED, mode specific or random) \
and press **Add Effect**. A new effect takes its LEDs from the older effects. Modes marked **Not on Linux** can be \
selected, but the keyboard does not show them (e.g. the audio modes need the sound driver).

**Effects** lists the effects of the keyboard: hovering highlights their LEDs, a click selects them, ✕ removes the \
effect. **Reset To Default** restores the effects of the keyboard. **Control** sets the brightness, the keyboard \
profile and the logo light." },

        { title: "Profiles", icon: "limits", text:
"## Profiles

A profile is a named snapshot of the current hardware configuration (power profile, power limits, fan curve, CPU \
and GPU settings). The profiles are saved and applied by the daemon, so they work without the GUI too.

- **Save Current Configuration** saves the current settings under a name; an existing name is overwritten after \
confirmation and keeps its description. The RGB keyboard is saved as it is now: on the battery the firmware \
switches its backlight off in Quiet and back on when Quiet is left, so a profile saved then switches the keyboard \
off; for a lit keyboard in Quiet set the brightness while Quiet runs, then save. **Keep its settings** (off by \
default): while the profile is active, changes by other programs of the CPU governor, the CPU power state \
(energy performance preference, turbo), the CPU frequency limits and the voltage offsets are set back to it, told once (not the power \
limits and the fans, which the firmware sets with the power mode, not your own changes); a program which changes them \
again and again leaves the profile. Without it such a change leaves the profile (the status bar shows no profile); \
CPU Power → Power Configuration finds the programs (e.g. power-profiles-daemon writes the energy performance preference; \
tuned on Fedora applies its profile on every change of the power mode: powersave switches the turbo off, which limits \
the frequencies to the base one)
- **Presets** (*Battery Saver*, *Quiet*, *Balanced*, *Performance*, *Gaming*, *Defaults*) set the power mode and the \
CPU and GPU settings where the hardware offers them; power limits, the fan curve and the voltage offsets stay (except \
*Defaults*). *Gaming* switches the GPU Working Mode to Dedicated, it takes effect after a restart. Save the result as your own \
profile to tune it.
- **Automatic Switching** loads a saved profile when the power source changes: on the full power adapter, on USB-C \
power (a charger, a dock; the firmware runs in the battery mode then, so a profile usable on the battery, without one \
the battery rules), on the battery (also a low wattage adapter, the firmware runs in the battery mode) and when the \
battery is at or below a level (on the battery, and on USB-C or a low wattage adapter while the battery discharges; \
never on the full adapter). The daemon does it also without the GUI and when the notebook starts; a profile you load \
yourself stays until the next change. All rules can be set at any time, the one which applies now is marked ● now; \
the cards show which rule loads the profile. Performance, Extreme and Custom need the full power adapter: without it \
the firmware sets Balanced, so they are grayed and not loaded. Known firmware bug of the Legion Pro 7 16IAX10H: \
started with a USB-C charger connected, the firmware keeps reporting the USB-C power after the charger is unplugged \
(a second UCSI connector without a port, also the desktop stays on AC), so the USB-C rule stays until a restart \
or `sudo modprobe -r ucsi_acpi && sudo modprobe ucsi_acpi`; plugged in after the start it works.

- **Command** of a profile (optional, in the save form) runs in your session after the profile is loaded (by the \
automatic switching, this page, D-Bus or the command line tool) and once after the login for the active profile, \
e.g. the refresh rate of the display (`kscreen-doctor output.eDP-1.mode.2560x1600@60` on KDE, `hyprctl keyword \
monitor ...` on Hyprland). The agent runs it as you by `/bin/sh -c` (`LEGION_PROFILE` and `LEGION_REASON` tell the \
profile and why); it is kept in your settings, not in the profile of the daemon, so another user can not set it. \
**Set** changes only the command, **Run now** lets the agent run it the same way; a failure is a desktop \
notification. Without the agent running (desktop notifications switched off) the commands do not run.

- **Applications** take precedence over the power source (not over the low battery) while they run: an application by its name (`*` allowed), \
any Steam game, any Wine / Proton application or any game with GameMode, the first matching rule of the list. When \
it exits (after 5 s) the power rule applies again, without it the state before the application. A profile which \
needs the full power adapter is used only on it. A rule can be added from the running applications.
- The cards of the saved profiles show the time of the save and what the profile contains, the newest first; hover \
a part (Power profile, CPU frequency, …) to see its saved values
- **⚠ Not fully compatible** on a card: some settings of the profile can not be set now, the same as its load \
would report – the hardware or the BIOS changed since the save (e.g. no NVIDIA GPU with the GPU Working Mode \
Integrated) or the charger is needed (a Custom profile on the battery). The tool tip lists them with what to do; \
the rest of the profile is applied. The rules of Automatic Switching show ⚠ by such a profile.
- **⚠ Partly applied** on the card of the profile loaded last: what could not be set at that moment
- **Load** applies the profile after confirmation, all pages read the data again
- **✎** (on hover) puts the name and the description into the form (to save the current settings under this name)
- **✕** (on hover) deletes the profile after confirmation

**Saved Profiles** on the Home page applies a profile with one click.

The **active profile** in the status bar is the profile loaded or saved last while its settings are still set. A \
manual change which does not match it (or Fn+Q to another power mode) clears it.

In **Settings** you can let the daemon apply the saved settings when it starts and save them when it exits." },

        { title: "Settings", icon: "power", text:
"## Settings

All changes are saved at once. The page opens also without the daemon (settings of the application, Reconnect).

**Appearance** – the theme: No Theme (colors of the system), White, Gray, Dark; the cards show a preview and the \
theme is applied at once to all pages.

**Application**

- Start minimized to the system tray, minimize to the tray on close
- Debug and trace logging of the GUI

**Notification Agent** – the agent of your session (started at the login) shows desktop notifications, also when \
the application is not running: what the keys and the firmware change (power mode by Fn+Q, keyboard lighting, \
camera, Fn lock, touchpad / Windows key, logo light, the power adapter – off by default), a power mode set by another \
program (e.g. the power profiles of the desktop at the login; with its name, its button sets the previous mode again) \
or refused by the exclusive power mode control (once per program), a profile loaded \
by the automatic switching, a low wattage power adapter, the daemon not running and a restart needed after an update. The \
switch Desktop notifications turns the agent off, every category can be switched off; changes made in the application \
or by a profile are not told.

**Power Assistant**

- Show the power assistant, show the ignored findings again
- Collect power statistics (the daemon samples the CPU power, temperature and throttling), the sampling interval of \
the daemon, how often the measured values are read, reset of the statistics

**Daemon**

- Apply the saved settings when the daemon starts, save the settings when it exits
- **Exclusive power mode control** (on by default): only the application, Fn+Q and the firmware change the power \
mode, other programs (power-profiles-daemon, tuned, the power profiles of the desktop) are refused by the kernel module \
and told once per program (every change through the driver lenovo_legion; on AMD notebooks with amd-pmf the firmware \
may change the mode on its own way). Off: their changes are told with the name of the program. Switching it off is asked \
first, the status bar then warns. The description tells why it is not active (e.g. an older kernel module: restart \
the computer after an update); the notification agent tells it once at the login
- Debug and trace logging of the daemon
- **Save Current Configuration** saves the current hardware settings to the configuration of the daemon
- **Reconnect** connects to the daemon again (e.g. after a restart of the service)

**Reset to Defaults** resets the settings of the application, the configuration of the daemon is not changed." },

        { title: "Information", icon: "gpu", text:
"## Information

The machine at a glance: model, machine type, processor, graphics, BIOS, board and chassis.

- Every value can be selected by the mouse, the button on the right of a row copies it
- **Copy All** copies all the information as text – please attach it to bug reports" },

        { title: "How It Works", icon: "frequency", text:
"## How It Works

The toolkit has five parts:

1. **lenovo_legion** – kernel driver of the notebook (WMI, embedded controller). It provides the standard Linux \
interfaces (sysfs, hwmon, firmware attributes) for the power profiles, power limits and fans.
2. **legion_intel_msr** – kernel driver of the Intel CPU voltage offsets (OC mailbox). It does not depend on the \
notebook.
3. **LenovoLegion-Daemon** – service running as root (`lenovo-legion-daemon.service`). It reads and writes the \
hardware through its modules (drivers, NVIDIA NVML, the RGB keyboard over USB HID) and saves the settings and \
profiles.
4. **LenovoLegion** – this application. It talks only to the daemon over the socket \
`/run/lenovo-legion/lenovo_legion_daemon.socket`, members of the group `legion` may use it.
5. **LenovoLegion-Agent** – the notification agent of your session (started at the login): it shows the events of \
the daemon as desktop notifications. The daemon also offers its settings on D-Bus \
(`io.github.bolekjar.LenovoLegion`, system bus) for widgets and scripts.

The GUI never touches the hardware directly: every value is read from and written by the daemon." },

        { title: "Troubleshooting", icon: "fan", text:
"## Troubleshooting

**Restart needed in the status bar**

- An update was installed, but the daemon or a kernel module still runs the previous release (they are loaded at \
the boot). Restart the system; the check Versions above shows what runs in which release.

**The GUI does not connect to the daemon**

- Check the service: `systemctl status lenovo-legion-daemon.service`
- Your user must be in the group `legion`: `groups` – after adding the group log in again
- Settings → **Reconnect**

**Tabs are grayed: Requires the Lenovo Legion kernel driver**

- Check `sudo dmesg | grep lenovo-legion`: the driver prints `Legion platform driver was loaded`
- With DKMS the module is rebuilt for a new kernel automatically; otherwise rebuild it after a kernel update
- Secure Boot needs a signed module (MOK)

**CPU voltage offsets are not applied**

- Only the voltage planes verified on the CPU model are offered (the OC mailbox of Intel is specific to the model) \
and only when the CPU allows them: the page shows why the offsets are not available (locked by the BIOS, or not \
verified on this CPU). The kernel module parameter allow_unverified=1 of legion_intel_msr offers the others at \
your own risk; a write the CPU ignores then grays the plane out. A profile with offsets shows them as not settable.

**NVIDIA values are missing**

- NVML needs the proprietary NVIDIA driver. A sleeping GPU (runtime suspend) is not woken up, the last values are shown.

**The GPU stays at a low power after the battery**

- On the battery the firmware disables NVIDIA Dynamic Boost and `nvidia-powerd` does not enable it again when the \
charger is connected. The daemon restarts `nvidia-powerd` 3 s after the charger is connected and after threads are \
switched on / off; `nvidia-powerd` itself resets the maximal CPU frequency when it starts, the daemon sets its own \
maximum again.

**The discrete GPU stays in the system in the GPU mode iGPU**

- The daemon removes it only when no program holds it; Device lists them. A compositor opens every GPU: keep it on \
the integrated one (Hyprland `env = AQ_DRM_DEVICES,<card>`, KWin `KWIN_DRM_DEVICES`, wlroots `WLR_DRM_DEVICES`; the \
card of the iGPU in `ls -l /dev/dri/by-path/`). A tool calling `nvidia-smi` keeps it awake too. At the next boot the \
daemon removes it before the graphical session starts.

**A game shows a white window after iGPU → Default**

- The GPU came back to a running session: log out and in again and restart Steam.

**GPU Configuration: The NVIDIA driver hangs in its unload**

- A bug of the NVIDIA driver (an ACPI notification of the firmware while it is unloaded). Restart the system (maybe \
by a long press of the power button); the daemon does not try again.

**The power mode changes at the login**

- Another program set it, usually the power profiles of the desktop (power-profiles-daemon or tuned, e.g. the Omarchy \
shell at every login and at a change of the charger). With the exclusive power mode control (Settings → Daemon, on by \
default) it is refused, the notification names the program once. Without it the daemon does not change it back; the \
notification names the program and offers to load the profile which the change left again (the mode alone does not \
bring the rest of the profile back) or to set the previous mode. Change the setting of that program to keep yours.

**The energy performance preference of the profile is replaced**

- Another program sets it: power-profiles-daemon with its CPU driver (intel_pstate, amd_pstate) writes the EPP of \
its profile, also when the exclusive power mode control refuses its power mode; tuned, TLP, tlp-pd, auto-cpufreq, \
system76-power and others set it too. The group Power Configuration of CPU Power finds them; its Fix starts \
power-profiles-daemon with its CPU drivers blocked (a drop-in of its service), then load the profile again. TLP keeps \
running: its Fix sets its power settings of the CPU, the power mode, the iGPU frequency and PCIe ASPM empty in \
/etc/tlp.d/90-lenovo-legion.conf (the settings of /etc/tlp.conf take precedence, the check lists them). tuned keeps \
running too: its Fix uses tuned profiles of the toolkit (lenovo-legion-<profile>: the profile without its plugins \
cpu and acpi) in /etc/tuned/ppd.conf and as the active profile. The \
changes of its fixes are listed below the checks with their Undo. The notifications and the log of a profile left or kept name the programs it found (probably by ...).

**The power limits, the voltage offsets or the fan curves are replaced**

- thermald lowers the power limits of the CPU by its temperatures, throttled rewrites the power limits, the TCC offset \
and the undervolt every few seconds, intel-undervolt writes the undervolt at the start, legiond (LenovoLegionLinux) \
writes its fan curves at every change of the power mode and runs its undervolt and ryzenadj every 30 s. Power \
Configuration finds them, its Fix stops them (also auto-cpufreq, auto-epp, watt, cpupower): the services are \
disabled and recorded, Undo enables them again.

**The governor changes to performance while a game runs**

- Feral GameMode sets the governor performance for the game (the energy performance preference is then performance \
too) and puts the governor back after it, not the preference. A profile which keeps its settings sets them back and \
is left after three restores. Power Configuration finds GameMode, its Fix writes /etc/gamemode.ini with `desiredgov` \
and `defaultgov` powersave (Undo removes it); ~/.config/gamemode.ini of a user takes precedence, the check lists it.

**A game runs only on the E-cores**

- intel_lpmd (Intel Low Power Mode Daemon, off by default) confines the work to the E-cores of hybrid CPUs when it \
finds a low load. Stop it (sudo systemctl disable --now intel_lpmd) or leave it off.

**The RGB keyboard responds late or stops after powertop --auto-tune**

- powertop --auto-tune switches the autosuspend of all USB devices on; the lights of some models are USB devices. Set \
the autosuspend of the keyboard back to on (`power/control` of the device) or do not run --auto-tune at the start.

**The power profile of the desktop differs from the one of the application**

- With the exclusive power mode control power-profiles-daemon keeps showing the profile it was refused to set, its \
widget of the desktop shows it. The power mode of the notebook is the one of the application. Switch on Follow the \
power profile of the desktop (Settings → Daemon): the widget then sets the power mode and shows the one of the application.

**The light of the power mode shows another mode than the application**

- With the exclusive power mode control switched off tuned (Fedora) writes two power modes after every change, about \
30 ms apart: the firmware runs the second one, its light (and the next mode of Fn+Q) stays at the first one. The mode \
in the application is the real one (e.g. the light Performance, the GPU limited as in Balanced). Switch the exclusive \
control on again (Settings → Daemon), or use the fix of tuned in Power Configuration (its profiles without the power \
mode); choosing the power mode again puts the light right.

**Reloading the kernel module: lenovo_legion is in use**

- The daemon holds /dev/legion-power-mode of the module (exclusive power mode control): stop it first \
(`sudo systemctl stop lenovo-legion-daemon.service`), reload the module, start the daemon again.

**E-cores limited to their base frequency after threads were switched on**

- A kernel bug (fixed in newer kernels): a thread switched off while turbo was enabled keeps the range without turbo. \
The daemon refreshes the turbo range when threads come online.

**Bug reports**

Attach the archive of **About → Export Diagnostics…** (logs, settings, the state of all settings, the CPU model and \
microcode, the parameters of the kernel modules, dmesg, the journal; the serial numbers and the host name are masked). For a new model or an older firmware check **Include firmware \
tables** (the ACPI tables and the WMI descriptions of the BIOS)." },

        { title: "Tips & Safety", icon: "limits", text:
"## Tips & Safety

- **Change one thing at a time** and test it under load before the next change.
- **Voltage offsets**: start small (e.g. −25 mV), test the stability (e.g. stress-ng, a game), go down in small steps. \
An unstable undervolt can freeze the notebook; the offsets are not kept after a reboot unless the daemon applies \
the saved settings.
- **Fan curve**: quiet curves raise the temperatures and the CPU and GPU can lower their clocks; the points can not \
go below the default curve of the firmware, the tool tip of a point shows its temperatures and the fan speeds.
- **Power limits**: lower limits mean less heat and noise with a small loss of performance; *Quiet* or *Balanced* \
with lower limits extends the battery life.
- **GPU clock offsets**: use the presets first, artifacts or crashes mean too high offsets.
- Save a working configuration as a **profile** before experimenting." },

        { title: "About", icon: "device", text:
"## About

**Lenovo Legion Linux Toolkit** – unofficial control application for Lenovo Legion notebooks, tested on Legion Pro 7 \
Gen 9 and Gen 10 (Intel), Legion Slim 5 Gen 8 (AMD) and Legion 5 Gen 7 15IAH7H (Intel, older firmware), other \
notebooks of Gen 8 and newer should work as well; experimentally the other notebooks of Gen 7 with the older \
firmware – feedback is welcome. This \
project is not affiliated with Lenovo in any way.

License: GPL-2.0

Source code, issues and releases: [github.com/bolekjar/lenovo-legion-linux-toolkit](" + projectUrl + ")" }
    ]

    property int currentTopic: 0

    // Markdown of the topics -> HTML with the spacing and colors of the theme (the Markdown of Qt has no spacing
    // between the blocks): ## / ### headings, "- " and "1. " lists, paragraphs, **bold**, *italic*, `command`, [text](url)
    function inline(text) {
        const code = "font-family: monospace; color: " + theme.accentHover + ";"
        return text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
                   .replace(/`([^`]+)`/g, "<span style=\"" + code + "\">$1</span>")
                   .replace(/\*\*([^*]+)\*\*/g, "<b>$1</b>")
                   .replace(/\*([^*]+)\*/g, "<i>$1</i>")
                   .replace(/\[([^\]]+)\]\(([^)]+)\)/g, "<a href=\"$2\" style=\"color: " + theme.accentHover + ";\">$1</a>")
    }

    function toHtml(markdown) {
        const blocks = markdown.split(/\n\s*\n/)
        let html = ""

        for (const block of blocks) {
            const lines = block.split("\n").filter(line => line.trim().length > 0)
            if (lines.length === 0)
                continue

            if (lines[0].startsWith("## ")) {
                html += "<p style=\"margin-top: 0; margin-bottom: 14px; font-size: " + (theme.fontPixelSize + 8) + "px;\"><b>"
                      + inline(lines[0].substring(3)) + "</b></p>"
                lines.shift()
            } else if (lines[0].startsWith("### ")) {
                html += "<p style=\"margin-top: 10px; margin-bottom: 6px; font-size: " + (theme.fontPixelSize + 2) + "px; color: "
                      + theme.accentHover + ";\"><b>" + inline(lines[0].substring(4)) + "</b></p>"
                lines.shift()
            }

            if (lines.length === 0)
                continue

            const bullet = /^- /, numbered = /^\d+\. /
            if (bullet.test(lines[0]) || numbered.test(lines[0])) {
                const tag = bullet.test(lines[0]) ? "ul" : "ol"
                html += "<" + tag + " style=\"margin-top: 0; margin-bottom: 12px; -qt-list-indent: 1;\">"
                for (const line of lines)
                    html += "<li style=\"margin-bottom: 6px;\">" + inline(line.replace(bullet, "").replace(numbered, "")) + "</li>"
                html += "</" + tag + ">"
            } else {
                const bold = lines.length === 1 && /^\*\*[^*]+\*\*$/.test(lines[0])
                html += "<p style=\"margin-top: " + (bold ? 8 : 0) + "px; margin-bottom: " + (bold ? 6 : 12) + "px; line-height: 130%;\">"
                      + inline(lines.join(" ")) + "</p>"
            }
        }

        return html
    }

    // Title of the page with the system check
    Rectangle {
        id: hero

        Layout.fillWidth: true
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
            spacing: 24

            ColumnLayout {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                spacing: 4

                Label {
                    text: "Help"
                    font.pixelSize: theme.fontPixelSize + 12
                    font.bold: true
                    color: theme.text
                }

                Label {
                    Layout.fillWidth: true
                    text: "Lenovo Legion Linux Toolkit – how the pages work, what to check when something is missing."
                    color: theme.disabledText
                    wrapMode: Text.Wrap
                }
            }

            // System check: the parts of the toolkit and their state, the hint how to fix a missing part
            Rectangle {
                Layout.alignment: Qt.AlignTop
                Layout.preferredWidth: Math.min(520, hero.width * 0.55)
                implicitHeight: checkColumn.implicitHeight + 20
                radius: theme.radius
                color: theme.window
                border.width: 1
                border.color: theme.groupBorder

                ColumnLayout {
                    id: checkColumn

                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 2

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.bottomMargin: 4

                        Label {
                            Layout.fillWidth: true
                            text: "System Check"
                            font.bold: true
                            color: theme.text
                        }

                        ThemedButton {
                            text: "Check Again"
                            onClicked: {
                                daemonCheck.reload()
                                lenovoCheck.reload()
                                msrCheck.reload()
                                nvidiaCheck.reload()
                                rgbCheck.reload()
                                modulesCheck.reload()
                            }
                        }
                    }

                    Repeater {
                        model: page.checks

                        delegate: Rectangle {
                            id: checkRow

                            required property var modelData

                            Layout.fillWidth: true
                            implicitHeight: checkColumnLayout.implicitHeight + 8
                            radius: theme.inputRadius
                            color: checkHover.hovered ? theme.itemHoverBackground : "transparent"

                            // Missing required part: red, missing optional part: gray
                            readonly property color stateColor: modelData.ok ? "#3fb950" : modelData.required ? "#e5534b" : theme.disabledText

                            // Row with details (Daemon modules): opened / closed by a click
                            readonly property bool hasDetails: modelData.details !== undefined && modelData.details.length > 0
                            property bool expanded: false

                            HoverHandler {
                                id: checkHover

                                cursorShape: checkRow.hasDetails ? Qt.PointingHandCursor : Qt.ArrowCursor
                            }

                            TapHandler {
                                enabled: checkRow.hasDetails
                                onTapped: checkRow.expanded = !checkRow.expanded
                            }

                            ColumnLayout {
                                id: checkColumnLayout

                                anchors.fill: parent
                                anchors.leftMargin: 6
                                anchors.rightMargin: 6
                                spacing: 4

                                RowLayout {
                                    id: checkLayout

                                    Layout.fillWidth: true
                                    spacing: 10

                                    // State: check mark / cross in a circle
                                    Rectangle {
                                        Layout.alignment: Qt.AlignTop
                                        Layout.topMargin: 2
                                        implicitWidth: 18
                                        implicitHeight: 18
                                        radius: 9
                                        color: Qt.rgba(checkRow.stateColor.r, checkRow.stateColor.g, checkRow.stateColor.b, 0.18)
                                        border.width: 1.5
                                        border.color: checkRow.stateColor

                                        Text {
                                            anchors.centerIn: parent
                                            text: checkRow.modelData.ok ? "✓" : "✕"
                                            font.pixelSize: 11
                                            font.bold: true
                                            color: checkRow.stateColor
                                        }
                                    }

                                    // A long name wraps in its column (e.g. Exclusive power mode control)
                                    Label {
                                        Layout.alignment: Qt.AlignTop
                                        Layout.preferredWidth: 150
                                        Layout.maximumWidth: 150
                                        text: checkRow.modelData.name
                                        wrapMode: Text.Wrap
                                        font.bold: true
                                        color: checkHover.hovered ? theme.itemHoverText : theme.text
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        Layout.alignment: Qt.AlignTop
                                        text: checkRow.modelData.ok ? checkRow.modelData.okText : checkRow.modelData.failText
                                        color: checkRow.modelData.ok ? (checkHover.hovered ? theme.itemHoverText : theme.disabledText)
                                                                     : (checkHover.hovered ? theme.itemHoverText : theme.text)
                                        wrapMode: Text.Wrap
                                    }

                                    // Open / closed details
                                    Label {
                                        Layout.alignment: Qt.AlignTop
                                        visible: checkRow.hasDetails
                                        text: checkRow.expanded ? "▾" : "▸"
                                        color: checkHover.hovered ? theme.itemHoverText : theme.disabledText
                                    }
                                }

                                // Details: name, state mark, version / reason
                                Repeater {
                                    model: checkRow.expanded ? checkRow.modelData.details : []

                                    delegate: RowLayout {
                                        id: detailRow

                                        required property var modelData

                                        Layout.fillWidth: true
                                        Layout.leftMargin: 28
                                        spacing: 10

                                        readonly property color detailColor: modelData.state === 0 ? "#3fb950" : "#e5534b"

                                        Text {
                                            Layout.alignment: Qt.AlignTop
                                            text: detailRow.modelData.state === 0 ? "✓" : "✕"
                                            font.pixelSize: 11
                                            font.bold: true
                                            color: detailRow.detailColor
                                        }

                                        Label {
                                            Layout.alignment: Qt.AlignTop
                                            Layout.preferredWidth: 132
                                            text: detailRow.modelData.name
                                            elide: Text.ElideRight
                                            color: checkHover.hovered ? theme.itemHoverText : theme.text
                                        }

                                        Label {
                                            Layout.fillWidth: true
                                            Layout.alignment: Qt.AlignTop
                                            text: detailRow.modelData.text
                                            color: detailRow.modelData.state === 0 ? (checkHover.hovered ? theme.itemHoverText : theme.disabledText)
                                                                                   : (checkHover.hovered ? theme.itemHoverText : theme.text)
                                            wrapMode: Text.Wrap
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // Topics: list on the left, the selected topic on the right
    RowLayout {
        Layout.fillWidth: true
        spacing: 12

        Rectangle {
            Layout.alignment: Qt.AlignTop
            Layout.preferredWidth: 210
            implicitHeight: topicList.implicitHeight + 12
            radius: theme.radius
            color: theme.groupBackground
            border.width: theme.styled ? 2 : 1
            border.color: theme.groupBorder

            ColumnLayout {
                id: topicList

                anchors.fill: parent
                anchors.margins: 6
                spacing: 2

                Repeater {
                    model: page.topics

                    delegate: AbstractButton {
                        id: topicButton

                        required property var modelData
                        required property int index

                        readonly property bool current: page.currentTopic === index

                        Layout.fillWidth: true
                        implicitHeight: 34
                        hoverEnabled: true
                        onClicked: page.currentTopic = index

                        background: Rectangle {
                            radius: theme.inputRadius
                            color: topicButton.current ? theme.accent
                                 : topicButton.hovered ? theme.itemHoverBackground : "transparent"

                            Rectangle {
                                anchors.fill: parent
                                visible: topicButton.current && theme.styled
                                radius: parent.radius
                                gradient: Gradient {
                                    orientation: Gradient.Horizontal
                                    GradientStop { position: 0.0; color: theme.accent }
                                    GradientStop { position: 1.0; color: theme.accentHover }
                                }
                            }
                        }

                        contentItem: Row {
                            leftPadding: 10
                            spacing: 10

                            TintedIcon {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 16
                                height: 16
                                source: "qrc:/ui/icons/" + topicButton.modelData.icon + ".svg"
                                color: topicButton.current ? theme.accentText
                                     : topicButton.hovered ? theme.itemHoverText : theme.text
                            }

                            Label {
                                anchors.verticalCenter: parent.verticalCenter
                                text: topicButton.modelData.title
                                font.bold: topicButton.current
                                color: topicButton.current ? theme.accentText
                                     : topicButton.hovered ? theme.itemHoverText : theme.text
                            }
                        }
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignTop
            implicitHeight: topicText.implicitHeight + 40
            radius: theme.radius
            color: theme.groupBackground
            border.width: theme.styled ? 2 : 1
            border.color: theme.groupBorder

            TextEdit {
                id: topicText

                x: 24
                y: 16
                width: parent.width - 48
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.Wrap
                textFormat: TextEdit.RichText
                text: page.toHtml(page.topics[page.currentTopic].text)
                font.pixelSize: theme.fontPixelSize
                color: theme.text
                selectionColor: theme.accent
                selectedTextColor: theme.accentText

                onLinkActivated: link => Qt.openUrlExternally(link)

                HoverHandler {
                    cursorShape: topicText.hoveredLink.length > 0 ? Qt.PointingHandCursor : Qt.IBeamCursor
                }
            }
        }
    }
}
