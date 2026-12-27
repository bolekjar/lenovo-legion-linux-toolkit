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
#include "LegionFirmwareSwitch.h"

#include <map>


namespace LenovoLegionDaemon::Kit {

class SysFsDriverLegionFanMode : public SysFsDriver
{
public:

    enum LegionVmiFanModeEventType : int {
        LENOVO_WMI_FAN_CURVE				= 2000,
        LENOVO_WMI_FAN_FULL_SPEED			= 2001
    };

public:

    class FanMode {
    public:

        class FanCurve {
        public:

            /*
             * The default tables of the modes (cpu, gpu: not on the older firmware, its fan table has no mode;
             * cpusen, sys: optional)
             */
            enum class Table { CPU, GPU, CPUSEN, SYS };

            // The values of the steps of a default table: step -> values (fan levels or sensor temperatures)
            using Steps = std::map<quint32,QList<quint32>>;

            explicit FanCurve(const DescriptorType& descriptor);

            // The kernel driver has the fan curve (not when the firmware has none: Legion 5 15ACH6H)
            bool exists() const;

            // The 10 points of the custom mode, empty when the firmware can not read them (older firmware); throws
            QList<int> points() const;
            void       setPoints(const std::vector<quint8>& points) const;

            // The limits of the levels of the points of the firmware, optional (older kernel module)
            bool           hasLimits() const;
            QList<quint32> minValues() const;
            QList<quint32> maxValues() const;

            bool  hasDefault(Table table) const;
            Steps defaultFans(Table table) const;     // throws INVALID_DATA for the data of another format
            Steps defaultSensors(Table table) const;

        private:
            struct Default {
                std::filesystem::path m_fan;
                std::filesystem::path m_sensor;
            };

            const Default& table(Table table) const;

            std::filesystem::path m_current_value;
            std::filesystem::path m_min_value;
            std::filesystem::path m_max_value;
            Default               m_cpu;
            Default               m_gpu;
            Default               m_cpusen;
            Default               m_sys;
        };

        explicit FanMode(const DescriptorType& descriptor) :
            m_fanCurve(descriptor),
            m_fanFullSpeed(descriptor,"fan_full_speed_")
        {}

        const FanCurve& fanCurve() const { return m_fanCurve; }

        /*
         * Fan full speed of the older firmware (Fan_Get/Set_FullSpeed, the newer firmware has it in the other mode),
         * optional
         */
        const LegionFirmwareSwitch& fanFullSpeed() const { return m_fanFullSpeed; }

    private:
        FanCurve                m_fanCurve;
        LegionFirmwareSwitch m_fanFullSpeed;
    };

    using View = FanMode;

public:

    SysFsDriverLegionFanMode();

    ~SysFsDriverLegionFanMode() override = default;

    /*
     * Init Driver
     */
    virtual void init() override;


    void handleKernelEvent(const KernelEvent::Event &event) override;


public:

    /*
     * Driver name, system driver __ prefix is used to mark  system driver no modprobe loadable
     */
    static constexpr const char* DRIVER_NAME   =  "legion_wmi_fan_method";
    static constexpr const char* MODULE_NAME   =  LEGION_MODULE_NAME;
    static constexpr const char* DEPENDENCY[]  =  {"legion_wmi_ftable"};

};


}
