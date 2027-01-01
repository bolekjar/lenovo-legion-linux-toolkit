// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once


#include "../SysFsDriver.h"
#include "SysFsDriverLegion.h"

#include "../PciAddress.h"

#include <chrono>
#include <optional>

#include <sys/types.h>

namespace LenovoLegionDaemon::Kit {

class SysFsDriverLegionGameZone : public SysFsDriver
{
public:

    /*
     * The view of the driver (ModulesDesign.md 2.7), made by SysFsDriverManager::view<>() / find<>(): keep it while its
     * parts are used (they are its members)
     */
    class GameZone {
    public:

        /*
         * A firmware attribute of the game zone (<name>/current_value, <name>/supported), empty paths without it on the
         * firmware
         */
        class Attribute {
        public:
            Attribute(const SysFsDriver::DescriptorType& descriptor,const QString& name) :
                m_current_value(descriptor.value(name + "_current_value")),
                m_supported(descriptor.value(name + "_supported"))
            {}

            // The firmware has the attribute
            bool exists() const { return !m_current_value.empty(); }

            // supported > 0, false without the attribute; throws when it can not be read
            bool supported() const;

            // The value, throws when it can not be read; optionalValue empty then
            int                value() const;
            std::optional<int> optionalValue() const;

            void set(int value) const;

        private:
            const std::filesystem::path m_current_value;
            const std::filesystem::path m_supported;
        };

        /*
         * A switch of the game zone (StateONOFF of the kernel module: 0 off, 1 on)
         */
        class Switch {
        public:
            Switch(const SysFsDriver::DescriptorType& descriptor,const QString& name) :
                m_attribute(descriptor,name)
            {}

            bool exists() const    { return m_attribute.exists(); }
            bool supported() const { return m_attribute.supported(); }

            // Throws when it can not be read
            bool enabled() const              { return m_attribute.value() == 1; }
            void setEnabled(bool enabled) const { m_attribute.set(enabled ? 1 : 0); }

        private:
            const Attribute m_attribute;
        };

        /*
         * The thermal mode (power mode) set by the smart fan of the firmware (the effective one by the kernel driver)
         */
        class SmartFan {
        public:
            explicit SmartFan(const SysFsDriver::DescriptorType& descriptor) :
                m_attribute(descriptor,"smart_fan"),
                m_extreme_supported(descriptor.value("smart_fan_extreme_supported")),
                m_owner(descriptor.value("smart_fan_owner")),
                m_last_writer(descriptor.value("smart_fan_last_writer")),
                m_last_refused(descriptor.value("smart_fan_last_refused"))
            {}

            bool exists() const    { return m_attribute.exists(); }
            bool supported() const { return m_attribute.supported(); }

            // Throws when it can not be read; optionalMode empty then
            ThermalMode                mode() const { return static_cast<ThermalMode>(m_attribute.value()); }
            std::optional<ThermalMode> optionalMode() const;

            /*
             * Throws when the kernel refused it; owned by another process (exclusive control, /dev/legion-power-mode)
             * with its name
             */
            void setMode(ThermalMode mode) const;

            // The extreme mode is supported (throws when it can not be read)
            bool extremeSupported() const;

            /*
             * A process which changed or was refused to change the thermal mode (smart_fan/last_writer, last_refused
             * of the kernel module)
             */
            struct Writer {
                pid_t       tgid = 0;
                quint64     timeNs = 0;     // CLOCK_BOOTTIME
                ThermalMode mode = ThermalMode::Balanced;
                QString     comm;
            };

            // The process which owns the thermal mode (smart_fan/owner: holds /dev/legion-power-mode open)
            struct Owner {
                pid_t   tgid = 0;
                QString comm;
            };

            // Empty without an owner, without the attribute (older kernel module) or when it can not be read
            std::optional<Owner> owner() const;

            // The kernel module records the writers (an older one does not)
            bool writersSupported() const { return !m_last_writer.empty(); }

            // Empty without a writer, without the attribute or when it can not be read
            std::optional<Writer> lastWriter() const  { return readWriter(m_last_writer); }
            std::optional<Writer> lastRefused() const { return readWriter(m_last_refused); }

        private:
            static std::optional<Writer> readWriter(const std::filesystem::path& path);

            const Attribute             m_attribute;
            const std::filesystem::path m_extreme_supported;
            const std::filesystem::path m_owner;
            const std::filesystem::path m_last_writer;
            const std::filesystem::path m_last_refused;
        };

        /*
         * The methods of the other interface of the game zone: the charge mode, the thermal mode of the firmware, the power
         * of the adapter, the owner of the lights
         */
        class Other {
        public:
            explicit Other(const SysFsDriver::DescriptorType& descriptor) :
                m_power_charge_mode(descriptor.value("other_get_power_charge_mode")),
                m_thermal_mode(descriptor.value("other_get_thermal_mode")),
                m_ac_fit_for_oc(descriptor.value("other_is_ac_fit_for_oc")),
                m_light_control_owner(descriptor.value("other_set_light_control_owner"))
            {}

            // Battery.PowerChargeMode, empty without it or when it can not be read
            std::optional<int> powerChargeMode() const;

            // GetThermalMode (the older firmware reports custom as performance), throws when it can not be read
            ThermalMode thermalMode() const;

            // The adapter can supply the full power (IsACFitForOC: 0 for a USB-C or a smaller adapter), empty without it
            std::optional<bool> acFitForOc() const;

            // The lights set by the application (true) or by the keyboard (ITE), without it on the firmware
            bool hasLightControlOwner() const { return !m_light_control_owner.empty(); }
            void setLightControlOwner(bool application) const;

        private:
            const std::filesystem::path m_power_charge_mode;
            const std::filesystem::path m_thermal_mode;
            const std::filesystem::path m_ac_fit_for_oc;
            const std::filesystem::path m_light_control_owner;   // 1: the application, 0: the keyboard (ITE)
        };

        /*
         * The iGPU mode of the firmware (0 Default, 1 iGPU only, 2 Auto), without the attribute on the firmware without it
         */
        class IGPUMode {
        public:
            explicit IGPUMode(const SysFsDriver::DescriptorType& descriptor) :
                m_current_value(descriptor.value("igpu_mode_current_value")),
                m_supported(descriptor.value("igpu_mode_supported"))
            {}

            // The firmware has it (the attribute, its supported > 0)
            bool supported() const;

            // The mode, empty without the attribute or when it can not be read
            std::optional<int> current() const;

            void set(int mode) const;

        private:
            const std::filesystem::path m_current_value;
            const std::filesystem::path m_supported;
        };

        /*
         * dGPU of the firmware (gpu/dgpu_hwid: "PCI\\VEN_10DE&DEV_2C58&...", only with a vendor and a device), its
         * device on the PCI bus (/sys/bus/pci/devices/..., not there when it is switched off in the BIOS or removed in
         * iGPU only / Auto on the battery; followed by the events of the PCI bus) and the notification of the firmware
         * whether the system sees the dGPU (gpu/notify_dgpu_satus, NotifyDGPUStatus: 1 present, 0 not; after the iGPU
         * mode Default the firmware brings the dGPU back only with it)
         */
        class Dgpu {
        public:
            explicit Dgpu(const SysFsDriver::DescriptorType& descriptor) :
                m_hwid(descriptor.value("dgpu_hwid")),
                m_device(descriptor.value("dgpu_device")),
                m_notify(descriptor.value("dgpu_notify"))
            {}

            // The firmware has a dGPU (its hardware ID)
            bool known() const { return !m_hwid.empty(); }

            // The dGPU is on the PCI bus
            bool present() const { return !m_device.empty(); }

            // Its address on the PCI bus, empty when it is not there
            std::optional<PciAddress> address() const;

            /*
             * The hardware ID without the subsystem ("...&SUBSYS_FFFFFFFF"): the BIOS switched the dGPU off (GPU Working
             * Mode Integrated, 16IAX10H; a dGPU removed in iGPU only keeps its subsystem)
             */
            bool withoutSubsystem() const;

            // The firmware can be notified (NotifyDGPUStatus)
            bool canNotify() const { return !m_notify.empty(); }
            void notify(bool present) const;

            enum class Removal {
                DONE,       // the script ended: the NVIDIA driver unloaded, the functions removed (the event of the PCI bus)
                IN_USE,     // the NVIDIA driver is in use (modprobe failed), nothing removed
                HUNG,       // the script did not end in the timeout (the NVIDIA driver hangs in its unload)
                FAILED      // not started, the error set
            };

            /*
             * The dGPU removed from the PCI bus (all functions of its slot: the GPU and its HDMI audio) in a process of
             * its own, the NVIDIA driver unloaded first (the kernel blocks the removal of the GPU bound to nvidia /
             * nvidia_drm, the remove never returns: measured on Ubuntu); the steps in the journal (lenovo-legion-daemon,
             * `label` before them).
             *
             * Waits for the process at most `timeout`: nothing else of the daemon runs meanwhile, mainly no write to the
             * firmware. The NVIDIA driver (620.85) deadlocks in its unload when the firmware notifies NVPCF (\_SB.NPCF,
             * the power mode, the GPU limits: WMAE, EC queries) at that moment: RmShutdownAdapter holds the RM lock and
             * waits for the ACPI notifications, the handler of NVPCF waits for the RM lock (16IAX10H, the saved settings
             * applied right after the removal started). A hung process is left (never killed: it can not be).
             */
            Removal remove(const QString& label,std::chrono::milliseconds timeout,QString& error) const;

            /*
             * An NVIDIA module hangs in its unload (/sys/module/<module>/initstate "going"): it never ends, the dGPU
             * stays until a restart
             */
            static bool driverUnloadHung();

            /*
             * The PCI bus scanned again (a dGPU powered on again by the firmware is found)
             */
            static bool rescan(QString& error);

        private:
            const std::filesystem::path m_hwid;
            const std::filesystem::path m_device;
            const std::filesystem::path m_notify;
        };

        explicit GameZone(const SysFsDriver::DescriptorType& descriptor) :
            m_smartFan(descriptor),
            m_other(descriptor),
            m_disableTouchPad(descriptor,"disable_tp"),
            m_disableWinKey(descriptor,"disable_win_key"),
            m_gsync(descriptor,"gsync"),
            m_igpuMode(descriptor),
            m_dgpu(descriptor)
        {}

        const SmartFan&  smartFan() const        { return m_smartFan; }
        const Other&     other() const           { return m_other; }
        const Switch&    disableTouchPad() const { return m_disableTouchPad; }   // on: the touchpad disabled
        const Switch&    disableWinKey() const   { return m_disableWinKey; }     // on: the Windows key disabled
        const Attribute& gsync() const           { return m_gsync; }             // G-Sync (the MUX: dGPU only)
        const IGPUMode&  igpuMode() const        { return m_igpuMode; }
        const Dgpu&      dgpu() const            { return m_dgpu; }

    private:

        const SmartFan  m_smartFan;
        const Other     m_other;
        const Switch    m_disableTouchPad;
        const Switch    m_disableWinKey;
        const Attribute m_gsync;
        const IGPUMode  m_igpuMode;
        const Dgpu      m_dgpu;
    };

    using View = GameZone;

public:

    SysFsDriverLegionGameZone();

    ~SysFsDriverLegionGameZone() override = default;

    /*
     * Init Driver
     */
    virtual void init() override;

    void handleKernelEvent(const KernelEvent::Event &event) override;

public:

    /*
     * Driver name, system driver __ prefix is used to mark  system driver no modprobe loadable
     */
    static constexpr const char* DRIVER_NAME =  "legion_wmi_gamezone";
    static constexpr const char* POWER_MODE_REFUSED = "power_mode_refused";    // DRIVER_SPECIFIC: "<mode> <pid> <process>"
    static constexpr const char* MODULE_NAME =  LEGION_MODULE_NAME;


};

}
