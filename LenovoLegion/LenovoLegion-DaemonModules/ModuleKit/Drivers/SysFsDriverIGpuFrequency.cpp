// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDriverIGpuFrequency.h"
#include "../KitLog.h"

#include <SysFs.h>

#include <QStringList>

#include <algorithm>
#include <thread>
#include <vector>

namespace LenovoLegionDaemon::Kit {

// The DRM cards: the driver of the iGPU may register its card after the start of the daemon (Ubuntu, BIOS Integrated: i915
// 0.7 s later), it is searched again when a card comes or goes
SysFsDriverIGpuFrequency::SysFsDriverIGpuFrequency() : SysFsDriver(DRIVER_NAME,"/sys/class/drm",{"drm",{}}) {}

void SysFsDriverIGpuFrequency::handleKernelEvent(const KernelEvent::Event &event)
{
    if(m_blockKernelEvent || (event.m_action != "add" && event.m_action != "remove"))
    {
        return;
    }

    // A card, not its connectors (card1-eDP-1) or the render nodes
    const std::string name = event.m_sysName.toStdString();

    if(!name.starts_with("card") || name.find('-') != std::string::npos)
    {
        return;
    }

    const std::filesystem::path before = m_descriptor.value("i915",m_descriptor.value("xe",m_descriptor.value("amdgpu")));

    init();

    /*
     * i915 registers the card (its add event) before the files of its GTs: a card of an iGPU driver is awaited shortly
     */
    if(event.m_action == "add" && !isLoaded())
    {
        const std::filesystem::path driver = std::filesystem::path(m_path) / name / "device" / "driver";
        std::error_code             error;
        const std::string           bound  = std::filesystem::read_symlink(driver,error).filename().string();

        for(int i = 0; i < CARD_WAIT_TRIES && (bound == "i915" || bound == "xe" || bound == "amdgpu") && !isLoaded(); ++i)
        {
            std::this_thread::sleep_for(CARD_WAIT_STEP);
            init();
        }
    }

    const std::filesystem::path after = m_descriptor.value("i915",m_descriptor.value("xe",m_descriptor.value("amdgpu")));

    if(before == after)
    {
        return;
    }

    LOG_I(QString("iGPU frequency: ").append(after.empty() ? QString("the card of the iGPU is gone") : QString("the card of the iGPU found: ").append(after.c_str())));

    if(!after.empty())
    {
        validate();
    }

    emit kernelEvent({
        .m_driverName = DRIVER_NAME,
        .m_action = SubsystemEvent::Action::RELOADED,
        .m_DriverSpecificEventType = "reloaded",
        .m_DriverSpecificEventValue = {}
    });
}

void SysFsDriverIGpuFrequency::addThrottleReasons(const std::filesystem::path &directory, const std::string &prefix)
{
    static const QStringList REASONS = { "pl1", "pl2", "pl4", "thermal", "prochot", "ratl", "vr_tdc", "vr_thermalert" };

    for(const QString& reason : REASONS)
    {
        const std::filesystem::path path = directory / (prefix + reason.toStdString());

        if(std::filesystem::exists(path))
        {
            m_descriptor["throttle/" + reason] = path;
        }
    }
}

bool SysFsDriverIGpuFrequency::addIntel(const std::filesystem::path &card)
{
    /*
     * i915 with more GTs (Meteor Lake and newer: render gt0, media gt1): the files of the render GT. The files of
     * the card are written to all GTs, which have different ranges (e.g. render 550 - 1900 MHz, media 100 -
     * 1300 MHz), so one of them always rejects the value (EINVAL).
     */
    const std::filesystem::path gt = card / "gt" / "gt0";

    if(std::filesystem::exists(gt / "rps_max_freq_mhz") && std::filesystem::exists(gt / "rps_RP0_freq_mhz"))
    {
        m_descriptor["i915"]      = card;
        m_descriptor["min"]       = gt / "rps_min_freq_mhz";
        m_descriptor["max"]       = gt / "rps_max_freq_mhz";
        m_descriptor["rpn"]       = gt / "rps_RPn_freq_mhz";
        m_descriptor["rp0"]       = gt / "rps_RP0_freq_mhz";

        if(std::filesystem::exists(gt / "rps_boost_freq_mhz")) m_descriptor["boost"]     = gt / "rps_boost_freq_mhz";
        if(std::filesystem::exists(gt / "rps_RP1_freq_mhz"))   m_descriptor["efficient"] = gt / "rps_RP1_freq_mhz";
        if(std::filesystem::exists(gt / "rps_act_freq_mhz"))   m_descriptor["current"]   = gt / "rps_act_freq_mhz";
        if(std::filesystem::exists(gt / "rc6_residency_ms"))   m_descriptor["idle"]      = gt / "rc6_residency_ms";

        addThrottleReasons(gt,"throttle_reason_");

        LOG_D(QString("Intel iGPU frequency (i915, render GT) found: ") + gt.c_str());
        return true;
    }

    /*
     * i915 with one GT: the files of the card
     */
    if(std::filesystem::exists(card / "gt_max_freq_mhz") && std::filesystem::exists(card / "gt_RP0_freq_mhz"))
    {
        m_descriptor["i915"]      = card;
        m_descriptor["min"]       = card / "gt_min_freq_mhz";
        m_descriptor["max"]       = card / "gt_max_freq_mhz";
        m_descriptor["rpn"]       = card / "gt_RPn_freq_mhz";
        m_descriptor["rp0"]       = card / "gt_RP0_freq_mhz";

        if(std::filesystem::exists(card / "gt_boost_freq_mhz")) m_descriptor["boost"]     = card / "gt_boost_freq_mhz";
        if(std::filesystem::exists(card / "gt_RP1_freq_mhz"))   m_descriptor["efficient"] = card / "gt_RP1_freq_mhz";
        if(std::filesystem::exists(card / "gt_act_freq_mhz"))   m_descriptor["current"]   = card / "gt_act_freq_mhz";
        if(std::filesystem::exists(card / "power" / "rc6_residency_ms")) m_descriptor["idle"] = card / "power" / "rc6_residency_ms";

        LOG_D(QString("Intel iGPU frequency (i915) found: ") + card.c_str());
        return true;
    }

    /*
     * xe: the first GT of the first tile
     */
    const std::filesystem::path freq = card / "device" / "tile0" / "gt0" / "freq0";

    if(std::filesystem::exists(freq / "max_freq") && std::filesystem::exists(freq / "rp0_freq"))
    {
        m_descriptor["xe"]        = card;
        m_descriptor["min"]       = freq / "min_freq";
        m_descriptor["max"]       = freq / "max_freq";
        m_descriptor["rpn"]       = freq / "rpn_freq";
        m_descriptor["rp0"]       = freq / "rp0_freq";

        if(std::filesystem::exists(freq / "rpe_freq")) m_descriptor["efficient"] = freq / "rpe_freq";
        if(std::filesystem::exists(freq / "act_freq")) m_descriptor["current"]   = freq / "act_freq";

        const std::filesystem::path idle = card / "device" / "tile0" / "gt0" / "gtidle" / "idle_residency_ms";

        if(std::filesystem::exists(idle)) m_descriptor["idle"] = idle;

        addThrottleReasons(freq / "throttle","reason_");

        LOG_D(QString("Intel iGPU frequency (xe) found: ") + freq.c_str());
        return true;
    }

    return false;
}

bool SysFsDriverIGpuFrequency::addAmd(const std::filesystem::path &card)
{
    const std::filesystem::path device = card / "device";

    if(Module::SysFs::readOptional(device / "vendor").value_or(QString()).trimmed() != "0x1002")
    {
        return false;
    }

    /*
     * An APU has OD_SCLK (minimum and maximum of the soft limits) without OD_MCLK / OD_VDDC_CURVE of a discrete GPU
     */
    const QString overdrive = Module::SysFs::readOptional(device / "pp_od_clk_voltage").value_or(QString());

    if(!overdrive.contains("OD_SCLK") || !overdrive.contains("OD_RANGE") || overdrive.contains("OD_MCLK") ||
       !std::filesystem::exists(device / "power_dpm_force_performance_level"))
    {
        return false;
    }

    m_descriptor["amdgpu"]    = card;
    m_descriptor["overdrive"] = device / "pp_od_clk_voltage";
    m_descriptor["level"]     = device / "power_dpm_force_performance_level";

    if(std::filesystem::exists(device / "gpu_busy_percent")) m_descriptor["busy"] = device / "gpu_busy_percent";

    std::error_code error;

    for(const auto& hwmon : std::filesystem::directory_iterator(device / "hwmon",error))
    {
        if(std::filesystem::exists(hwmon.path() / "freq1_input"))
        {
            m_descriptor["current"] = hwmon.path() / "freq1_input";
            break;
        }
    }

    LOG_D(QString("AMD iGPU frequency (amdgpu) found: ") + device.c_str());
    return true;
}

void SysFsDriverIGpuFrequency::init()
{
    LOG_D(__PRETTY_FUNCTION__);

    clean();

    std::error_code                    error;
    std::vector<std::filesystem::path> cards;

    for(const auto& entry : std::filesystem::directory_iterator(m_path,error))
    {
        const std::string name = entry.path().filename().string();

        if(name.starts_with("card") && name.find('-') == std::string::npos)
        {
            cards.push_back(entry.path());
        }
    }

    std::sort(cards.begin(),cards.end());

    /*
     * Intel first (a notebook with an AMD CPU has no Intel GPU, an Intel one may have an AMD discrete GPU)
     */
    for(const auto& card : cards)
    {
        if(addIntel(card))
        {
            return;
        }
    }

    for(const auto& card : cards)
    {
        if(addAmd(card))
        {
            return;
        }
    }

    LOG_D("iGPU frequency not found");
}

}
