// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "../SysFsDriver.h"

#include <chrono>
#include <QStringList>
#include <string_view>
#include <optional>
#include <utility>
#include <vector>

namespace LenovoLegionDaemon::Kit {

/*
 * Frequency of the integrated GPU:
 *  - Intel i915 (gt/gt0/rps_min / max / boost / RPn / RP0 / RP1 / act_freq_mhz of the render GT, gt_*_freq_mhz of the DRM
 *    card with one GT) or xe (device/tile0/gt0/freq0: min / max / rpn / rp0 / rpe / act_freq), with the throttling
 *    reasons of the GT (pl1, pl2, thermal, ...) when they exist;
 *  - AMD amdgpu of an APU (device/pp_od_clk_voltage with OD_SCLK and without OD_MCLK of a discrete GPU): the minimum and
 *    the maximum in OD_SCLK, the limits in OD_RANGE, power_dpm_force_performance_level, the current frequency of hwmon
 *    (freq1_input, Hz).
 * The first DRM card of these drivers, Intel first.
 */
class SysFsDriverIGpuFrequency : public SysFsDriver
{
public:

    /*
     * The view of the driver (ModulesDesign.md 2.7): the frequency of the iGPU in MHz. Intel (i915, xe): the limits of
     * the driver (min, max, boost of i915), the hardware range (RPn, RP0); AMD (amdgpu, APU): the soft limits of OD_SCLK
     * of pp_od_clk_voltage in the manual performance level.
     */
    class Frequency {
    public:

        // The soft limits of an APU (OD_SCLK) and their range (OD_RANGE)
        struct Overdrive {
            quint32 min      = 0;
            quint32 max      = 0;
            quint32 minLimit = 0;
            quint32 maxLimit = 0;
        };

        explicit Frequency(const SysFsDriver::DescriptorType& descriptor) :
            m_driver(descriptor.contains("i915") ? "i915" : descriptor.contains("amdgpu") ? "amdgpu" : "xe"),
            m_min(descriptor.value("min")),
            m_max(descriptor.value("max")),
            m_boost(descriptor.value("boost")),
            m_rpn(descriptor.value("rpn")),
            m_rp0(descriptor.value("rp0")),
            m_efficient(descriptor.value("efficient")),
            m_current(descriptor.value("current")),
            m_overdrive(descriptor.value("overdrive")),
            m_level(descriptor.value("level")),
            m_idle(descriptor.value("idle")),
            m_busy(descriptor.value("busy"))
        {
            for(auto it = descriptor.cbegin(); it != descriptor.cend(); ++it)
            {
                if(it.key().startsWith("throttle/"))
                {
                    m_throttleReasons.push_back({ it.key().mid(9), it.value() });
                }
            }
        }

        const QString& driver() const { return m_driver; }     // "i915", "xe", "amdgpu"

        /*
         * Intel: the limits of the driver and the range of the hardware (throw when they can not be read); boost only of
         * i915 (empty without it)
         */
        quint32 min() const;
        quint32 max() const;
        quint32 rpn() const;
        quint32 rp0() const;
        bool                   hasBoost() const { return !m_boost.empty(); }
        std::optional<quint32> boost() const;
        std::optional<quint32> efficient() const;     // RP1 / RPe

        void setMin(quint32 mhz) const;
        void setMax(quint32 mhz) const;
        void setBoost(quint32 mhz) const;

        /*
         * AMD: the soft limits (empty when pp_od_clk_voltage can not be read or parsed); the performance level (manual:
         * the soft limits are used, auto: the driver selects) and the commands of pp_od_clk_voltage: the soft minimum
         * and maximum ("s 0 <MHz>", "s 1 <MHz>"), the default table restored ("r"), the table committed ("c")
         */
        enum class PerformanceLevel { Auto, Manual };

        std::optional<Overdrive> overdrive() const;
        void setPerformanceLevel(PerformanceLevel level) const;
        void setSoftMin(quint32 mhz) const;
        void setSoftMax(quint32 mhz) const;
        void restoreOverdrive() const;
        void commitOverdrive() const;

        // The actual frequency (MHz; amdgpu: hwmon freq1_input in Hz), empty without it
        std::optional<quint32> current() const;

        // Intel: the time of the render engine in RC6 (ms, a counter); amdgpu: gpu_busy_percent
        std::optional<quint64> idleResidencyMs() const;
        std::optional<quint32> busyPercent() const;
        bool                   hasIdleResidency() const { return !m_idle.empty(); }
        bool                   hasBusyPercent() const   { return !m_busy.empty(); }

        // The throttling reasons of the GT (i915 throttle_reason_<name>, xe throttle/reason_<name>): their names, the active ones
        QStringList throttleReasons() const;
        QStringList activeThrottleReasons() const;

    private:

        const QString               m_driver;
        const std::filesystem::path m_min;         // rw
        const std::filesystem::path m_max;         // rw
        const std::filesystem::path m_boost;       // rw, i915 only (empty path otherwise)
        const std::filesystem::path m_rpn;         // lowest frequency of the hardware
        const std::filesystem::path m_rp0;         // highest frequency of the hardware
        const std::filesystem::path m_efficient;   // RP1 / RPe
        const std::filesystem::path m_current;     // actual frequency (amdgpu: hwmon freq1_input in Hz)
        const std::filesystem::path m_overdrive;   // amdgpu: pp_od_clk_voltage (OD_SCLK min / max, OD_RANGE), rw
        const std::filesystem::path m_level;       // amdgpu: power_dpm_force_performance_level, rw
        const std::filesystem::path m_idle;        // Intel: time of the render engine in RC6, ms (counter)
        const std::filesystem::path m_busy;        // amdgpu: gpu_busy_percent

        std::vector<std::pair<QString,std::filesystem::path>> m_throttleReasons;
    };

    using View = Frequency;

public:

    explicit SysFsDriverIGpuFrequency();
    ~SysFsDriverIGpuFrequency() override = default;

    void init() override;

    // A DRM card added / removed: the iGPU searched again, RELOADED when it changed
    void handleKernelEvent(const KernelEvent::Event& event) override;

private:

    void addThrottleReasons(const std::filesystem::path& directory,const std::string& prefix);
    bool addIntel(const std::filesystem::path& card);
    bool addAmd(const std::filesystem::path& card);

public:

    static constexpr const char* DRIVER_NAME =  "__system_igpu_frequency__";

    static constexpr std::chrono::milliseconds CARD_WAIT_STEP{50};    // the files of the GTs after the add event of the card
    static constexpr int                       CARD_WAIT_TRIES = 20;
};

}
