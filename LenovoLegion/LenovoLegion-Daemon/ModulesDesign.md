# LenovoLegion-Daemon – framework and modules

State: design, nothing changed in the code yet.

Goal: turn the daemon into a **generic framework** (protocol, authorization, loading of modules, life cycle, udev, settings, logging, fault isolation) that knows no specific hardware. All the knowledge of the hardware (today `SysFsDrivers/`, `SysFsDataProviders/`, `DataProviders/`) will be in **modules**, which are as independent of the framework and of each other as possible. The result should be a more robust system: an error of one module does not affect the others nor the connection with the GUI.

---

## 1. Current state

*The state before the modules (2026-10): the drivers and providers of the daemon. Today the providers get typed
views of the drivers, ch. 2.7.*

**Drivers (16)** inherit from `SysFsDriver`. A provider communicates with them in two ways:

- **At run time only by the name:** `SysFsDriverManager::getDriverDesriptor(DRIVER_NAME)` returns the map `name → path in sysfs`.
- **At compile time by the header of the driver:** a helper structure (e.g. `SysFsDriverLegionIntelMSR::IntelMSR`) built from that map, enums of the events and `DRIVER_NAME`.

A driver is basically a holder of the sysfs paths and a reaction to the udev events. It makes no sense on its own, some provider always uses it.

**Providers (17 sysfs and 3 others)** inherit from `DataProvider`:

- the interface consists of `serializeAndGetData`, `deserializeAndSetData`, `init`, `clean` and `kernelEventHandler`,
- they are identified by `dataType` from the central `MessageRegistry.proto`,
- from the driver manager they use only `getDriverDesriptor`, `getDriverDescriptorsInVector`, `blockKernelEvent`, `refreshDriver` and `processAllUdevEvents`.

**Dependencies of the providers on the drivers:**

| Provider | Drivers |
|---|---|
| Battery | LegionGameZone, PowerSuplyBattery0 |
| CPUFrequency | CPUXList |
| CPUInfo | CPUInfo |
| CPUOptions | CPUXList |
| CPUPower | LegionOther |
| CPUPState | CPUIntelPState |
| CPUAmdPState | CPUAmdPState |
| CPUUncore | CPUIntelUncore |
| CPUTcc | CPUIntelTcc |
| GPURuntimePM | GPURuntimePM |
| IGPUFrequency | IGpuFrequency |
| PCIeASPM | PcieAspm |
| RGB4Zone | LegionGameZone (light control owner), hidapi |
| CPUSMT | CPU, CPUXList |
| CPUTopology | CPU, CPUAtom, CPUCore |
| FanCurve | LegionFanMode |
| FanOption | LegionOther |
| GPUPower | LegionOther |
| HWMon | CPUXList, IntelPowercapRapl, LegionHWMon |
| IntelMSR | LegionIntelMSR |
| MachineInformation | LegionMachineInformation |
| Other | LegionEvents, LegionGameZone |
| OtherGpuSwitch | LegionGameZone |
| PowerProfile | LegionGameZone, LegionOther |
| *RGBController* | *LegionEvents (events)* |
| *NvidiaNvml, DaemonSettings* | *no driver* |

`SysFsDriverACPIPlatformProfile` is only registered in `Application`, no provider or notifier uses it. A candidate for removal.

**The framework already hardly depends on the content of the messages.** `ProtocolProcessor` sends the payload as opaque bytes and routes it only by `dataType`. The only places that know specific hardware or messages:

1. **`Application` (constructor):** hard-codes the registration of 16 drivers and 20 providers.
2. **`ProtocolProcessorNotifier`:** converts the events of 6 specific drivers and 2 providers to the message `Notification`.
3. **`DaemonSettingsManager` and `Settings.h`/`Settings.cpp`:** 27 classes for loading and saving the settings, one for every provider, and a fixed order of application (the power profile first, some only in the custom mode).
4. **Central `.proto` in `LenovoLegion-PrepareBuild`:** all messages, the enum `DataType` and the enum of the actions in `Notification`.

**BJLibs already has a module mechanism:**

- `ApplicationModulesLoader` loads `.so` from the directory `modules/` by `QLibrary` and looks up the `extern "C"` functions by name,
- the macros `APPLICATION_PLUGIN_DEF`/`DEC` declare the factory functions,
- `appInitImpl` gets `ApplicationModulesHandler`, but the daemon ignores it so far.

---

## 2. Framework and modules

### 2.1 Split of responsibilities

| Framework (daemon) | Module |
|---|---|
| socket, protocol, authorization (group `legion`) | knowledge of the hardware (sysfs, HID, NVML) |
| loading and verification of the modules (owner, permissions, ABI) | own `.proto` messages |
| life cycle, order, dependencies | reading and writing of the values, range checks |
| udev monitor and dispatch of the events | reaction to the events, own notifications |
| settings storage (per module) | content and format of its own settings |
| logger | |
| system services shared by several modules (list of CPUs, Legion WMI attributes) | |
| fault isolation (exception → module disabled, not a crash of the daemon) | |

The framework knows no message of a module. It works only with the name of the module and opaque bytes.

### 2.2 Feature modules instead of separate drivers

Module = **one feature** (today's provider) **including its drivers**. A driver used by one provider only becomes an internal detail of the module and does not leak outside. There are then no compile-time dependencies between the modules.

Drivers shared by several providers become **system services of the framework**. The modules use them through the SDK interface, not through the headers of other modules:

| Shared driver | Used by | Framework service |
|---|---|---|
| CPUXList | CPUFrequency, CPUOptions, CPUSMT, HWMon | `ICpuList` – list of the CPUs and their sysfs paths |
| CPU | CPUSMT, CPUTopology | part of `ICpuList` |
| LegionOther | CPUPower, FanOption, GPUPower, PowerProfile | `ILegionAttributes` – Legion WMI attributes (other) |
| LegionGameZone | Battery, Other, OtherGpuSwitch, PowerProfile | part of `ILegionAttributes` (gamezone) |
| LegionEvents | Other, RGBController | `ILegionEvents` – WMI events of the firmware |

The system services are generic for Legion notebooks and Linux, not for one feature, therefore they belong to the framework.

### 2.3 Own messages and a dynamic `dataType`

- Every module has its **own `.proto`**. The message is known only to the module and the GUI, not to the framework.
- `dataType` is no longer a central enum. A module is identified by its **name** (`"IntelMSR"`) and the framework assigns it a number at start (`quint8`, the format of the message header does not change).
- On connection the GUI asks with the new request `LIST_MODULES` for the list `{name, dataType, version}` and then works with the assigned numbers.
- A new module therefore needs no change of the framework or the protocol.
- Temporarily the framework may assign the numbers by today's `MessageRegistry.proto`, so that the old GUI keeps working.

### 2.4 Settings

- The framework gives a module its **own storage**: the group `[IntelMSR]` in `QSettings`, or a separate file `data/modules/IntelMSR.ini`.
- The module determines the format and the content. `Settings.cpp`/`Settings.h` become 20 small pieces in the modules.
- The framework keeps only the **order of application** and the condition **"only in the custom profile"** (`SettingsPolicy`).

### 2.5 Notifications

- `Notification.proto` contains a central enum of the actions today.
- The framework will have a generic notification `{module, payload}`. The payload is a message defined by the module. The framework only forwards it and the GUI interprets it by the module.
- The conversion of an event to a notification (today in `ProtocolProcessorNotifier`) moves to the module that logically owns the event.

### 2.6 Fault isolation and robustness

A module in a `.so` runs **in the same process** as the framework:

| Error in a module | `.so` in the daemon process | Module as a separate process |
|---|---|---|
| Exception | the framework catches it, disables the module, the rest runs | the same |
| Segfault, `abort`, infinite loop | **the whole daemon crashes or hangs** | only the module crashes, the framework restarts it |
| Memory corruption | affects the whole daemon | only the module |
| Memory or fd leak | the whole daemon | only the module |

Rules for the modules in a `.so`:

- The framework wraps **every call of a module** (`init`, get, set, event, settings) in `try/catch`.
- An exception from get/set: the framework answers the client with an error and **does not close** the connection (today `Application::notify()` disconnects the GUI).
- Repeated errors or an error in `init`: the framework **disables** the module (state `FAILED`), logs it and the other modules keep running. The GUI learns the state from `LIST_MODULES`.
- An exception must not pass through Qt code (signal/slot), that is undefined behavior. The framework therefore calls the modules directly, not through slots.

Real isolation of crashes is given only by modules as **separate processes**: the framework starts them and communicates with them over a socketpair by the same protocol that already exists. It is considerably more complex, but it makes sense for the risky parts with foreign code:

- **NVML** (proprietary `libnvidia-ml`),
- **RGB/HID** (`hidapi`, communication with the keyboard).

Recommended compromise: sysfs modules as `.so` with exception isolation, NVML and RGB later as separate processes. The module API (ch. 4) is designed so that a module in another process can be hidden behind the same interface.

### 2.7 Drivers and data providers inside a module (rule, 2026-12-26)

A module (ModuleKit) has two layers:

| Driver (`SysFsDriver…`, `ModuleKit/Drivers`) | Data provider (`SysFsDataProvider…`, `DataProvider`) |
|---|---|
| finds the hardware (`init`), follows its changes (kernel events, `handleKernelEvent`) | maps the hardware to the messages of the module (protobuf) |
| **all I/O**: reads, writes and parses the files (sysfs, `/proc`, hidraw, MSR) | checks what can be set (`settable`, `Origin`), the ranges |
| a typed **view** with methods (`RuntimePM::status()`, `setAutoSuspend()`) | saves and restores the settings (by the module) |

Rules:

- **I/O only in the views of the drivers.** A provider or a module calls the methods of a view, it reads or writes no
  file itself and parses no file format. `Kit::FileIO` (the text files of the kernel, sysfs and procfs) is for the
  drivers only; `SysFsDataProvider` has no file helpers. A write the kernel refused throws (`FileIO::WRITE_ERROR`):
  a `WriteBatch` reports the value and writes the other ones of the request.
- **The descriptor stays inside the driver.** `DescriptorType` (paths by name) is the storage of the driver, filled by
  `init()` and updated by the kernel events. It is not given out: the modules get the view.
- **A view is short lived.** It is made from the current descriptor for one use and not kept (neither the view nor its
  paths): a change of the hardware (the dGPU removed and back, a card registered later) is then always seen.
- **Access by the type of the driver:** `drivers().view<Driver>()` (the error `DRIVER_NOT_AVAILABLE` without it) and
  `drivers().find<Driver>()` (empty without it), `Driver::View` is the type of its view; a driver with its descriptors
  in a vector (fans, CPUs) gets them in its view (also with the descriptor when the view takes both). The descriptors
  by the name of the driver are private to `SysFsDriverManager`.
- **Required and optional parts:** the driver tells its required keys (`requiredKeys()`), `validate()` checks only them;
  an optional part (e.g. the files of the NVIDIA driver) is asked by the view (`hasNvidiaDriver()`), not by the presence
  of a key in the descriptor.
- **Not there is not an error:** a driver whose hardware or kernel driver is not there (e.g. the dGPU switched off in
  the BIOS) says why in `init()` (`setNotAvailable(reason)`): `validate()` checks nothing, the manager logs it as debug,
  the provider may give the reason to the GUI (`drivers().notAvailableReason<Driver>()`, `Module::NotAvailable`). A
  driver with required keys which finds nothing without a reason is an error (a bug of the driver).
- **A rule over several drivers** (e.g. `DgpuPolicy`: the iGPU mode and the power adapter) takes their views, it reads
  nothing itself.
- **Repeated fields are a table.** The same read / write / check of several fields of a message (the firmware limits,
  the switches of the other settings) is one table (the view of the field, the number of the field of the message
  `Message::k<Name>FieldNumber`, its kind) and generic code (`OtherLimits`, `CpuGpuLimits`, `LimitFields`,
  `DataProvider::settableLimits`, the switch tables of the Other provider). The fields are found by their numbers
  (a field renamed or removed does not compile), the labels for the user come from the UI options of the messages.
- **Shared parts of several drivers** are one view class (`LegionFirmwareSwitch`, `CpufreqEppPolicy`, `CpuList`).
- **Tests:** a view is made from a descriptor of fake files in a temporary directory (`LenovoLegion-ModuleKitTests`):
  the view is tested without the hardware.

Done on the branch `feature/driver-views` (2026-12-26 .. 2026-12-27): every driver of ModuleKit has its view, no
provider uses the descriptors or file helpers. The modules with an I/O of their own keep the same rule inside:
IntelMSR (only the SDK, without ModuleKit) in its `IntelMsrDevice` (the planes, `/proc/cpuinfo`), RGB4Zone in
`Ite4ZoneKeyboard` (hidapi, the format of the report). An exception: RGBController keeps the architecture of OpenRGB
(its controllers are the drivers: they find the devices and write their protocols, the provider maps the messages).
Not part of it:
shared instances of the drivers for several modules (system services, ch. 2.2) and renaming "SysFs" (the drivers read
also `/proc`, hidraw and MSR).

---

## 3. Architecture

```
LenovoLegion-Daemon                (framework: protocol, authorization, modules, udev, settings, fault isolation)
 ├─ libLenovoLegionDaemonSDK.so    module interface, IModuleHost, system services (ICpuList,
 │                                 ILegionAttributes, ILegionEvents), SysFsDriver, logger
 ├─ libBJLibs.so                   shared (logger, exceptions – see ch. 6)
 └─ modules/                       root:root 0755, every .so root:root 0644
     ├─ libModuleIntelMSR.so       + IntelMSR.proto, internal driver LegionIntelMSR
     ├─ libModuleHWMon.so          + HWMon.proto, internal drivers IntelPowercapRapl, LegionHWMon
     ├─ libModuleNvidiaNvml.so     (optional, the only one linking libnvidia-ml)
     ├─ libModuleRGBController.so  (optional, the only one linking hidapi)
     └─ ...
```

The messages of the modules are compiled into the library of the module (`libModuleX.so`) and the GUI. No message is in more than one `.so` (see ch. 6, item 2).

---

## 4. Module API

### 4.1 Identification of a module

```cpp
// LenovoLegionDaemonSDK/ModuleApi.h
namespace LenovoLegionDaemon::Module {

constexpr uint32_t ABI_VERSION = 3;          // increment on every incompatible change of the SDK (2: onKernelModule, kernelModuleWaiting; 3: deviceMemory, loadState, IModuleHost::saveSettings)

struct Info {
    uint32_t            abiVersion;          // must match ABI_VERSION of the framework
    const char*         name;                // "IntelMSR" – unique identification of the module
    const char*         version;             // version of the module
    const char* const*  requiredServices;    // nullptr terminated array, e.g. {"CpuList", nullptr}
};

}

/* Exported symbols, looked up by ApplicationModulesLoader */
extern "C" const LenovoLegionDaemon::Module::Info* legion_module_info();
extern "C" LenovoLegionDaemon::IModule*            legion_module_create(LenovoLegionDaemon::IModuleHost& host);
extern "C" void                                    legion_module_destroy(LenovoLegionDaemon::IModule* module);
```

The framework loads `legion_module_info()` before it creates anything:

- with a different `abiVersion` it refuses the module,
- it refuses a module with a name that is already loaded,
- it does not create a module that misses a service from `requiredServices` (only logs it).

`legion_module_destroy` frees the module in the same library in which it was created (allocator and types from one `.so`).

### 4.2 Module interface

```cpp
// LenovoLegionDaemonSDK/IModule.h
class IModule {
public:
    virtual ~IModule() = default;

    /* Lifecycle – exception from init → module FAILED, the others run */
    virtual void init()  = 0;
    virtual void clean() = 0;

    /* Data – the payload is a message of the module (protobuf), the framework does not know it */
    virtual QByteArray get(const QByteArray& request) = 0;
    virtual QByteArray set(const QByteArray& request) = 0;

    /* Kernel events – the module registers its udev filter through the host, the framework passes it only its events */
    virtual void onKernelEvent(const KernelEvent& event) {}

    /* Kernel module loaded (once all modules have its drivers ready) / removed (at once), only modules with the filter "module" */
    virtual void onKernelModule(const QString& name, bool loaded) {}

    /* Settings */
    struct SettingsPolicy {
        int  order      = 100;    // order of application at start (PowerProfile = 0)
        bool customOnly = false;  // apply only with a saved CUSTOM profile (FanCurve, CPUPower, GPUPower)
        bool deviceMemory = false; // the device keeps no state (4-zone keyboard): saved after every set and on
                                   // IModuleHost::saveSettings, loaded on every start (loadState without "apply on start")
        bool persistent = false;  // the module saves settings
    };
    virtual SettingsPolicy settingsPolicy() const          { return {}; }
    virtual void loadSettings(ISettingsStorage& storage)   {}   // load the saved settings and apply them
    virtual void saveSettings(ISettingsStorage& storage)   {}   // read the state and save it
    virtual void loadState(const ISettingsStorage& storage) {}  // deviceMemory: load the saved settings, not apply them
};
```

### 4.3 Framework interface for a module

```cpp
// LenovoLegionDaemonSDK/IModuleHost.h
class IModuleHost {
public:
    virtual ~IModuleHost() = default;

    /* Logging (shared logger of the framework, see ch. 6 item 1) */
    virtual ILogger& logger() = 0;

    /* Kernel events */
    virtual void addKernelEventFilter(const KernelEvent::Filter& filter) = 0;
    virtual void blockKernelEvents(bool block) = 0;                     // only the events of this module
    virtual void processPendingKernelEvents(int timeoutInMiliseconds) = 0;
    virtual void kernelModuleWaiting(const QString& kernelModule, bool waiting) = 0;  // the module is still initializing the drivers of the kernel module

    /* Notification to clients – the payload is a message of the module */
    virtual void notify(const QByteArray& payload) = 0;
    virtual void saveSettings() = 0;                             // deviceMemory: save the settings of the module now
    virtual void hardwareAvailable() = 0;                        // a driver came after the start: the settings of the module applied again (ProviderModule calls it itself)
    virtual void holdAutomation(bool hold) = 0;                  // the module sets the hardware now (no module uses it since the exclusive power mode control): the profiles of the automation wait (ABI 7)

    /* Shared system services */
    virtual ICpuList&          cpuList() = 0;
    virtual ILegionAttributes& legionAttributes() = 0;
    virtual ILegionEvents&     legionEvents() = 0;
};
```

The module does not get `SysFsDriverManager`, `DataProviderManager` nor another module. It sees only `IModuleHost`.

### 4.4 Loading in the framework

```
appInitImpl(modules):
  1. verify modules/ (root:root, no write for the group and the others), the same as prepareSocketDir()
  2. modules->load()                                      (ApplicationModulesLoader)
  3. for every .so: verify the owner and the permissions, legion_module_info() → ABI, name, requiredServices
  4. legion_module_create(host) → assign dataType → init() in try/catch (error → FAILED)
  5. load the settings by settingsPolicy (order, customOnly), every module in try/catch
appStopImpl:
  save the settings → clean() → legion_module_destroy() of all modules → only then modules->unload()
```

---

## 5. Mapping of the files to the modules

**Feature modules (provider + its internal drivers):**

| Module | From the provider | Internal drivers | Framework services |
|---|---|---|---|
| `Battery` | SysFsDataProviderBattery | PowerSuplyBattery0 | LegionAttributes |
| `CPUFrequency` | SysFsDataProviderCPUFrequency | – | CpuList |
| `CPUInfo` | SysFsDataProviderCPUInfo | CPUInfo | – |
| `CPUOptions` | SysFsDataProviderCPUOptions | – | CpuList |
| `CPUPower` | SysFsDataProviderCPUPower | – | LegionAttributes |
| `CPUPState` | SysFsDataProviderCPUPState | CPUIntelPState | – |
| `CPUAmdPState` | SysFsDataProviderCPUAmdPState | CPUAmdPState | – |
| `RGB4Zone` | DataProviderRGB4Zone | LegionGameZone | – |
| `CPUSMT` | SysFsDataProviderCPUSMT | – | CpuList |
| `CPUTopology` | SysFsDataProviderCPUTopology | CPUAtom, CPUCore | CpuList |
| `FanCurve` | SysFsDataProviderFanCurve | LegionFanMode | – |
| `FanOption` | SysFsDataProviderFanOption | – | LegionAttributes |
| `GPUPower` | SysFsDataProviderGPUPower | – | LegionAttributes |
| `HWMon` | SysFsDataProviderHWMon | IntelPowercapRapl, LegionHWMon | CpuList |
| `IntelMSR` | SysFsDataProviderIntelMSR | LegionIntelMSR | – |
| `MachineInformation` | SysFsDataProviderMachineInformation | LegionMachineInformation | – |
| `Other` | SysFsDataProviderOther | – | LegionAttributes, LegionEvents |
| `OtherGpuSwitch` | SysFsDataProviderOtherGpuSwitch | – | LegionAttributes |
| `PowerProfile` | SysFsDataProviderPowerProfile | – | LegionAttributes |
| `NvidiaNvml` | DataProviderNvidiaNvml | – | – (optional, candidate for a separate process) |
| `RGBController` | DataProviderRGBController + `RGBControlers/` | – | LegionEvents (optional, candidate for a separate process) |

**Framework:**

| Files | Where |
|---|---|
| SysFsDriverCPUXList.*, SysFsDriverCPU.* | service `ICpuList` |
| SysFsDriverLegionOther.*, SysFsDriverLegionGameZone.* | service `ILegionAttributes` |
| SysFsDriverLegionEvents.* | service `ILegionEvents` |
| SysFsDriverLegion.h | SDK (common definitions) |
| DataProviderDaemonSettings.* | framework (settings of the daemon itself) |
| SysFsDriverACPIPlatformProfile.* | used by nobody – remove |
| Settings.*, DaemonSettingsManager.* | framework only the storage and the order, the content to the modules |
| ProtocolProcessorNotifier.* | framework only forwards `{module, payload}`, the conversion to the modules |

The optional modules `NvidiaNvml` and `RGBController` allow building and installing the daemon without CUDA (today a mandatory dependency `cuda` in `PKGBUILD`) and without `hidapi`.

---

## 6. Technical pitfalls

1. **Logger separately in every `.so` (verified in the code).** `LoggerHolder` is a template singleton with a static variable and BJLibs is compiled with `--no-gnu-unique`. Every module would therefore have **its own uninitialized logger** and the first `LOG_*` in a module would throw the exception "The log file engine was not initialized".
   → Solution: pass the logger through `IModuleHost::logger()`, or build BJLibs as a shared library.

2. **Protobuf messages in more than one `.so`.** If the same `*.pb.cc` were linked into more libraries, protobuf would register the messages in the global pool more than once and on loading the second library it would end with a fatal error ("File already exists in database").
   → Solution: a message of a module is only in its `.so` (and in the GUI, which is another process). The shared messages of the framework (header, `LIST_MODULES`, generic notification) are only in the SDK.

3. **Exception types and RTTI across the `.so` boundary.** `DEFINE_EXCEPTION` creates types that are caught through the base class `bj::framework::exception::Exception`. This works only when the base class is in one shared library and the modules are compiled by the same compiler. The framework additionally catches `std::exception` and `...`.

4. **Security: a root daemon loads `.so`.** Whoever can write into `modules/` runs code as root.
   - `modules/` and its content must belong to `root:root` with the permissions `0755`/`0644`, **unlike** `log/` and `data/`, which the group `legion` can write.
   - Before loading, the framework checks the owner and the permissions of the directory and of every `.so`.
   - State it explicitly in `tmpfiles.d` and `PKGBUILD`.

5. **Unloading of the modules.** The objects of a module (including `QObject`, timers and signal connections) must be destroyed before `dlclose`. Load the modules once at start and unload them only after `legion_module_destroy`. Do not use `ApplicationModulesLoader::reload()` at run time.

6. **Exceptions through Qt.** An exception that passes through Qt code (signal/slot, `QTimer`) is undefined behavior. The framework calls the methods of a module directly and wraps every call in `try/catch`. Modules with their own timers must catch the exceptions themselves (a helper in the SDK helps).

---

## 7. Recommended procedure

Every step can be built and tested separately. Steps 1–4 improve the robustness even without modules.

1. **Fault isolation in the framework:** wrap the calls of the providers in `try/catch`, an error answer instead of disconnecting the client (replaces today's behavior of `Application::notify()`).
2. **System services:** turn `CPUXList`/`CPU`, `LegionOther`/`LegionGameZone` and `LegionEvents` into the interfaces `ICpuList`, `ILegionAttributes` and `ILegionEvents` and convert the providers to them.
3. **Settings into the providers:** `SettingsPolicy`, `loadSettings`/`saveSettings`, the framework only the storage and the order. Removes 27 classes in `Settings.h`.
4. **Notifications into the providers:** conversion of the events from `ProtocolProcessorNotifier` into the providers.
5. **SDK and logger:** `libLenovoLegionDaemonSDK.so` with `IModule`, `IModuleHost` and the services, the logger through the host.
6. **Feature modules:** convert the providers including the internal drivers to `.so`, replace the registration in `Application` by loading from `modules/` including the check of the owner and the permissions. Start with the optional `NvidiaNvml` and `RGBController`, which bring the biggest benefit (removal of mandatory dependencies).
7. **Own messages and a dynamic `dataType`:** `.proto` into the modules, `LIST_MODULES` in the protocol, the GUI on the assigned numbers.
   **Phase A done (2026-11-14):** the list of the data providers as the data type `MODULES` (`ModuleList`, `DataProviderModules`): modules with the state (running / failed with the reason of `init`), the providers of the framework and the module files which were not loaded (`ModuleLoader::NotLoaded`). The GUI reads it on connection and does not request a data type without a running provider (shown as not available with the reason); Help shows the modules. The numbers stay fixed (`MessageRegistry.proto`); the dynamic numbers and own messages of the modules (phase B) only when there are modules outside of the repository.
8. **Optionally:** `NvidiaNvml` and `RGBController` as separate processes.

### 7.1 Proposed order of the first steps (2026-10-22, not approved yet)

Do not design the whole API up front, verify it at once on a pilot module:

1. **DONE (2026-10-22, not committed):** **Fault isolation** in `ProtocolProcessor::processRequest` (try/catch, an error answer instead of disconnecting the client). Corresponds to step 1 above.
   - New message type `MessageHeader::ERROR_RESPONSE = 5`, the payload is a UTF-8 description of the error.
   - Daemon: an exception from a provider and an unknown `dataType` → `LOG_E` + `ERROR_RESPONSE`, the connection stays. Parser errors (invalid length) still close the connection.
   - GUI: `ProtocolProcessor::get/setDataRequest` returns `{false, description}`, `DataProvider::throwRequestError` throws an exception with the code `DAEMON_ERROR` and the text from the daemon.
   - Verified by a test in `/tmp` (real `ProtocolProcessor`, fake provider): error → type 5 with a text, unknown `dataType` → type 5, the next request works, the client stayed connected.
   - Exceptions from timers and kernel events (ToDo item 7) unchanged so far.
2. **DONE as a design (2026-10-22, not committed, waits for comments):** **API as headers** in the directory `LenovoLegion/LenovoLegion-DaemonSDK/`, the subproject `LenovoLegion-DaemonSDK.pro` (`TEMPLATE = aux`, compiles nothing) is in `LenovoLegion.pro` only to be shown in Qt Creator. **The headers are binding, ch. 4 is only the original sketch.**
   - `ModuleTypes.h` – `KernelEvent` (+ `Filter`), `ILogger`, `ISettingsStorage`, timer types.
   - `IModuleHost.h` – framework interface for one module (logger, udev filters, blocking and processing of the events, `notify`, `addTimer`/`removeTimer`) and RAII `KernelEventBlocker` (replaces `blockKernelEvent` + `qScopeGuard` + `processAllUdevEvents(100)`).
   - `IModule.h` – module interface (`init`/`clean`/`isAvailable`, `get`/`set`, `onKernelEvent`, `settingsPolicy`/`loadSettings`/`saveSettings`) and the rules for the exceptions.
   - `ModuleApi.h` – `Info` (ABI version, name, version, `legacyDataType`, `settingsGroup`, `requiredServices`), types and names of the factory functions, macro `LEGION_MODULE_DECLARE_ENTRY_POINTS`.
   - Refinements against ch. 4: timers through the framework (the framework catches the exceptions from the callback), temporary `legacyDataType` and `settingsGroup` for the compatibility with the current GUI and `.ini`, loading/removal of a kernel module through a udev filter on the subsystem `module` (no special method), `isAvailable()`.
   - The system services (`ICpuList`, …) are not in the API yet, they come with the step "system services".
   - Verified: a fake module in `/tmp` built as a `.so` with `-Wall -Wextra -fvisibility=hidden` exports only `legion_module_info`, `legion_module_create`, `legion_module_destroy`.
3. **DONE (2026-10-23, not committed, waits for a test of the author as root with the GUI):** **Pilot `IntelMSR` as an `IModule` inside the daemon** (without `.so`, through an adapter in the framework).
   - Module: `LenovoLegion/LenovoLegion-DaemonModules/IntelMSR/` (`ModuleIntelMSR.h/.cpp`). Own project `IntelMSR.pro` (static library `libDaemonModuleIntelMSR.a` in `Lib/`), `LenovoLegion-DaemonModules.pro` is `subdirs` with the list of the modules. The daemon links it (`LIBS`, `PRE_TARGETDEPS`), `LenovoLegion-Daemon.depends` contains `LenovoLegion-DaemonModules`. `IntelMSR.pro` sets `INCLUDEPATH` again (only the module, SDK, `LenovoLegion-PrepareBuild`), because `.qmake.conf` adds BJLibs and `LenovoLegion-Daemon` to all projects – the compiler thus ensures that the module uses nothing from the daemon. It uses only the SDK, Qt Core and the messages `CpuIntelMSR`, `Notification`, `MessageRegistry`. The class is hidden in the `.cpp`, only `info()`/`create()`/`destroy()` are visible (+ `create(host, sysfsPath)` for tests).
   - SDK extended: `Module::Error` (`ModuleTypes.h`), `SysFs.h` (`exists`/`read`/`write`, an unbuffered write returns `false` when the kernel refuses it), `<chrono>` in `IModuleHost.h`.
   - Framework (`LenovoLegion-Daemon/Modules/`): `ModuleHost` (implementation of `IModuleHost`, `QPointer` to `SysFsDriverManager`, `callModule` with try/catch, timers through `QTimer`), `ModuleDataProviderAdapter` (module as a `DataProvider`, states CREATED/RUNNING/FAILED, check of `Info`), `ModuleSettingsStorage` (`ISettingsStorage` over the same `.ini`), `StaticModules` (list of the statically linked modules).
   - Changes: `SysFsDriverManager` – listeners of kernel events for the modules (`addKernelEventListener`/`removeKernelEventListeners`, the filters are restored also after `reconnectUdevMonitor`); `DataProvider` – virtual `loadSettings()`/`saveSettings()` and the signal `notification(QByteArray)`; `DataProviderManager` – signal `providerNotification`; `ProtocolProcessorNotifier` – `providerNotificationHandler` (sends `NOTIFICATION` with the payload of the module); `Application` – registration from `staticModules()` instead of `SysFsDriverLegionIntelMSR` and `SysFsDataProviderIntelMSR`; `DaemonSettingsManager::loadIntelMSR`/`saveIntelMSR` call `loadSettings()`/`saveSettings()` of the provider.
   - `SysFsDriverManager.h` includes the SDK by a relative path (`../LenovoLegion-DaemonSDK/ModuleTypes.h`), because the GUI includes it as well through the headers of the providers.
   - Intentional differences against the old behavior: (1) with an unavailable device the settings are **not saved** (the old saving overwrote the saved offsets with zero), (2) a SET with an unavailable device is only logged (formerly an exception), (3) a sysfs write error is logged (item 3 of `ToDoList.txt` for this module), the other planes are written. Rounding of the offset to whole mV on saving is kept.
   - Verified by tests in `/tmp`: the module with a fake host and a fake sysfs (get, set of the present planes only, blocking of events, write error, notification `CPU_OFFSET_CHANGED`, saving with rounding, loading, removal/loading of the kernel module, invalid message → `Error`) and the framework with the real udev and the real sysfs of this notebook (reading through the adapter, saving to `.ini` in the same format as before).

   **To be deleted after the verification of the pilot (the author wished to keep it for now):**
   - `SysFsDrivers/SysFsDriverLegionIntelMSR.h/.cpp`,
   - `SysFsDataProviders/SysFsDataProviderIntelMSR.h/.cpp` (the GUI uses `SysFsDataProviderIntelMSR::dataType` in 4 places – `OffsetsControl.cpp`, `ToolBarProfilesWidget.cpp` – replace by `legion::messages::DataType::CPU_INTEL_MSR`),
   - `SettingsLoaderIntelMSR`/`SettingsSaverIntelMSR` in `Settings.h/.cpp`,
   - the branch `SysFsDriverLegionIntelMSR::DRIVER_NAME` and the include in `ProtocolProcessorNotifier.cpp`,
   - the entries in `LenovoLegion-Daemon.pro`.
4. **Adjustment of the API by the pilot**, then the rest of the procedure.

### 7.2 Dynamic modules (`.so`) – plan of 2026-10-23

Verified by tests: BJLibs `ApplicationModulesLoader` can load a `.so` and find the factory functions (`getModules<...>`). When both the module and the daemon contain the same protobuf message, the daemon **crashes at `dlopen`** ("File already exists in database") – the messages must be in a shared library.

1. **DONE (not committed):** shared library of the messages `LenovoLegion-Messages/` (`libLenovoLegionMessages.so` in `Installation/`, `plugin` = without the version symlinks). The daemon and the GUI use it through `LenovoLegion-Messages.pri` (`LIBS`, `PRE_TARGETDEPS`, `rpath $ORIGIN`), they no longer compile their own `*.pb.cc`. Verified: the registration of the messages (`descriptor_table_*`) is only in the library, the binaries contain only weak inline methods; the GUI starts.
2. **DONE (not committed):** BJLibs `ApplicationModulesLoader` (backward compatible):
   - `setFileFilter(FileFilter)` – `bool(const QFileInfo&, QString& reason)`, called before loading every file, the default accepts everything,
   - `errors()` – `{m_file, m_reason}` for the files refused by the filter, errors of `QLibrary::load` (`errorString()`) and libraries without the symbols requested in `getModules`,
   - default suffix `defaultSuffix()` = `\.(so|dll)$`, compared with the file name (formerly `".dll|so$"` on the whole path),
   - only files (`QDir::Files`), directories are ignored, sorted by name,
   - `ApplicationModulesHandler`: `setFileFilter`, `errors`, `path`,
   - unit test `test_modulesLoader` in `BJLibs-UnitTests` (copy of the system `libz`, refusal by the filter, corrupted library, suffixes, missing symbol).
3. **DONE (not committed):** the **daemon** loads the modules only dynamically, `StaticModules` removed (decision of the author).
   - `Modules/ModuleLoader` – `loadModules(handler, drivers, providers)` called in `appInitImpl` after `initDrivers()` and before `initDataProviders()`; `getModules<InfoFn, CreateFn, DestroyFn>` with the symbols from `ModuleApi.h`; an error of one module (ABI, duplicate name or `dataType`, exception) is logged and the module is skipped; the errors of the loader (`errors()`) are logged; `unload()` is not called (the libraries stay loaded until the end of the process).
   - Security filter `isTrusted`: `lstat` (symlinks are not accepted), directory / regular file, owner **root or the owner of the daemon binary** (a development build belongs to the developer – whoever owns the binary can replace it anyway), no write for the group and the others. Untrusted directory → no module is loaded.
   - `ModuleDataProviderAdapter::Definition` uses `std::function` (that is how the loader returns them), new method `info()`.
   - SDK: macro `LEGION_MODULE_VISIBLE` (visibility `default`) on `Error`, `ILogger`, `ISettingsStorage`, `IModuleHost`, `IModule` – typeinfo and vtable across the `.so` boundary even with `-fvisibility=hidden`.
   - The daemon no longer depends on `LenovoLegion-DaemonModules` (not even when linking).
4. **DONE (not committed):** **Module `IntelMSR.pro`:** `TEMPLATE = lib`, `CONFIG += plugin hide_symbols`, `DESTDIR = Installation/modules/`, `rpath $ORIGIN/..`, `-Wl,--no-undefined -Wl,--as-needed`, links `libLenovoLegionMessages.so`. Exported entry points `legion_module_info/create/destroy` (`LEGION_MODULE_DECLARE_ENTRY_POINTS`) in `ModuleIntelMSR.cpp`. Verified: only 3 symbols exported, no registration of messages in the module, the code of the module is not in the daemon.
5. **DONE (not committed):** **Package:** `PKGBUILD` – `modules/` 0755, `*.so` 0644, `tmpfiles.d` – `d /opt/<pkg>/modules 0755 root root -`.

Verified by an end-to-end test in `/tmp` (real `ModuleLoader` + BJLibs loader + `.so` of the module): directory writable by the group → nothing is loaded; module writable by the group → refused with the reason in the log; correct permissions → the module is loaded and reads the real sysfs through `DataProviderManager`.

Note: when a module is missing (not installed or refused), the GUI gets `ERROR_RESPONSE` "Data provider not found" for its `dataType` and shows an error. For the optional modules (NVML, RGB) the GUI will need to handle a missing module (e.g. through `LIST_MODULES`).

Side finding: when the daemon cannot open the log, `main.cpp` exits with the code 0 (systemd does not restart it), the same as item 6 in `ToDoList.txt`.

### 7.3 Conversion of all providers to modules (2026-10-24, not committed, waits for a test of the author as root with the GUI)

Decision of the author: shared drivers as source code without sharing at run time (variant A), the notification is owned by the module that writes the attribute, the settings "only in the custom profile" are temporarily handled by `DaemonSettingsManager`. The old code stays (unused), it is deleted after the verification (list below and in `ToDoList.txt`).

**`LenovoLegion-DaemonModules/ModuleKit/`** (static library `libDaemonModuleKit.a`, linked into every module, nothing shared at run time):
- `SysFsDriver`, `SysFsDriverManager`, `DataProvider`, `SysFsDataProvider` – the same interface as in the daemon (the code of the providers and drivers is converted mechanically), without `QObject` and BJLibs, connected to `IModuleHost`: `emit kernelEvent/dataProviderEvent` are ordinary methods, `startTimer/killTimer/timerEvent` through the timers of the host, `LOG_*` through the logger of the host (`KitLog.h`), `THROW_EXCEPTION`/`DEFINE_EXCEPTION`/`errcodeInfo`/`descriptionInfo` in `KitException.h` (exceptions derived from `Module::Error`).
- `SysFsDriverManager` (kit): one udev filter per subsystem with merged properties (the old `SysFsDriverManager` passed `EVENT_TYPE` to the drivers on `wmi` by the order in the map), filter `module` – when the kernel module is loaded the drivers are initialized again, an error of a driver is logged and the driver is cleaned; drivers that are not loaded yet (the kernel module creates the sysfs files only a while after the event, `lenovo_legion` binds the WMI parts later) are retried after 250 ms at most 12 times and meanwhile the module reports `kernelModuleWaiting(module, true)`; on removal the drivers are cleaned.
- `SysFsDataProvider::setData` (kit): unbuffered write, a failed open throws an exception (as before), a write error is logged (item 3 of `ToDoList.txt`). *Replaced: the writes are in `Kit::FileIO`, a refused write throws (ch. 2.7, 8.2).*
- `ProviderModule` – generic `IModule` over a provider and its drivers: hooks `notificationFor` (events of the drivers and of the provider), `readSettings`/`writeSettings` (conversion of the message to keys), helpers `notification`, `eventType`, `arrayKey`/`arraySizeKey` (arrays in the `QSettings` format), `serialize`/`parse`.
- `ModuleEntry.h` – macro `LEGION_KIT_MODULE(class, name, version, dataType, settings group)` for the entry points.
- `ModuleKit.pri` – common settings of a module `.pro` (`plugin`, `hide_symbols`, `INCLUDEPATH` only kit/SDK/messages, `libLenovoLegionMessages.so`, `rpath $ORIGIN/..`, `--no-undefined`, `--as-needed`).
- `Drivers/` – 14 drivers moved from the daemon (without IntelMSR and the unused ACPIPlatformProfile), the `wmi` filters have the properties `EVENT_TYPE`/`EVENT_VALUE`.

**Modules (18 new + IntelMSR, every one `Installation/modules/libDaemonModule<Name>.so`):**

| Module | Drivers | Notifications | Settings (group, order) |
|---|---|---|---|
| MachineInformation | LegionMachineInformation | `LENOVO_DRIVER_ADDED/REMOVED` (kernel module `lenovo_legion`) | – |
| CPUInfo | CPUInfo | – | – |
| Battery | LegionGameZone, PowerSuplyBattery0 | `POWER_SUPPLY_BATTERY0_CHANGE` | – |
| HWMon | CPUXList, IntelPowercapRapl, LegionHWMon | – | – |
| PowerProfile | LegionGameZone, LegionOther, LegionEvents | `THERMAL_MODE_CHANGE` | PowerProfileData, 0 |
| CPUOptions | CPUXList | `CPU_X_LIST_RELOADED` | CPUsControlData, 10 |
| CPUFrequency | CPUXList | `CPU_FREQUENCY_CHANGED` (timer) | CPUFrequencyData, 20 |
| FanCurve | LegionFanMode | `FAN_CURVE_CHANGED` (LegionFanMode) | FanCurveData, 30, custom |
| CPUPower | LegionOther | `POWER_CONTROL_CHANGED` (CPU_*, APU_PPT, GPU_TAC) | CPUPowerData, 40, custom |
| GPUPower | LegionOther | `POWER_CONTROL_CHANGED` (GPU_PB, GPU_TGP, GPU_TMP) | GPUPowerData, 50, custom |
| FanOption | LegionOther | `FAN_CURVE_CHANGED` (FF_S) | FanOptionData, 60 |
| CPUSMT | CPU, CPUXList | – | CPUSMTData, 70 |
| NvidiaNvml | – (links `libnvidia-ml`) | – | NvidiaNvmlData, 80 |
| IntelMSR | own | `CPU_OFFSET_CHANGED` | IntelMSRData, 90 |
| Other | LegionEvents, LegionGameZone | `KEYLOCK_STATUS_CHANGE` | OtherData, 100 |
| CPUPState | CPUIntelPState | `CPU_PSTATE_CHANGED` (timer) | CPUPStateData, 110 |
| CPUAmdPState | CPUAmdPState | `CPU_AMD_PSTATE_CHANGED` (timer) | CPUAmdPStateData, 111 |
| CPUUncore | CPUIntelUncore | – | CPUUncoreData, 112 |
| CPUTcc | CPUIntelTcc | – | CPUTccData, 113 |
| GPURuntimePM | GPURuntimePM | – | – (not saved, set by the NVIDIA driver) |
| IGPUFrequency | IGpuFrequency | – | IGPUFrequencyData, 114 |
| PCIeASPM | PcieAspm | – | PCIeASPMData, 115 |
| RGB4Zone | LegionGameZone | – | RGB4ZoneData, 200 |
| CPUTopology | CPU, CPUAtom, CPUCore | – | – |
| OtherGpuSwitch | LegionGameZone | – | – |
| RGBController | LegionEvents (links `hidapi`, contains `RGBControlers/`) | `SPECIAL_KEY_PRESSED` | – |

Deviations from the original table (by the rule "the notification is sent by whoever writes the attribute"): `FF_S` is owned by FanOption (writes `fan_full_speed`), `CPU_X_LIST_RELOADED` is owned by CPUOptions (writes the online state of the CPUs; a change of SMT from CPUSMT is notified as well – the GUI only refreshes the CPU controls once more), `GPU_TAC` is owned by CPUPower (writes `gpu_total_onac`).

**Framework:** `Application` registers only `DataProviderDaemonSettings`, everything else are modules. `DaemonSettingsManager::loadAllSettings/saveAllSettings` go through the modules by `settingsPolicy().order` (`persistentModules`), the modules with `customOnly` are loaded only with a saved CUSTOM profile (the detection of the profile stays the old one). `ModuleDataProviderAdapter::settingsPolicy()`.

**Verified** by a comparison program (`/tmp/legion-tools/compare`, the old providers against the modules on this notebook, read only): all modules except RGB return the same data, the differences are only in the values that change between the reads (energy, current frequency, PCIe throughput). RGB cannot be compared without root (`/dev/hidraw*` only for root) – only the loading and the initialization verified. The saved settings (`saveAllSettings` through the modules against the old functions `save*`) are the same in all groups including the arrays. Loading of the settings not tested (writes to the hardware).

**DELETED 2026-10-27 (not committed)** – the old implementations by the list below:
- daemon: `SysFsDrivers/`, `SysFsDataProviders/`, `RGBControlers/`, `SysFsDriver.*`, `SysFsDataProvider.*`, `RGBController.*`, `RGBControllerDetector.h`, `StringUtils.*`, `DataProviders/DataProviderNvidiaNvml.*`, `DataProviders/DataProviderRGBController.*`,
- `SysFsDriverManager` is only a udev monitor for the modules (listeners, `processAllUdevEvents`, restoring of the monitor), the support of the old drivers and the signals `kernelEvent`/`moduleSubsystem` removed; `DataProvider::kernelEventHandler` and `DataProviderManager::kernelEventHandler` removed, `DataProviderManager(QObject*)`,
- `ProtocolProcessorNotifier(DataProviderManager*, QLocalSocket*, QObject*)` only forwards the notifications of the modules,
- `DaemonSettingsManager` without the functions `load*/save*` for the individual providers, `Settings.h/.cpp` only `Settings`, `SettingsLoaderPowerProfiles` (detection of the CUSTOM profile) and `SettingsLoader/SaverDaemonSettings`,
- `LenovoLegion-Daemon.pro` without `hidapi`, CUDA and `libnvidia-ml` – the daemon depends only on `libLenovoLegionMessages.so` and `libudev` (binary ~12 MB instead of ~43 MB),
- the GUI uses `legion::messages::DataType::*` instead of `LenovoLegionDaemon::*::dataType`.

`RGBControllerKeyNames.h` – key names shared by the module RGBController and the GUI (`Ui/KeyboardLayout.cpp`) – is one header in `LenovoLegion-DaemonSDK` (namespace `LenovoLegionDaemon`, found by the module code in `Kit` without qualification). `RGBControllerInterface.h` is not needed by the GUI after the removal of the old keyboard widgets, it is only in the module.

Verified: the whole build without errors and warnings, all 19 modules are loaded and return data (test with the new objects of the daemon), the GUI starts.

**Original list to delete:**
- `LenovoLegion-Daemon/SysFsDrivers/*`, `SysFsDataProviders/*`, `DataProviders/DataProviderNvidiaNvml.*`, `DataProviders/DataProviderRGBController.*`, `RGBController.*`, `RGBControlers/*`, `RGBController*.h`, `StringUtils.*`, `SysFsDataProvider.*`, `SysFsDriver.*` (unless `SysFsDriverManager` needs it – that one stays because of udev),
- the per-provider functions `DaemonSettingsManager::load*/save*` and the classes `SettingsLoader*/SettingsSaver*` in `Settings.h/.cpp` (except `PowerProfiles` – used for the detection of the CUSTOM profile – and `DaemonSettings`),
- the conversions of the events in `ProtocolProcessorNotifier` (`kernelEventHandler`, `dataProviderEventHandler`, `moduleSubsystemHandler`), only `providerNotificationHandler` stays,
- the entries in `LenovoLegion-Daemon.pro`, the dependencies of the daemon on `cuda`/`libnvidia-ml` and `hidapi` (then only the modules NvidiaNvml and RGBController have them),
- GUI: replace `LenovoLegionDaemon::SysFsDataProvider*::dataType` and `DataProvider*::dataType` by `legion::messages::DataType::*`.

---

## 8. Context for continuing the conversation

This chapter serves for continuing the work in a new conversation (Claude Code). It describes the state as of **2026-10-22**.

### 8.1 What is already done (commits in `main`)

| Commit | Content |
|---|---|
| `a6fcb6c` | daemon: `deleteLater` for the protocol processors, async-signal-safe `bj::framework::Signal` (self-pipe + `QSocketNotifier`), exception on a failure of `listen()`, `Restart=on-failure` in the service |
| `0544c42` | `log/`, `data/` as `root:legion 2770` through `tmpfiles.d`, logger with `O_NOFOLLOW`, `umask(0007)` in the daemon and the GUI |
| `ca26196` | kernel: errors of the MSR offset write are returned from `store`; protocol: message length limit 1 MiB, non-blocking `tryParseMessage` in the daemon |
| `e3fdacc` | RAPL udev rule: `root:legion 0440` (formerly `0444`, `energy_uj` was readable by everybody – CVE-2020-8694) |
| `3c22730` | `processAllUdevEvents` with a common timeout, `reconnectUdevMonitor` without a crash (retry after 5 s) |
| `9aa933d` | RGB: range check of the profile/brightness, wait timeout in real time; NVML: range check of the offsets, initialization of min/max; GUI: order of termination; exception from `init` of a driver on loading the module; CPU frequency: polling only `scaling_min/max`, fix of an index in `init()` |
| `ddd1667` | GUI: the power profile switches load the state again after a SET; update of `ToDoList.txt` |

The remaining known problems are in `LenovoLegion/ToDoList.txt`.

### 8.2 Decisions and preferences of the author

- **Invalid request from a client:** the daemon **only logs it (`LOG_E`) and ignores it**, it does not throw an exception (an exception today disconnects the GUI through `Application::notify()`). After a SET the GUI loads the value again and shows the real state.
- **Sysfs write errors:** a write the kernel refused is an error for the client (2026-12-27, main fe3cc63, the
  former decision "logging is enough" of item 3 in `ToDoList.txt` replaced): the requests of the GUI return the error
  (no disconnection: the errors of the providers are an error response), the batches write the other values and
  report the failed ones, the saved settings and profiles report them in the summary.
- **Blocking of own kernel events** during a SET (`blockKernelEvent` + `processAllUdevEvents(100)`) stays, the author does not want to change it. Since 2026-12-31 the 100 ms are the longest wait: it ends after 20 ms without an event (`UDEV_QUIET`; the events of a write come within 0 - 4 ms on 16IAX10H), the fixed wait made every SET ~100 ms longer (a profile ~1 s).
- **Checks of the saved profiles are cached** (2026-12-31, `DaemonSettingsManager::profileCheck`): the list of the profiles (`DataProviderProfiles`, after every LOAD / SAVE and every GET of the clients) checked every profile against the hardware (`checkProfile`, `savedGroups`: ~500 ms with 4 profiles). They are kept by the name of the profile, computed with the full power adapter state (`acRequired` of Custom, another state computes them again, the level of the battery does not) and dropped by `invalidateProfileCheck` (only the profile saved or deleted) and `invalidateProfileChecks`: hardware came after the start, a set of a client of the data types in `CLIENT_SETS_CHANGING_CHECKS` (socket, D-Bus: their values change what another one can be set to: the threads, the governor, turbo, the GPU mode) and the notifications of `PROFILE_CHECK_CHANGES` (drivers, power source, CPUs and their ranges, voltage offsets, GPUs). The load of a profile does not use them (`lastSkipped`).
- **Permissions:** `log/`, `data/` writable by the group `legion`, nothing for the others. `modules/` will be for root only.
- **`bj::framework::Signal`** stays in BJLibs, it is used in other projects as well.
- **Commit messages in English**, in the style of the repository (imperative mood in the subject, bullets in the body). The author makes the commits himself, Claude only proposes the message.
- **`ToDoList.txt` in English.** Communication with the author in Czech.
- Before a bigger change a proposal first, the implementation only after the approval.

### 8.3 Environment

- Repository: `/home/bojar/Git-projects/lenovo-legion-linux-toolkit`, branch `main`.
- Qt 6.12 (`/home/bojar/Qt/6.12.0/gcc_64`), Qt Creator, build directory `LenovoLegion/build/Desktop_Qt_6_12_0_Debug`.
- Build: `make -j24` in the build directory (or `build` through the Qt Creator MCP). The kernel module can be built in a copy in `/tmp` (`make -C <copy> all`), the headers of the running kernel are available.
- Claude does not test the daemon and the GUI at run time (the daemon needs root, the GUI a running daemon). Verification by building and small tests in `/tmp`.

### 8.4 Open questions about the modules

- Approve the order in ch. 7.1 (fault isolation → API headers → pilot `IntelMSR`).
- Logger in the modules: through `IModuleHost::logger()`, or BJLibs as a shared library?
- Switch to the dynamic `dataType` (`LIST_MODULES`) at once, or only after the conversion of all modules (temporarily the numbers by `MessageRegistry.proto`)?
- Remove the unused `SysFsDriverACPIPlatformProfile`?

## 9. Class and communication diagrams

State after the conversion of all modules and the deletion of the old code (2026-10-29). The diagrams are in Mermaid (Qt Creator / GitHub show them), arrows:
`<|--` inheritance, `*--` ownership, `o--` reference without ownership, `..>` call / signal.

### 9.1 Binaries and libraries

```
                  +----------------------------------+
                  |  libLenovoLegionMessages.so      |   protobuf messages, only once in a process
                  +----------------------------------+
                     ^             ^              ^
                     |             |              |
+--------------------+--+   +------+--------+   +-+-----------------------------------+
| LenovoLegion (GUI)    |   | daemon        |   | modules/*.so  (19 modules)          |
| QLocalSocket x2       |   | framework     |   |  ModuleKit (staticlib, in source)   |
+-----------+-----------+   | + BJLibs      |   |  + drivers ModuleKit/Drivers        |
            |               | + libudev     |   |  + own provider of the module       |
            |  socket       +------+--------+   +-+-----------------------------------+
            |  (requests,          |   dlopen      ^
            |   notifications)     +---------------+  only through the C ABI: legion_module_info/create/destroy
            +--------------------->|                  and the interfaces of LenovoLegion-DaemonSDK (IModule, IModuleHost)
```

The daemon links no module, a module does not link the daemon (`-Wl,--no-undefined`). Only the SDK headers and the message library are common.

### 9.2 Framework of the daemon (LenovoLegion-Daemon)

```mermaid
classDiagram
    direction LR

    class QCoreApplication
    class ApplicationInterface["bj::framework::ApplicationInterface"]
    class Application {
        -QLocalServer* m_serverSocket
        -QLocalServer* m_serverSocketNotification
        -SysFsDriverManager* m_sysFsDriverManager
        -DataProviderManager* m_dataProviderManager
        -ProtocolProcessorBase* m_protocolProcessor
        -ProtocolProcessorBase* m_protocolProcessorNotification
        +appInitImpl(modules)
        +appStopImpl()
        +newConnectionHandler()
        +newConnectionNotificationHandler()
        -acceptConnection~Processor~(server, processor, name)
        -deleteProtocolProcessor(processor)
    }
    QCoreApplication <|-- Application
    ApplicationInterface <|-- Application

    class ProtocolProcessorBase {
        <<QObject>>
        #QLocalSocket* m_clientSocket
        +start()
        #readyReadHandlerSlot() try/catch
        #dropClient(reason)
        #disconnectedHandler()
        signal clientDisconnected()
    }
    class ProtocolProcessor {
        +processRequest(header, data)
        -sendMessage(type, dataType, data)
    }
    class ProtocolProcessorNotifier {
        +providerNotificationHandler(payload)
    }
    class ProtocolParser {
        +tryParseMessage()
        MAX_MESSAGE_LENGTH = 1 MiB
    }
    ProtocolProcessorBase <|-- ProtocolProcessor
    ProtocolProcessorBase <|-- ProtocolProcessorNotifier
    ProtocolProcessorBase ..> ProtocolParser : parses

    class DataProviderManager {
        <<QObject>>
        -map dataType to DataProvider*
        +addDataProvider(p)
        +initDataProviders()
        +cleanDataProviders()
        +getDataProvider(dataType)
        +forEachDataProviderDo(fn)
        signal providerNotification(payload)
    }
    class DataProvider {
        <<QObject>>
        +quint8 m_dataType
        +serializeAndGetData()
        +deserializeAndSetData(data)
        +init() / clean()
        +loadSettings() / saveSettings()
        signal notification(payload)
        signal dataProviderEvent(event)
    }
    class DataProviderDaemonSettings
    class ModuleDataProviderAdapter {
        -Module::Info* m_info
        -ModuleHost* m_host
        -IModule* m_module
        -State m_state  CREATED|RUNNING|FAILED
        +info()
        +settingsPolicy()
    }
    DataProvider <|-- DataProviderDaemonSettings
    DataProvider <|-- ModuleDataProviderAdapter

    class IModuleHost["Module::IModuleHost (SDK)"] {
        <<interface>>
    }
    class ModuleHost {
        <<QObject>>
        -QPointer~SysFsDriverManager~ m_sysFsDriverManager
        -IModule* m_module
        -map TimerId to QTimer*
        -bool m_kernelEventsBlocked
        +setModule(module)
        +release()
        +callModule(what, call) noexcept
        signal notification(payload)
    }
    IModuleHost <|.. ModuleHost

    class ISettingsStorage["Module::ISettingsStorage (SDK)"] {
        <<interface>>
    }
    class Settings {
        QSettings group
    }
    class ModuleSettingsStorage
    Settings <|-- ModuleSettingsStorage
    ISettingsStorage <|.. ModuleSettingsStorage

    class ModuleLoader {
        <<static>>
        +loadModules(modules, sysFsDriverManager, dataProviderManager)
        +isTrusted(file, directory, reason)
    }
    class SysFsDriverManager {
        <<QObject>>
        udev monitor
        +addKernelEventListener(owner, filter, listener)
        +removeKernelEventListeners(owner)
        +addKernelModuleListener(owner, listener)
        +setKernelModuleWaiting(owner, module, waiting)
        +processAllUdevEvents(timeout)
        -onDataReceived()
    }
    class DaemonSettingsManager {
        <<singleton>>
        +loadAllSettings(manager)
        +saveAllSettings(manager)
        +saveAllSettingsOnExit(manager)
        +persistentModules(manager)
    }
    class IModule["Module::IModule (in .so)"] {
        <<interface>>
    }

    Application *-- SysFsDriverManager
    Application *-- DataProviderManager
    Application *-- ProtocolProcessor : 1 client
    Application *-- ProtocolProcessorNotifier : 1 client
    Application ..> ModuleLoader : appInitImpl
    Application ..> DaemonSettingsManager : load / save
    ModuleLoader ..> ModuleDataProviderAdapter : creates
    ModuleLoader ..> DataProviderManager : addDataProvider
    DataProviderManager o-- DataProvider : owns (QObject parent)
    ModuleDataProviderAdapter *-- ModuleHost
    ModuleDataProviderAdapter o-- IModule : create / destroy
    ModuleDataProviderAdapter ..> ModuleSettingsStorage : load / saveSettings
    ModuleHost o-- SysFsDriverManager : listener, processAllUdevEvents
    ModuleHost o-- IModule : onKernelEvent, timers
    ProtocolProcessor o-- DataProviderManager : getDataProvider
    ProtocolProcessorNotifier o-- DataProviderManager : providerNotification
    DaemonSettingsManager ..> ModuleDataProviderAdapter : persistentModules
```

The framework knows no hardware. It sees the modules only as a `DataProvider` (through `ModuleDataProviderAdapter`), the only own provider of the framework is `DataProviderDaemonSettings`.

### 9.3 Module side (LenovoLegion-DaemonSDK + ModuleKit + modules)

```mermaid
classDiagram
    direction LR

    class IModule["Module::IModule"] {
        <<interface>>
        +init() / clean()
        +isAvailable()
        +get(request) QByteArray
        +set(request) QByteArray
        +onKernelEvent(event)
        +onKernelModule(name, loaded)
        +settingsPolicy()
        +loadSettings(storage)
        +saveSettings(storage)
    }
    class IModuleHost["Module::IModuleHost"] {
        <<interface>>
        +logger() ILogger
        +addKernelEventFilter(filter)
        +blockKernelEvents(block)
        +processPendingKernelEvents(timeout)
        +kernelModuleWaiting(module, waiting)
        +notify(payload)
        +addTimer(interval, callback)
        +removeTimer(id)
    }
    class ISettingsStorage["Module::ISettingsStorage"] {
        <<interface>>
    }
    class ModuleError["Module::Error"] {
        std::runtime_error
    }

    class ProviderModule["Kit::ProviderModule"] {
        -IModuleHost& m_host
        -Kit::SysFsDriverManager m_drivers
        -unique_ptr DataProvider m_provider
        #drivers()
        #setProvider(provider)
        #notificationFor(driverEvent)
        #notificationFor(providerEvent)
        #readSettings(storage)
        #writeSettings(storage, message)
        #notify(notification)
    }
    IModule <|.. ProviderModule

    class ModuleBattery["ModuleBattery (example)"]
    class ModuleIntelMSR["ModuleIntelMSR (without ModuleKit)"]
    ProviderModule <|-- ModuleBattery
    IModule <|.. ModuleIntelMSR

    class KitSysFsDriverManager["Kit::SysFsDriverManager"] {
        -map name to SysFsDriver
        +addDriver(driver)
        +initDrivers() / cleanDrivers()
        +handleKernelEvent(event)
        +setEventSink(sink)
        +blockKernelEvent(driver, block)
        +view~Driver~() / find~Driver~()
        +processAllUdevEvents(timeout)
        -getDriverDesriptor(driver)
    }
    class KitSysFsDriver["Kit::SysFsDriver"] {
        <<abstract>>
        +init()*
        +validate()
        +handleKernelEvent(event)
        +desriptor()
        +setEventSink(sink)
    }
    class Drivers["SysFsDriverLegion*, SysFsDriverCPU*, ..."] {
        +View: the typed view (methods, private paths)
    }
    KitSysFsDriver <|-- Drivers

    class KitFileIO["Kit::FileIO"] {
        +read(path) / readOptional(path)
        +write(path, value)
    }
    Drivers ..> KitFileIO

    class KitDataProvider["Kit::DataProvider"] {
        +serializeAndGetData()
        +deserializeAndSetData(data)
        +settableData(data, origin)
        +init() / clean()
        +kernelEventHandler(driverEvent)
        +attach(host, sink)
        #dataProviderEvent(event)
        #startTimer(interval) / killTimer(id)
        #timerEvent(event)
    }
    class KitSysFsDataProvider["Kit::SysFsDataProvider"] {
        #m_sysFsDriverManager: the views of the drivers
        +WriteBatch.run(field, write)
    }
    class SysFsDataProviderBattery["SysFsDataProviderBattery (example)"]
    KitDataProvider <|-- KitSysFsDataProvider
    KitSysFsDataProvider <|-- SysFsDataProviderBattery

    class KitException["Kit::Exception"]
    ModuleError <|-- KitException
    KitException <|-- DriverException
    KitException <|-- ProviderException

    ProviderModule o-- IModuleHost
    ProviderModule *-- KitSysFsDriverManager
    ProviderModule *-- KitDataProvider
    KitSysFsDriverManager *-- KitSysFsDriver
    KitSysFsDriverManager ..> IModuleHost : addKernelEventFilter, blockKernelEvents
    KitDataProvider o-- KitSysFsDriverManager : descriptors, block, refresh
    KitDataProvider ..> IModuleHost : addTimer, logger
    ProviderModule ..> ISettingsStorage : read / writeSettings
```

The entry points of a `.so` are created by the macro `LEGION_KIT_MODULE(ModuleClass, name, version, legacyDataType, settingsGroup)` from `ModuleEntry.h`, `IntelMSR` has them written by hand. The ModuleKit drivers are compiled into every module separately, they are not shared at run time.

### 9.4 Start and loading of the modules

```mermaid
sequenceDiagram
    participant App as Application
    participant ML as ModuleLoader
    participant BJ as ApplicationModulesHandler (BJLibs)
    participant A as ModuleDataProviderAdapter
    participant H as ModuleHost
    participant M as IModule (.so)
    participant DPM as DataProviderManager
    participant DSM as DaemonSettingsManager

    App->>App: check of root, socket dir, signals, listen() of both servers
    App->>ML: loadModules(modules, sysFsDriverManager, dataProviderManager)
    ML->>ML: isTrusted(directory modules/)
    ML->>BJ: setFileFilter(isTrusted), load() = dlopen
    ML->>BJ: getModules(info, create, destroy)
    loop every module
        ML->>A: new Adapter(definition)
        A->>A: info(), checkInfo() (ABI, name, dataType)
        A->>H: new ModuleHost(name)
        A->>M: legion_module_create(host)
        A->>H: setModule(M), connect(notification)
        ML->>DPM: addDataProvider(A) (duplicate dataType / name = the module is not loaded)
    end
    App->>DPM: initDataProviders()
    loop every provider
        DPM->>A: connect(notification), init()
        A->>H: callModule("init")
        H->>M: init()
        Note over A: exception = FAILED, host.release(), the other modules run
    end
    App->>DSM: loadAllSettings(DPM)
```

### 9.5 GET / SET request

```mermaid
sequenceDiagram
    participant GUI
    participant PP as ProtocolProcessor
    participant DPM as DataProviderManager
    participant A as ModuleDataProviderAdapter
    participant M as ProviderModule
    participant P as Kit::DataProvider
    participant D as Kit::SysFsDriverManager

    GUI->>PP: readyRead (header + protobuf)
    PP->>PP: ProtocolParser::tryParseMessage
    PP->>DPM: getDataProvider(dataType)
    alt GET_DATA_REQUEST
        PP->>A: serializeAndGetData(data)
        A->>A: checkRunning()
        A->>M: get(request)
        M->>P: serializeAndGetData()
        P->>D: view of the driver → it reads sysfs (FileIO)
        PP-->>GUI: GET_DATA_RESPONSE
    else SET_DATA_REQUEST
        PP->>A: deserializeAndSetData(data)
        A->>M: set(request)
        M->>P: deserializeAndSetData()
        P->>D: blockKernelEvent(true) → the view writes sysfs → processAllUdevEvents → blockKernelEvent(false)
        PP-->>GUI: SET_DATA_RESPONSE
    end
    Note over PP,GUI: any exception (unknown dataType, FAILED module, error of the module)<br/>→ ERROR_RESPONSE with the error text, the connection stays
```

Blocking of the own kernel events on SET means that after its own write the GUI gets no notification and must load the values again (ToDoList 1, 5).

### 9.6 Kernel event → notification

```mermaid
sequenceDiagram
    participant K as kernel (udev)
    participant SDM as SysFsDriverManager (daemon)
    participant H as ModuleHost
    participant M as ProviderModule
    participant D as Kit::SysFsDriverManager
    participant Drv as Kit::SysFsDriver
    participant P as Kit::DataProvider
    participant A as ModuleDataProviderAdapter
    participant DPM as DataProviderManager
    participant PN as ProtocolProcessorNotifier
    participant GUI

    K->>SDM: uevent (QSocketNotifier::activated → onDataReceived)
    SDM->>H: listener(event) for every matching filter
    H->>M: if m_kernelEventsBlocked == false: callModule("kernel event") → onKernelEvent(event)
    M->>D: handleKernelEvent(event)
    alt subsystem "module"
        D->>D: add: initialize the drivers of the kernel module again, remove: clean them
        opt add and some driver is not loaded yet
            D->>H: kernelModuleWaiting(name, true), retries by a timer
            Note over D,H: after all drivers are loaded / the attempts are exhausted kernelModuleWaiting(name, false)
        end
    else driver
        D->>Drv: handleKernelEvent(event)
        Drv->>M: kernelEvent sink(SubsystemEvent)
        M->>P: kernelEventHandler(driverEvent)
        M->>M: notificationFor(driverEvent)
    end
    M->>H: notify(Notification) (only the module that owns the attribute)
    H-->>A: signal notification(payload)
    A-->>DPM: signal DataProvider::notification
    DPM-->>PN: signal providerNotification
    PN-->>GUI: NOTIFICATION (dataType 0)
```

A kernel module (subsystem `module`) is coordinated by the daemon's `SysFsDriverManager` for all modules (every module has its own copy of the static ModuleKit, therefore not in the kit):

- `add`: state PENDING, the event is delivered to all listeners; whoever is still initializing the drivers reports `kernelModuleWaiting(name, true)`. When nobody waits after the delivery (or when the last one reports `false`), `onKernelModule(name, true)` is called for all modules with the filter `module` – e.g. MachineInformation then sends `LENOVO_DRIVER_ADDED` and the GUI loads the data once the drivers of all modules are ready.
- `remove`: right after the delivery of the event `onKernelModule(name, false)` (`LENOVO_DRIVER_REMOVED`), the waiting is cancelled.
- A released module (`removeKernelEventListeners`) no longer waits; the announcement is then evaluated deferred (`QTimer::singleShot(0)`), because the daemon may just be shutting down.
- The name of the kernel module is hard-coded nowhere in the kit nor in `ProviderModule`, `ModuleMachineInformation` only filters `LEGION_MODULE_NAME` for its notification.

### 9.7 Timer → notification

```mermaid
sequenceDiagram
    participant P as Kit::DataProvider
    participant H as ModuleHost
    participant T as QTimer
    participant M as ProviderModule

    P->>H: startTimer(interval) → addTimer(interval, callback)
    H->>T: new QTimer, start
    T-->>H: timeout
    H->>P: callModule("timer") → timerEvent()
    P->>M: dataProviderEvent(event) (sink from attach)
    M->>M: notificationFor(providerEvent)
    M->>H: notify(payload)
    Note over H: further the same as in 9.6 (ModuleHost::notification → … → GUI)
```

### 9.8 Settings (start, saving, shutdown)

```mermaid
sequenceDiagram
    participant DSM as DaemonSettingsManager
    participant DPM as DataProviderManager
    participant A as ModuleDataProviderAdapter
    participant S as ModuleSettingsStorage
    participant M as ProviderModule
    participant P as Kit::DataProvider

    DSM->>DSM: loadDaemonSettings(), SettingsLoaderPowerProfiles (saved CUSTOM profile?)
    DSM->>DPM: persistentModules() = RUNNING modules with persistent, sorted by order
    loop every module (customOnly only with the CUSTOM profile)
        DSM->>A: loadSettings()
        A->>S: ModuleSettingsStorage(settingsGroup)
        A->>M: callModule("load settings") → loadSettings(storage)
        M->>M: readSettings(storage) → message (empty = nothing is set)
        M->>P: deserializeAndSetData(message) → settable(message, REQUEST)
    end
    Note over DSM,P: saving (saveAllSettings / saveAllSettingsOnExit):<br/>A.saveSettings → M.saveSettings → P.settableData(P.serializeAndGetData(), STATE) → writeSettings(storage)
    Note over A: exceptions from the settings are only logged
```

#### Profiles

The profiles are saved and applied by the daemon, the GUI has no saving of its own (`DataType::PROFILES`, `Profiles.proto`, `DataProviderProfiles`):

- GET returns the list of the profiles (name, description). SET sends `ProfileCommand` (`SAVE`, `LOAD`, `DELETE`) and the answer is the list of the profiles after the command. An invalid name or a non-existent profile returns ERROR_RESPONSE.
- A profile is the same settings of the modules as the saved settings of the daemon, only in the groups `Profiles/<name>/<settingsGroup>` of the file `LenovoLegion-Daemon.ini` (`SettingsProfiles::prefix`). `DaemonSettingsManager` has one path for both: `applyModuleSettings(prefix)` and `storeModuleSettings(prefix)`, i.e. the order of the modules, `customOnly` by the saved `PowerProfile` and `settableData`.
- `SAVE` first deletes the whole profile, so no old values remain in it after an overwrite.
- The name must not be empty, start or end with a space, contain a slash or a backslash and have more than 64 characters.
- The old GUI profiles in `LenovoLegionGui.ini` (`Profile_<name>`) are not converted.

#### What can be set (`settableData`)

The rules which fields of a message can be written to the hardware are only in the provider (`Kit::DataProvider::settableData`, for `IntelMSR` in `ModuleIntelMSR::settable`). They are used in two cases:

- **Write (`deserializeAndSetData`):** only `settable(request, REQUEST)` is written. This applies to a direct write from the GUI, loading of a GUI profile and loading of the daemon settings. A skipped field is logged as a warning, the other fields are written.
- **Saving:** only `settableData(current state, STATE)` is saved. A skipped field is logged as debug only. A field that is not written does not overwrite a previously saved value.

Rules:

- Read-only fields (descriptors, `supported`, `available_governors`, topology IDs etc.) are removed without a log.
- An invalid value is removed and logged by `skipField`.
- The limits are always taken from the hardware, not from the request, because the request contains only the values.
- `writeSettings` saves only the fields present in the message (`has_*`).
- The GUI does not know the values of the kernel. What can be set is told by the data: `supported`, ranges, `steps`, `supported_profiles`, `available_governors` and for string values a list from the same rule (`CPUSMT.settable_controls`, `CPUPState.settable_statuses`).

| Module | Only this is written |
|-------|---------------|
| CPUSMT | `control` `on`/`off`, and only when the current state is `on`/`off` (not `forceoff`, `notsupported`, `notimplemented`). `on` means "SMT runs": with `control=on` and `active=0` (all sibling threads disabled in CPUOptions) the daemon writes `off` and then `on`. This state is saved as `off`. |
| CPUOptions | `online` only for a CPU with the file `online` (CPU0 cannot be disabled), a governor from `scaling_available_governors` of an enabled CPU, at most as many CPUs as there are |
| CPUFrequency | `scaling_min/max_freq` in the range `cpuinfo_min/max_freq` of an enabled CPU |
| CPUPState | `status` `active`/`passive` (not `off`), `min/max_perf_pct` in the range 0–100 |
| CPUAmdPState | `status` `active`/`guided`/`passive` (not `disable`), `boost` only with a boost file, `energy_performance_preference` one of `energy_performance_available_preferences` of the mode set before it |
| CPUPower, GPUPower | a value supported in the descriptor `POWER_PROFILE_CUSTOM`, one of `steps`, or in the range `<min_value,max_value>` (the same as the GUI) |
| FanCurve | the whole curve, 10 points with a level 0–10 |
| FanOption, Other, PowerProfile (Fn+Q) | only when the feature is `supported` |
| PowerProfile | a profile from `supported_profiles` (not `UNKNOWN`) |
| OtherGpuSwitch | a valid mode and supported `gsync` and `igpu_mode`, a request without a mode writes nothing |
| NvidiaNvml | offsets in the range from the device, only when there is an NVIDIA GPU |
| IntelMSR | a supported plane, an offset in the range `<-max_undervolt,max_overvolt>` |

### 9.9 Error boundaries

| Place | Catches | Consequence |
|-------|---------|----------|
| `ModuleLoader::loadModules` | dlopen error, missing symbol, `checkInfo`, duplicate name / dataType | the module is not loaded, the others are |
| `ModuleDataProviderAdapter::init` (`callModule`) | exception from `IModule::init` | module FAILED, GET/SET returns ERROR_RESPONSE |
| `ProtocolProcessor::processRequest` | exception from `get`/`set` | ERROR_RESPONSE, the client stays connected |
| `ModuleHost::callModule` | exception from a kernel event, timer, settings, `clean` | only a log |
| `ProtocolProcessorBase::readyReadHandlerSlot` | exception while reading a message of the client, e.g. `ProtocolParser::validateHeader` (length outside 0..1 MiB), data on the notification socket | only this client is disconnected (`dropClient`) |
| `Application::acceptConnection` | error while creating the processor of a new connection | the connection is dropped, the daemon keeps running |
| `Application::notify` | other exceptions from the event loop | only a log, the clients stay connected |

## 10. Phase B: modules defined outside of the framework (plan, 2026-11-14)

**Goal of the author:** a general framework for controlling a PC, the modules define what is controlled (e.g. AMD CPUs,
other notebooks), not only Lenovo Legion. A new module is only a `.so` (with its `.proto`) in `modules/`: no change of the
daemon framework, of `MessageRegistry.proto` or of the GUI. The GUI learns the module from `MODULES` and shows its data on
generic pages.

**Idea:** the GUI already works with the messages by protobuf reflection (`DataSource`, `Reflection`, `FieldModel`), the
generated classes are used only to create the message. With the descriptor of the message from the daemon the GUI creates
it dynamically (`DynamicMessageFactory`) and the rest of the GUI stays.

Steps:

1. **B1 – descriptor in the module:** the build of a module creates `protoc --descriptor_set_out --include_imports` of its
   `.proto` (`FileDescriptorSet`) embedded into the `.so`; `Module::Info` gets `descriptorSet` (bytes), the names of the
   messages `message` / `request` / `command` and the reload rules (today the annotations of `MessageRegistry`). `ABI_VERSION`
   of the SDK is increased, modules without a descriptor work by `legacyDataType`.
2. **B2 – numbers by name:** the built-in modules keep 0–21 (`legacyDataType`, an older GUI keeps working); a module without
   `legacyDataType` gets a number from 64 by the alphabetical order of the names (stable between starts with the same set of
   modules). The message header stays `quint8`.
3. **B3 – `MODULES` with the descriptions:** `ModuleList.Module` gets the names of the messages and the reload rules; the
   descriptors by a separate request `MODULE_DESCRIPTOR(name)` (small list), the GUI asks only for unknown modules.
4. **B4 – GUI by module names:** `DataSource.module: "IntelMSR"` (number and message from the list), `dataType: "CPU_POWER"`
   stays as an alias of the built-in modules (pages unchanged). A module with a descriptor: `DescriptorPool` from its
   `FileDescriptorSet`, dynamic message; built-in modules keep the compiled classes. A new module is shown on a generic page
   (`AutoSection`, all fields by `(legion.ui.field)`); an own QML page of a module is an optional later step.
5. **B5 – notifications of a module:** generic notification `{module, payload}` (ch. 2.5) instead of the central enum
   `Notification.Action`, the reload rules in the description of the module; the built-in notifications stay.

Risks:

- **UI annotations of a dynamic descriptor:** custom options (`(legion.ui.field)`) of a dynamically built pool are unknown
  fields, not extensions; the options of every field are serialized again and parsed into the generated `FieldOptions` with
  the extension registry of `UiOptions.proto` (known technique, the most complex part).
- **Security:** the descriptor comes from a module loaded by the root daemon after the check of its owner and permissions;
  it is data, not code. Own QML pages of modules would be code in the GUI – only optional and later.
- **Compatibility:** test old daemon + new GUI and new daemon + old GUI (`legacyDataType` keeps both working).

Cheapest first step preparing everything else: **B4 without dynamic messages** – `DataSource.module` as an alias of
`dataType`, pages written by module names. Size of B1–B4: 3–4 larger commits (comparable with the generic GUI), B5 separate.
