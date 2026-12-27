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
        const SysFsDriverLegionCpuGpu::CpuGpu::CPU cpu(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionCpu::DRIVER_NAME));

        CpuGpuLimits::read(cpu.m_cpu_ltp_limit,cpuPower.mutable_cpu_ltp_limit());
        CpuGpuLimits::read(cpu.m_cpu_stp_limit,cpuPower.mutable_cpu_stp_limit());
        CpuGpuLimits::read(cpu.m_cpu_pp_limit,cpuPower.mutable_cpu_pp_limit());
        CpuGpuLimits::read(cpu.m_cpu_clp_limit,cpuPower.mutable_cpu_clp_limit());
        CpuGpuLimits::read(cpu.m_apus_pptp_limit,cpuPower.mutable_apus_pptp_limit());
        CpuGpuLimits::read(cpu.m_cpu_tmp_limit,cpuPower.mutable_cpu_tmp_limit());

        LimitSteps::fill<legion::messages::CPUPower::Limit>(cpuPower);

        return serializeMessage(cpuPower);
    }

    try {
        SysFsDriverLegionOther::Other::CPU cpuControl(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionOther::DRIVER_NAME));
        SysFsDriverLegionOther::Other::GPU gpuControl(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionOther::DRIVER_NAME));

        /*
         * STP power limit
         */
        if(!cpuControl.m_cpu_stp_limit.m_current_value.empty())
        {
            cpuPower.mutable_cpu_stp_limit()->set_current_value(getData(cpuControl.m_cpu_stp_limit.m_current_value).toUInt());
            setValue(cpuControl.m_cpu_stp_limit.m_default_value,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_default_value(value);
            },cpuPower.mutable_cpu_stp_limit()->mutable_mode_descriptor_map());

            setValue(cpuControl.m_cpu_stp_limit.m_max_value,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_max_value(value);
            },cpuPower.mutable_cpu_stp_limit()->mutable_mode_descriptor_map());

            setValue(cpuControl.m_cpu_stp_limit.m_min_value,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_min_value(value);
            },cpuPower.mutable_cpu_stp_limit()->mutable_mode_descriptor_map());

            setValue(cpuControl.m_cpu_stp_limit.m_scalar_increment,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_scalar_increment(value);
            },cpuPower.mutable_cpu_stp_limit()->mutable_mode_descriptor_map());

            setValue(cpuControl.m_cpu_stp_limit.m_supported,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_supported(value);
            },cpuPower.mutable_cpu_stp_limit()->mutable_mode_descriptor_map());
        }


        /*
         * LTP power limit
         */
        if(!cpuControl.m_cpu_ltp_limit.m_current_value.empty())
        {
            cpuPower.mutable_cpu_ltp_limit()->set_current_value(getData(cpuControl.m_cpu_ltp_limit.m_current_value).toUInt());
            setValue(cpuControl.m_cpu_ltp_limit.m_default_value,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_default_value(value);
            },cpuPower.mutable_cpu_ltp_limit()->mutable_mode_descriptor_map());
            setValue(cpuControl.m_cpu_ltp_limit.m_max_value,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_max_value(value);
            },cpuPower.mutable_cpu_ltp_limit()->mutable_mode_descriptor_map());
            setValue(cpuControl.m_cpu_ltp_limit.m_min_value,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_min_value(value);
            },cpuPower.mutable_cpu_ltp_limit()->mutable_mode_descriptor_map());
            setValue(cpuControl.m_cpu_ltp_limit.m_scalar_increment,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_scalar_increment(value);
            },cpuPower.mutable_cpu_ltp_limit()->mutable_mode_descriptor_map());
            setValue(cpuControl.m_cpu_ltp_limit.m_supported,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_supported(value);
            },cpuPower.mutable_cpu_ltp_limit()->mutable_mode_descriptor_map());
        }



        /*
         * CLP power limit
         */
        if(!cpuControl.m_cpu_clp_limit.m_current_value.empty())
        {
            cpuPower.mutable_cpu_clp_limit()->set_current_value(getData(cpuControl.m_cpu_clp_limit.m_current_value).toUInt());
            setValue(cpuControl.m_cpu_clp_limit.m_default_value,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_default_value(value);
            },cpuPower.mutable_cpu_clp_limit()->mutable_mode_descriptor_map());
            setValue(cpuControl.m_cpu_clp_limit.m_max_value,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_max_value(value);
            },cpuPower.mutable_cpu_clp_limit()->mutable_mode_descriptor_map());
            setValue(cpuControl.m_cpu_clp_limit.m_min_value,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_min_value(value);
            },cpuPower.mutable_cpu_clp_limit()->mutable_mode_descriptor_map());
            setValue(cpuControl.m_cpu_clp_limit.m_scalar_increment,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_scalar_increment(value);
            },cpuPower.mutable_cpu_clp_limit()->mutable_mode_descriptor_map());
            setValue(cpuControl.m_cpu_clp_limit.m_supported,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_supported(value);
            },cpuPower.mutable_cpu_clp_limit()->mutable_mode_descriptor_map());
        }



        /*
         * TMP power limit
         */
        if(!cpuControl.m_cpu_tmp_limit.m_current_value.empty())
        {
            cpuPower.mutable_cpu_tmp_limit()->set_current_value(getData(cpuControl.m_cpu_tmp_limit.m_current_value).toUInt());
            setValue(cpuControl.m_cpu_tmp_limit.m_default_value,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_default_value(value);
            },cpuPower.mutable_cpu_tmp_limit()->mutable_mode_descriptor_map());
            setValue(cpuControl.m_cpu_tmp_limit.m_max_value,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_max_value(value);
            },cpuPower.mutable_cpu_tmp_limit()->mutable_mode_descriptor_map());
            setValue(cpuControl.m_cpu_tmp_limit.m_min_value,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_min_value(value);
            },cpuPower.mutable_cpu_tmp_limit()->mutable_mode_descriptor_map());
            setValue(cpuControl.m_cpu_tmp_limit.m_scalar_increment,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_scalar_increment(value);
            },cpuPower.mutable_cpu_tmp_limit()->mutable_mode_descriptor_map());
            setValue(cpuControl.m_cpu_tmp_limit.m_supported,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_supported(value);
            },cpuPower.mutable_cpu_tmp_limit()->mutable_mode_descriptor_map());
        }


        /*
         * Peak power limit and APU sPPT (AMD): only when the firmware has them (the kernel driver hides them otherwise,
         * e.g. on Intel)
         */
        const auto readLimit = [&](const SysFsDriverLegionOther::Other::StandardAttributesCapData01& attributes,legion::messages::CPUPower::Limit* limit) {
            if(attributes.m_current_value.empty())
            {
                return;
            }

            limit->set_current_value(getData(attributes.m_current_value).toUInt());
            setValue(attributes.m_default_value,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_default_value(value);
            },limit->mutable_mode_descriptor_map());
            setValue(attributes.m_max_value,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_max_value(value);
            },limit->mutable_mode_descriptor_map());
            setValue(attributes.m_min_value,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_min_value(value);
            },limit->mutable_mode_descriptor_map());
            setValue(attributes.m_scalar_increment,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_scalar_increment(value);
            },limit->mutable_mode_descriptor_map());
            setValue(attributes.m_supported,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_supported(value);
            },limit->mutable_mode_descriptor_map());
        };

        readLimit(cpuControl.m_cpu_pp_limit,cpuPower.mutable_cpu_pp_limit());
        readLimit(cpuControl.m_apus_pptp_limit,cpuPower.mutable_apus_pptp_limit());


        /*
         * PL1 tau
         */
        if(!cpuControl.m_cpu_pl1_tau.m_current_value.empty())
        {
            cpuPower.mutable_cpu_pl1_tau()->set_current_value(getData(cpuControl.m_cpu_pl1_tau.m_current_value).toUInt());
            setValue(cpuControl.m_cpu_pl1_tau.m_default_value,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_default_value(value);
            },cpuPower.mutable_cpu_pl1_tau()->mutable_mode_descriptor_map());
            setValue(cpuControl.m_cpu_pl1_tau.m_supported,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_supported(value);
            },cpuPower.mutable_cpu_pl1_tau()->mutable_mode_descriptor_map());
            setValuesSteps(cpuControl.m_cpu_pl1_tau.m_steps,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,const QList<QString>& values){
                for (const auto& val : values) {
                    descriptor.add_steps(val.toUInt());
                }
            },cpuPower.mutable_cpu_pl1_tau()->mutable_mode_descriptor_map());
        }


        /*
         * GPU total on ac
         */
        if(!gpuControl.m_gpu_total_onac.m_current_value.empty())
        {
            cpuPower.mutable_gpu_total_onac()->set_current_value(getData(gpuControl.m_gpu_total_onac.m_current_value).toUInt());
            setValue(gpuControl.m_gpu_total_onac.m_default_value,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_default_value(value);
            },cpuPower.mutable_gpu_total_onac()->mutable_mode_descriptor_map());
            setValue(gpuControl.m_gpu_total_onac.m_max_value,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_max_value(value);
            },cpuPower.mutable_gpu_total_onac()->mutable_mode_descriptor_map());
            setValue(gpuControl.m_gpu_total_onac.m_min_value,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_min_value(value);
            },cpuPower.mutable_gpu_total_onac()->mutable_mode_descriptor_map());
            setValue(gpuControl.m_gpu_total_onac.m_scalar_increment,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_scalar_increment(value);
            },cpuPower.mutable_gpu_total_onac()->mutable_mode_descriptor_map());
            setValue(gpuControl.m_gpu_total_onac.m_supported,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_supported(value);
            },cpuPower.mutable_gpu_total_onac()->mutable_mode_descriptor_map());
        }


        /*
         * GPU to CPU dynamic boost
         */
        if(!gpuControl.m_gpu_to_cpu_dynamic_boost.m_current_value.empty())
        {
            cpuPower.mutable_gpu_to_cpu_dynamic_boost()->set_current_value(getData(gpuControl.m_gpu_to_cpu_dynamic_boost.m_current_value).toUInt());
            setValue(gpuControl.m_gpu_to_cpu_dynamic_boost.m_default_value,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_default_value(value);
            },cpuPower.mutable_gpu_to_cpu_dynamic_boost()->mutable_mode_descriptor_map());
            setValue(gpuControl.m_gpu_to_cpu_dynamic_boost.m_supported,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_supported(value);
            },cpuPower.mutable_gpu_to_cpu_dynamic_boost()->mutable_mode_descriptor_map());
            setValuesSteps(gpuControl.m_gpu_to_cpu_dynamic_boost.m_steps,[&](legion::messages::CPUPower::Limit::Descriptor &descriptor,const QList<QString>& values){
                for (const auto& val : values) {
                    descriptor.add_steps(val.toUInt());
                }
            },cpuPower.mutable_gpu_to_cpu_dynamic_boost()->mutable_mode_descriptor_map());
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
        const SysFsDriverLegionCpuGpu::CpuGpu::CPU cpu(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionCpu::DRIVER_NAME));

        m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionCpu::DRIVER_NAME,true);
        auto cleanup =  qScopeGuard([this] { m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionCpu::DRIVER_NAME,false); });

        WriteBatch batch(*this);

        CpuGpuLimits::write(batch,cpu.m_cpu_ltp_limit,cpuPower.has_cpu_ltp_limit(),cpuPower.cpu_ltp_limit(),"CPU long term power limit","W");
        CpuGpuLimits::write(batch,cpu.m_cpu_stp_limit,cpuPower.has_cpu_stp_limit(),cpuPower.cpu_stp_limit(),"CPU short term power limit","W");
        CpuGpuLimits::write(batch,cpu.m_cpu_pp_limit,cpuPower.has_cpu_pp_limit(),cpuPower.cpu_pp_limit(),"CPU peak power limit","W");
        CpuGpuLimits::write(batch,cpu.m_cpu_clp_limit,cpuPower.has_cpu_clp_limit(),cpuPower.cpu_clp_limit(),"CPU cross loading power limit","W");
        CpuGpuLimits::write(batch,cpu.m_apus_pptp_limit,cpuPower.has_apus_pptp_limit(),cpuPower.apus_pptp_limit(),"APU sPPT power limit","W");
        CpuGpuLimits::write(batch,cpu.m_cpu_tmp_limit,cpuPower.has_cpu_tmp_limit(),cpuPower.cpu_tmp_limit(),"CPU temperature limit","°C");

        m_sysFsDriverManager->processAllUdevEvents(100);

        batch.finish();
        return {};
    }

    SysFsDriverLegionOther::Other::CPU                   cpuControl(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionOther::DRIVER_NAME));
    SysFsDriverLegionOther::Other::GPU                   gpuControl(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionOther::DRIVER_NAME));

    m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionOther::DRIVER_NAME,true);
    auto cleanup =  qScopeGuard([this] { m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionOther::DRIVER_NAME,false); });

    /*
     * A limit refused by the firmware does not stop the others
     */
    WriteBatch batch(*this);

    if(cpuPower.has_cpu_tmp_limit()) {
        batch.set(cpuControl.m_cpu_tmp_limit.m_current_value,cpuPower.cpu_tmp_limit().current_value(),"cpu_tmp_limit");
    }
    if(cpuPower.has_cpu_clp_limit()) {
        batch.set(cpuControl.m_cpu_clp_limit.m_current_value,cpuPower.cpu_clp_limit().current_value(),"cpu_clp_limit");
    }
    if(cpuPower.has_cpu_ltp_limit()) {
        batch.set(cpuControl.m_cpu_ltp_limit.m_current_value,cpuPower.cpu_ltp_limit().current_value(),"cpu_ltp_limit");
    }
    if(cpuPower.has_cpu_stp_limit()) {
        batch.set(cpuControl.m_cpu_stp_limit.m_current_value,cpuPower.cpu_stp_limit().current_value(),"cpu_stp_limit");
    }
    if(cpuPower.has_cpu_pp_limit()) {
        batch.set(cpuControl.m_cpu_pp_limit.m_current_value,cpuPower.cpu_pp_limit().current_value(),"cpu_pp_limit");
    }
    if(cpuPower.has_apus_pptp_limit()) {
        batch.set(cpuControl.m_apus_pptp_limit.m_current_value,cpuPower.apus_pptp_limit().current_value(),"apus_pptp_limit");
    }
    if(cpuPower.has_cpu_pl1_tau()) {
        batch.set(cpuControl.m_cpu_pl1_tau.m_current_value,cpuPower.cpu_pl1_tau().current_value(),"cpu_pl1_tau");
    }
    if(cpuPower.has_gpu_total_onac()) {
        batch.set(gpuControl.m_gpu_total_onac.m_current_value,cpuPower.gpu_total_onac().current_value(),"gpu_total_onac");
    }
    if(cpuPower.has_gpu_to_cpu_dynamic_boost()) {
        batch.set(gpuControl.m_gpu_to_cpu_dynamic_boost.m_current_value,cpuPower.gpu_to_cpu_dynamic_boost().current_value(),"gpu_to_cpu_dynamic_boost");
    }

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
    if(cpuPower.has_cpu_pp_limit()             && !settableLimit(*cpuPower.mutable_cpu_pp_limit(),current.cpu_pp_limit(),mode,origin,"cpu_pp_limit"))                         cpuPower.clear_cpu_pp_limit();
    if(cpuPower.has_apus_pptp_limit()          && !settableLimit(*cpuPower.mutable_apus_pptp_limit(),current.apus_pptp_limit(),mode,origin,"apus_pptp_limit"))                cpuPower.clear_apus_pptp_limit();

    if(cpuPower.has_cpu_tmp_limit()            && !settableLimit(*cpuPower.mutable_cpu_tmp_limit(),current.cpu_tmp_limit(),mode,origin,"cpu_tmp_limit"))                       cpuPower.clear_cpu_tmp_limit();
    if(cpuPower.has_cpu_clp_limit()            && !settableLimit(*cpuPower.mutable_cpu_clp_limit(),current.cpu_clp_limit(),mode,origin,"cpu_clp_limit"))                       cpuPower.clear_cpu_clp_limit();
    if(cpuPower.has_cpu_ltp_limit()            && !settableLimit(*cpuPower.mutable_cpu_ltp_limit(),current.cpu_ltp_limit(),mode,origin,"cpu_ltp_limit"))                       cpuPower.clear_cpu_ltp_limit();
    if(cpuPower.has_cpu_stp_limit()            && !settableLimit(*cpuPower.mutable_cpu_stp_limit(),current.cpu_stp_limit(),mode,origin,"cpu_stp_limit"))                       cpuPower.clear_cpu_stp_limit();
    if(cpuPower.has_cpu_pl1_tau()              && !settableLimit(*cpuPower.mutable_cpu_pl1_tau(),current.cpu_pl1_tau(),mode,origin,"cpu_pl1_tau"))                           cpuPower.clear_cpu_pl1_tau();
    if(cpuPower.has_gpu_total_onac()           && !settableLimit(*cpuPower.mutable_gpu_total_onac(),current.gpu_total_onac(),mode,origin,"gpu_total_onac"))                     cpuPower.clear_gpu_total_onac();
    if(cpuPower.has_gpu_to_cpu_dynamic_boost() && !settableLimit(*cpuPower.mutable_gpu_to_cpu_dynamic_boost(),current.gpu_to_cpu_dynamic_boost(),mode,origin,"gpu_to_cpu_dynamic_boost")) cpuPower.clear_gpu_to_cpu_dynamic_boost();
}

void SysFsDataProviderCPUPower::setValue(const std::filesystem::path &path, std::function<void (legion::messages::CPUPower::Limit::Descriptor &, uint)> setter, auto map) const
{
    if(!getData(path).trimmed().isEmpty())
    {
        auto modeValue = getData(path).split(',');

        for (unsigned int i = 0; i < modeValue.size(); ++i) {
            auto range = modeValue.at(i).split('=');

            if(range.size() == 2)
            {
                setter((*map)[range.at(0).toUInt()],range.at(1).toUInt());
            }
            else
            {
                THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::INVALID_DATA,std::string("Invalid power data !").c_str());
            }
        }
    }
    else
    {
        THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::INVALID_DATA,std::string("Invalid power data !").c_str());
    }
}

void SysFsDataProviderCPUPower::setValuesSteps(const std::filesystem::path &path, std::function<void (legion::messages::CPUPower::Limit::Descriptor &, const QList<QString> &)> setter, auto map) const
{
    if(!getData(path).trimmed().isEmpty())
    {
        auto modeValue = getData(path).split(',');

        for (unsigned int i = 0; i < modeValue.size(); ++i) {
            auto range = modeValue.at(i).split('=');

            if(range.size() == 2)
            {
                setter((*map)[range.at(0).toUInt()],range.at(1).split("|"));
            }
            else
            {
                THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::INVALID_DATA,std::string("Invalid power data !").c_str());
            }
        }
    }
    else
    {
        THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::INVALID_DATA,std::string("Invalid power data !").c_str());
    }
}


}
