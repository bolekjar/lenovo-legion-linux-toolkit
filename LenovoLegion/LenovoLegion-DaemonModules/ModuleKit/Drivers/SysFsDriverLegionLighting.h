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

#include <optional>

namespace LenovoLegionDaemon::Kit {

/*
 * Lights of the firmware (lenovo_legion legion-wmi-lighting.c, LENOVO_LIGHTING_METHOD): Y logo, ports, the white
 * keyboard backlight. Every light is optional (the directory of the light exists only when the firmware controls it,
 * e.g. the Y logo and the white keyboard backlight of Legion 5 15ACH6H).
 */
class SysFsDriverLegionLighting : public SysFsDriver
{
public:

    class Lighting {
    public:

        /*
         * A light on / off (<name>_current_value, <name>_supported: 1 when the firmware supports it), without its
         * files when the firmware does not control it
         */
        class Light {
        public:
            Light(const SysFsDriver::DescriptorType& descriptor,const QString& name) :
                m_current_value(descriptor.value(name + "_current_value")),
                m_supported(descriptor.value(name + "_supported"))
            {}

            bool exists() const { return !m_current_value.empty() && !m_supported.empty(); }

            // Throw when they can not be read
            bool supported() const;
            bool enabled() const;

            void setEnabled(bool enabled) const;

        private:
            const std::filesystem::path m_current_value;
            const std::filesystem::path m_supported;
        };

        /*
         * The keyboard backlight: 0 off .. its maximal level
         */
        class Backlight {
        public:
            explicit Backlight(const SysFsDriver::DescriptorType& descriptor) :
                m_light(descriptor,"keyboard_backlight"),
                m_current_value(descriptor.value("keyboard_backlight_current_value")),
                m_max_value(descriptor.value("keyboard_backlight_max_value"))
            {}

            bool exists() const    { return m_light.exists(); }
            bool supported() const { return m_light.supported(); }

            // Throws when it can not be read
            quint32 level() const;
            void    setLevel(quint32 level) const;

            // The maximal level of the firmware, empty without it (older kernel module) or when it can not be read
            std::optional<quint32> maxLevel() const;

        private:
            const Light                 m_light;
            const std::filesystem::path m_current_value;
            const std::filesystem::path m_max_value;
        };

        explicit Lighting(const SysFsDriver::DescriptorType& descriptor) :
            m_logoLight(descriptor,"logo_light"),
            m_portsLight(descriptor,"ports_light"),
            m_keyboardBacklight(descriptor)
        {}

        const Light&     logoLight() const         { return m_logoLight; }
        const Light&     portsLight() const        { return m_portsLight; }
        const Backlight& keyboardBacklight() const { return m_keyboardBacklight; }

    private:
        const Light     m_logoLight;
        const Light     m_portsLight;
        const Backlight m_keyboardBacklight;
    };

    using View = Lighting;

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
