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

namespace LenovoLegionDaemon::Kit {


class SysFsDriverLegionHWMon : public SysFsDriver
{
public:


    /*
     * The fans and the temperatures of the hwmon "legion" (one descriptor for each fan or temperature number)
     */
    class HWMon {
    public:

        class Fan {
        public:
            explicit Fan(const DescriptorType& descriptor);

            QString label() const;
            quint32 speed() const;      // rpm
            quint32 minSpeed() const;
            quint32 maxSpeed() const;

        private:
            const std::filesystem::path m_input;
            const std::filesystem::path m_min;
            const std::filesystem::path m_max;
            const std::filesystem::path m_label;
        };

        class Temp {
        public:
            explicit Temp(const DescriptorType& descriptor);

            QString label() const;
            quint32 value() const;      // as the driver gives it

        private:
            const std::filesystem::path m_input;
            const std::filesystem::path m_label;
        };

        explicit HWMon(const DescriptorsInVectorType& descriptorInVector);

        const std::vector<Fan>&  fans() const  { return m_fans; }
        const std::vector<Temp>& temps() const { return m_temps; }

    private:
        std::vector<Fan>  m_fans;
        std::vector<Temp> m_temps;
    };

    using View = HWMon;

public:

    SysFsDriverLegionHWMon();

    ~SysFsDriverLegionHWMon() override = default;

    /*
     * Init Driver
     */
    virtual void init() override;
public:

    /*
     * Driver name, system driver __ prefix is used to mark  system driver no modprobe loadable
     */
    static constexpr const char* DRIVER_NAME =  "hwmon";
    static constexpr const char* MODULE_NAME =  LEGION_MODULE_NAME;

};

}
