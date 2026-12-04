// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

/*
 * Interface of one module (one feature, e.g. IntelMSR, including its internal sysfs drivers).
 *
 * Rules:
 *  - all methods are called from the daemon event loop thread,
 *  - methods may throw, the framework catches every call:
 *      init()            -> module is FAILED, other modules run,
 *      get()/set()       -> ERROR_RESPONSE to the client, the connection stays open,
 *      other methods     -> logged,
 *  - invalid values in set() should be logged and ignored, not thrown (the GUI re-reads the values after set),
 *  - the module must not keep references to the host after clean().
 */

#include "ModuleTypes.h"

namespace LenovoLegionDaemon::Module {

class IModuleHost;

class LEGION_MODULE_VISIBLE IModule
{
public:

    struct SettingsPolicy
    {
        bool persistent = false;  // module saves and restores settings
        int  order      = 100;    // order of restoring on start, lower first (PowerProfile = 0)
        bool customOnly = false;  // restore only when CUSTOM power profile is saved (FanCurve, CPUPower, GPUPower)

        /*
         * The device keeps no state, the settings are its only memory (e.g. the presets of the 4-zone keyboard): saved
         * after every set and on IModuleHost::saveSettings(), also without "save settings on exit", and loaded on every
         * start (loadState() without "apply settings on start")
         */
        bool deviceMemory = false;
    };

public:

    virtual ~IModule() = default;


    /*
     * Lifecycle
     */

    /* Detect hardware, register kernel event filters and timers. Throw if the module can not run. */
    virtual void init()  = 0;

    /* Release everything acquired in init() (timers are removed by the framework) */
    virtual void clean() = 0;

    /* Hardware is available (e.g. kernel module is loaded), unavailable module answers get() with empty data */
    virtual bool isAvailable() const = 0;


    /*
     * Data, request and response are messages defined by the module (protobuf), the framework does not know them
     */

    /* GET_DATA_REQUEST, request may be empty */
    virtual QByteArray get(const QByteArray& request) = 0;

    /* SET_DATA_REQUEST */
    virtual QByteArray set(const QByteArray& request) = 0;


    /*
     * Kernel events of the subsystems registered by IModuleHost::addKernelEventFilter
     */
    virtual void onKernelEvent(const KernelEvent&) {}

    /*
     * Kernel module loaded / removed, called for every module with a filter for subsystem "module":
     *  - loaded: once the drivers of the kernel module are ready in all modules (a module still initializing them
     *    reports it by IModuleHost::kernelModuleWaiting, e.g. sysfs files are created a while after the event),
     *  - removed: at once (after onKernelEvent of the remove event was delivered to all modules).
     */
    virtual void onKernelModule(const QString& /*name*/,bool /*loaded*/) {}


    /*
     * Settings
     */
    virtual SettingsPolicy settingsPolicy() const        { return {}; }

    /* Read saved settings and apply them to the hardware */
    virtual void loadSettings(const ISettingsStorage&)   {}

    /*
     * Read saved settings (a profile) and check them against the hardware without applying them: values which can not
     * be set on this hardware are reported by IModuleHost::reportSkipped (conditions which the settings change
     * themselves, e.g. a CPU switched on by the same settings, or the charger, are not checked)
     */
    virtual void checkSettings(const ISettingsStorage&)  {}

    /*
     * Saved settings (a profile) as the message of the module (the same as get()/set()), empty without them: shown to the
     * user, nothing is applied
     */
    virtual QByteArray savedSettings(const ISettingsStorage&) { return {}; }

    /* Read current state of the hardware and save it */
    virtual void saveSettings(ISettingsStorage&)         {}

    /* SettingsPolicy::deviceMemory: read saved settings without applying them (start without "apply settings on start") */
    virtual void loadState(const ISettingsStorage&)      {}
};

}
