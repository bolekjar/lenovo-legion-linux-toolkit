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
        const SysFsDriverLegionCpuGpu::CpuGpu::GPU gpu(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionGpu::DRIVER_NAME));

        CpuGpuLimits::read(gpu.m_gpu_power_boost,power.mutable_gpu_power_boost());
        CpuGpuLimits::read(gpu.m_gpu_configurable_tgp,power.mutable_gpu_configurable_tgp());
        CpuGpuLimits::read(gpu.m_gpu_temperature_limit,power.mutable_gpu_temperature_limit());

        power.set_ctgp_offset(true);

        LimitSteps::fill<legion::messages::GPUPower::Limit>(power);

        return serializeMessage(power);
    }


    try {
        SysFsDriverLegionOther::Other::GPU gpuControl(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionOther::DRIVER_NAME));

        auto setValue = [](const std::filesystem::path& path,std::function<void (legion::messages::GPUPower::Limit::Descriptor &descriptor,uint value)> setter,auto map)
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
                        THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::INVALID_DATA,std::string("Invalid CPU power data !").c_str());
                    }
                }
            }
            else
            {
                THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::INVALID_DATA,std::string("Invalid CPU power data !").c_str());
            }
        };

        auto setValuesSteps = [](const std::filesystem::path& path,std::function<void (legion::messages::GPUPower::Limit::Descriptor &descriptor,const QList<QString>& values)> setter,auto map)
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
                        THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::INVALID_DATA,std::string("Invalid CPU power data !").c_str());
                    }
                }
            }
            else
            {
                THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::INVALID_DATA,std::string("Invalid CPU power data !").c_str());
            }
        };



        if(!gpuControl.m_gpu_power_boost.m_current_value.empty())
        {
            power.mutable_gpu_power_boost()->set_current_value(static_cast<quint8>(getData(gpuControl.m_gpu_power_boost.m_current_value).toUShort()));
            setValue(gpuControl.m_gpu_power_boost.m_default_value,[&](legion::messages::GPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_default_value(value);
            },power.mutable_gpu_power_boost()->mutable_mode_descriptor_map());
            setValue(gpuControl.m_gpu_power_boost.m_supported,[&](legion::messages::GPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_supported(value);
            },power.mutable_gpu_power_boost()->mutable_mode_descriptor_map());
            setValuesSteps(gpuControl.m_gpu_power_boost.m_steps,[&](legion::messages::GPUPower::Limit::Descriptor &descriptor,const QList<QString>& values){
                for (const auto& val : values) {
                    descriptor.add_steps(val.toUInt());
                }
            },power.mutable_gpu_power_boost()->mutable_mode_descriptor_map());
        }



        if(!gpuControl.m_gpu_configurable_tgp.m_current_value.empty())
        {
            power.mutable_gpu_configurable_tgp()->set_current_value(static_cast<quint8>(getData(gpuControl.m_gpu_configurable_tgp.m_current_value).toUShort()));
            setValue(gpuControl.m_gpu_configurable_tgp.m_default_value,[&](legion::messages::GPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_default_value(value);
            },power.mutable_gpu_configurable_tgp()->mutable_mode_descriptor_map());
            setValue(gpuControl.m_gpu_configurable_tgp.m_supported,[&](legion::messages::GPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_supported(value);
            },power.mutable_gpu_configurable_tgp()->mutable_mode_descriptor_map());
            setValuesSteps(gpuControl.m_gpu_configurable_tgp.m_steps,[&](legion::messages::GPUPower::Limit::Descriptor &descriptor,const QList<QString>& values){
                for (const auto& val : values) {
                    descriptor.add_steps(val.toUInt());
                }
            },power.mutable_gpu_configurable_tgp()->mutable_mode_descriptor_map());
        }




        if(!gpuControl.m_gpu_temperature_limit.m_current_value.empty())
        {
            power.mutable_gpu_temperature_limit()->set_current_value(static_cast<quint8>(getData(gpuControl.m_gpu_temperature_limit.m_current_value).toUShort()));
            setValue(gpuControl.m_gpu_temperature_limit.m_default_value,[&](legion::messages::GPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_default_value(value);
            },power.mutable_gpu_temperature_limit()->mutable_mode_descriptor_map());

            setValue(gpuControl.m_gpu_temperature_limit.m_max_value,[&](legion::messages::GPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_max_value(value);
            },power.mutable_gpu_temperature_limit()->mutable_mode_descriptor_map());

            setValue(gpuControl.m_gpu_temperature_limit.m_min_value,[&](legion::messages::GPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_min_value(value);
            },power.mutable_gpu_temperature_limit()->mutable_mode_descriptor_map());

            setValue(gpuControl.m_gpu_temperature_limit.m_scalar_increment,[&](legion::messages::GPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_scalar_increment(value);
            },power.mutable_gpu_temperature_limit()->mutable_mode_descriptor_map());

            setValue(gpuControl.m_gpu_temperature_limit.m_supported,[&](legion::messages::GPUPower::Limit::Descriptor &descriptor,uint value){
                descriptor.set_supported(value);
            },power.mutable_gpu_temperature_limit()->mutable_mode_descriptor_map());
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
        const SysFsDriverLegionCpuGpu::CpuGpu::GPU gpu(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionGpu::DRIVER_NAME));

        m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionGpu::DRIVER_NAME,true);
        auto cleanup =  qScopeGuard([this] { m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionGpu::DRIVER_NAME,false); });

        WriteBatch batch(*this);

        CpuGpuLimits::write(batch,gpu.m_gpu_power_boost,power.has_gpu_power_boost(),power.gpu_power_boost(),"GPU Dynamic Boost","W");
        CpuGpuLimits::write(batch,gpu.m_gpu_configurable_tgp,power.has_gpu_configurable_tgp(),power.gpu_configurable_tgp(),"GPU configurable TGP","W");
        CpuGpuLimits::write(batch,gpu.m_gpu_temperature_limit,power.has_gpu_temperature_limit(),power.gpu_temperature_limit(),"GPU temperature limit","°C");

        m_sysFsDriverManager->processAllUdevEvents(100);

        batch.finish();
        return {};
    }

    SysFsDriverLegionOther::Other::GPU gpuControl(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionOther::DRIVER_NAME));

    m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionOther::DRIVER_NAME,true);
    auto cleanup =  qScopeGuard([this] { m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionOther::DRIVER_NAME,false); });

    /*
     * A limit refused by the firmware does not stop the others
     */
    WriteBatch batch(*this);

    if(power.has_gpu_power_boost()) {
        batch.set(gpuControl.m_gpu_power_boost.m_current_value,power.gpu_power_boost().current_value(),"gpu_power_boost");
    }
    if(power.has_gpu_configurable_tgp()) {
        batch.set(gpuControl.m_gpu_configurable_tgp.m_current_value,power.gpu_configurable_tgp().current_value(),"gpu_configurable_tgp");
    }
    if(power.has_gpu_temperature_limit()) {
        batch.set(gpuControl.m_gpu_temperature_limit.m_current_value,power.gpu_temperature_limit().current_value(),"gpu_temperature_limit");
    }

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

    if(gpuPower.has_gpu_power_boost()       && !settableLimit(*gpuPower.mutable_gpu_power_boost(),current.gpu_power_boost(),mode,origin,"gpu_power_boost"))             gpuPower.clear_gpu_power_boost();
    if(gpuPower.has_gpu_configurable_tgp()  && !settableLimit(*gpuPower.mutable_gpu_configurable_tgp(),current.gpu_configurable_tgp(),mode,origin,"gpu_configurable_tgp"))   gpuPower.clear_gpu_configurable_tgp();
    if(gpuPower.has_gpu_temperature_limit() && !settableLimit(*gpuPower.mutable_gpu_temperature_limit(),current.gpu_temperature_limit(),mode,origin,"gpu_temperature_limit")) gpuPower.clear_gpu_temperature_limit();
}


}
