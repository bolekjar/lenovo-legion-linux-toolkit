# Generic GUI – design

State: design and the pilot page "Other settings (QML)" (2026-11-02). The existing GUI stays unchanged until the new pages replace it.

## 1. Goal

Today's GUI has a hand-written widget for every data type (`OtherControl`, `PowerControl`, `CPUControl`, …). Each of them repeats the same patterns:

- hide a feature the hardware does not support (`supported`, missing field),
- set the range of the control (`min/max`, `steps`, descriptors by the mode),
- offer only the values that can be set (`settable_*`, `supported_profiles`, `available_governors`),
- send the change (at once, or by Apply/Cancel) and read the real state again.

After the split into modules the daemon is generic, the GUI stayed tied to 12 data types. Goal:

- **the GUI is rendered from the data**: the description of the view is at the data (`.proto`), the pages only compose sections,
- **a new field or module needs no code in the GUI** (an annotation in `.proto` and possibly a line in the layout is enough),
- **special views stay custom components** (RGB keyboard, fan curve, CPU grid, charts), only with the same data source.

It is not a purely generic GUI. Where the pattern is not enough, there is a custom component. The generic renderer should not bend to every exception.

## 2. Architecture

```
 .proto + (legion.ui.*) options          page (QML)
 ┌──────────────────────────────┐        ┌──────────────────────────────┐
 │ CPUPState                    │        │ SettingsPage                 │
 │  status  [label, combo,      │        │  AutoSection CPU_PSTATE      │
 │           choices_from ...]  │        │  Section OTHER               │
 │  max_perf_pct [slider, %]    │        │    Field touch_pad.current   │
 └──────────────┬───────────────┘        │  FanCurveEditor (custom)     │
                │ Descriptor / Reflection└──────────────┬───────────────┘
                ▼                                       │ field(path)
 ┌──────────────────────────────────────────────────────▼───────────────┐
 │ DataSource (C++, one for all types)                                  │
 │  dataType "CPU_PSTATE" -> message by (legion.ui.message)             │
 │  reload() GET, apply() SET of the changed fields only, cancel(),     │
 │  autoApply                                                           │
 │  FieldModel: value, label, unit, widget, min, max, choices, visible  │
 └──────────────────────────────┬───────────────────────────────────────┘
                                │ DataProvider::getData/setData (bytes)
                                ▼
                              daemon
```

Layers:

1. **Metadata** (`UiOptions.proto`): custom options of fields, enum values and data types.
2. **Generic model** (`Ui/DataSource`, `Ui/FieldModel`): message by `dataType`, access to the fields by protobuf reflection, the changes of the user in a separate message.
3. **QML components** (`Ui/qml`): `SettingsPage`, `Section`, `AutoSection`, `Field`, `ApplyBar`, later custom views.
4. **Pages** (`Ui/qml/*Page.qml`): layout, nothing more.
5. **Host** (`ToolBarQmlPageWidget`): QML page in a `QQuickWidget` as one item of the toolbar, forwards the notifications of the daemon.

## 3. Metadata (`LenovoLegion-PrepareBuild/UiOptions.proto`)

### 3.1 Field (`(legion.ui.field)`)

| Option | Meaning |
|-------|--------|
| `label` | Label. When missing at a leaf, the label of the parent field is used (e.g. `touch_pad` for `touch_pad.current`). |
| `unit` | Unit after the label. |
| `widget` | `AUTO` (by the type), `SWITCH`, `SLIDER`, `SPIN`, `COMBO`, `RADIO` (a button for every choice), `LABEL`, `HIDDEN`. |
| `readonly` | Display only. |
| `min`, `max` | A number, or a path to the field with the limit (`"max_perf_pct"`, `"min"`). `-` at the beginning negates the value of the field (`"-max_undervolt"`). |
| `not_above`, `not_below` | Path to the other field of a pair (a minimum and its maximum). Both sliders keep the whole range of the hardware, a higher minimum moves the maximum up with it and a lower maximum moves the minimum down (`CPUUncore`, `IGpuFrequency`). A limit `max: "max_freq"` would collapse the range when both values are equal. |
| `default_value` | Default of the field: a number or a path as `min`/`max` (`"max_limit"`, `"0"`), `true`/`false`, a string or the name of an enum value. Alternatives separated by `\|` (`"powersave\|schedutil"`): the first one of the choices of the field. The mark ↺ in the title of the group (Section) sets the defaults of all its shown fields as changes (applied by Apply), dimmed while all values are the defaults; values which are not fields join by `extraDefaults` / `resetExtraDefaults` (governor of the CPU threads). Inherited from the parent field (`touch_pad` → `touch_pad.current`). Defaults set by the BIOS are not given. |
| `choices_from` | Path to a `repeated` field (strings or enum) with the allowed values (`"settable_statuses"`, `"supported_profiles"`). |
| `supported_from` | Path to a `bool` field, the control is hidden when `false`. Inherited from the parent field. |
| `enabled_when` | Condition like `visible_when`: `false` grays the control out (the EPP while the governor `performance` keeps it, `epp_fixed`), the tool tip says why. Such a field is not reset by ↺. |
| `visible_when` | Simple condition `path == value` or `path != value`. |
| `hint` | Note under the control (e.g. restart needed). Inherited from the parent field. |
| `value_from` | Path to the field whose value is shown, the field itself is written (`PowerProfile`: `thermal_mode` is shown, `current_value` is written). Such a field is always written, even when the written field already has the same value. |
| `scale` | Shown value = stored × `scale`, rounded away from zero as on the widget pages (µV → mV: `0.001`, −39062 µV → −40 mV). Applies to the limits as well. Returning to the shown value of the daemon cancels the change. |
| `step` | Step of `SLIDER`/`SPIN` in the shown units, default 1. `SLIDER`/`SPIN` with a non-empty `choices_from` is shown as a choice (`steps` of the power limits). |
| `tooltip` | Tooltip of the label. Inherited from the parent field. |
| `atomic` | The submessage is sent whole (state of the daemon + changes) when any of its fields changes. The kernel accepts only the whole fan curve (`FanCurve.current_value`). |

Paths may lead into a value of a map by key, read only: `mode_descriptor_map[255].min_value` (descriptor of the custom mode of a power limit), and into an element of a `repeated` message by index: `cpus[3].cpu_online`. Writing an element creates empty elements before it, the daemon skips them, so also for lists only the changes are sent.

`choices_from` pointing to a string splits the value by spaces (`available_governors` = `"performance powersave"`).

The paths in the options are relative to the message containing the field with the option. The options in `CpuIntelMSR.VoltageSettings` (`min: "-max_undervolt"`, `supported_from: "supported"`) therefore apply to every plane (`cpu.offset` → `cpu.max_undervolt`).

`AUTO`: `bool` → switch, enum or `choices_from` → choice, number → number field, string → read-only label.

### 3.2 Enum values (`(legion.ui.value_label)`, `(legion.ui.value_color)`, `(legion.ui.value_tooltip)`)

Label of the value in a choice, e.g. `HYBRID_MODE_ONAUTO` → "Hybrid Mode (Auto)". Without a label the name of the value is shown. `value_color` is the text color of the value of radio buttons (`RADIO`), e.g. the colors of the power profiles as `PowerProfileControl.ui` (QUIET `#55aaff`, BALANCED `#919191`, PERFORMANCE `#ff0000`, EXTREME `#000000`, CUSTOM `#aa55ff`). Without a color the color of the theme is used.
`value_tooltip` is the tooltip of the value of radio buttons and in the list of a combo (GPU modes as `OtherControl.ui`).

### 3.3 Data type (`(legion.ui.message)` on the values of `DataType`)

Full name of the message of the data type, e.g. `CPU_PSTATE` → `legion.messages.CPUPState`. From it `DataSource` creates the message by `DescriptorPool::generated_pool()` and `MessageFactory`. The GUI therefore needs no table of the types.

### 3.3.1 Command (`(legion.ui.command)` on the values of `DataType`)

Data type whose SET sends a different message than GET returns: `PROFILES` sends `ProfileCommand` and the answer is the list `Profiles`. `DataSource.sendCommand({path: value})` builds the command (enum by name, e.g. `"LOAD"`), sends it and reads the answer as the data of the source. `reloadAllSources()` then reads all sources again (a loaded profile changes everything). The panel `SavedProfilesPanel` under the power profiles: saved profiles of the profile management, Load without confirmation.

### 3.3.2 Request (`(legion.ui.request)` on the values of `DataType`)

Data type whose GET needs a request message: `RGB_CONTROLLER` sends `RGBControllerRequest` (`request_flags`). `DataSource.request` (`{"request_flags": 4095}`) is built into this message and sent with every load. Writing RGB is a command (`RGBControllerSetRequest`), the daemon answers empty and `sendCommand` then reads the data again. `sendCommand` also takes whole messages and repeated fields as QML objects and arrays (`{"led_group_effects": [{mode, speed, colors: [...], leds: [{name, value}]}]}`, `Reflection::fromVariant`), `DataSource.data(field, revision)` returns a whole field of the data as QML objects (`Reflection::toVariant`: modes, effects, LEDs).

### 3.3.3 Reload after a write (`(legion.ui.reload_after_set)` on the values of `DataType`)

Data types that change together with a written data type. The daemon blocks the kernel events of its own write (or the event of the firmware may not come), so the GUI does not expect a notification after its own write: after `apply()` and `sendCommand()` it reads the written data type and the data types of the annotation again itself (ToDo 1). The lists are the same as `(legion.ui.reload)` of the notification the write would cause:

| Written | Read again | Why |
|---|---|---|
| `CPU_OPTIONS` | `CPU_FREQUENCY,CPU_TOPOLOGY,CPU_SMT` | enabled and disabled CPUs (`CPU_X_LIST_RELOADED`) |
| `CPU_SMT` | `CPU_OPTIONS,CPU_FREQUENCY,CPU_TOPOLOGY` | SMT switches the sibling threads |
| `CPU_PSTATE` | `CPU_OPTIONS,CPU_FREQUENCY` | the status changes the governors, the performance limits change the frequency limits |
| `POWER_PROFILE` | `CPU_POWER,GPU_POWER,FAN_CURVE,FAN_OPTION` | values of the thermal mode (`THERMAL_MODE_CHANGE`) |
| `CPU_POWER`, `GPU_POWER` | the other one | `POWER_CONTROL_CHANGED` |
| `FAN_CURVE`, `FAN_OPTION` | the other one | `FAN_CURVE_CHANGED` |

`PROFILES` (`LOAD`) reads all data types again (`reloadAllSources`). The other data types change only themselves.

### 3.3.4 Hardware not present (`(legion.ui.available_from)`, `(legion.ui.unavailable_reason)` on the values of `DataType`)

A module that runs but has no hardware answers with data without its main field: `NVIDIA_NWML` without an NVIDIA GPU (or without the NVIDIA driver) has no `name`. Such data are not available: the groups hide their fields and presets and show `unavailable_reason`, the page is grayed out with the same reason (`PageSources.reason`), the Help check reports it. It is a state, not an error of a request: `lastError` is set without `failed` (no notification on every load, the HW monitor polls NVML) and the daemon does not log an error on every poll.

### 3.3.5 Daemon module not running (`(legion.ui.module)` on the values of `DataType`, data type `MODULES`)

On connection `DataSource` reads the list of the data providers of the daemon (`MODULES`, `ModuleList`). A data type without a running provider is not requested; it is not available with `moduleError`, which names the module from `(legion.ui.module)`: "Daemon module NvidiaNvml is not installed (libDaemonModuleNvidiaNvml.so is missing …)", "… is not loaded: <reason of the loader>" or "… failed: <reason of init>". `moduleError` comes before the other reasons (also before "Requires the Lenovo Legion kernel driver") in the groups (`Section.unavailableReason`), on the pages and tabs (`PageSources.reason`), in the power profile panel and in the Help check, which lists all modules after a click on "Daemon modules". A daemon without `MODULES` (older version) is used as before.

### 3.4 Platform (`(legion.ui.platform)` on the values of `DataType`)

`PLATFORM_GENERIC` (default): standard Linux interfaces (cpufreq, intel_pstate, NVML, `legion-intel-msr`), works on any notebook. `PLATFORM_LENOVO`: needs the Lenovo Legion driver (`legion`): power profiles, fans, power limits, touchpad, Win key, GPU switch, RGB. `HW_MONITORING` and `BATTERY` are mixed and stay generic (temperatures and fans are missing without the driver, their groups are hidden).

Tabs of the home page (Home): generic (CPU Control, CPU Freq Control, CPU Power, GPU), a gap, Lenovo (Power, Fan Curve, Device). All tabs have an icon of the feature (custom monochrome SVG in `Ui/icons`, `tabIcon` of the page, `ThemedTabButton.functionIcon`) colored by the text color of the tab (`TintedIcon`, Canvas with the composition "source-in", works with software rendering as well). The Lenovo tabs additionally have the Legion logo as a mark after the text and the power profiles panel in the title (`ThemedTabButton.iconSource`, `Section.titleIcon`), the tooltip of the tab says what controls the page (`PageSources.description`: the Lenovo Legion driver, or the standard interfaces). Width of the tab by the text, more tabs than the width scroll. The group and the state of the tab are given by the data sources of the page (`PageSources`): a page without data is grayed out but can be opened, the reason is on the top ("Requires the Lenovo Legion kernel driver", the tooltip of the tab the same) and the content is disabled. The power profiles panel is grayed out the same way. The state follows the notifications (`LENOVO_DRIVER_ADDED/REMOVED` → `reloadAll()`).

### 3.5 Display rules

- **A field the daemon did not send is not shown** (explicit field presence, `edition = "2024"`). This covers unsupported features, e.g. `hwp_dynamic_boost` outside the mode `active`.
- `supported_from` and `visible_when` hide the control further.
- Ranges and choices come from the data of the daemon, not from the GUI. The daemon checks the values anyway (`settableData`, ModulesDesign.md 9.8).

## 4. Generic model

### 4.1 `DataSource`

- `dataType` (name of the `DataType` value, e.g. `"CPU_PSTATE"`).
- `reload()`: GET, unsaved changes of the user stay (a notification must not overwrite an edit in progress).
- `apply()`: SET of the changed fields only, then `reload()`. An error (ERROR_RESPONSE) is shown in `lastError`.
- Writes (`apply()`, `sendCommand()`) run in one worker thread for all sources (`writePool`: they reach the daemon in the order they were started, e.g. a fix of the power assistant sets the Custom mode before the limits), the GUI does not wait for them (the daemon handles one request after another, a profile takes ~0.5 s). The changes stay shown while they are written; changes made meanwhile are sent by one `apply()` when the write is done, commands meanwhile wait in their order (`latestCommandOnly`: a waiting command with the same fields is replaced by the newer one, the brightness slider of the RGB keyboard while it is dragged). `sendCommand(values, done)` calls `done(ok)` when the daemon answered (its return value only tells it could be sent). While a write runs `reload()` and the notifications read in the worker thread too (the daemon answers after the write); a reload asked while one runs reads again afterwards. `writing` of the source, `DataSourceHub.writes` / `writeType` (context property `dataSources`): the status bar shows "Applying …" when a write takes longer than 300 ms.
- `cancel()`: discards the changes.
- `applyValues({path: value})`: preset of the layout, discards the changes and sends the values at once.
- `setValues({path: value})`: preset of the layout, fills the values as changes of the user.
- `count(path)`: number of elements of a `repeated` field (CPUs, ranges of the topology), `daemonValue(path)`: value of the daemon without the changes of the user.
- `revision`: incremented on every change of the message. A binding calling `value()` must depend on it: a call with the revision as an argument (`source.value(path, source.revision)`, also `field`, `daemonValue`, `count`, `repeatedValues`), without comma expressions. Helper JS functions call the source the same way, a binding calling them then depends by itself.
- `autoApply`: a change of a field is sent at once (switches without an Apply button).
- After `apply()` all sources of the same type are read again (power profiles panel and the page Power).
- `interval` (ms): periodic load in a worker thread (monitoring), runs only while the source exists; unsent changes are kept.
- `dirty`: there are unsaved changes.
- `beginChanges()`/`endChanges()`: a batch of changes of many fields (all threads, points of a curve) emits one notification and one `autoApply` at the end; every notification re-evaluates all bindings of the source, without a batch the cost grows with the square of the number of fields. `setValues` batches by itself.
- `failed(message)`: signal on every error (also with the same text), `Section` shows the error for `errorTimeout` ms (default 10 s) and then hides it. On the home page (`isNotificationHost`) the error goes to `Notifications`: a notification in the bottom right corner with an icon, the name of the group and the text, disappears after 10 s or by the cross, the same error only renews the time.
- `available`: the last load from the daemon succeeded (the daemon provides the data type), `platform`: `"generic"` or `"lenovo"` from `(legion.ui.platform)`.
- `fieldPaths()`: leaves of the message in the order of the `.proto` without `HIDDEN` and `repeated` (for `AutoSection`).
- `field(path)`: `FieldModel`, created once for every path.
- Static `reloadAll()`: called by the host on a notification of the daemon.

### 4.2 `FieldModel`

Properties for QML: `value` (writing goes to the changes), `label`, `unit`, `hint`, `widget`, `min`, `max`, `choices` (`[{text, value}]`), `visible`, `readonly`, `modified` (unsaved change of the user). All of them are re-evaluated on every change of the message (limits may depend on other fields, e.g. `min_perf_pct` ≤ `max_perf_pct`).

## 5. QML components

| Component | Purpose |
|------------|------|
| `SettingsPage` | Scrollable page with a title; `available`, `platform`, `reason` from the data sources of the page, without data a disabled content with the reason; a change bar at the bottom (`changeBar`): "N changes not applied · Cancel · Apply" of all sources of the page (`PageSources.changeCount/apply/cancel`, `DataSource.changeCount`), only with changes, stays visible while scrolling; the groups on such a page show only the presets; `columnWidth` (minimal width of a column, 0 = one column): on a wide page the groups in columns of the same width, the groups of a row of the same height, content at the top and presets at the bottom (CPU Power, Power, Device: 540 px). `Section.stretchContent` stretches the content over the whole height (profiles panel, fan curve). |
| `PageSources` (C++) | Finds all `DataSource` of the page: `available` (one of them has data), `platform` (`lenovo` when one of them needs the driver), `reason`. |
| `Section` | Group like the `QGroupBox` of the stylesheet: frame 18 px under the top edge with a background gradient, the title as a tab at the top left as wide as the text (padding 6/16 px, top corners 10 px, horizontal gradient `titleBackground` → `titleBackgroundEnd`), the error `lastError` and an optional `ApplyBar` (`presetLabel`); `titleColor`/`backgroundColor` for a single group (cells of the threads in `CpuGrid` and `FrequencyGrid` as `ThreadControl`/`ThreadFrequencyControl`); the cells of the threads are by columns, the number of columns by the width (up to 4, cell 290 px), every type of threads (P, E, disabled D) in its own columns, never mixed (`CellLayout.js`: the fewest rows, one column per type when the grid is at most 25 % higher), in `CpuGrid` Enabled and Governor in one row, in `FrequencyGrid` Min and Max by one `ThemedRangeSlider` with the text "Min – Max MHz"; `checkable`/`checked` adds a check box to the title (checkable `QGroupBox`). |
| `DetailWindow` | Separate window with the theme of the application, shown while `open`, closing it sets `open` to false. |
| `AutoSection` | `Section` that renders all fields of a `DataSource` (`fieldPaths()`). |
| `Field` | Label, unit, control by `widget`, note `hint`; slider with the value and the unit in a cell of a fixed width (by the longest value); a changed value has the mark "●" besides the color `#995e5e` (also in the custom views); `vertical` (label above the control, radio buttons below each other), `labelVisible` and `labelAfter` (label right of the control, "Custom - Toggle Fn+Q") for narrow panels. |
| `ApplyBar` | Apply/Cancel, enabled when `dirty`. |
| `ThemedButton` | Button in the colors of the theme (`QPushButton` of the stylesheet). |
| `ThemedComboBox`, `ThemedSpinBox` | Input fields in the colors of the theme: accent frame, lighter on hover and focus, rounding 10 px, disabled state (`QComboBox`, `QSpinBox` of the stylesheet). List of a combo: background and frame of the theme, the selected item with a gradient and a left stripe, the item under the mouse (`QComboBox QAbstractItemView` of the stylesheet). |
| `ThemedSwitch` | Switch in the style of the check box of the theme: rounding 6 px, accent frame, checked with an accent fill (`QCheckBox::indicator` of the stylesheet). |
| `ThemedCheckBox`, `ThemedRadioButton` | Check box and radio button of the theme (`QCheckBox::indicator`, `QRadioButton::indicator`). |
| `ThemedSlider` | Slider of the theme, horizontal and vertical: groove, filled part with a gradient, round handle with an accent frame (`QSlider`). |
| `ThemedTextField` | Text field of the theme, text in the accent color (`QLineEdit`). |
| `ThemedTabBar`, `ThemedTabButton` | Tabs of the theme: rounded at the top, the selected one with a gradient, the unselected lower (`QTabBar::tab`); `available`/`reason` (grayed out with a tooltip), `groupStart` (gap before a group). The pages are in a pane (`QTabWidget::pane`: gradient, frame `theme.paneBorder`, rounding 12 px, padding 8 px), `SettingsPage.transparent`. |
| `ThemedScrollBar` | Scroll bar of an area of the theme (`QScrollBar`), used by `SettingsPage`. |
| `ThemedToolTip` | Tooltip of the theme (`QToolTip`). |
| `ThemedListBackground`, `ThemedListDelegate` | List and its items of the theme (`QListWidget`, `QListWidget::item`). |

Tables (`QTableWidget`) and `QLCDNumber` have no equivalent yet, they come with the custom views that need them.

### 5.1 Themes

QML does not use the stylesheets of Qt Widgets (`ToolBarSettingsWidget::getStylesheetTheme`). The main colors of every stylesheet are in `Ui/Theme` (background, text, input fields, group, title bar, accent, button, disabled controls, rounding, font size). The host of the page gives it to QML as the context property `theme` and follows `ApplicationSettings::themeChanged`, so a change of the theme in Settings applies at once.

- `SettingsPage` sets the palette of the page from `theme`, the controls (style `Fusion`) take it over. `palette.button` is the color of the input fields, because Fusion draws switches, choices and the arrows of number fields with it.
- `Section` draws the group and the title bar, `ThemedButton` the buttons like the stylesheet.
- `NoTheme` takes the colors from the system palette, the same as widgets without a stylesheet.
- New theme = a new case in `Theme::setTheme` next to a new stylesheet.

`Field.overrideValue` shows a different value instead of the value of the field (the field is usually disabled).

Custom views (only a wrapper of the generic components with the same `DataSource`):

- **`LimitField`** (done): power limit (`CPUPower.Limit`, `GPUPower.Limit`) as `PowerControl`. In the custom mode `current_value` is edited, otherwise the section is disabled and shows the default value of the current profile (`overrideValue`). Range, steps and support come from the annotation (`mode_descriptor_map[255]`). The presets "Preset" with the default values of the supported profiles are built by `PowerPage.profilePresets()` from the data.
- **`FanCurveEditor`** (done): fan curve as `FanControl`. Own tab "Fan Curve" (`FanCurvePage`, `SettingsPage.fillHeight`), stretched over the whole page: buttons Maximum/Custom over the whole width above the group "Fan curve" (outside the custom mode and with Maximum the whole group is disabled) (full speed, only in the custom mode when supported), 10 vertical sliders over the whole height and width, axis 100–0 % at the levels of the handles (level 1–10, point *n* at least *n*, point 10 at least 9 as `FanControl`, labels and limits from the annotation; a handle under the limit returns to the limit), monotonic curve when a point moves, button Default (curve 1–10, sent at once; the original does not have it), tooltip of a point with the temperatures and speeds of the default curves of the profile. Outside the custom mode 1–10 is shown, with Maximum 10 everywhere. Apply sends the whole curve (`atomic`).
- **`CpuGrid`** (done, page "CPU"): threads as `CPUControl`. Grid of 8 rows, P/E by the topology, D = disabled in the data of the daemon, colors of the cells and titles as `ThreadControl` (fixed, outside the themes, the text in the P/E cells always light). "Show threads" filters the grid and determines what the governor and Enable/Disable apply to. CPU0 cannot be disabled. "Disabled SMP" is written at once (`applyValues`, "on" enables the sibling threads also with `control` "on"). Apply sends only the changed threads (elements of `cpus` by index).
- **`FrequencyGrid`** (done, page "CPU"): frequencies of the threads as `CPUFrequencyControl`. Grid of the active threads (P from `active_cpus_core`, without them all active, E from `active_cpus_atom`), per thread Min/Max in MHz in its range (annotations of `CPUFrequency.proto`, `scale`), Min ≤ Max. The global Min/Max in the range of all threads is applied to the threads by "Show threads" (clamped to their range), the buttons Min/X, X/X and Default set the global Min/Max. After loading data without changes the global values are taken from the first thread.
- Next: `RgbKeyboard`, `HwMonitorCharts`.

## 6. Behavior that is not in the data

| Behavior | Solution |
|---------|--------|
| Immediate write vs. Apply/Cancel | `autoApply` on `DataSource`, `applyBar` on `Section` |
| Unsaved change | label of the field in the color `theme.modified` (`#995e5e`, the same as `MainWindow::VALUE_CHANGE_COLOR`), returning to the value of the daemon cancels the change |
| Restart needed (GPU mode) | `hint` at the field |
| Presets (Default of P-state) | `presets` on `Section` (`[{text, values: {path: shown value}}]`), a button in `ApplyBar` before Cancel/Apply, `DataSource.applyValues()` discards the changes and sends the values at once (the same as Default of the existing pages) |
| Presets that only fill the values (offsets) | a preset with `apply: false` is an item of the choice "Preset" in `ApplyBar`, `DataSource.setValues()` fills the values as changes of the user (visible fields only), Apply sends them |
| Section only in a certain state (fan only in the custom mode) | `visible` of the section by a field of another `DataSource` in the layout (`power.field("thermal_mode").value === 255`) |
| Feature only in the CUSTOM profile | `visible`/`enabled` of the section by another `DataSource` in the layout (`customMode` on the page "Power") |
| Coupling SMT ↔ online CPUs | in the daemon (module CPUSMT), the GUI only shows it |

## 7. Steps

1. **Pilot** (done, waits for a test): `UiOptions.proto`, annotations of `CPUPState`, `OtherSettings`, `GpuSwitchValue`, generic model, components, page "Other settings (QML)" next to the existing one.
2. Compare the pilot with the existing page (behavior, look, style). The look by the themes, the color of unsaved changes and the preset Default are done.
3. Annotate the other messages and data types, convert the simple pages. Done: page "Power" (PowerProfile, FanOption, offsets of the CPU voltage and GPU clocks) in a tab of the home page (`HomePage.qml`, formerly "Preview"). CPUFrequency is per CPU (`repeated`), it belongs to the custom view `CpuGrid` (step 4).
4. Custom views. Done: CPU and GPU power limits (`LimitField`) and the fan curve (`FanCurveEditor`) on the page "Fan Curve", CPU threads (`CpuGrid`) and their frequencies (`FrequencyGrid`) on the page "CPU", HW monitor (`HwMonitorPage`, charts `HistoryChart` with a grid and axis labels in a 9 px font: values of the grid rows on the left, time "-50 s" to "0 s" at the bottom (`sampleInterval`), thresholds `warning`/`critical` (bars and the value orange/red: temperatures 75/90 °C, GPU slowdown − 10 / slowdown, fans 85 % of the maximum orange only), in narrow charts the name and below it the current value in a larger bold font, always visible over the whole width at the top, all groups in one row, chart titles on two lines), below it the power profiles (`PowerProfilesPanel`, always visible: the active profile in a large font, a card for every profile with a stripe in the color of the profile, the active card in the accent of the theme) on the left next to the tabs without page titles with detail windows (`DetailWindow`: `CpuFrequencyWindow` – "CPU Details": live tiles `StatTile` at the top (average of all / P / E threads, the fastest and the slowest thread, CPU power and temperature), below them the thread charts in the groups "Performance threads" / "Efficient threads" with columns by the width of the window (chart 200 px) and next to them in the right column (380 px) the processor and the cache as rows of `InfoSection` (model, generation, threads P + E, frequency ranges with base, set limits, cache in KB/MB); `GpuDetailsWindow` – name with the state Active/Suspended, tiles of the clocks, load, VRAM, temperature (against the slowdown), power (against the enforced limit) and PCIe, below them the charts in the groups Clocks / Load and memory / Thermal, power and PCIe and next to them in the right column (380 px) the specifications (clock ranges, offsets, power limit and default, temperature thresholds, current and maximal PCIe link); without the hybrid topology all active threads are P-threads, an overflow of the RAPL energy counter is skipped), opened by checking the section (`Section.checkable`/`checked`), they take the data of the page and fill the charts only while shown. RGB keyboard (`KeyboardPage.qml`, toolbar page "Keyboard"): step 1 done (group Control: brightness, profile, logo; device information), step 2 done (`KeyboardView`: layout from `KeyboardLayout` in C++. Lenovo Legion keyboard (at least 60 key codes of the template found): three views of the notebook switched by a switch in the style of the notebook (dark chassis, pictogram of the view, the selected view with a light line in the accent, a badge with the number of selected; neither the page nor the group has the title "Keyboard") with the same scale and the same height (no jumping), the drawing centered on the background of the theme (gradient like the tab pane of the home page, no frame, the notebook itself dark), at most 1100 px wide and at most 55 % of the window height high (not huge and without a scroll bar in a large window): "Keyboard" from the top (open lid with the display, keys), "Front" from the front (display, front edge with the front bar), "Back" from the back, lid and body as large as in "Front" (lid with the logo, rear edge with the grilles, rear bar as an outline around the ribs by the photo: the LEDs are in the top row of the matrix in two interleaved rows, the upper row 1001–1010 goes up along the outer left edge, over the top edge of the left grilles, by a slope into the vertical middle of the ribs (no grille in the middle), over the top edge of the right grilles and down along the outer right edge, the lower row 1011–1018 under the left (first half by the columns) and under the right grilles (second half) and up along the inner edges to the middle; segments of the same length in the order of the columns); the selection the same in all themes: outline 3 px in the accent of the theme lightened to a lightness of at least 0.6 (the dark accent of the gray / light theme is not visible on the dark notebook) with a white inside, the color of the other LEDs dimmed while something is selected or highlighted (keys to 45 %, bars and logo only to 65 %, a more dimmed thin light looks off; a selected bar has an outline and a thin white rim, the color of the LED stays visible); every LED has a light housing (edge of the keys, rim of the segments and lines of the rear bar, outline of the logo) which is not dimmed, so even a dark / off LED is visible on the black notebook; a click selects the LED of a key / segment (again: nothing), Ctrl+click adds / removes, the active area of the mouse is the whole group (also around the drawing and the padding of the group, the switch and the buttons above it), a click outside the LEDs clears the selection, dragging with the left button selects everything in the rectangle (continuously, with Ctrl it adds), the segments of the rear bar are hit by the distance from their line, the selection is common for all views, the tabs show the number of selected, "Select all" selects all LEDs of all views, "Clear" nothing; keys at their physical positions by the LED codes (template measured from a photo of the keyboard of the Legion Pro 7i Gen 10, the matrix of the driver only approximates the positions and the names are not unique, twice "\\ (ISO)": 0xA8 is \\ of the ANSI keyboard, 0x4E belongs to the left Shift), LEDs without a key as light bars by the place in the matrix (top row = rear bar around the grilles, codes 1001–1018; perimeter = front bar at the bottom, 501–510, one bar along the front edge in the order around the matrix, width of a segment by the number of its cells), logo 1501 as the text LEGION on the lid, other unknown LEDs in a row under the notebook. Other devices: layout by the former widget `DeviceView` (matrix, large keys over empty cells, touching LEDs with the same name are one key, holes of one cell are filled by the neighboring large key). Everything drawn (the photos did not match the keys), gap between the keys at least 3 px, keys with a plastic bottom edge, long labels shrink, colors of the LEDs from a second source with `REQUEST_STATE_FOR_ALL_LEDS` every 100 ms in a worker thread); steps 3 and 4 done: group "Color" (`ColorPicker`: hue/saturation wheel drawn by gradients, brightness, preview, hex, presets; grayed out for effects without colors), "Effect" (mode, LEDs by the flags of the mode: selected / all / all keys (`KeyboardLayout.keyLeds`) / whole device, speed, direction by the flags, colors per LED / given by the mode (count +/−, a click on a color edits it) / random, "Add Effect", a message at the maximum of effects; memory of the keyboard: the effects go in one report (header 7 + effect 16 + 3 per color + 2 per LED code, every code once), the keyboard keeps only a part and silently drops the rest (whole effects or LEDs at the end; c197 about 481 bytes by the tests), the length byte is 0xC0 as in the factory profiles; the limit is given by the daemon per model in `max_effects_bytes` (c197 481, others 0 = unknown); number of effects `max_effects` 20 (c197 stores more by the test, but only the first 20 light; the daemon refuses more effects by an error), "Effects" shows the number of effects and with a known limit the memory usage, "Add Effect" is blocked with an explanation, the daemon reads the effects back after a write and reports a truncated list by an error), "Effects" (list with the colors, mode and the number of LEDs; hovering highlights the LEDs of the effect in white in the drawing (`KeyboardView.marked`), a click selects them, the cross removes the effect, "Clear All", "Reset To Default"); the daemon always gets the whole list of effects, a new effect with LEDs takes them from the older effects (empty ones disappear), a new effect without LEDs replaces all of them (the same as `RGBController::AddEffect`); step 5 done: the old widgets (`RGBKeyboardDevice`, `DeviceView`, `ColorWheel`, `Swatches`, `RGBController` GUI, `QTooltipedSlider`, `ToolBarKeyboardWidget`) and the photos of the keyboard removed.
5. Replace the existing pages, delete the old widgets. Done: the toolbar page "Home" shows `HomePage.qml`, the old widget pages of the home page and Qt Charts are removed. Done for the RGB keyboard as well (the toolbar page "Keyboard" shows `KeyboardPage.qml`, the old keyboard widgets removed). Done for "Information" as well (`InformationPage.qml`: header with the model, manufacturer, machine type and chips of the main parts, groups `InfoSection` Processor (with cache chips), Graphics, System, BIOS, Board & Chassis; the values can be selected by the mouse and copied by a button in the row, "Copy All" copies a text overview, a confirmation in `Notifications` of the kind "info"; `MACHINE_INFORMATION` has a message annotation). Done for "Help" as well (`HelpPage.qml`: live system check – daemon, drivers lenovo_legion and legion_intel_msr, NVIDIA NVML, RGB keyboard (the same test as `KeyboardPage`: brightness > 0) with instructions on an error, "Check Again"; topics on the left, text on the right, Markdown of the topics converted to HTML with spacing and the colors of the theme, commands in a monospace font, links to the browser; text written again by the current GUI). Done for "Profiles" as well (`ProfilesPage.qml`: on the left the form "Save Current Configuration" (name, description; an existing name fills its description and the button is "Overwrite Profile" with a question), on the right the saved profiles as cards with an initial, description, Load (with a question, then all sources are read again), Edit (to the form) and delete (with a question); questions in `ConfirmDialog` (modal, destructive actions in red), results and errors in `Notifications`). Done for "Settings" as well (`PreferencesPage.qml`, opens also without the daemon: look – theme cards with a preview in the colors of the theme (No Theme from `SystemPalette`); application – switches by `appSettings` (`Ui/AppSettings`, bridge to `ApplicationSettings`, saves at once); daemon – `DAEMON_SETTINGS` has a message and a command annotation, the daemon replaces the settings by the whole message, so all four values are always sent (`sendCommand`), Save Current Configuration sends `save_now` after a question, Reconnect by `AppSettings.reconnectDaemon` (set by `MainWindow`); Reset to Defaults after a question). The stylesheets of the main window are in `Stylesheets` (`Application::applyTheme`). All widget pages are replaced. The main window is done as well: `MainWindow` is only a `QMainWindow` (close to the tray) with one `QQuickWidget` and `Shell.qml` – header with the logo (About) and the navigation of the pages (SVG icons, the current page with a light line of the accent), the page in a `Loader` (pages with the daemon only while connected, created again after a new connection, without a connection a card "Not connected" with Reconnect and Help; Settings and Help also without the daemon), status bar with the state of the daemon (Reconnect), the active power profile, the battery (`BatteryIndicator`: icon with the level, charging / adapter, %, remaining time, on hover a card with the energy, health, power, voltage, cycles, model; the daemon sends from power_supply BAT0 the capacity, energy, power, voltage, cycles, model and the adapter state, the battery also without the Lenovo driver) and the version; `AboutDialog` (logo, version, license, GitHub, also from the tray menu). State for QML in `Ui/AppState` (connection, version, Reconnect, Quit, About). The widgets `ToolBar*Widget`, `BateryStatus`, `AboutWindow`, `TaskList`, `Utils`, the `.ui` files and the stylesheets are removed, only the tray stays in the widgets (`QSystemTrayIcon`).

## 8. Open questions

- Themes: done, they are only in `Ui/Theme` (the stylesheets of the widgets are removed together with the widgets).
- Rust CLI: may use the same metadata (labels, units, choices) for a generic listing and setting.
- Notifications: done. The actions in `Notification.proto` have the annotation `(legion.ui.reload)` with the list of data types the GUI reads again after the notification (`DataSource::reloadForNotification`); actions without an annotation (driver added / removed) and a wrong annotation read everything. Sources with an interval (HW monitor, NVML, battery, keyboard colors) are read in a worker thread on notifications, `reloadAll` (connection) and `reloadAllSources`; the first load stays in the GUI thread (the bindings of the page get the data at once, e.g. the value of a slider is not clamped by an empty range).

## 9. Power assistant (`Ui/Advisor`)

Many settings depend on each other (power profile of the firmware, CPU / GPU power limits, P-State, EPP, frequencies,
disabled threads, TCC, power adapter, ...). The user sets them on different pages and does not see the result. The
assistant tells what the settings really give, what they are good for and where they conflict, and offers help.

Requirements of the author (2026-11-29):

- in the GUI only (the CLI is going to be rewritten),
- independent of the pages and their elements: the pages know nothing about it, a new GUI element or data type needs
  no change of it; new knowledge = a new rule (one file),
- it reacts to every change, also to a change the user did not apply yet,
- it offers a fix, not binding: the user confirms what is changed (later phase),
- it can be switched off and single findings ignored (Settings),
- spoken recommendations (what the settings are good for).

### 9.1 Structure

```
 DataSource (all instances) ── DataSourceHub::sourceChanged (data of the daemon, changes of the user)
        ▼
 Advisor ── debounce 200 ms ── two snapshots: "applied" (daemon) and "pending" (with the changes of the user)
        ▼
 Rules (RuleRegistry, one file per rule) ── Finding { id, severity, title, text, recommendation, target, fix }
        ▼
 AdvisorModel (QML list) ── AdvisorBanner / AdvisorPanel (Home page)
```

- **`DataSourceHub`** (the only hook in `DataSource`): signals `sourceChanged(source)` (data, changes of the user or
  data type of any data source) and `sourceRemoved(source)`; `DataSource::sources()` lists all instances.
- **`Snapshot`** (interface, read only): `available(type)`, `present(type, path)`, `value(type, path)`,
  `changed(type, path)`, `count(type, path)`. `SourcesSnapshot` reads the data sources of the GUI: "applied" takes the
  values of the daemon, "pending" the change of the user of any instance of the data type first. Rules see no
  `DataSource`, so they can be tested with a snapshot of fixed values.
- **`Rule`** (interface): `id()`, `dataTypes()` (the data types it reads), `evaluate(snapshot)` → findings. A rule
  registers itself (`ADVISOR_RULE(Class)` in its `.cpp`), the assistant creates own data sources of these data types
  (data also without an open page).
- **`Finding`**: `id` (stable, also for ignoring: `<rule>` or `<rule>:<key>`), `severity` (`Conflict`: a setting does
  not work; `Warning`: a risk or a waste; `Info`), `title`, `text` (why), `recommendation` (what to do),
  `target` (`advisorId` of a page), optional `fix` (`{text, changes: [{dataType, path, value}]}`).
- **Tests** (`LenovoLegion-UnitTests`, `Lib/LenovoLegion-UnitTests`): the rules, the metrics and the assessment on
  fixed snapshots (`MapSnapshot`: values of the daemon, changes of the user, repeated fields), without the daemon and
  the GUI. A new rule or metric gets its test there.
- **Two snapshots**: the rules are evaluated on both. A finding in both is `active`; only in "pending" is `pending`
  (a change not applied yet causes it); only in "applied" is `resolved` (a change not applied yet fixes it).
- **`Advisor`** (context property `advisor`): `enabled`, `model`, `conflicts`, `warnings`, `infos`, `pending`,
  `worst`, `summary`, `ignore(id)`, `restoreIgnored()`, `ignoredCount`, `navigate(target)` → `navigateRequested`.
- **`Metric`** (interface, `ADVISOR_METRIC(Class)`, the same registry as the rules, `Registry<T>`): an effective value
  of the settings (`MetricValue`: `text`, `limitedBy`, `detail`), `group` (CPU, GPU), `label`, `order`; `headline`
  metrics are in the banner. Evaluated on both snapshots, a value changed by the changes not applied yet is shown as
  "old → new". Metrics now: CPU sustained power (long term limit, the short term limit and the power source),
  short term power, highest frequency (Max of the threads, turbo / boost, MAX performance), throttling temperature
  (temperature limit, TCC offset), threads (disabled, SMT), GPU highest power (TGP + Dynamic Boost), GPU
  temperature limit. `Advisor.metrics`, `Advisor.headline`.
- **Fix** (`FixDialog`, "Help Me" of a finding): the values of `FixChange` are in the shown units (the same as the
  presets of the pages). The dialog shows every change "current → proposed" (`Advisor.fixChanges`: label of the field,
  the shown value with a change not applied yet, a choice by its text). "Apply Now" sends the values by the own data
  source of the assistant (`applyValues`) and drops changes of the same fields not applied yet on the pages (their
  Apply would write the old value); "Fill In" (only with an open page of the data type, `canFillFix`) fills the
  values in as changes of the user (`setValues`), the user changes them or sends them by Apply.
- **Details of a metric**: `MetricValue.columns` / `rows` (a table of texts, e.g. every core of the CPU throttling:
  core, threads, throttle events, throttled ms, max / average temperature, the most throttled first); the tile shows
  "Details ▸" and opens the table in a window over the panel, bound to the live metric.
- **CPU thermal throttling** (2026-11-30): "% at the limit" are the seconds at the throttling temperature (TjMax - TCC
  offset) or the throttled time where the kernel counts it, a sustained limit; the events of the counters are short
  throttles (peaks of single cores at TjMax between the samples, PROCHOT of the embedded controller) and only
  informative (detail and the table of the cores), a second with an event is not "throttled".
- **Intervals** (Settings → Power Assistant, the defaults as before): the sample interval of the daemon
  (`POWER_STATISTICS sample_interval_ms`, 250 - 10000 ms, default 1000, saved by the module, a change drops the
  samples; the windows stay 10 s / 1 min / 10 min, the GUI converts the samples to seconds by it) and how often the
  assistant reads the statistics (`Advisor.statisticsRefreshMs`, 1 - 60 s, default 5 s, `AdvisorSettings`).
- **`AdvisorSettings`** (group `Advisor` of the settings of the GUI): enabled, ignored findings.
- **Navigation**: a page which can be the target of a finding has `advisorId` (e.g. `"power"`); the home page selects
  the tab with this id on `navigateRequested`.

### 9.2 Phases

1. Framework (DataSourceHub, snapshots, rules, model, banner and panel on the Home page, settings) and the first rules:
   custom power limits not used outside the Custom mode, short term limit below the long term limit, CPU frequency
   capped (turbo / boost off, maximal performance below 100 %).
2. Effective values (`Metric`: sustained / short term CPU power, maximal CPU frequency, ... with what limits them),
   summary in the banner.
3. Fixes (`Fix`, a dialog with the changes current → new value, apply or only fill in as changes of the user).
4. More rules. Done: battery waste (PCIe ASPM performance, the dGPU runtime PM off, the dGPU only mode, a raised
   minimal frequency of the iGPU and of the uncore; on the battery only), the energy performance preference against
   the mode (a saving preference in a high power mode, performance on the battery), the battery conservation mode
   (note), the fan curve of the Custom mode (a point below the minimum of the firmware: conflict; the points 6 - 10
   lowered by 3 levels or more with the long term limit of the Performance mode or higher: warning; Fan full speed:
   note).
5. What the settings are good for (done, `Assessment`): the long term power limit of the CPU and the TGP (+ Dynamic
   Boost) of the GPU compared with the default values of the modes of the firmware
   (`mode_descriptor_map[mode].default_value`, e.g. CPU 55 / 90 / 145 / 160 W on 16IAX10H): the nearest mode, "above
   Extreme" / "below Quiet" by more than 5 %; the use by the combination of the levels of the CPU and the GPU and
   notes of what lowers the result (battery, turbo / boost off, disabled threads). `Advisor.assessment`, the card
   "Good for" at the top of the panel, "After Apply" when the changes not applied yet change it.

### 9.3 Measured behaviour (approved 2026-11-29, done for the CPU and the iGPU)

State: module `PowerStatistics` (`SysFsDataProviderPowerStatistics` with the drivers `SysFsDriverIntelPowercapRapl`
(RAPL power), `SysFsDriverCPUThermal` (package temperature, Intel thermal throttling counters) and
`SysFsDriverIGpuFrequency` (iGPU throttling reasons)), the switch "Collect power statistics" in Settings (saved by the module), the assistant reads the statistics
every 5 s (`PERIODIC_MS` of `Advisor`), metrics "Measured" (CPU power of the last minute, thermal throttling and the
iGPU throttling of 10 minutes) and the rule `measured` (thermal throttling > 10 % below 90 % of the sustained limit,
iGPU at PL1 > 20 %; at least 2 minutes collected). Discrete GPU (2026-11-29): its time awake / suspended from the
PCI runtime PM counters (`SysFsDriverGPURuntimePM`, part "dgpu" of `POWER_STATISTICS`, the GPU is not woken) always;
its power and clock limit reasons (`nvmlDeviceGetCurrentClocksEventReasons`: power cap, thermal, hardware slowdown)
by the module `NvidiaNvml` itself (`NVIDIA_NWML statistics`), only while NVML is open anyway and the GPU awake: NVML
is never opened for the statistics (an open NVML keeps the GPU awake), so without the GUI (and without a clock
offset) the power of the dGPU is not collected. Rule `measured-gpu`: awake > 50 % on the battery, the power cap
> 50 % of the measured time. Reset of every part by its metric (↺), `dgpu_power` goes to `NVIDIA_NWML
reset_statistics`.

Goal: the assistant compares the settings with what really happens ("the limit is 120 W, the CPU throttles by the
temperature at 85 W"). Requirement of the author: **the daemon collects the statistics** all the time (also without
the GUI), the GUI only reads what was collected; nothing is collected in the GUI.

**Daemon module `PowerStatistics`** (ModuleKit provider, data type `POWER_STATISTICS`, read only):

- A timer of the module samples every second (counters every 5 s), the values go to ring buffers in memory (not
  saved, they start again with the daemon). Windows: last 10 s, 1 min, 10 min; for every window the average, the
  maximum and the share of the time with throttling.
- Sources, all optional (a missing source = the field is not sent):

| Part | Source | Collected |
|---|---|---|
| CPU power | RAPL energy (`powercap intel-rapl:0/energy_uj`, also AMD) | average / maximum power, wrap of the counter handled |
| CPU throttling | `cpu*/thermal_throttle/{core,package}_throttle_{count,total_time_ms}` (Intel), the first thread of every core / package | new events and the throttled time in the window |
| CPU temperature | the Legion hwmon (CPU sensor) | average / maximum |
| iGPU throttling | `gt/gt0/throttle_reason_{pl1,pl2,pl4,thermal,prochot,ratl,vr_tdc,vr_thermalert}` (i915) | share of the samples with the reason |
| dGPU | NVML: power, clock event reasons (power cap, thermal, hardware slowdown), only while the GPU is awake (`runtime_status` active, the sampling must not wake the GPU or keep NVML open longer than now) | average / maximum power, share of the samples with the reason |

- AMD: no throttling counters in sysfs, only the power and the temperature (temperature at the limit = throttling).
- Cost: a few file reads per second, no NVML while the GPU sleeps. A switch in the daemon settings
  ("Collect power statistics", on by default) stops the timer.

**Message** (`PowerStatistics.proto`): `collecting_since`, `sample_count` and per window (`seconds`): `cpu_power_avg`,
`cpu_power_max`, `cpu_temp_avg`, `cpu_temp_max`, `cpu_throttle_events`, `cpu_throttled_ms`, `igpu_throttle_share`
(map reason → %), `gpu_power_avg`, `gpu_power_max`, `gpu_reason_share` (map reason → %), `gpu_awake_share`.

**GUI**: the assistant reads `POWER_STATISTICS` by its own data source (interval 5 s while the GUI runs) and adds
metrics "Measured" (CPU power of the last minute against the sustained limit, throttled time) and rules, e.g. the CPU
throttled by the temperature for more than 10 % of the last 10 minutes with the limit above the measured power →
warning with fixes by the fan curve or lower limits; the dGPU at its power cap; the iGPU at PL1.

**Later**: the history of the HW monitor charts (now collected by the GUI for 50 s) from the same buffers of the daemon,
so the charts are full at once when the GUI opens.
