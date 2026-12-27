// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */

#include "SysFsDataProviderGPUPower.h"
#include <Drivers/SysFsDriverLegionCpuGpu.h>
#include <Drivers/SysFsDriverLegionOther.h>
#include <CpuGpuLimits.h>
#include <CustomMode.h>
#include <OtherLimits.h>
#include <LimitSteps.h>

#include <GPUPower.pb.h>


#include <KitLog.h>


namespace LenovoLegionDaemon::Kit {

SysFsDataProviderGPUPower::SysFsDataProviderGPUPower(SysFsDriverManager* sysFsDriverManager) : SysFsDataProvider(sysFsDriverManager,dataType) {}


bool SysFsDataProviderGPUPower::legacy() const
{
    return !m_sysFsDriverManager->isLoaded(SysFsDriverLegionOther::DRIVER_NAME) && m_sysFsDriverManager->isLoaded(SysFsDriverLegionGpu::DRIVER_NAME);
}

QByteArray SysFsDataProviderGPUPower::serializeAndGetData()
{
    legion::messages::GPUPower         power;
    QByteArray                         byteArray;

    LOG_T(__PRETTY_FUNCTION__);

    /*
     * Older firmware: limits of the custom mode from LENOVO_GPU_METHOD
     */
    if(legacy())
    {
        const auto gpu = m_sysFsDriverManager->view<SysFsDriverLegionGpu>();

        CpuGpuLimits::read(gpu,CpuGpuLimits::GPU_POWER,power);

        power.set_ctgp_offset(true);

        LimitSteps::fill<legion::messages::GPUPower::Limit>(power);

        return serializeMessage(power);
    }


    try {
        const auto other = m_sysFsDriverManager->view<SysFsDriverLegionOther>();

        OtherLimits::read(other,OtherLimits::GPU_POWER,power);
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

    LimitSteps::fill<legion::messages::GPUPower::Limit>(power);

    byteArray.resize(power.ByteSizeLong());
    if(!power.SerializeToArray(byteArray.data(),byteArray.size()))
    {
        THROW_EXCEPTION(exception_T,DataProvider::DataProvider::ERROR_CODES::SERIALIZE_ERROR,"Serialize of data message error !");
    }

    return byteArray;
}

QByteArray SysFsDataProviderGPUPower::deserializeAndSetData(const QByteArray &data)
{
    legion::messages::GPUPower         power;

    LOG_T(__PRETTY_FUNCTION__);


    if(!power.ParseFromArray(data.data(),data.size()))
    {
        THROW_EXCEPTION(exception_T,DataProvider::DataProvider::ERROR_CODES::INVALID_DATA,"Parse of data message error !");
    }

    settable(power,Origin::REQUEST);

    /*
     * Not in the Custom mode now (e.g. changed while a profile is applied): not written, the reason reported
     */
    if(power.ByteSizeLong() > 0 && CustomMode::skipOutOfCustom(*this,*m_sysFsDriverManager,"GPU power limits"))
    {
        return {};
    }

    /*
     * Older firmware: the order of Lenovo Legion Toolkit (power boost, configurable TGP, temperature), a failed
     * write does not stop the next limits, the failed ones are reported at the end
     */
    if(legacy())
    {
        const auto gpu = m_sysFsDriverManager->view<SysFsDriverLegionGpu>();

        m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionGpu::DRIVER_NAME,true);
        auto cleanup =  qScopeGuard([this] { m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionGpu::DRIVER_NAME,false); });

        WriteBatch batch(*this);

        CpuGpuLimits::write(batch,gpu,CpuGpuLimits::GPU_POWER,power);

        m_sysFsDriverManager->processAllUdevEvents(100);

        batch.finish();
        return {};
    }

    const auto other = m_sysFsDriverManager->view<SysFsDriverLegionOther>();

    m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionOther::DRIVER_NAME,true);
    auto cleanup =  qScopeGuard([this] { m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionOther::DRIVER_NAME,false); });

    /*
     * A limit refused by the firmware does not stop the others
     */
    WriteBatch batch(*this);

    OtherLimits::write(batch,other,OtherLimits::GPU_POWER,power);

    m_sysFsDriverManager->processAllUdevEvents(100);

    batch.finish();
    return {};
}


QByteArray SysFsDataProviderGPUPower::settableData(const QByteArray &data, Origin origin)
{
    return settableMessage<legion::messages::GPUPower>(data,[this,origin](legion::messages::GPUPower& gpuPower) { settable(gpuPower,origin); });
}

void SysFsDataProviderGPUPower::settable(legion::messages::GPUPower &gpuPower, Origin origin)
{
    gpuPower.clear_ctgp_offset();

    /*
     * Limits are set in the custom power mode, values are checked against its descriptor (same as the GUI)
     */
    constexpr int mode = legion::messages::PowerProfile::POWER_PROFILE_CUSTOM;

    /*
     * Descriptors of the limits from the hardware (separate copy, the message may be the current state itself)
     */
    const auto current = parseMessage<legion::messages::GPUPower>(serializeAndGetData());

    settableLimits(gpuPower,current,mode,origin);
}


}
