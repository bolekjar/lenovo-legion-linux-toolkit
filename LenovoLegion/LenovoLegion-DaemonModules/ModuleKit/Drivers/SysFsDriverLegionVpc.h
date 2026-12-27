// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once


#include "../SysFsDriver.h"
#include "SysFsDriverLegion.h"

namespace LenovoLegionDaemon::Kit {

/*
 * Features of the ACPI device VPC2004 (lenovo_legion legion-acpi-vpc.c): conservation mode, rapid charge,
 * USB charging, Fn lock, camera power. Every feature is optional (directory of the feature exists, its supported is 1).
 */
class SysFsDriverLegionVpc : public SysFsDriver
{
public:

    class Vpc {
    public:

        /*
         * A feature on / off (<name>_current_value, <name>_supported: 1 when the firmware supports it; the kernel
         * verifies a write and sets it to 0 when the firmware ignored the write)
         */
        class Feature {
        public:
            Feature(const SysFsDriver::DescriptorType& descriptor,const QString& name) :
                m_current_value(descriptor.value(name + "_current_value")),
                m_supported(descriptor.value(name + "_supported"))
            {}

            bool exists() const { return !m_current_value.empty() && !m_supported.empty(); }

            // Throw when they can not be read (the current value of a feature which is not supported)
            bool supported() const;
            bool enabled() const;

            void setEnabled(bool enabled) const;

        private:
            const std::filesystem::path m_current_value;
            const std::filesystem::path m_supported;
        };

        explicit Vpc(const SysFsDriver::DescriptorType& descriptor) :
            m_conservationMode(descriptor,"conservation_mode"),
            m_usbCharging(descriptor,"usb_charging"),
            m_fnLock(descriptor,"fn_lock"),
            m_cameraPower(descriptor,"camera_power"),
            m_rapidCharge(descriptor,"rapid_charge")
        {}

        const Feature& conservationMode() const { return m_conservationMode; }
        const Feature& usbCharging() const      { return m_usbCharging; }
        const Feature& fnLock() const           { return m_fnLock; }
        const Feature& cameraPower() const      { return m_cameraPower; }
        const Feature& rapidCharge() const      { return m_rapidCharge; }

    private:
        const Feature m_conservationMode;
        const Feature m_usbCharging;
        const Feature m_fnLock;
        const Feature m_cameraPower;
        const Feature m_rapidCharge;
    };

    using View = Vpc;

    /*
     * EVENT_TYPE of the uevents of the class device (legion-common.h, order of the features)
     */
    enum class EventType : int {
        CONSERVATION_MODE = 3000,
        USB_CHARGING      = 3001,
        FN_LOCK           = 3002,
        CAMERA_POWER      = 3003,
        RAPID_CHARGE      = 3004
    };

public:

    SysFsDriverLegionVpc();

    ~SysFsDriverLegionVpc() override = default;

    virtual void init() override;

    void handleKernelEvent(const KernelEvent::Event &event) override;

public:

    static constexpr const char* DRIVER_NAME =  "legion_acpi_vpc";
    static constexpr const char* MODULE_NAME =  LEGION_MODULE_NAME;

    /*
     * Class device of the features (uevents add, remove, change)
     */
    static constexpr const char* SUBSYSTEM   =  "legion-firmware-attributes";
    static constexpr const char* SYS_NAME    =  "legion-vpc-0";
};

}
