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
 * Lights of the firmware (lenovo_legion legion-wmi-lighting.c, LENOVO_LIGHTING_METHOD): Y logo, ports, the white
 * keyboard backlight. Every light is optional (the directory of the light exists only when the firmware controls it,
 * e.g. the Y logo and the white keyboard backlight of Legion 5 15ACH6H).
 */
class SysFsDriverLegionLighting : public SysFsDriver
{
public:

    struct Lighting {

        struct Light {

            Light(const SysFsDriver::DescriptorType& descriptor,const QString& name) :
                m_current_value(descriptor.value(name + "_current_value")),
                m_supported(descriptor.value(name + "_supported"))
            {}

            bool exists() const { return !m_current_value.empty() && !m_supported.empty(); }

            const std::filesystem::path m_current_value;
            const std::filesystem::path m_supported;
        };

        explicit Lighting(const SysFsDriver::DescriptorType& descriptor) :
            m_logoLight(descriptor,"logo_light"),
            m_portsLight(descriptor,"ports_light"),
            m_keyboardBacklight(descriptor,"keyboard_backlight"),
            m_keyboardBacklightMax(descriptor.value("keyboard_backlight_max_value"))
        {}

        const Light m_logoLight;
        const Light m_portsLight;

        /*
         * The keyboard backlight: 0 off .. its maximal level
         */
        const Light                 m_keyboardBacklight;
        const std::filesystem::path m_keyboardBacklightMax;
    };

    /*
     * EVENT_TYPE of the uevents of the class device (legion-common.h, order of the lights)
     */
    enum class EventType : int {
        LOGO_LIGHT         = 5000,
        PORTS_LIGHT        = 5001,
        KEYBOARD_BACKLIGHT = 5002
    };

public:

    SysFsDriverLegionLighting();

    ~SysFsDriverLegionLighting() override = default;

    virtual void init() override;

    void handleKernelEvent(const KernelEvent::Event &event) override;

public:

    static constexpr const char* DRIVER_NAME =  "legion_wmi_lighting_method";
    static constexpr const char* MODULE_NAME =  LEGION_MODULE_NAME;

    /*
     * Class device of the lights (uevents add, remove, change)
     */
    static constexpr const char* SUBSYSTEM   =  "legion-firmware-attributes";
    static constexpr const char* SYS_NAME    =  "legion-wmi-lighting-0";
};

}
