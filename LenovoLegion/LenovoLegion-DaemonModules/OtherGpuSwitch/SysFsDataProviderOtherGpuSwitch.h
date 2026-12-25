// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <SysFsDataProvider.h>

#include <Other.pb.h>

#include <MessageRegistry.pb.h>

#include <Drivers/SysFsDriverLegionGameZone.h>

#include <functional>
#include <optional>

namespace LenovoLegionDaemon::Kit {

class SysFsDataProviderOtherGpuSwitch : public SysFsDataProvider
{
    enum GSyncState {
        GSYNC_DISABLED    = 0,
        GSYNC_ENABLED     = 1
    };

    enum IGPUModeState {
        IGPU_MODE_DEFAULT     = 0,
        IGPU_MODE_IGPUONLY    = 1,
        IGPU_MODE_AUTO        = 2
    };

    struct PackedGPUSettings {
        const GSyncState    m_gSyncState;
        const IGPUModeState m_iGPUModeState;
    };

public:

    SysFsDataProviderOtherGpuSwitch(SysFsDriverManager* sysFsDriverManager);

    /*
     * Called after the iGPU mode was written (0 Default, 1 iGPU only, 2 Auto): the module notifies the firmware about the
     * dGPU (NotifyDGPUStatus) as Lenovo Legion Toolkit
     */
    void setIGPUModeWritten(std::function<void(int)> callback) { m_iGPUModeWritten = std::move(callback); }

    /*
     * The dGPU came onto the PCI bus (seconds since the epoch), empty while it is not on the bus (dgpu_plugged_time)
     */
    void setDgpuPlugged(std::optional<quint64> time) { m_dgpuPlugged = time; }


    virtual QByteArray serializeAndGetData()                    override;
    virtual QByteArray deserializeAndSetData(const QByteArray&) override;

    QByteArray settableData(const QByteArray& data,Origin origin) override;

private:

    void settable(legion::messages::GpuSwitchValue& gpuSwitch,Origin origin) const;

    PackedGPUSettings   packGPUSettings(const legion::messages::GpuSwitchValue& gpuSwitchValue) const;
    legion::messages::GpuSwitchValue unPackGPUSettings(const PackedGPUSettings& packedGPUSettings) const;

    /*
     * Parts of the switch the firmware has (the same as Lenovo Legion Toolkit): G-Sync (the MUX, dGPU only after a
     * restart) and the iGPU mode (Hybrid, Auto, iGPU only at once); G-Sync only e.g. Legion 5 15ACH6H, the iGPU mode only
     * the notebooks without the MUX
     */
    struct Support {
        bool m_gSync    = false;
        bool m_iGPUMode = false;

        bool any() const { return m_gSync || m_iGPUMode; }
    };

    Support support(const SysFsDriverLegionGameZone::GameZone& gameZone) const;

    /*
     * Modes of the parts, in the order of the radio buttons
     */
    static QList<legion::messages::GpuSwitchValue_HybridModeState> modes(const Support& support);

    /*
     * The dGPU of the firmware is not on the PCI bus (the game zone driver): switched off in the BIOS (GPU Working
     * Mode: Integrated). The BIOS switches off also the PCIe port of the dGPU and the firmware reports its id without
     * the subsystem ("...&SUBSYS_FFFFFFFF", 16IAX10H, the iGPU mode then reads iGPU only); a dGPU removed in iGPU only
     * (by the firmware or the daemon) keeps its subsystem. Without that mark the iGPU mode Default tells it (the dGPU
     * missing in iGPU only / Auto is expected, the modes stay settable).
     */
    static bool dgpuDisabled(const SysFsDriverLegionGameZone::GameZone& gameZone)
    {
        if(gameZone.m_dgpu.m_hwid.empty() || !gameZone.m_dgpu.m_device.empty())
        {
            return false;
        }

        if(getData(gameZone.m_dgpu.m_hwid).toUpper().contains("SUBSYS_FFFFFFFF"))
        {
            return true;
        }

        return gameZone.m_igpuMode.m_current_value.empty() || getData(gameZone.m_igpuMode.m_current_value).toShort() == IGPU_MODE_DEFAULT;
    }

private:

    /*
     * Mode set since the start of the daemon: the firmware applies it after a restart of the system and until then
     * reports the active G-Sync with the new iGPU mode (measured on Legion Slim 5 16APH8: dGPU only -> iGPU only reads
     * G-Sync on with iGPU only, the active dGPU only without this), so the mode set is reported while the daemon runs
     */
    std::optional<legion::messages::GpuSwitchValue_HybridModeState> m_requested;

    /*
     * Mode active since the start of the system, read before the first change (restart_required)
     */
    std::optional<legion::messages::GpuSwitchValue_HybridModeState> m_active;

    std::function<void(int)> m_iGPUModeWritten;

    std::optional<quint64>   m_dgpuPlugged;

public:

    static constexpr quint8  dataType = legion::messages::DataType::OTHER_GPU_SWITCH;
};

}
