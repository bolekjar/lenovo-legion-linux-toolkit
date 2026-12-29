// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */

#include "SysFsDataProviderOtherGpuSwitch.h"
#include <Drivers/SysFsDriverLegionGameZone.h>
#include <Drivers/SysFsDriverGPURuntimePM.h>
#include <DgpuPolicy.h>


#include <Other.pb.h>


#include <KitLog.h>


namespace LenovoLegionDaemon::Kit {

SysFsDataProviderOtherGpuSwitch::SysFsDataProviderOtherGpuSwitch(SysFsDriverManager* sysFsDriverManager) : SysFsDataProvider(sysFsDriverManager,dataType) {}


QByteArray SysFsDataProviderOtherGpuSwitch::serializeAndGetData()
{
    legion::messages::GpuSwitchValue    gpuSwitchMsg;
    QByteArray                          byteArray;

    LOG_T(__PRETTY_FUNCTION__);

    gpuSwitchMsg.set_supported(false);

    try {
        SysFsDriverLegionGameZone::GameZone gameZone(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionGameZone::DRIVER_NAME));

        if(const Support parts = support(gameZone); parts.any())
        {
            const auto gSync    = parts.m_gSync    ? static_cast<GSyncState>(getData(gameZone.m_gsync.m_current_value).toUShort())     : GSYNC_DISABLED;
            const auto iGPUMode = parts.m_iGPUMode ? static_cast<IGPUModeState>(getData(gameZone.m_igpuMode.m_current_value).toShort()) : IGPU_MODE_DEFAULT;

            gpuSwitchMsg = unPackGPUSettings({gSync,iGPUMode});
            gpuSwitchMsg.set_supported(true);

            if(!m_requested.has_value() && gpuSwitchMsg.has_current())
            {
                m_active = gpuSwitchMsg.current();
            }

            /*
             * Modes shown, in the order of the radio buttons. The dGPU switched off in the BIOS: the firmware reads
             * Hybrid (G-Sync off, iGPU mode default), the mode is Integrated Only (BIOS); only dGPU only can be set
             * (known with both parts only). Not back on the bus (a display on an output of the dGPU in Default): the modes
             * stay settable.
             */
            const DgpuPolicy::Absence absence = DgpuPolicy::absence(*m_sysFsDriverManager);
            const bool                disabled = parts.m_gSync && parts.m_iGPUMode && absence == DgpuPolicy::Absence::BIOS_INTEGRATED;

            gpuSwitchMsg.set_dgpu_disabled(disabled);

            gpuSwitchMsg.set_dgpu_not_back(m_dgpuNotBack && absence == DgpuPolicy::Absence::NOT_BACK);

            gpuSwitchMsg.set_dgpu_released(DgpuPolicy::released(*m_sysFsDriverManager));

            if(m_dgpuPlugged.has_value())
            {
                gpuSwitchMsg.set_dgpu_plugged_time(*m_dgpuPlugged);
            }

            if(disabled)
            {
                gpuSwitchMsg.set_current(legion::messages::GpuSwitchValue_HybridModeState_HYBRID_MODE_BIOS_INTEGRATED);
                gpuSwitchMsg.add_settable_modes(legion::messages::GpuSwitchValue_HybridModeState_HYBRID_MODE_BIOS_INTEGRATED);
                gpuSwitchMsg.add_settable_modes(legion::messages::GpuSwitchValue_HybridModeState_HYBRID_MODE_OFF);
            }
            else
            {
                for(const auto mode : modes(parts))
                {
                    gpuSwitchMsg.add_settable_modes(mode);
                }
            }

            if(m_requested.has_value())
            {
                gpuSwitchMsg.set_current(*m_requested);
                /*
                 * Only G-Sync (the MUX, dGPU only) waits for a restart; Hybrid, Auto and iGPU only are set by the
                 * firmware at once (the iGPU mode in the EC, the dGPU plugged in / out by ACPI)
                 */
                const auto dgpuOnly = [](legion::messages::GpuSwitchValue_HybridModeState mode) {
                    return mode == legion::messages::GpuSwitchValue_HybridModeState_HYBRID_MODE_OFF;
                };

                gpuSwitchMsg.set_restart_required(m_active.has_value() && dgpuOnly(*m_requested) != dgpuOnly(*m_active));
            }
        }

    } catch(SysFsDriver::exception_T& ex)
    {
        /*
         * Lenovo Legion kernel driver not loaded: an error, not an empty message. The GUI shows the data type as
         * not available (pages grayed, Help system check) and no empty settings are saved over the saved ones.
         */
        if(ex.errcodeInfo().value() == SysFsDriver::ERROR_CODES::DRIVER_NOT_AVAILABLE)
        {
            LOG_D(QString(__PRETTY_FUNCTION__) + "- Driver not available");
        }

        throw;
    }

    byteArray.resize(gpuSwitchMsg.ByteSizeLong());
    if(!gpuSwitchMsg.SerializeToArray(byteArray.data(),byteArray.size()))
    {
        THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::SERIALIZE_ERROR,"Serialize of data message error !");
    }

    return byteArray;
}

QByteArray SysFsDataProviderOtherGpuSwitch::deserializeAndSetData(const QByteArray &data)
{
    SysFsDriverLegionGameZone::GameZone gameZone(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionGameZone::DRIVER_NAME));
    legion::messages::GpuSwitchValue    gpuSwitchMsg;

    LOG_T(__PRETTY_FUNCTION__);

    if(!gpuSwitchMsg.ParseFromArray(data.data(),data.size()))
    {
        THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::INVALID_DATA,"Parse of data message error !");
    }

    settable(gpuSwitchMsg,Origin::REQUEST);

    /*
     * Without the mode nothing is written (packGPUSettings would switch to the default hybrid mode)
     */
    if(!gpuSwitchMsg.has_current())
    {
        return {};
    }

    // Convert from GpuSwitchValue to packed settings
    PackedGPUSettings packedSettings = packGPUSettings(gpuSwitchMsg);

    /*
     * Only the changed values, G-Sync first, then the iGPU mode (the same as Lenovo Legion Toolkit). After a change
     * since the start of the daemon both: G-Sync reads the active value until a restart, not the one written (dGPU only
     * -> iGPU only -> dGPU only would skip G-Sync on and stay in iGPU only).
     */
    const bool    pending = m_requested.has_value();
    const Support parts   = support(gameZone);

    if(parts.m_gSync && (pending || getData(gameZone.m_gsync.m_current_value).toUShort() != packedSettings.m_gSyncState))
    {
        setData(gameZone.m_gsync.m_current_value,packedSettings.m_gSyncState);
    }

    if(parts.m_iGPUMode && (pending || getData(gameZone.m_igpuMode.m_current_value).toShort() != packedSettings.m_iGPUModeState))
    {
        /*
         * iGPU only, Auto: the dGPU woken and kept powered first. The firmware ejects a powered down dGPU at once (ACPI
         * Eject Request of SetIGPUModeStatus; Auto on the battery), which the NVIDIA driver with nvidia_drm never finishes
         * (the PCI lock of the kernel stays held, DgpuPolicy); the daemon removes it itself, the NVIDIA driver unloaded
         * first.
         */
        if(DgpuPolicy::keptPowered(packedSettings.m_iGPUModeState) && m_sysFsDriverManager->isLoaded(SysFsDriverGPURuntimePM::DRIVER_NAME))
        {
            const SysFsDriverGPURuntimePM::RuntimePM pm(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverGPURuntimePM::DRIVER_NAME));

            if(!pm.m_control.empty())
            {
                setData(pm.m_control,std::string_view("on"));
            }
        }

        setData(gameZone.m_igpuMode.m_current_value, packedSettings.m_iGPUModeState);

        if(m_iGPUModeWritten)
        {
            m_iGPUModeWritten(packedSettings.m_iGPUModeState);
        }
    }

    m_requested = gpuSwitchMsg.current();

    LOG_D(QString("GPU Switch: Setting hybrid mode to: ").append(QString::number(gpuSwitchMsg.current())).append(" (after a restart)"));

    return {};
}

QByteArray SysFsDataProviderOtherGpuSwitch::settableData(const QByteArray &data, Origin origin)
{
    return settableMessage<legion::messages::GpuSwitchValue>(data,[this,origin](legion::messages::GpuSwitchValue& gpuSwitch) { settable(gpuSwitch,origin); });
}

void SysFsDataProviderOtherGpuSwitch::settable(legion::messages::GpuSwitchValue &gpuSwitch, Origin origin) const
{
    gpuSwitch.clear_supported();
    gpuSwitch.clear_restart_required();
    gpuSwitch.clear_dgpu_disabled();
    gpuSwitch.clear_settable_modes();
    gpuSwitch.clear_dgpu_plugged_time();
    gpuSwitch.clear_dgpu_released();
    gpuSwitch.clear_dgpu_not_back();

    if(!gpuSwitch.has_current())
    {
        return;
    }

    SysFsDriverLegionGameZone::GameZone gameZone(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionGameZone::DRIVER_NAME));

    const QString field = QString("GPU hybrid mode=").append(QString::number(gpuSwitch.current()));

    if(!legion::messages::GpuSwitchValue_HybridModeState_IsValid(gpuSwitch.current()))
    {
        skipField(origin,field,"unknown mode");
        gpuSwitch.clear_current();
    }
    else if(!support(gameZone).any())
    {
        skipField(origin,field,"not supported");
        gpuSwitch.clear_current();
    }
    else if(gpuSwitch.current() == legion::messages::GpuSwitchValue_HybridModeState_HYBRID_MODE_BIOS_INTEGRATED)
    {
        skipField(origin,field,"set in the BIOS setup only");
        gpuSwitch.clear_current();
    }
    else if(!modes(support(gameZone)).contains(gpuSwitch.current()))
    {
        /*
         * A mode of the other part (e.g. iGPU only on the firmware with G-Sync only, a profile of another notebook)
         */
        skipField(origin,field,"not supported by the firmware of this notebook");
        gpuSwitch.clear_current();
    }
    else if(const Support parts = support(gameZone); parts.m_gSync && parts.m_iGPUMode && DgpuPolicy::absence(*m_sysFsDriverManager) == DgpuPolicy::Absence::BIOS_INTEGRATED &&
            gpuSwitch.current() != legion::messages::GpuSwitchValue_HybridModeState_HYBRID_MODE_OFF)
    {
        /*
         * The dGPU switched off in the BIOS: the hybrid modes have no effect (a saved setting or a profile is skipped)
         */
        skipField(origin,field,"the dGPU is switched off in the BIOS (GPU Working Mode: Integrated)");
        gpuSwitch.clear_current();
    }
}

SysFsDataProviderOtherGpuSwitch::Support SysFsDataProviderOtherGpuSwitch::support(const SysFsDriverLegionGameZone::GameZone& gameZone) const
{
    const auto supported = [](const std::filesystem::path& path) { return !path.empty() && getData(path).toUShort() > 0; };

    return { supported(gameZone.m_gsync.m_supported), supported(gameZone.m_igpuMode.m_supported) };
}

QList<legion::messages::GpuSwitchValue_HybridModeState> SysFsDataProviderOtherGpuSwitch::modes(const Support& support)
{
    QList<legion::messages::GpuSwitchValue_HybridModeState> result;

    if(support.any())
    {
        result.append(legion::messages::GpuSwitchValue_HybridModeState_HYBRID_MODE_ON);
    }

    if(support.m_iGPUMode)
    {
        result.append(legion::messages::GpuSwitchValue_HybridModeState_HYBRID_MODE_ONAUTO);
        result.append(legion::messages::GpuSwitchValue_HybridModeState_HYBRID_MODE_ONIGPUONLY);
    }

    if(support.m_gSync)
    {
        result.append(legion::messages::GpuSwitchValue_HybridModeState_HYBRID_MODE_OFF);
    }

    return result;
}

legion::messages::GpuSwitchValue SysFsDataProviderOtherGpuSwitch::unPackGPUSettings(const PackedGPUSettings &packedGPUSettings) const
{
    legion::messages::GpuSwitchValue   gpuSwitchValue;

    if(packedGPUSettings.m_gSyncState == GSYNC_DISABLED)
    {
        switch(packedGPUSettings.m_iGPUModeState)
        {
        case IGPU_MODE_IGPUONLY:
            gpuSwitchValue.set_current(legion::messages::GpuSwitchValue_HybridModeState_HYBRID_MODE_ONIGPUONLY);
            break;
        case IGPU_MODE_AUTO:
            gpuSwitchValue.set_current(legion::messages::GpuSwitchValue_HybridModeState_HYBRID_MODE_ONAUTO);
            break;
        case IGPU_MODE_DEFAULT:
            gpuSwitchValue.set_current(legion::messages::GpuSwitchValue_HybridModeState_HYBRID_MODE_ON);
            break;
        }
    }
    else
    {
        /*
         * G-Sync on with any iGPU mode is dGPU only (the same as Lenovo Legion Toolkit): with an iGPU mode it is a change
         * from dGPU only waiting for a restart, the active mode is reported
         */
        if(packedGPUSettings.m_iGPUModeState != IGPU_MODE_DEFAULT)
        {
            LOG_D(QString("GPU Switch: G-Sync on with iGPU mode %1, a change waiting for a restart").arg(packedGPUSettings.m_iGPUModeState));
        }

        gpuSwitchValue.set_current(legion::messages::GpuSwitchValue_HybridModeState_HYBRID_MODE_OFF);
    }

    return gpuSwitchValue;
}

SysFsDataProviderOtherGpuSwitch::PackedGPUSettings SysFsDataProviderOtherGpuSwitch::packGPUSettings(const legion::messages::GpuSwitchValue &gpuSwitchValue) const
{
    GSyncState      gSyncState     = GSYNC_DISABLED;
    IGPUModeState   iGPUModeState  = IGPU_MODE_DEFAULT;

    // G-Sync State
    if(gpuSwitchValue.has_current())
    {
        switch(gpuSwitchValue.current())
        {
        case legion::messages::GpuSwitchValue_HybridModeState_HYBRID_MODE_ON:
        {
                gSyncState = GSYNC_DISABLED;
                iGPUModeState = IGPU_MODE_DEFAULT;
        }
                break;
        case legion::messages::GpuSwitchValue_HybridModeState_HYBRID_MODE_OFF:
        {
                gSyncState = GSYNC_ENABLED;
                iGPUModeState = IGPU_MODE_DEFAULT;
        }
                break;
        case legion::messages::GpuSwitchValue_HybridModeState_HYBRID_MODE_ONIGPUONLY:
        {
                gSyncState = GSYNC_DISABLED;
                iGPUModeState = IGPU_MODE_IGPUONLY;
        }
                break;
        case legion::messages::GpuSwitchValue_HybridModeState_HYBRID_MODE_ONAUTO:
        {
                gSyncState = GSYNC_DISABLED;
                iGPUModeState = IGPU_MODE_AUTO;
        }
                break;
        default:
        {
                gSyncState = GSYNC_DISABLED;
                iGPUModeState = IGPU_MODE_DEFAULT;
        }
                break;
        }
    }

    // iGPU Mode State
    return {gSyncState,iGPUModeState};
}


}
