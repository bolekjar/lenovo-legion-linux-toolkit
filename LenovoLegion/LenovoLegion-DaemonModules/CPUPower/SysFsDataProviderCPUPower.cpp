// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */

#include "SysFsDataProviderCPUPower.h"
#include <Drivers/SysFsDriverLegionCpuGpu.h>
#include <Drivers/SysFsDriverLegionOther.h>
#include <CpuGpuLimits.h>
#include <CustomMode.h>
#include <OtherLimits.h>
#include <LimitSteps.h>

#include <KitLog.h>


namespace LenovoLegionDaemon::Kit {

SysFsDataProviderCPUPower::SysFsDataProviderCPUPower(SysFsDriverManager* sysFsDriverManager) :
    SysFsDataProvider(sysFsDriverManager,dataType)
{}



bool SysFsDataProviderCPUPower::legacy() const
{
    return !m_sysFsDriverManager->isLoaded(SysFsDriverLegionOther::DRIVER_NAME) && m_sysFsDriverManager->isLoaded(SysFsDriverLegionCpu::DRIVER_NAME);
}

QByteArray SysFsDataProviderCPUPower::serializeAndGetData()
{
    legion::messages::CPUPower         cpuPower;
    QByteArray                         byteArray;

    LOG_T(__PRETTY_FUNCTION__);

    /*
     * Older firmware: limits of the custom mode from LENOVO_CPU_METHOD (no GPU to CPU dynamic boost, total on AC
     * and PL1 tau there)
     */
    if(legacy())
    {
        const auto cpu = m_sysFsDriverManager->view<SysFsDriverLegionCpu>();

        CpuGpuLimits::read(cpu,CpuGpuLimits::CPU_POWER,cpuPower);

        LimitSteps::fill<legion::messages::CPUPower::Limit>(cpuPower);

        return serializeMessage(cpuPower);
    }

    try {
        const auto other = m_sysFsDriverManager->view<SysFsDriverLegionOther>();

        OtherLimits::read(other,OtherLimits::CPU_POWER,cpuPower);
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

    LimitSteps::fill<legion::messages::CPUPower::Limit>(cpuPower);

    byteArray.resize(cpuPower.ByteSizeLong());
    if(!cpuPower.SerializeToArray(byteArray.data(),byteArray.size()))
    {
        THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::SERIALIZE_ERROR,"Serialize of data message error !");
    }

    return byteArray;
}

QByteArray SysFsDataProviderCPUPower::deserializeAndSetData(const QByteArray &data)
{
    legion::messages::CPUPower                           cpuPower;

    LOG_T(__PRETTY_FUNCTION__);


    if(!cpuPower.ParseFromArray(data.data(),data.size()))
    {
        THROW_EXCEPTION(exception_T,DataProvider::DataProvider::ERROR_CODES::INVALID_DATA,"Parse of data message error !");
    }

    settable(cpuPower,Origin::REQUEST);

    /*
     * Not in the Custom mode now (e.g. changed while a profile is applied): not written, the reason reported
     */
    if(cpuPower.ByteSizeLong() > 0 && CustomMode::skipOutOfCustom(*this,*m_sysFsDriverManager,"CPU power limits"))
    {
        return {};
    }

    /*
     * Older firmware: the order of Lenovo Legion Toolkit (long term, short term, peak, cross loading, APU sPPT,
     * temperature), a failed write does not stop the next limits, the failed ones are reported at the end
     */
    if(legacy())
    {
        const auto cpu = m_sysFsDriverManager->view<SysFsDriverLegionCpu>();

        m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionCpu::DRIVER_NAME,true);
        auto cleanup =  qScopeGuard([this] { m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionCpu::DRIVER_NAME,false); });

        WriteBatch batch(*this);

        CpuGpuLimits::write(batch,cpu,CpuGpuLimits::CPU_POWER,cpuPower);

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

    OtherLimits::write(batch,other,OtherLimits::CPU_POWER,cpuPower);

    m_sysFsDriverManager->processAllUdevEvents(100);

    batch.finish();
    return {};
}

QByteArray SysFsDataProviderCPUPower::settableData(const QByteArray &data, Origin origin)
{
    return settableMessage<legion::messages::CPUPower>(data,[this,origin](legion::messages::CPUPower& cpuPower) { settable(cpuPower,origin); });
}

void SysFsDataProviderCPUPower::settable(legion::messages::CPUPower &cpuPower, Origin origin)
{
    /*
     * Limits are set in the custom power mode, values are checked against its descriptor (same as the GUI)
     */
    constexpr int mode = legion::messages::PowerProfile::POWER_PROFILE_CUSTOM;

    /*
     * Descriptors of the limits from the hardware (separate copy, the message may be the current state itself)
     */
    const auto current = parseMessage<legion::messages::CPUPower>(serializeAndGetData());

    /*
     * Peak power limit and APU sPPT: only when the firmware has them (e.g. AMD), a limit the kernel driver does not
     * register is not in the current data and is skipped
     */
    settableLimits(cpuPower,current,mode,origin);
}


}
