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

namespace LenovoLegionDaemon::Kit {

class SysFsDriverLegionGameZone : public SysFsDriver
{
public:

    struct GameZone {

        struct SmartFan {

            SmartFan(const SysFsDriver::DescriptorType& descriptor) :
                m_current_value(descriptor["smart_fan_current_value"]),
                m_display_name(descriptor["smart_fan_display_name"]),
                m_supported(descriptor["smart_fan_supported"]),
                m_extreme_supported(descriptor["smart_fan_extreme_supported"])
            {}

            const std::filesystem::path m_current_value;
            const std::filesystem::path m_display_name;
            const std::filesystem::path m_supported;
            const std::filesystem::path m_extreme_supported;
        };

        struct DisableTP {

            DisableTP(const SysFsDriver::DescriptorType& descriptor) :
                m_current_value(descriptor["disable_tp_current_value"]),
                m_display_name(descriptor["disable_tp_display_name"]),
                m_supported(descriptor["disable_tp_supported"])
            {}

            const std::filesystem::path m_current_value;
            const std::filesystem::path m_display_name;
            const std::filesystem::path m_supported;
        };

        struct DisableWinKey {

            DisableWinKey(const SysFsDriver::DescriptorType& descriptor) :
                m_current_value(descriptor["disable_win_key_current_value"]),
                m_display_name(descriptor["disable_win_key_display_name"]),
                m_supported(descriptor["disable_win_key_supported"])
            {}

            const std::filesystem::path m_current_value;
            const std::filesystem::path m_display_name;
            const std::filesystem::path m_supported;
        };

        struct Gsync {

            Gsync(const SysFsDriver::DescriptorType& descriptor) :
                m_current_value(descriptor["gsync_current_value"]),
                m_display_name(descriptor["gsync_display_name"]),
                m_supported(descriptor["gsync_supported"])
            {}

            const std::filesystem::path m_current_value;
            const std::filesystem::path m_display_name;
            const std::filesystem::path m_supported;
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

        struct Other {

            Other(const SysFsDriver::DescriptorType& descriptor) :
                get_power_charge_mode(descriptor["other_get_power_charge_mode"]),
                get_thermal_mode(descriptor["other_get_thermal_mode"]),
                is_ac_fit_for_oc(descriptor["other_is_ac_fit_for_oc"]),
                set_light_control_owner(descriptor["other_set_light_control_owner"])
            {}

            const std::filesystem::path  get_power_charge_mode;
            const std::filesystem::path  get_thermal_mode;
            const std::filesystem::path  is_ac_fit_for_oc;          // 1: the adapter can supply the full power
            const std::filesystem::path  set_light_control_owner;   // 1: the lights are set by the application, 0: by the keyboard (ITE); empty path without it
        };

        explicit GameZone(const SysFsDriver::DescriptorType& descriptor) :
            m_smartFan(descriptor),
            m_other(descriptor),
            m_disableTP(descriptor),
            m_disableWinKey(descriptor),
            m_gsync(descriptor),
            m_igpuMode(descriptor),
            m_dgpu(descriptor)
        {}

        const SmartFan      m_smartFan;
        const Other         m_other;
        const DisableTP     m_disableTP;
        const DisableWinKey m_disableWinKey;
        const Gsync         m_gsync;
        const IGPUMode      m_igpuMode;
        const Dgpu          m_dgpu;

        // The view of the converted parts (ModulesDesign.md 2.7: IGPUMode, Dgpu)
        const IGPUMode& igpuMode() const { return m_igpuMode; }
        const Dgpu&     dgpu() const     { return m_dgpu; }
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
    static constexpr const char* MODULE_NAME =  LEGION_MODULE_NAME;


};

}
