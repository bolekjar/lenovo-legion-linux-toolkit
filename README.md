<p align="center">
  <img src="LenovoLegion/LenovoLegion-Application/LenovoLegionIco.png" width="96" alt="Lenovo Legion Linux Toolkit">
</p>

<h1 align="center">Lenovo Legion Linux Toolkit</h1>

<p align="center">
  Unofficial control center for Lenovo Legion notebooks on Linux –
  an alternative to Lenovo Vantage, Legion Zone and Legion Space (Windows only).
</p>

<p align="center">
  <a href="https://github.com/bolekjar/lenovo-legion-linux-toolkit/releases">Releases</a> ·
  <a href="#installation">Installation</a> ·
  <a href="#supported-notebooks">Supported notebooks</a> ·
  <a href="#troubleshooting">Troubleshooting</a>
</p>

> This project is not affiliated with Lenovo in any way. It was made by reverse engineering the ACPI/WMI firmware
> interfaces of the notebooks. Use it at your own risk.

<p align="center">
  <img src="docs/screenshots/home.png" width="900" alt="Home page: HW monitor, power profiles and controls">
</p>

## Contents

- [Features](#features)
- [Screenshots](#screenshots)
- [How it works](#how-it-works)
- [Supported notebooks](#supported-notebooks)
- [Requirements](#requirements)
- [Installation](#installation)
- [Usage](#usage)
- [Troubleshooting](#troubleshooting)
- [Uninstallation](#uninstallation)
- [Support the project](#support-the-project)
- [License](#license)
- [Credits](#credits)

## Features

**Power and thermals**
- Power profiles Quiet, Balanced, Performance, Extreme and Custom, switched in the application or by Fn+Q.
- CPU power limits (short term, long term, peak, cross loading, PL1 tau, temperature) and GPU power limits
  (configurable TGP, power boost, temperature, GPU to CPU dynamic boost) in the Custom profile, with the default
  values of every power profile from the firmware.
- The CPU power limits of the active profile are applied to the kernel powercap (RAPL), also after Fn+Q (Intel).
- AMD: the firmware sets the limits of the processor itself (ALIB): short term = slow PPT, peak = fast PPT,
  temperature = Tctl; the sustained limit (SPL / STAPM) comes from the long term limit, or from the cross loading
  limit while the CPU and the GPU are loaded, so give both the same value (see the tool tips).
- `platform_profile` support, so other tools (e.g. power-profiles-daemon) see the power profile as well.
- Exclusive power mode control (on by default, Settings → Daemon): only the application, Fn+Q and the firmware change
  the power mode; power-profiles-daemon, tuned and the power profiles of the desktop are refused and told once. Off:
  a change by another program is told with its name. Switched off or not working: a warning in the status bar, the
  system check of Help and a notification at the login (not working). It covers every change through `lenovo_legion`;
  on AMD notebooks with `amd-pmf` (a second handler of `platform_profile`, newer generations) the firmware may change
  the mode on its own way, which the toolkit can not refuse.
- Follow the power profile of the desktop (off by default, Settings → Daemon): the widget of the desktop (and
  `powerprofilesctl`; power-profiles-daemon, tuned-ppd, tlp-pd) sets the power mode (power-saver Quiet, balanced
  Balanced, performance Performance, also with the exclusive control: the daemon sets it), the desktop shows the mode
  set by the application or Fn+Q (Extreme and Custom as performance). A desktop which switches its profile itself (at
  the login, on the charger, on a low battery) changes the power mode then too.

**Fans**
- Custom fan curve with 10 points, editable in the Custom profile. The points are kept in the limits of the firmware
  (the default curve may only be raised) and labeled by the sensor temperatures of the firmware, the tool tip shows
  the fan speeds of a point.
- Fan full speed (Maximum).

**CPU**
- Enable / disable threads, SMT, CPU governor per thread.
- Minimal and maximal frequency per thread (also `amd-pstate`), Intel P-State (status, min / max performance, HWP
  dynamic boost, turbo, energy performance preference), AMD P-State (mode, boost, energy performance preference,
  preferred core).
- Intel uncore frequency (ring bus, L3 cache, memory controller) and the TCC offset (the temperature at which the CPU
  throttles), when the kernel provides them.
- Intel CPU voltage offsets (undervolt) – only the planes verified on the CPU model (the OC mailbox is specific to the
  model: an offset must measurably change the voltage) and allowed by the CPU (not locked in the BIOS). Verified so
  far: Core Ultra 200HX (Arrow Lake) and Core 13th / 14th Gen HX (Raptor Lake, e.g. i9-14900HX): core, cache and
  integrated GPU; other CPUs with `options legion_intel_msr allow_unverified=1` at your own risk.

**GPU (NVIDIA)**
- Live clocks, load, VRAM, temperature, power and PCIe link (NVML).
- GPU and memory clock offsets.
- Runtime power management of the discrete GPU: its state (active / suspended) and a warning when it is never
  powered down (kept on by the daemon in the GPU modes iGPU and Auto, the switch is grayed then).
- The processes which hold the discrete GPU (they keep it powered), with their video memory while the GPU is awake;
  read without waking the GPU (GPU Details window of the HW monitor).
- NVIDIA Dynamic Boost after the battery: the firmware disables it on the battery and `nvidia-powerd` does not
  enable it again, the daemon restarts `nvidia-powerd` when the charger is connected (the GPU gets its full power
  again) and keeps the CPU frequency limits `nvidia-powerd` resets at its start.
- Frequency of the integrated GPU: minimum, maximum and boost on Intel (i915, xe), minimum and maximum on AMD (amdgpu).
- GPU Working Mode as in the BIOS: Dynamic with its modes Default, Auto and iGPU (set at once) and Dedicated (G-Sync,
  after a restart, the application offers to restart); Integrated set in the BIOS is recognized. In iGPU and in Auto
  on the battery the daemon removes the discrete GPU from the system once no program holds it (the NVIDIA services
  stopped, the NVIDIA driver unloaded first); in iGPU and Auto it keeps the GPU powered while it is in the system (the
  firmware ejects a powered down GPU, which the NVIDIA driver blocks), so in Auto on the charger it is not powered
  down when idle. The Device page lists the programs which still hold the GPU (a compositor opens every GPU: how to keep
  it on the integrated one) and asks to log in again when the GPU came back to a running session (the session and
  Steam use only the GPUs they found at their start). A firmware with
  G-Sync only (e.g. Legion 5 15ACH6H) offers Hybrid and Dedicated, a firmware without G-Sync the hybrid modes only.
- Check of the system configuration for the discrete GPU (Device page, GPU Configuration; a finding of the Power
  assistant too): another GPU manager (supergfxd and its leftovers: the blacklist of the NVIDIA driver, the inactive
  Vulkan driver of NVIDIA), blacklists and udev rules which remove the GPU, the Vulkan driver and the EGL vendor of
  NVIDIA, DRM modeset, the power management of the driver and of the PCI device, Dynamic Boost (`nvidia-powerd`),
  global GPU variables, an NVIDIA driver hung in its unload. A fix shows its steps and is applied after confirmation.
  Do not use `supergfxctl` on a Legion: it does not know the firmware of the notebook, the toolkit sets the GPU modes.

**RGB keyboard**
- Brightness, device profiles and the logo LED.
- Effects with colors and speed per LED, per key group or for the whole keyboard, drawn on a picture of the notebook
  (keyboard, front and rear light bar).
- 4-zone keyboards (e.g. Legion Slim 5 16APH8): presets Off and 1 - 4 switched in the application or by Fn+Space,
  each with an effect (static, breath, wave with direction, smooth), speed, brightness and the colors of the 4 zones;
  the presets are kept by the daemon (the keyboard can not be read), without a saved preset the daemon starts with Off.

**Power assistant**
- A bar under the tabs of the Home page tells what the settings really give: the effective CPU and GPU power, the
  highest frequency, the throttling temperature and what limits them, also for changes not applied yet.
- What the settings are good for, compared with the default values of the modes of the firmware of the notebook.
- Conflicts, warnings and notes (e.g. a short term limit below the long term limit, turbo off in a high power mode,
  a fan curve too low for the limits, settings which waste the battery) with fixes shown before they are applied.
- Measured by the daemon all the time (the last 10 minutes in memory): CPU power, temperature and thermal throttling
  (also per core), iGPU throttling, the time the discrete GPU is awake; the NVIDIA power only while the application
  runs (NVML would keep the GPU awake). Sampling interval and refresh in Settings.

**Monitoring**
- Live charts of the CPU and GPU temperatures, fan speeds, CPU and GPU power, frequencies and the load of the
  integrated GPU with warning and critical thresholds; the daemon keeps their history (10 or 30 minutes), so the
  charts are full when the application opens (time window 1, 10 or 30 minutes).
- CPU Details and GPU Details windows with live tiles and charts.
- Battery state, health, power and cycles, a warning when a low wattage power adapter (e.g. USB-C) is connected.

**Other**
- Disable the touchpad and the Windows key, Fn lock, camera power, display overdrive.
- The Y logo, the ports lights and the white keyboard backlight (Off, Low, High) when the firmware controls them
  (e.g. the Y logo and the white keyboard backlight of Legion 5 15ACH6H).
- Keys reported only by the firmware work in the desktop: the camera switch (`KEY_CAMERA_ACCESS_ENABLE` /
  `DISABLE`, on-screen display of KDE / GNOME), Fn+R (`KEY_REFRESH_RATE_TOGGLE`), Fn+N and Fn+F9 (`KEY_PROG1` /
  `KEY_PROG2`, free for own shortcuts), Fn+F4 (`KEY_MICMUTE`) and Fn+F8 (airplane mode, `KEY_RFKILL`).
- Instant Boot (turn on when the charger or a USB-C power delivery charger is connected) and Flip to Start (turn on
  when the lid is opened), when the firmware provides them.
- Battery conservation mode (charging stops at about 80 %), rapid charge and USB charging when the notebook is off;
  since kernel 6.16 the charge mode is also `charge_types` of the battery (battery settings of KDE / GNOME).
- PCIe power saving (ASPM policy of the kernel).
- Profiles: save the whole configuration under a name and load it later, presets Battery Saver, Quiet, Balanced,
  Performance, Gaming and Defaults; automatic switching of the profiles on the charger, on the battery, on a low
  battery and while an application runs (by its name, any Steam game, any Wine / Proton application, any game with
  GameMode) by the daemon. Every profile is checked against the hardware and the power source now (what its load
  would not set, e.g. NVIDIA settings with the GPU Working Mode Integrated, the Custom mode on the battery), the
  saved values are shown in the tool tips of its parts and the active profile in the status bar. A profile may keep
  its settings: changes by other programs of the CPU governor, the CPU power state (EPP, turbo), the CPU frequency
  limits and the voltage offsets are set back while it is active (e.g. tuned on Fedora switches the turbo off);
  without it such a change leaves the profile.
- Every group of settings can be set back to its defaults (↺ in its title).
- The settings are restored by the daemon after a reboot (can be switched off in Settings).
- Desktop notifications by the notification agent of the session, also when the application is not running: what
  the keys and the firmware change (power mode by Fn+Q, keyboard lighting, camera, Fn lock, touchpad / Windows key,
  logo light, power adapter), a power mode set by another program (e.g. the power profiles of the desktop at the login,
  with its name and a button to set the previous one again) or refused by the exclusive power mode control, a profile loaded automatically, a low wattage power adapter, the
  daemon not running, a restart needed after an update; every category can be switched off.
- D-Bus interface of the daemon for widgets and scripts: profiles, power profile, every setting as JSON, events.
- Themes, tray icon, system check on the Help page.
- Command line tool `lenovo-legion-cli`.

## Screenshots

> The screenshots are in [`docs/screenshots`](docs/screenshots).

| | |
|:---:|:---:|
| <img src="docs/screenshots/home.png" width="440" alt="Home"><br>**Home** – HW monitor, power profiles, tabs | <img src="docs/screenshots/power.png" width="440" alt="Power"><br>**Power** – CPU and GPU power limits (Custom) |
| <img src="docs/screenshots/cpu-frequency.png" width="440" alt="CPU frequency"><br>**CPU frequency** – per thread limits | <img src="docs/screenshots/device.png" width="440" alt="Device"><br>**Device** – touchpad, keys, charging, power on, GPU mode |
| <img src="docs/screenshots/cpu-gpu-details.png" width="440" alt="CPU and GPU details"><br>**CPU and GPU details** – live tiles and charts | <img src="docs/screenshots/settings.png" width="440" alt="Settings"><br>**Settings** – theme, application, daemon, notification agent, power assistant |
| <img src="docs/screenshots/keyboard.png" width="440" alt="Keyboard"><br>**RGB keyboard** – effects and LEDs | <img src="docs/screenshots/keyboard-back.png" width="440" alt="Keyboard rear light bar"><br>**RGB keyboard** – rear light bar |
| <img src="docs/screenshots/profiles.png" width="440" alt="Profiles"><br>**Profiles** | <img src="docs/screenshots/information.png" width="440" alt="Information"><br>**Information** |
| <img src="docs/screenshots/help.png" width="440" alt="Help"><br>**Help** – system check |  |

## How it works

```
 ┌───────────────────────┐   ┌─────────────────────┐
 │ LenovoLegion (GUI)    │   │ lenovo-legion-cli,  │
 │ Qt Quick, any user of │   │ notification agent, │
 │ the group "legion"    │   │ widgets, scripts    │
 └──────────┬────────────┘   └──────────┬──────────┘
            │ local socket              │ D-Bus (system bus)
            │ /run/lenovo-legion/       │ io.github.bolekjar.LenovoLegion
 ┌──────────▼───────────────────────────▼──────────┐
 │ LenovoLegion-Daemon (root, systemd)             │
 │ framework + modules/*.so (28 modules)           │
 └──────────┬──────────────────────────────────────┘
            │ sysfs, hwmon, powercap, NVML, HID
 ┌──────────▼──────────────────────────────────────┐
 │ kernel modules lenovo_legion, legion_intel_msr  │
 │ + standard kernel interfaces (cpufreq,          │
 │   intel_pstate, powercap, power_supply, DMI)    │
 └─────────────────────────────────────────────────┘
```

| Part | Description |
|---|---|
| `lenovo_legion` (kernel module, DKMS) | WMI drivers of the Legion firmware: game zone (power profile, touchpad, Win key, GPU mode), other mode (power limits, fan full speed), fan curve, firmware events and keys (input device `Lenovo Legion WMI hotkeys`), ACPI device VPC2004 (conservation mode, rapid charge, USB charging, Fn lock, camera power, the keys of its events: input device `Lenovo Legion VPC hotkeys`), hwmon `legion` (temperatures and fan speeds), `platform_profile`. Loaded automatically on a supported notebook. The points of the fan curve are kept in the limits of the firmware (the default curve may only be raised), a lower curve (down to level 1 for all points) with `options lenovo_legion allow_low_fan_curve=1` in `/etc/modprobe.d/` – the fans then may run slowly under load. |
| `legion_intel_msr` (kernel module, DKMS) | Intel CPU voltage offsets through the OC mailbox (MSR 0x150), `/sys/class/legion-intel-msr/legion-intel-msr-0/attributes/<plane>_offset/` (the same structure as the firmware attributes of `lenovo_legion`). Independent of the notebook. Undervolt only (down to −150 mV), an overvolt up to +150 mV with `options legion_intel_msr allow_overvolt=1` in `/etc/modprobe.d/`. Only the planes verified on the CPU model and allowed by the CPU are offered (`status`: available, locked, not_verified, not_supported), the others with `allow_unverified=1`. Offsets reset by a resume are written again. |
| `LenovoLegion-Daemon` | Root service. Reads and writes the hardware, checks the values, restores the settings after a reboot, stores the profiles. Every feature is a module in `/opt/LenovoLegion/modules`; a failing module does not stop the others. It is ready before the display manager starts (the session finds the hardware set). |
| `LenovoLegion` | The GUI. It runs as a normal user of the group `legion` and talks to the daemon only. |
| `lenovo-legion-cli` | Command line tool for scripts: a client of the D-Bus interface of the daemon (no root needed for the members of the group `legion`). |

Features that need the Lenovo kernel module are grayed out with the reason when it is not loaded. The generic ones
(CPU, frequencies, NVIDIA GPU, battery, information) work on any notebook.

## Supported notebooks

Tested:
- Legion Pro 7 16IRX9H (Gen 9)
- Legion Pro 7 16IAX10H (Gen 10)
- Legion Slim 5 16APH8 (Gen 8, AMD Ryzen 5 7640HS, BIOS M3CN): power profiles with Custom, CPU and GPU power limits,
  temperatures, battery, CPU frequencies, AMD P-State, 4-zone RGB keyboard, Flip to Start (Intel undervolt and Intel
  P-State are not available on AMD)
- Legion Pro 5 16ARX8 (Gen 8, AMD, type 82WM, model 82WM00DPHV): everything tested works, reported by a user
  ([#7](https://github.com/bolekjar/lenovo-legion-linux-toolkit/issues/7), thanks to bidzapfc)
- Legion Pro 5 16IRX9 (Gen 9, type 83DF, Intel Core i9-14900HX, BIOS N0CN35WW): everything used works, the voltage
  offsets of core and cache -50 mV stable, NVIDIA clock offsets +150 / +500 MHz, reported by a user
  ([#9](https://github.com/bolekjar/lenovo-legion-linux-toolkit/issues/9), thanks to Lidelse)
- Legion 5 15IAH7H (Gen 7, Intel Core i7-12700H, older firmware, BIOS J2CN): power profiles with Custom, CPU and GPU
  power limits (the configurable TGP on top of the base TGP of the card), fan curve, fan full speed, temperatures and
  fan speeds, 4-zone RGB keyboard, charge limit, Fn lock, camera power (Intel undervolt is locked by its BIOS)
- Legion 5 15ACH6H (Gen 6, AMD Ryzen 5 5600H, RTX 3070 Laptop, older firmware, BIOS GKCN): power profiles with Custom,
  CPU and GPU power limits (the configurable TGP on top of the base TGP of the card, by 5 W), fan full speed (the
  firmware has no fan curve), temperatures and fan speeds, GPU mode (G-Sync: Hybrid / Dedicated), the Y logo light.
  The firmware does not keep the GPU limits of 0 W (it returns its default), the application tells it.

Other notebooks of Gen 8 and newer (Intel and AMD) have the same firmware interface and should work as well. Other
notebooks of Gen 6 and 7 with the older firmware are supported experimentally, feedback is welcome.

The kernel module is loaded on the Legion models of its DMI table (the product family contains e.g. `16IRX9`,
`16IAX10`, `16ARX8`, `17ACH`, …, see `legion_models` in
[`LenovoLegion-dkms/legion-dkms.c`](LenovoLegion-dkms/legion-dkms.c)). On other notebooks it is not loaded (no error)
and only the generic features are available. The features are enabled by what the firmware reports, so a model that
loads the module but does not support a feature simply does not show it.

Did it work on your notebook? Please open an issue with the output of
`cat /sys/class/dmi/id/product_family /sys/class/dmi/id/product_name` so that the model can be added to the list.
For a bug attach the archive of **About → Export Diagnostics…** (logs, settings, the state of all settings, the data
the kernel module read from the firmware, the CPU model and microcode, the parameters of the kernel modules, dmesg, the journal; the serial numbers and the host name are masked), for a new model with **Include firmware tables** (the
ACPI tables and the WMI descriptions of the BIOS, never the tables with the Windows license).

## Requirements

- **Linux kernel 6.12 or newer** with its headers (`linux-headers` or the headers package of your kernel). The kernel
  modules are not built for older kernels.
- systemd.
- Build dependencies:

| Arch package | Purpose |
|---|---|
| `dkms`, `make`, `gcc`, `pkgconf` | kernel modules, build |
| `qt6-base`, `qt6-declarative`, `qt6-5compat` | daemon and GUI (Qt 6) |
| `qt6-svg` | SVG icons of the GUI (the image format plugin; Ubuntu `qt6-svg-plugins`) |
| `protobuf` | protocol between the GUI and the daemon |
| `hidapi`, `systemd-libs` (libudev) | RGB keyboard, kernel events |
| `cuda` | NVIDIA GPU module (NVML): `nvml.h` and the stub library, build only (`CUDA_PATH`, `/opt/cuda` or `/usr/local/cuda`) |
| `nvidia-utils` (optional) | NVIDIA driver with `libnvidia-ml.so.1`, needed at run time for the NVIDIA GPU module |
| `rust` | `lenovo-legion-cli` |

On other distributions install the packages with the same purpose (e.g. `qt6-base-dev`, `qt6-declarative-dev`,
`libprotobuf-dev`, `protobuf-compiler`, `libhidapi-dev`, `libudev-dev`; Qt 6.10 or newer, protobuf 3.21 or newer; CUDA
from the distribution or the NVIDIA repository). The Ubuntu packages are listed in [`debian/control`](debian/control).

## Installation

### Arch Linux, Manjaro, EndeavourOS

The latest release from the AUR
([`lenovo-legion-linux-toolkit-release`](https://aur.archlinux.org/packages/lenovo-legion-linux-toolkit-release)):

```bash
yay -S lenovo-legion-linux-toolkit-release
```

Or the current development state of the repository
([`LenovoLegion-archpkg/PKGBUILD`](LenovoLegion-archpkg/PKGBUILD), package `lenovo-legion-linux-toolkit`):

```bash
git clone https://github.com/bolekjar/lenovo-legion-linux-toolkit.git
cd lenovo-legion-linux-toolkit/LenovoLegion-archpkg
makepkg -si
```

Install only one of them. The package installs the application to `/opt/LenovoLegion`, the kernel modules by DKMS, the systemd service and adds
the installing user to the group `legion`. Then:

```bash
sudo systemctl enable --now lenovo-legion-daemon.service
reboot      # loads the kernel modules, applies the blacklist and the new group
```

### Ubuntu 26.04 or newer

Every release has the packages for Ubuntu 26.04 LTS and 26.10 attached on the
[releases page](https://github.com/bolekjar/lenovo-legion-linux-toolkit/releases) (since 2.31.0), one for every Ubuntu
release:

```bash
sudo apt install ./lenovo-legion-linux-toolkit_<version>+ubuntu26.04_amd64.deb
reboot      # loads the kernel modules, starts the daemon, applies the blacklist and the new group
```

Or build the package from the repository ([`debian/`](debian/)):

```bash
sudo apt install git devscripts equivs
git clone https://github.com/bolekjar/lenovo-legion-linux-toolkit.git
cd lenovo-legion-linux-toolkit
sudo mk-build-deps -i -r debian/control     # build dependencies
dpkg-buildpackage -b -us -uc
sudo apt install ../lenovo-legion-linux-toolkit_*_amd64.deb
reboot
```

The package installs the same files as the Arch package (the application to `/opt/LenovoLegion`, the kernel modules by
DKMS), enables the service (started after the restart) and adds the installing user to the group `legion`.

- The build needs `cuda-nvml-dev-13-1` (only `nvml.h` and the stub library of NVML) from the `multiverse` component,
  enabled on a desktop installation (otherwise `sudo add-apt-repository multiverse`). The NVIDIA GPU module needs the
  NVIDIA driver at run time.
- With Secure Boot enabled DKMS signs the kernel modules with the machine owner key (MOK): the first installation asks
  for a password and the key must be enrolled at the next boot (MOK Manager: *Enroll MOK*, the same password), otherwise
  the kernel does not load the modules. Check the state with `mokutil --sb-state`.
- Ubuntu 24.04 is not supported: its Qt 6.4 is too old.

### Fedora 44 or newer

Every release has the packages for Fedora 44 and 45 attached on the
[releases page](https://github.com/bolekjar/lenovo-legion-linux-toolkit/releases), one for every Fedora release:

```bash
sudo dnf install ./lenovo-legion-linux-toolkit-<version>-1.fc44.x86_64.rpm
reboot      # loads the kernel modules, starts the daemon, applies the blacklist and the new group
```

Or build the package from the repository ([`fedora/`](fedora/)):

```bash
# cuda-nvml-devel (only nvml.h and the stub library of NVML) from the NVIDIA repository of Fedora 44 (also on 45)
sudo dnf config-manager addrepo \
    --from-repofile=https://developer.download.nvidia.com/compute/cuda/repos/fedora44/x86_64/cuda-fedora44.repo
sudo dnf install git rpm-build
git clone https://github.com/bolekjar/lenovo-legion-linux-toolkit.git
cd lenovo-legion-linux-toolkit
sudo dnf builddep fedora/lenovo-legion-linux-toolkit.spec
./fedora/build-rpm.sh                      # the package in ~/rpmbuild/RPMS/x86_64
sudo dnf install ~/rpmbuild/RPMS/x86_64/lenovo-legion-linux-toolkit-*.rpm
reboot
```

The package installs the same files as the Arch and Ubuntu packages, enables the service (started after the restart)
and adds the installing user to the group `legion`. The NVIDIA GPU module needs the NVIDIA driver (RPM Fusion) at run
time. With Secure Boot enabled the kernel modules built by DKMS must be signed by an enrolled machine owner key (MOK),
otherwise the kernel does not load them.

### Other distributions (from source)

Run the commands from the root of the repository.

1. **Kernel modules** (DKMS, rebuilt automatically for new kernels):

   ```bash
   cd LenovoLegion-dkms
   make                 # only build, the results are lenovo_legion.ko and legion_intel_msr.ko
   sudo make dkms       # build and install by DKMS
   # or: sudo make install   (only for the running kernel)
   cd ..
   ```

2. **Daemon, modules and GUI:**

   ```bash
   cd LenovoLegion
   qmake6 && make -j$(nproc)     # result in LenovoLegion/Installation
   cd ..
   ```

3. **Installation of the files:**

   ```bash
   sudo cp -r LenovoLegion/Installation /opt/LenovoLegion
   sudo chmod 755 /opt/LenovoLegion/modules && sudo chmod 644 /opt/LenovoLegion/modules/*.so

   # systemd service, group "legion", directories of the settings and the logs, modules/
   sudo cp LenovoLegion/LenovoLegion-Daemon/lenovo-legion-daemon.service /usr/lib/systemd/system/
   sudo cp LenovoLegion/LenovoLegion-Daemon/lenovo-legion.sysusers /usr/lib/sysusers.d/lenovo-legion.conf
   printf 'd /var/lib/lenovo-legion 2750 root legion -\nd /var/log/lenovo-legion 2750 root legion -\nd /opt/LenovoLegion/modules 0755 root root -\n' \
       | sudo tee /usr/lib/tmpfiles.d/lenovo-legion.conf
   sudo systemd-sysusers && sudo systemd-tmpfiles --create

   # kernel module configuration
   sudo cp LenovoLegion-dkms/blacklist-lenovo-legion.conf /etc/modprobe.d/
   sudo cp LenovoLegion-dkms/99-rapl-readonly.rules /etc/udev/rules.d/
   sudo install -m 755 LenovoLegion-dkms/rapl-readonly.sh /opt/LenovoLegion/

   # application menu entry
   sudo cp LenovoLegion/LenovoLegion-Application/LenovoLegion.desktop /usr/share/applications/

   # D-Bus interface of the daemon and the notification agent of the sessions (desktop notifications)
   sudo cp LenovoLegion/LenovoLegion-Daemon/io.github.bolekjar.LenovoLegion.conf /usr/share/dbus-1/system.d/
   sudo cp LenovoLegion/LenovoLegion-Agent/lenovo-legion-agent.desktop /etc/xdg/autostart/

   # optional: command line tool
   cargo build --release --manifest-path lenovo-legion-cli/Cargo.toml
   sudo cp lenovo-legion-cli/target/release/lenovo-legion-cli /opt/LenovoLegion/
   ```

4. **Your user in the group `legion`** (the GUI may talk to the daemon):

   ```bash
   sudo install -m 755 LenovoLegion/LenovoLegion-Daemon/lenovo-legion-setup.sh /opt/LenovoLegion/
   sudo install -m 755 LenovoLegion/LenovoLegion-Daemon/lenovo-legion-cleanup.sh /opt/LenovoLegion/
   sudo /opt/LenovoLegion/lenovo-legion-setup.sh
   ```

5. **Start:**

   ```bash
   sudo systemctl enable --now lenovo-legion-daemon.service
   reboot
   ```

### What the installation changes in the system

- The kernel module `lenovo_legion` creates `/dev/legion-power-mode` (root only): the process which holds it open owns
  the power mode, the other programs get `EBUSY` when they change it (`platform_profile`, the attributes of the power
  mode). The daemon holds it while the exclusive power mode control is on; the kernel closes it when the daemon ends.
  `/sys/class/legion-firmware-attributes/legion-wmi-gamezone-0/attributes/smart_fan/` has `owner`, `last_writer` and
  `last_refused` (root only): who owns the power mode, who changed it last and who was refused last.
- `/etc/modprobe.d/blacklist-lenovo-legion.conf` blacklists `ideapad_laptop` and the kernel `lenovo_wmi_*` drivers.
  Only one driver can bind a WMI device and these drivers use the same firmware interfaces as `lenovo_legion`. The
  features of `ideapad_laptop` (battery conservation mode, rapid charge, USB charging, Fn lock, camera power) are
  provided by `lenovo_legion` (ACPI device VPC2004).
- It blacklists also `legion_laptop` of [LenovoLegionLinux](https://github.com/johnfanv2/LenovoLegionLinux) (e.g. in
  the CachyOS kernels): it controls the same hardware (power mode, `platform_profile`, the lights, the fans, the
  embedded controller directly) and the two drivers would change it against each other. Use one of the projects.
- The kernel modules are loaded by the kernel itself: `lenovo_legion` on a Lenovo notebook (its WMI devices),
  `legion_intel_msr` on an Intel CPU. Versions before 2.31.0 had `/etc/modules-load.d/lenovo-legion.conf`.
- `99-rapl-readonly.rules` (`/etc/udev/rules.d` on Arch, `/usr/lib/udev/rules.d` on Ubuntu and Fedora) makes the
  RAPL powercap files readable only by root and the group `legion` (`energy_uj`, CVE-2020-8694) and the power limits
  read-only for other tools; the daemon writes them.
- The group `legion` (`sysusers.d/lenovo-legion.conf`): its members use the GUI and change the settings over D-Bus.
  The package adds the installing user (`sudo`, or the user of the graphical session when a software center installed
  it); another user: `sudo /opt/LenovoLegion/lenovo-legion-setup.sh <user>`, then log in again.
- `lenovo-legion-daemon.service`: the Ubuntu and Fedora packages enable it (Fedora by the preset
  `80-lenovo-legion.preset`), it starts after the restart; on Arch enable it yourself. It is wanted by
  `multi-user.target` (also without a graphical session; up to 2.32 `graphical.target`, an upgrade enables it again).
  The daemon starts before the display manager (`Type=notify`: ready when its modules are initialized and the saved
  settings applied): the session finds the hardware set, and in the GPU mode iGPU only the discrete GPU is already
  removed from the PCI bus, the NVIDIA services stopped first (the firmware switches it off only when nothing uses it, a
  graphical session opens every GPU). The daemon holds the power mode from its start (exclusive power mode control):
  power-profiles-daemon, tuned or the desktop starting later can not change it.
- The settings, the profiles and the logs of the daemon in `/var/lib/lenovo-legion` and `/var/log/lenovo-legion`
  (`tmpfiles.d/lenovo-legion.conf`, readable by the group `legion`).
- `/usr/share/dbus-1/system.d/io.github.bolekjar.LenovoLegion.conf` lets the daemon own its name on the system bus
  (D-Bus interface, see below).
- `/etc/xdg/autostart/lenovo-legion-agent.desktop` starts the notification agent in the session of every user at the
  login (switched off per user in Settings → Notification Agent → Desktop notifications).

## Usage

Start **Lenovo Legion** from the application menu or run `/opt/LenovoLegion/LenovoLegion`.

- **Home** – live HW monitor and power profiles on the top, below the tabs CPU Control, CPU Freq Control, CPU Power,
  GPU, Power, Fan Curve and Device. Tabs grayed out with a reason in the tool tip need a driver that is not loaded.
  Check the box in the title of a chart group to open the CPU Details / GPU Details window.
- **Changes** are applied by Apply in the bar at the bottom of the page (or Cancel). Switches are applied at once.
- **Power limits and the fan curve** can be changed only in the **Custom** profile. In the other profiles their values
  of the profile are shown.
- **Keyboard** – click a key or a light bar to select its LED (Ctrl+click adds, dragging selects a rectangle),
  choose an effect and colors and press Add Effect.
- **Profiles** – presets, save the current configuration and load it later, automatic switching by the power source
  and by the running applications. ⚠ on a card lists the settings which can not be set now.
- **Settings** – theme, application settings, daemon settings (apply the settings on start, save them on exit,
  logging) and Save Current Configuration.
- **Help** – system check of the daemon, the kernel modules, NVML and the RGB keyboard with hints how to fix them.

The window can be closed to the tray, the daemon keeps the settings applied also without the GUI.

### Command line

```bash
/opt/LenovoLegion/lenovo-legion-cli status                      # power profile, active profile, power source
/opt/LenovoLegion/lenovo-legion-cli power-profile set quiet     # quiet, balanced, performance, extreme, custom
/opt/LenovoLegion/lenovo-legion-cli profile load Gaming         # profile list / active / load / save / delete
/opt/LenovoLegion/lenovo-legion-cli types                       # the data types (CPU_POWER, GPU_POWER, FAN_CURVE, …)
/opt/LenovoLegion/lenovo-legion-cli get CPU_POWER               # all as JSON
/opt/LenovoLegion/lenovo-legion-cli get CPU_POWER cpu_ltp_limit.current_value
/opt/LenovoLegion/lenovo-legion-cli set CPU_POWER cpu_ltp_limit.current_value=80 cpu_stp_limit.current_value=100
/opt/LenovoLegion/lenovo-legion-cli set CPU_INTEL_MSR cpu.offset=-50000   # CPU voltage offset in uV
/opt/LenovoLegion/lenovo-legion-cli set KEYBOARD_FOUR_ZONE presets.1.zone1_color=#ff8000   # a color #RRGGBB
/opt/LenovoLegion/lenovo-legion-cli set RGB_CONTROLLER profile.current=2   # profile of the per-key RGB keyboard
/opt/LenovoLegion/lenovo-legion-cli monitor                     # the events of the daemon, readable in a terminal
/opt/LenovoLegion/lenovo-legion-cli monitor --tsv --timestamps  # one line per signal with tabulators for scripts
```

The command line tool is a client of the D-Bus interface of the daemon: every value goes through the daemon (its
checks, the active profile, the application shows the change). Reading is allowed to everybody, a change to root and
the members of the group `legion` (no `sudo` needed for them). The fields are the ones of the `.proto` files
(`LenovoLegion/LenovoLegion-PrepareBuild`), `get` shows them; `--help` of every command has examples.

### D-Bus

The daemon offers `io.github.bolekjar.LenovoLegion` on the system bus (object `/io/github/bolekjar/LenovoLegion`) for
widgets and scripts. Everybody may read it; the methods which change something are allowed to root and the members of
the group `legion`. A change made over D-Bus is shown by the GUI at once.

| Interface | Members |
|---|---|
| `….Profiles` | properties `ActiveProfile`, `Profiles`; methods `Load(name)`, `Save(name, description)`, `Delete(name)`; signals `ProfileLoaded(name, reason, skipped)`, `ActiveProfileChanged(name)` |
| `….Power` | properties `PowerProfile`, `SupportedPowerProfiles`, `OnBattery`, `LowWattageAdapter`; method `SetPowerProfile(name)` (`quiet`, `balanced`, `performance`, `extreme`, `custom`); signal `PowerProfileChanged(name)` |
| `….Notifications` | signal `Event(category, kind, title, text)`: what the user should see, shown by the notification agent – the changes made by the keys or the firmware (`power-mode`, `keyboard`, `camera`, `fn-lock`, `key-lock`, `logo`, `charger`), `profile` (loaded automatically), `adapter` (low wattage); `EventAction(category, kind, title, text, actions)` the same with buttons, `actions` the pairs action, label, the first one the main one (`power-mode-external`: another program set the power mode (a program refused by the exclusive power mode control: `Event`, once per program), `profile:<name>` loads the profile which the change left again, `power-profile:<name>` sets the previous mode again); `Notify(kind, title, text)` only the profile and the adapter (older clients) |
| `….Data` | every setting and value of the GUI by its data type: property `DataTypes`; methods `Get(type)` (JSON), `GetWith(type, request)` (with the request message of HW_MONITORING, NVIDIA_NWML, RGB_CONTROLLER, GPU_RUNTIME_PM: the histories, the state of the LEDs, the processes of the GPU – these only for root and the group `legion`), `Set(type, json)` (only the fields to change, checked as a change in the GUI; the values skipped by the daemon are the error of the reply; RGB_CONTROLLER takes the fields of `RGBControllerSetRequest`, e.g. `profile.current`, `britness.current`); signal `Changed(type)` |

```bash
busctl get-property io.github.bolekjar.LenovoLegion /io/github/bolekjar/LenovoLegion io.github.bolekjar.LenovoLegion.Power PowerProfile
busctl call io.github.bolekjar.LenovoLegion /io/github/bolekjar/LenovoLegion io.github.bolekjar.LenovoLegion.Profiles Load s Gaming
busctl monitor io.github.bolekjar.LenovoLegion

# any data type as JSON (the field names of the .proto files), Set takes only the fields to change
busctl call io.github.bolekjar.LenovoLegion /io/github/bolekjar/LenovoLegion io.github.bolekjar.LenovoLegion.Data Get s CPU_POWER
busctl call io.github.bolekjar.LenovoLegion /io/github/bolekjar/LenovoLegion io.github.bolekjar.LenovoLegion.Data Set ss \
    CPU_POWER '{"cpu_ltp_limit":{"current_value":80}}'
```

The properties announce their changes by `org.freedesktop.DBus.Properties.PropertiesChanged`.

The **notification agent** (`/opt/LenovoLegion/LenovoLegion-Agent`, started in every session at the login) shows the
events as notifications of the desktop, also when the application is not running: the changes of the keys short and
not kept in the history, the categories switched off in Settings → Notification Agent are skipped
(`~/.config/LenovoLegion/notifications.conf`). Changes made in the application or by a profile are not told. It also
tells when the daemon is not running and when a restart is needed after an update (the daemon or the kernel modules of
another release). A notification waits for the notification server of the desktop at the login (at most 1 minute).
More in the [wiki](https://github.com/bolekjar/lenovo-legion-linux-toolkit/wiki/D-Bus#notification-agent).

## Troubleshooting

Start with the **Help** page of the application, it checks all parts and tells what is missing.

**The GUI shows "Not connected"**
```bash
systemctl status lenovo-legion-daemon.service
journalctl -u lenovo-legion-daemon.service -b
groups          # must contain "legion", log in again after the installation
```
Not in the group `legion`: `sudo /opt/LenovoLegion/lenovo-legion-setup.sh <user>`, then log in again.
The log of the daemon is in `/var/log/lenovo-legion`, the log of the application and of the notification agent in
`~/.local/state/LenovoLegion`.

**"Restart needed" in the status bar**
The application, the daemon or a kernel module run in different releases: an update was installed, but the system was
not restarted (the kernel modules and the daemon are loaded at the boot, a new daemon with the old kernel modules
would not fit). Restart the system; Help → System check (Versions) shows what runs in which release.

**Settings and profiles**
Since 2.22.0 the settings and the profiles of the daemon are in `/var/lib/lenovo-legion`, the settings of the
application in `~/.config/LenovoLegion` (every user his own): an update keeps them. Up to 2.21 every version kept them
in its own directory `/opt/lenovo-legion-linux-toolkit-<version>/data`; the first start of 2.22.0 takes the newest of
them over (the log of the daemon tells from where). The directories of the old versions can be removed then.

**Lenovo features are grayed out ("Requires the Lenovo Legion kernel driver")**
```bash
lsmod | grep lenovo_legion
modinfo -F version lenovo_legion     # the same version as the application (old module after an update: reboot)
dkms status
# the WMI drivers of lenovo_legion are bound:
for d in /sys/bus/wmi/devices/*; do echo "$(basename $d) -> $(basename "$(readlink $d/driver)")"; done | grep legion
grep -l '^legion$' /sys/class/hwmon/hwmon*/name
```
- Not loaded on your model: the model is not in the DMI table (see [Supported notebooks](#supported-notebooks)).
- Not built: check the kernel version (`uname -r`, 6.12+) and that the headers of the running kernel are installed.
- Secure Boot: the DKMS modules must be signed by an enrolled machine owner key (MOK). On Ubuntu the installation
  asks for a password, at the next boot choose *Enroll MOK* in the MOK Manager; on Fedora and Arch
  `sudo mokutil --import /var/lib/dkms/mok.pub` and *Enroll MOK* at the next boot. `mokutil --sb-state` shows the state.
- `ideapad_laptop`, `lenovo_wmi_*` or `legion_laptop` loaded: the blacklist is missing, reboot after the installation.
  A package of LenovoLegionLinux may load `legion_laptop` by its own configuration: remove the package.

**CPU voltage offsets are not available**
The page shows why: *locked by the BIOS* (the CPU reports that it does not allow voltage offsets, e.g. Legion 5
15IAH7H), or *not verified on this CPU*. The OC mailbox is specific to the CPU model, so the offsets are offered only
on the verified models; `options legion_intel_msr allow_unverified=1` in `/etc/modprobe.d/` offers the others at your
own risk. `dmesg | grep legion-intel-msr` shows the state of every plane. To add a CPU model, run
`tools/msr-undervolt-verify.py` and `tools/msr-undervolt-cache.py` on AC and open an issue with their output.

**GPU temperature limit shows 135 °C (older firmware, e.g. Legion 5 15IAH7H)**
The firmware starts with the value `0x87` (135) instead of 87 (`0x57`, its default and maximum). It is only the
reported value, the GPU gets the limit when it is set: the value of the custom mode replaces it until the next
reboot.

**Flip to Start: ACPI error in `dmesg` (e.g. Legion Slim 5 16APH8, BIOS M3CN)**
`ACPI BIOS Error (bug): Could not resolve symbol [\_SB.GZFD.WMAE.FEA0]` appears when Flip to Start is set: a typo
in the firmware (`FEA0` instead of `FEA1`) fails the method after the value is set. The kernel module reads the value
back, so the setting works; the message can be ignored.

**AMD: the long term power limit has no effect**
The firmware sets the sustained power limit (SPL / STAPM) from the long term limit or, while it uses its cross
loading table (the CPU and the GPU loaded), from the cross loading limit. Give both the same value. The processor
averages the sustained limit over minutes, so the power may stay at the short term limit for minutes.

**NVIDIA GPU values are missing**
The NVIDIA proprietary driver with NVML (`nvidia-utils`) is needed. A suspended GPU (hybrid mode, idle) is not
queried, its values appear when it wakes up.

**The GPU stays at a low power after the battery**
On the battery the firmware disables NVIDIA Dynamic Boost (`nvidia-powerd`: "Client (presumably SBIOS) has requested
to disable Dynamic Boost DC controller") and `nvidia-powerd` does not enable it again on the charger. The daemon
restarts `nvidia-powerd` 3 s after the charger is connected (and after threads are switched on / off). The unit of
NVIDIA allows only 5 starts per boot, the daemon resets the counter (`systemctl reset-failed`); a disabled
`nvidia-powerd` is not started.

**The discrete GPU stays in the system in the GPU mode iGPU**
The daemon removes it only when no program holds it (it never closes a program); the Device page lists them. A
compositor opens every GPU: keep it on the integrated one (Hyprland `env = AQ_DRM_DEVICES,<card>`, KWin
`KWIN_DRM_DEVICES=<card>`, wlroots `WLR_DRM_DEVICES=<card>`, the card of the iGPU in `ls -l /dev/dri/by-path/`); a
monitoring tool calling `nvidia-smi` keeps it awake too. At the next boot the daemon removes it before the graphical
session starts.

**A game shows a white window after iGPU → Default**
The discrete GPU came back to a running session: Xwayland, the compositor and Steam use only the GPUs they found at
their start. Log out and in again and restart Steam (the Device page asks for it).

**GPU Configuration: The NVIDIA driver hangs in its unload**
A bug of the NVIDIA driver (620): it deadlocks when the firmware notifies it (power mode, GPU limits) while it is
unloaded. The discrete GPU stays until a restart (it may need a long press of the power button); the daemon does not
try again.

**The power mode changes at the login**
Another program set it, usually the power profiles of the desktop through power-profiles-daemon or tuned (e.g. the
Omarchy shell sets its profile of the power source at every login and at a change of the charger, tuned puts
*balanced* back before every Fn+Q). With the exclusive power mode control (Settings → Daemon, on by default) the kernel
module refuses it, the notification *Power mode change refused* names the program once. Without it the daemon does
not change it back, the notification *Power mode changed by another program* names the program and offers the
previous mode; change the setting of that program to keep yours.

**The energy performance preference of the profile is replaced (e.g. power instead of balance_performance)**
Another program sets it: power-profiles-daemon with its CPU driver (intel_pstate, amd_pstate) writes the EPP of its
profile, also when the exclusive power mode control refuses its power mode (it sets its previous profile again);
tuned, TLP, tlp-pd, auto-cpufreq, system76-power and others set it too. The group **Power Configuration** of the CPU
Power page finds them; its **Fix** starts power-profiles-daemon with its CPU drivers blocked (a drop-in
`/etc/systemd/system/power-profiles-daemon.service.d/90-lenovo-legion.conf` with `--block-driver`, remove it to undo),
then load the profile again. TLP (also with tlp-pd) keeps running with its other power savings: its **Fix** writes
`/etc/tlp.d/90-lenovo-legion.conf` with the settings of the CPU, the power mode, the iGPU frequency and PCIe ASPM
empty (`CPU_BOOST_ON_AC=""`, ...; settings of `/etc/tlp.conf` take precedence, the check lists them). tuned (also
with tuned-ppd, the power profile of the desktop on Fedora) keeps running: its **Fix** writes tuned profiles of the
toolkit (`/etc/tuned/profiles/lenovo-legion-<profile>`: `include=` the profile, its plugins cpu and acpi
`enabled=false`), uses them in `/etc/tuned/ppd.conf` (the prefix `lenovo-legion-`) and as the active profile. For
system76-power it tells what to change in its configuration, the programs which only change the settings of the toolkit (auto-cpufreq, auto-epp, watt, cpupower, thermald,
throttled, intel-undervolt, legiond) its **Fix** stops (their services disabled, masked when the desktop starts them
through D-Bus). The changes are recorded (`/var/lib/lenovo-legion/system-changes`) and listed below the checks with
their **Undo**. The notifications and the log of a profile left or kept name the programs it found (*probably by ...*).

**The power limits, the voltage offsets or the fan curves are replaced**
thermald lowers the power limits of the CPU by its temperatures (and sets its own back when it stops), throttled
rewrites the power limits, the TCC offset and the undervolt every few seconds, intel-undervolt writes the undervolt at
the start, legiond of LenovoLegionLinux writes its fan curves at every change of the power mode and runs its undervolt
and ryzenadj every 30 s. **Power Configuration** finds them, its **Fix** stops them (**Undo** starts them again).

**The governor changes to performance while a game runs**
Feral GameMode sets the governor `performance` for the game (the energy performance preference is then `performance`
too) and puts the governor back after it, not the preference. A profile which keeps its settings sets them back and
is left after three restores. **Power Configuration** finds GameMode, its **Fix** writes `/etc/gamemode.ini` with
`desiredgov` and `defaultgov` `powersave` (with the energy performance preference of intel_pstate / amd_pstate active;
**Undo** removes it). `~/.config/gamemode.ini` of a user takes precedence: the check lists its governors.

**A game runs only on the E-cores**
intel_lpmd (Intel Low Power Mode Daemon, off by default) confines the work to the E-cores of hybrid CPUs when it
finds a low load. Stop it (`sudo systemctl disable --now intel_lpmd`) or leave it off.

**The RGB keyboard responds late or stops after `powertop --auto-tune`**
It switches the autosuspend of all USB devices on; the lights of some models are USB devices. Set the autosuspend of
the keyboard back to `on` (`power/control` of the device) or do not run `--auto-tune` at the start.

**The power profile of the desktop differs from the one of the application**
With the exclusive power mode control power-profiles-daemon keeps showing the profile it was refused to set (e.g.
*balanced* while the notebook runs Quiet): its widget of the desktop shows it. The application and `powerprofilesctl`
differ then, the power mode of the notebook is the one of the application. Switch on *Follow the power profile of the
desktop* (Settings → Daemon): the desktop then sets the power mode and shows the one of the application.

**The light of the power mode shows another mode than the application**
With the exclusive power mode control switched off tuned (Fedora, `sysfs_acpi_monitor=true`) writes two power modes
after every change (its previous one and then the new one, about 30 ms apart). The firmware then runs the second one
but its light (and the next mode of Fn+Q) stays at the first one, e.g. the light Performance while the notebook runs
Balanced: the GPU gets the power limit of Balanced. The mode in the application is the real one. Switch the exclusive
control on again (Settings → Daemon), or use the fix of tuned in **Power Configuration** (its profiles without the
power mode); choosing the power mode again puts the light right.

**Exclusive power mode control: not active**
Settings → Daemon and the system check on the Help page tell why. `/dev/legion-power-mode` does not exist: the kernel
module `lenovo_legion` is not loaded or is older (restart the computer after an update). Held by another process:
another instance of the daemon (named with its process ID): the daemon can not change the power mode while it
runs, the kernel module refuses its writes too; end it, the daemon takes the control within a few seconds.

**`modprobe -r lenovo_legion`: Module lenovo_legion is in use**
The daemon holds `/dev/legion-power-mode` of the module (exclusive power mode control). Stop the daemon first:
`sudo systemctl stop lenovo-legion-daemon.service`, reload the module, start the daemon again.

**E-cores limited to their base frequency after threads were switched on**
A kernel bug before commit `a636989f93b4` ("cpufreq: intel_pstate: Refresh cpuinfo.max_freq when a CPU goes
online"): a thread offline while turbo was enabled keeps the range without turbo. The daemon switches turbo off and
on when such a thread comes online, the range is right again.

## Uninstallation

```bash
# Arch
sudo pacman -R lenovo-legion-linux-toolkit-release     # or lenovo-legion-linux-toolkit (development package)

# Ubuntu
sudo apt remove lenovo-legion-linux-toolkit            # purge also removes the settings and logs of the daemon

# Fedora
sudo dnf remove lenovo-legion-linux-toolkit

# from source
sudo /opt/LenovoLegion/lenovo-legion-cleanup.sh       # --dry-run shows what it does
sudo systemctl disable --now lenovo-legion-daemon.service
sudo make -C LenovoLegion-dkms uninstall-dkms      # or: sudo make -C LenovoLegion-dkms uninstall
sudo rm -r /opt/LenovoLegion /usr/lib/systemd/system/lenovo-legion-daemon.service \
    /usr/lib/sysusers.d/lenovo-legion.conf /usr/lib/tmpfiles.d/lenovo-legion.conf \
    /etc/modprobe.d/blacklist-lenovo-legion.conf \
    /etc/udev/rules.d/99-rapl-readonly.rules /usr/share/applications/LenovoLegion.desktop \
    /usr/share/dbus-1/system.d/io.github.bolekjar.LenovoLegion.conf /etc/xdg/autostart/lenovo-legion-agent.desktop
sudo rm -f /etc/modules-load.d/lenovo-legion.conf     # installed by versions before 2.31.0
```

The packages undo the changes of the system which would stay without the toolkit (`lenovo-legion-cleanup.sh`, at the
removal, not at an upgrade): the drop-ins of the toolkit (the fixes of Power Configuration for power-profiles-daemon
and TLP) are removed and their services restarted (the settings of TLP applied again), tuned is switched back to its
own profiles and the tuned profiles of the toolkit are removed, the services masked by a fix are unmasked (the disabled ones stay disabled,
the script tells how to enable them), and the iGPU mode of the firmware (iGPU only, Auto) is set back to Default
(without the daemon the firmware would eject the discrete GPU, which the NVIDIA driver does not survive); the dGPU
comes back, the NVIDIA services are started again. The fixes of GPU Configuration repair the system and stay.

Every package version has its own directory `/opt/lenovo-legion-linux-toolkit-*-<version>`. After an upgrade or
removal the settings (`data`) and logs (`log`) of the previous version stay there and are not used by a new version
(settings of another version may be incompatible). The package lists these directories, remove them with
`sudo rm -r <directory>` when they are not needed.

## Support the project

The toolkit is developed in my free time. If it helps you, a small donation helps me to test new notebooks and keep
it going – thank you! Donations are voluntary, the toolkit stays free (GPL-2.0).

[5 €](https://paypal.me/JaroslavBolek/5EUR) · [10 €](https://paypal.me/JaroslavBolek/10EUR) ·
[15 €](https://paypal.me/JaroslavBolek/15EUR) · [20 €](https://paypal.me/JaroslavBolek/20EUR) ·
[custom amount](https://paypal.me/JaroslavBolek) (PayPal), also in the application: **About** (the logo in the header).

## License

[GPL-2.0](LICENSE) (GNU General Public License version 2). The files of the kernel module based on the `lenovo-wmi-*`
drivers of the Linux kernel (13 files in `LenovoLegion-dkms`, `SPDX-License-Identifier: GPL-2.0-or-later` in their
headers) keep their license GPL-2.0-or-later.

## Credits

- The WMI game zone, events, helpers, other mode and capability data drivers of `lenovo_legion` are based on the
  Lenovo WMI drivers of the Linux kernel by Derek J. Clark.
- Author: Jaroslav Bolek.

Bug reports and pull requests are welcome in the
[issues](https://github.com/bolekjar/lenovo-legion-linux-toolkit/issues).
