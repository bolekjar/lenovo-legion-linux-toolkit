#include "DataProviderNvidiaNvml.h"

#include <utility>

#include <QScopeGuard>
#include <KitLog.h>

#include <NvidiaNvml.pb.h>

#include <SysFs.h>

namespace LenovoLegionDaemon::Kit {


DataProviderNvidiaNvml::DataProviderNvidiaNvml(): DataProvider(dataType),
    m_maxGraphicsClock(0),
    m_maxSmClock(0),
    m_maxMemClock(0),
    m_minGpuOffset(0),
    m_minMemOffset(0),
    m_maxGpuOffset(0),
    m_maxMemOffset(0),
    m_device(nullptr),
    m_hasGpu(false),
    m_idleTimerId(-1),
    m_openFailureLogged(false)
{

}

DataProviderNvidiaNvml::~DataProviderNvidiaNvml()
{
    cleanUp();
}

QByteArray DataProviderNvidiaNvml::serializeAndGetData()
{
    legion::messages::NvidiaNvml gpuData;
    QByteArray                   byteArray;


    LOG_T(__PRETTY_FUNCTION__);

    /*
     * Suspended GPU (runtime D3) is not queried and NVML is not opened for it, every NVML query (and nvmlInit)
     * would wake it up. Static data are known after the first open.
     */
    /*
     * Released (iGPU only, Auto on the battery): closed, reported as suspended (the static data of the last open)
     */
    const bool released = m_released && m_released();
    const bool present  = !m_present || m_present();

    if((released || !present) && m_device != nullptr)
    {
        LOG_I(QString("NVML closed: ").append(present ? "the dGPU is released (iGPU only, Auto on the battery)" : "the dGPU is not on the PCI bus"));
        close();
    }

    const bool suspended = m_hasGpu && (released || isSuspended());

    if(!suspended && !released && present)
    {
        open();
    }

    /*
     * Static data, not without the GPU on the PCI bus (kept for its return)
     */
    if(m_hasGpu && present)
    {
        LOG_T("Filling NVML GPU data");

        /*
         * Name
         */
        gpuData.set_name(m_GPUName.toStdString());


        /*
         * Min Max values
         */
        gpuData.mutable_hardware_monitor()->mutable_memory_clock()->set_max_value(m_maxMemClock);
        gpuData.mutable_hardware_monitor()->mutable_memory_clock()->set_min_value(0);

        gpuData.mutable_hardware_monitor()->mutable_sm_clock()->set_max_value(m_maxSmClock);
        gpuData.mutable_hardware_monitor()->mutable_sm_clock()->set_min_value(0);

        gpuData.mutable_hardware_monitor()->mutable_gpu_clock()->set_max_value(m_maxGraphicsClock);
        gpuData.mutable_hardware_monitor()->mutable_gpu_clock()->set_min_value(0);

        gpuData.mutable_hardware_monitor()->mutable_gpu_utilization()->set_max_value(100);
        gpuData.mutable_hardware_monitor()->mutable_gpu_utilization()->set_min_value(0);

        gpuData.mutable_hardware_monitor()->mutable_memory_utilization()->set_max_value(100);
        gpuData.mutable_hardware_monitor()->mutable_memory_utilization()->set_min_value(0);

        /*
         * Specific data
         */
        gpuData.mutable_hardware_monitor()->mutable_temperature()->set_shutdown(m_shutdownTempThreshold);
        gpuData.mutable_hardware_monitor()->mutable_temperature()->set_slowdown(m_slowdownTempThreshold);


        gpuData.mutable_hardware_monitor()->mutable_power()->set_min_value(m_powerLimitMin);
        gpuData.mutable_hardware_monitor()->mutable_power()->set_max_value(m_powerLimitMax);


        gpuData.mutable_hardware_monitor()->mutable_pcie()->set_generation_max(m_pciGenerationMax);
        gpuData.mutable_hardware_monitor()->mutable_pcie()->set_width_max(m_pciWidthMax);


        gpuData.mutable_gpu_offset()->set_min(m_minGpuOffset);
        gpuData.mutable_gpu_offset()->set_max(m_maxGpuOffset);
        gpuData.mutable_memory_offset()->set_min(m_minMemOffset);
        gpuData.mutable_memory_offset()->set_max(m_maxMemOffset);



        if(suspended || isSuspended())
        {
            LOG_T("NVIDIA GPU is suspended, only static data and last known offsets");
            gpuData.set_gpu_suspended(true);

            if(m_defaultPowerLimit.has_value())
            {
                gpuData.mutable_hardware_monitor()->mutable_power()->set_default_value(*m_defaultPowerLimit);
            }
        }
        else if(m_device != nullptr)
        {
            readDynamicData(gpuData);
            m_lastUse = clock_T::now();
        }

        if(m_gpuOffset.has_value())
        {
            gpuData.mutable_gpu_offset()->set_value(*m_gpuOffset);
        }

        if(m_memOffset.has_value())
        {
            gpuData.mutable_memory_offset()->set_value(*m_memOffset);
        }

        if(m_statisticsEnabled)
        {
            fillStatistics(gpuData);
        }
    }
    else
    {
        LOG_T("No NVIDIA GPU detected, skipping data collection.");
    }

    gpuData.set_statistics_enabled(m_statisticsEnabled);


    byteArray.resize(gpuData.ByteSizeLong());
    if(!gpuData.SerializeToArray(byteArray.data(),byteArray.size()))
    {
        THROW_EXCEPTION(exception_T,ERROR_CODES::SERIALIZE_ERROR,"Serialize of data message error !");
    }

    return byteArray;
}

void DataProviderNvidiaNvml::readDynamicData(legion::messages::NvidiaNvml &gpuData)
{
    nvmlReturn_t result;
    unsigned int graphicsClock, smClock, memClock;
    int gpuOffset, memOffset;

    // Get current clock speeds
    result = nvmlDeviceGetClockInfo(m_device, NVML_CLOCK_GRAPHICS, &graphicsClock);
    if (NVML_SUCCESS == result) {
        gpuData.mutable_hardware_monitor()->mutable_gpu_clock()->set_value(graphicsClock);
    }

    result = nvmlDeviceGetClockInfo(m_device, NVML_CLOCK_SM, &smClock);
    if (NVML_SUCCESS == result) {
        gpuData.mutable_hardware_monitor()->mutable_sm_clock()->set_value(smClock);
    }

    result = nvmlDeviceGetClockInfo(m_device, NVML_CLOCK_MEM, &memClock);
    if (NVML_SUCCESS == result) {
        gpuData.mutable_hardware_monitor()->mutable_memory_clock()->set_value(memClock);
    }


    // Get utilization (GPU and memory)
    nvmlUtilization_t utilization;
    result = nvmlDeviceGetUtilizationRates(m_device, &utilization);
    if (NVML_SUCCESS == result) {
        gpuData.mutable_hardware_monitor()->mutable_gpu_utilization()->set_value(utilization.gpu);
        gpuData.mutable_hardware_monitor()->mutable_memory_utilization()->set_value(utilization.memory);
    }

    // Get temperature
    nvmlTemperature_t tempInfo;
    tempInfo.version = nvmlTemperature_v1;
    tempInfo.sensorType = NVML_TEMPERATURE_GPU;
    result = nvmlDeviceGetTemperatureV(m_device, &tempInfo);
    if (NVML_SUCCESS == result) {
        gpuData.mutable_hardware_monitor()->mutable_temperature()->set_value(tempInfo.temperature);
    }

    // Get memory info: v2 tells the reserve of the driver and the firmware apart (v1 counts it as used, about 400 MB),
    // v1 for an older driver
    nvmlMemory_v2_t memoryV2 {};
    memoryV2.version = nvmlMemory_v2;
    result = nvmlDeviceGetMemoryInfo_v2(m_device, &memoryV2);
    if (NVML_SUCCESS == result) {
        gpuData.mutable_hardware_monitor()->mutable_memory_use()->set_used(memoryV2.used);
        gpuData.mutable_hardware_monitor()->mutable_memory_use()->set_free(memoryV2.free);
        gpuData.mutable_hardware_monitor()->mutable_memory_use()->set_total(memoryV2.total);
        gpuData.mutable_hardware_monitor()->mutable_memory_use()->set_reserved(memoryV2.reserved);
    }
    else
    {
        nvmlMemory_t memory;
        result = nvmlDeviceGetMemoryInfo(m_device, &memory);
        if (NVML_SUCCESS == result) {
            gpuData.mutable_hardware_monitor()->mutable_memory_use()->set_used(memory.used);
            gpuData.mutable_hardware_monitor()->mutable_memory_use()->set_free(memory.free);
            gpuData.mutable_hardware_monitor()->mutable_memory_use()->set_total(memory.total);
        }
    }

    // Get current power draw
    unsigned int power_draw;
    result = nvmlDeviceGetPowerUsage(m_device, &power_draw);
    if (NVML_SUCCESS == result) {
        gpuData.mutable_hardware_monitor()->mutable_power()->set_value(power_draw);
    }

    // Get total energy consumption
    unsigned long long total_energy;
    result = nvmlDeviceGetTotalEnergyConsumption(m_device, &total_energy);
    if (NVML_SUCCESS == result) {
        gpuData.mutable_hardware_monitor()->mutable_power()->set_total(total_energy);
    }

    unsigned int default_power_limit;
    result = nvmlDeviceGetPowerManagementDefaultLimit(m_device, &default_power_limit);
    if (NVML_SUCCESS == result) {
        gpuData.mutable_hardware_monitor()->mutable_power()->set_default_value(default_power_limit);
        m_defaultPowerLimit = default_power_limit;
    }

    // Get enforced power limit (actual limit being enforced)
    unsigned int enforced_power_limit;
    result = nvmlDeviceGetEnforcedPowerLimit(m_device, &enforced_power_limit);
    if (NVML_SUCCESS == result) {
        gpuData.mutable_hardware_monitor()->mutable_power()->set_enforced_value(enforced_power_limit);
    }

    // Get PCIe info
    unsigned int curr_link_gen, curr_link_width;
    result = nvmlDeviceGetCurrPcieLinkGeneration(m_device, &curr_link_gen);
    if (NVML_SUCCESS == result) {
        gpuData.mutable_hardware_monitor()->mutable_pcie()->set_generation(curr_link_gen);
    }

    result = nvmlDeviceGetCurrPcieLinkWidth(m_device, &curr_link_width);
    if (NVML_SUCCESS == result) {
        gpuData.mutable_hardware_monitor()->mutable_pcie()->set_width(curr_link_width);
    }

    // Get PCIe throughput
    unsigned int tx_throughput, rx_throughput;
    result = nvmlDeviceGetPcieThroughput(m_device, NVML_PCIE_UTIL_TX_BYTES, &tx_throughput);
    if (NVML_SUCCESS == result) {
        gpuData.mutable_hardware_monitor()->mutable_pcie()->set_tx_bytes(tx_throughput);
    }

    result = nvmlDeviceGetPcieThroughput(m_device, NVML_PCIE_UTIL_RX_BYTES, &rx_throughput);
    if (NVML_SUCCESS == result) {
        gpuData.mutable_hardware_monitor()->mutable_pcie()->set_rx_bytes(rx_throughput);
    }

    // Get GPU clock offset
    result = nvmlDeviceGetGpcClkVfOffset(m_device, &gpuOffset);
    if (NVML_SUCCESS == result) {
        m_gpuOffset = gpuOffset;
    }

    // Get Memory clock offset
    result = nvmlDeviceGetMemClkVfOffset(m_device, &memOffset);
    if (NVML_SUCCESS == result) {
        m_memOffset = memOffset;
    }
}

void DataProviderNvidiaNvml::sampleStatistics()
{
    if(!m_statisticsEnabled)
    {
        return;
    }

    /*
     * History of the power every second: 0 W while suspended, unknown while NVML is not open
     */
    const bool suspended = m_device != nullptr && isSuspended();
    float      history   = suspended ? 0.0f : qQNaN();

    auto record = qScopeGuard([this,&history] {
        m_powerHistory.push_back(history);

        while(m_powerHistory.size() > HISTORY_SAMPLES)
        {
            m_powerHistory.pop_front();
        }
    });

    /*
     * Never opens NVML and never queries a suspended GPU: a sample only when it is open anyway, the use time is not
     * changed (NVML is closed after the idle time as before)
     */
    if(m_device == nullptr || suspended)
    {
        return;
    }

    Sample       sample;
    unsigned int power = 0;

    if(nvmlDeviceGetPowerUsage(m_device,&power) == NVML_SUCCESS)
    {
        sample.power = power / 1000.0;
        history      = static_cast<float>(sample.power);
    }

    if(nvmlDeviceGetCurrentClocksEventReasons(m_device,&sample.reasons) != NVML_SUCCESS)
    {
        sample.reasons = 0;
    }

    m_samples.push_back(sample);

    while(m_samples.size() > STATISTICS_SAMPLES)
    {
        m_samples.pop_front();
    }
}

void DataProviderNvidiaNvml::fillStatistics(legion::messages::NvidiaNvml &gpuData) const
{
    /*
     * Reasons which limit the clocks (not idle, application clocks, sync boost, display); the hardware reasons have
     * only the Throttle names in NVML
     */
    static const std::vector<std::pair<const char*,unsigned long long>> REASONS = {
        { "sw_power_cap",   nvmlClocksEventReasonSwPowerCap                },
        { "hw_slowdown",    nvmlClocksThrottleReasonHwSlowdown             },
        { "sw_thermal",     nvmlClocksEventReasonSwThermalSlowdown         },
        { "hw_thermal",     nvmlClocksThrottleReasonHwThermalSlowdown      },
        { "hw_power_brake", nvmlClocksThrottleReasonHwPowerBrakeSlowdown   }
    };

    auto* statistics = gpuData.mutable_statistics();

    for(const size_t seconds : { size_t(10), size_t(60), size_t(600) })
    {
        auto*        window = statistics->add_windows();
        const size_t count  = std::min(seconds,m_samples.size());
        double       sum    = 0;
        double       max    = 0;

        window->set_seconds(static_cast<uint32_t>(seconds));
        window->set_samples(static_cast<uint32_t>(count));

        std::vector<int> reasons(REASONS.size(),0);

        for(auto it = m_samples.end() - static_cast<std::ptrdiff_t>(count); it != m_samples.end(); ++it)
        {
            sum += it->power;
            max  = std::max(max,it->power);

            for(size_t i = 0; i < REASONS.size(); ++i)
            {
                if(it->reasons & REASONS[i].second)
                {
                    ++reasons[i];
                }
            }
        }

        if(count > 0)
        {
            window->set_power_avg(sum / static_cast<double>(count));
            window->set_power_max(max);

            for(size_t i = 0; i < REASONS.size(); ++i)
            {
                auto* reason = window->add_reasons();

                reason->set_name(REASONS[i].first);
                reason->set_share(100.0 * reasons[i] / static_cast<double>(count));
            }
        }
    }
}

bool DataProviderNvidiaNvml::isSuspended() const
{
    if(m_runtimeStatusPath.empty())
    {
        return false;
    }

    const QString status = Module::SysFs::readOptional(m_runtimeStatusPath).value_or(QString());

    return status == "suspended" || status == "suspending";
}

QByteArray DataProviderNvidiaNvml::serializeAndGetData(const QByteArray &requestData)
{
    legion::messages::NvidiaNvmlRequest request;

    if(!request.ParseFromArray(requestData.data(),static_cast<int>(requestData.size())))
    {
        THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::INVALID_DATA,"Parse of request message error !");
    }

    const QByteArray data = serializeAndGetData();

    if(!request.power_history() && !request.processes())
    {
        return data;
    }

    legion::messages::NvidiaNvml gpuData;

    if(!gpuData.ParseFromArray(data.data(),static_cast<int>(data.size())))
    {
        return data;
    }

    if(request.power_history())
    {
        for(const float value : m_powerHistory)
        {
            gpuData.add_power_history(value);
        }
    }

    /*
     * NVML is open by serializeAndGetData() only for the awake GPU
     */
    if(request.processes() && m_device != nullptr && !gpuData.gpu_suspended())
    {
        readProcessMemory(gpuData);
    }

    return serializeMessage(gpuData);
}

void DataProviderNvidiaNvml::readProcessMemory(legion::messages::NvidiaNvml &gpuData)
{
    /*
     * A process may have a graphics and a compute context: one entry of it, the larger memory (NVML reports the memory
     * of the process for each of them)
     */
    struct Context {
        std::optional<unsigned long long> used;
        bool                              graphics = false;
        bool                              compute  = false;
    };

    std::map<unsigned int,Context> contexts;

    for(const bool graphics : {true,false})
    {
        const auto query = graphics ? nvmlDeviceGetGraphicsRunningProcesses : nvmlDeviceGetComputeRunningProcesses;

        std::vector<nvmlProcessInfo_t> infos(64);
        unsigned int                   count  = static_cast<unsigned int>(infos.size());
        nvmlReturn_t                   result = query(m_device,&count,infos.data());

        // more processes than the space: once again with the number NVML told (it may grow in between)
        if(result == NVML_ERROR_INSUFFICIENT_SIZE)
        {
            infos.resize(count + 16);
            count  = static_cast<unsigned int>(infos.size());
            result = query(m_device,&count,infos.data());
        }

        if(result != NVML_SUCCESS)
        {
            LOG_D(QString("NVML processes of the GPU: ").append(nvmlErrorString(result)));
            continue;
        }

        for(unsigned int i = 0; i < count && i < infos.size(); ++i)
        {
            auto& context = contexts[infos[i].pid];

            (graphics ? context.graphics : context.compute) = true;

            if(infos[i].usedGpuMemory != static_cast<unsigned long long>(NVML_VALUE_NOT_AVAILABLE) && (!context.used.has_value() || *context.used < infos[i].usedGpuMemory))
            {
                context.used = infos[i].usedGpuMemory;
            }
        }
    }

    /*
     * Utilization by the processes: the samples of the last seconds (the time stamps of NVML are microseconds of the
     * real time clock), the newest one of a process. Not supported by every GPU and driver (then not sent).
     */
    std::map<unsigned int,nvmlProcessUtilizationSample_t> utilization;

    const unsigned long long since = static_cast<unsigned long long>(
        std::chrono::duration_cast<std::chrono::microseconds>((std::chrono::system_clock::now() - std::chrono::seconds(5)).time_since_epoch()).count());

    unsigned int samplesCount = 0;
    nvmlReturn_t result       = nvmlDeviceGetProcessUtilization(m_device,nullptr,&samplesCount,since);

    if(result == NVML_ERROR_INSUFFICIENT_SIZE && samplesCount > 0)
    {
        std::vector<nvmlProcessUtilizationSample_t> samples(samplesCount + 16);

        samplesCount = static_cast<unsigned int>(samples.size());
        result       = nvmlDeviceGetProcessUtilization(m_device,samples.data(),&samplesCount,since);

        if(result == NVML_SUCCESS)
        {
            for(unsigned int i = 0; i < samplesCount && i < samples.size(); ++i)
            {
                const auto found = utilization.find(samples[i].pid);

                if(found == utilization.end() || found->second.timeStamp < samples[i].timeStamp)
                {
                    utilization[samples[i].pid] = samples[i];
                }
            }
        }
    }

    if(result != NVML_SUCCESS && result != NVML_ERROR_NOT_FOUND && result != NVML_ERROR_INSUFFICIENT_SIZE)
    {
        LOG_D(QString("NVML utilization of the processes: ").append(nvmlErrorString(result)));
    }

    for(const auto& [pid,context] : contexts)
    {
        auto* process = gpuData.add_process_memory();

        process->set_pid(pid);
        process->set_graphics(context.graphics);
        process->set_compute(context.compute);

        if(context.used.has_value())
        {
            process->set_used_memory(*context.used);
        }

        if(const auto sample = utilization.find(pid); sample != utilization.end())
        {
            process->set_sm_util(sample->second.smUtil);
            process->set_memory_util(sample->second.memUtil);
            process->set_encoder_util(sample->second.encUtil);
            process->set_decoder_util(sample->second.decUtil);
        }
    }
}

QByteArray DataProviderNvidiaNvml::deserializeAndSetData(const QByteArray &data)
{
    legion::messages::NvidiaNvml       nvmlData;

    LOG_T(__PRETTY_FUNCTION__);


    if(!nvmlData.ParseFromArray(data.data(),data.size()))
    {
        THROW_EXCEPTION(exception_T,DataProvider::DataProvider::ERROR_CODES::INVALID_DATA,"Parse of data message error !");
    }

    /*
     * Reset of the statistics: no NVML (the GPU is not woken)
     */
    if(nvmlData.has_reset_statistics() && nvmlData.reset_statistics())
    {
        LOG_D("NVIDIA statistics: reset");
        m_samples.clear();
    }

    /*
     * Off: the samples are dropped (they would describe an old state)
     */
    if(nvmlData.has_statistics_enabled())
    {
        m_statisticsEnabled = nvmlData.statistics_enabled();

        if(!m_statisticsEnabled)
        {
            m_samples.clear();
            m_powerHistory.clear();
        }

        LOG_D(QString("NVIDIA statistics: ").append(m_statisticsEnabled ? "collecting" : "stopped"));
    }

    if(!nvmlData.has_gpu_offset() && !nvmlData.has_memory_offset())
    {
        return {};
    }

    /*
     * Released (iGPU only, Auto on the battery): not opened, the offsets are applied when the dGPU is used again
     */
    if(m_released && m_released())
    {
        skipField(Origin::REQUEST,"NVIDIA clock offsets","the dGPU is released (iGPU only, Auto on the battery)");
        return {};
    }

    /*
      * Apply GPU offset
      */
    if(!open())
    {
        skipField(Origin::REQUEST,"NVIDIA clock offsets","no NVIDIA GPU with its driver");
        return {};
    }

    m_lastUse = clock_T::now();

    settable(nvmlData,Origin::REQUEST);

    if(nvmlData.has_gpu_offset())
    {
        nvmlReturn_t result;
        nvmlClockOffset_t gpuClkOffset;
        gpuClkOffset.version = nvmlClockOffset_v1;
        gpuClkOffset.type = NVML_CLOCK_GRAPHICS;
        gpuClkOffset.pstate = NVML_PSTATE_0;
        gpuClkOffset.clockOffsetMHz = nvmlData.gpu_offset().value();

        result = nvmlDeviceSetClockOffsets(m_device, &gpuClkOffset);
        if (NVML_SUCCESS != result) {
            LOG_E(QString("Failed to set GPU clock offset: %1").arg(nvmlErrorString(result)));
        }
        else {
            m_gpuOffset = nvmlData.gpu_offset().value();
        }
    }

    /*
      * Apply Memory offset
      */
    if(nvmlData.has_memory_offset())
    {
        nvmlReturn_t result;
        nvmlClockOffset_t memClkOffset;
        memClkOffset.version = nvmlClockOffset_v1;
        memClkOffset.type = NVML_CLOCK_MEM;
        memClkOffset.pstate = NVML_PSTATE_0;
        memClkOffset.clockOffsetMHz = nvmlData.memory_offset().value();

        result = nvmlDeviceSetClockOffsets(m_device, &memClkOffset);
        if (NVML_SUCCESS != result) {
            LOG_E(QString("Failed to set Memory clock offset: %1").arg(nvmlErrorString(result)));
        }
        else {
            m_memOffset = nvmlData.memory_offset().value();
        }
    }

    return {};
}

QByteArray DataProviderNvidiaNvml::settableData(const QByteArray &data, Origin origin)
{
    /*
     * Ranges of the offsets are static data (e.g. saved settings applied before the first GET); not opened for the
     * released dGPU
     */
    if(!m_hasGpu && !(m_released && m_released()))
    {
        open();
    }

    return settableMessage<legion::messages::NvidiaNvml>(data,[this,origin](legion::messages::NvidiaNvml& nvml) { settable(nvml,origin); });
}

void DataProviderNvidiaNvml::settable(legion::messages::NvidiaNvml &nvml, Origin origin) const
{
    /*
     * If the range was not read from the device, it is 0 and only zero offset is allowed
     */
    auto check = [&](bool has,legion::messages::NvidiaNvml::OffsetSettings* offset,qint32 min,qint32 max,const char* field) {
        if(!has)
        {
            return true;
        }

        offset->clear_min();
        offset->clear_max();

        if(!offset->has_value())
        {
            return false;
        }

        const QString name = QString(field).append('=').append(QString::number(offset->value()));

        if(!m_hasGpu)
        {
            skipField(origin,name,"no NVIDIA GPU device");
            return false;
        }

        if(offset->value() < min || offset->value() > max)
        {
            skipField(origin,name,QString("range <").append(QString::number(min)).append(',').append(QString::number(max)).append('>'));
            return false;
        }

        return true;
    };

    nvml.clear_hardware_monitor();
    nvml.clear_name();
    nvml.clear_gpu_suspended();
    nvml.clear_statistics();

    if(!check(nvml.has_gpu_offset(),nvml.mutable_gpu_offset(),m_minGpuOffset,m_maxGpuOffset,"GPU clock offset"))
    {
        nvml.clear_gpu_offset();
    }

    if(!check(nvml.has_memory_offset(),nvml.mutable_memory_offset(),m_minMemOffset,m_maxMemOffset,"memory clock offset"))
    {
        nvml.clear_memory_offset();
    }
}

void DataProviderNvidiaNvml::init()
{
    /*
     * NVML is not opened here: the NVIDIA driver may not be ready at the daemon start (open is retried by requests)
     * and an idle NVML client is not kept for the daemon lifetime
     */
    m_idleTimerId       = startTimer(IDLE_CHECK);
    m_statisticsTimerId = startTimer(std::chrono::seconds(1));

    LOG_D("NVIDIA NVML is opened by the first request");
}

void DataProviderNvidiaNvml::timerEvent(QTimerEvent *event)
{
    if(event->timerId() == m_statisticsTimerId)
    {
        sampleStatistics();
        return;
    }

    if(event->timerId() != m_idleTimerId || m_device == nullptr)
    {
        return;
    }

    /*
     * Not zero clock offsets are kept by the driver only while a client holds the GPU
     */
    if(m_gpuOffset.value_or(0) != 0 || m_memOffset.value_or(0) != 0)
    {
        return;
    }

    if(clock_T::now() - m_lastUse >= IDLE_CLOSE)
    {
        LOG_D("NVIDIA NVML is idle, closing");
        close();
    }
}

bool DataProviderNvidiaNvml::open()
{
    if(m_device != nullptr)
    {
        return true;
    }

    if(m_lastFailedOpen.has_value() && clock_T::now() - *m_lastFailedOpen < OPEN_RETRY)
    {
        return false;
    }

    bool initialized = false;
    bool absent      = false;     // no NVIDIA GPU or its driver (BIOS Integrated, nouveau): not an error

    try {
        nvmlReturn_t result;
        unsigned int device_count, i;


        // Initialize NVML library
        result = nvmlInit();
        if (NVML_SUCCESS != result) {
            absent = result == NVML_ERROR_DRIVER_NOT_LOADED || result == NVML_ERROR_LIBRARY_NOT_FOUND;
            THROW_EXCEPTION(exception_T,ERROR_NVML_INIT_FAILED, QString("NVML initialization failed: %1").arg(nvmlErrorString(result)).toStdString().c_str());
        }

        initialized = true;

        // Get number of GPU devices
        result = nvmlDeviceGetCount(&device_count);
        if (NVML_SUCCESS != result) {
            THROW_EXCEPTION(exception_T,ERROR_NVML_DEVICE_COUNT_FAILED, "Failed to get NVML device count");
        }


        if(device_count == 0){
            absent = true;
            THROW_EXCEPTION(exception_T,ERROR_NVML_DEVICE_COUNT_FAILED, "Unusual NVML device count");
        }

        LOG_D(QString("NVIDIA NVML initialized with %1 device(s)").arg(device_count));

        for (i = 0; i < device_count; i++) {
            char name[NVML_DEVICE_NAME_BUFFER_SIZE];

            // Get device handle
            result = nvmlDeviceGetHandleByIndex(i, &m_device);
            if (NVML_SUCCESS != result) {
                m_device = nullptr;
                LOG_W(QString("Failed to get handle for device %1: %2").arg(i).arg(nvmlErrorString(result)));
                continue;
            }

            // Get device name
            result = nvmlDeviceGetName(m_device, name, NVML_DEVICE_NAME_BUFFER_SIZE);
            if (NVML_SUCCESS != result) {
                m_device = nullptr;
                LOG_W(QString("Failed to get name for device %1: %2").arg(i).arg(nvmlErrorString(result)));
                continue;
            }

            // Get max clocks
            result = nvmlDeviceGetMaxClockInfo(m_device, NVML_CLOCK_GRAPHICS, &m_maxGraphicsClock);
            if (NVML_SUCCESS != result) {
                LOG_W(QString("Failed to get max graphics clock for device %1: %2").arg(i).arg(nvmlErrorString(result)));
            }

            result = nvmlDeviceGetMaxClockInfo(m_device, NVML_CLOCK_SM, &m_maxSmClock);
            if (NVML_SUCCESS != result) {
                LOG_W(QString("Failed to get max SM clock for device %1: %2").arg(i).arg(nvmlErrorString(result)));
            }

            result = nvmlDeviceGetMaxClockInfo(m_device, NVML_CLOCK_MEM, &m_maxMemClock);
            if (NVML_SUCCESS != result) {
                LOG_W(QString("Failed to get max memory clock for device %1: %2").arg(i).arg(nvmlErrorString(result)));
            }

            // Get temperature thresholds
            result = nvmlDeviceGetTemperatureThreshold(m_device, NVML_TEMPERATURE_THRESHOLD_SHUTDOWN, &m_shutdownTempThreshold);
            if (NVML_SUCCESS != result) {
                LOG_W(QString("Failed to get shutdown temperature for device %1: %2").arg(i).arg(nvmlErrorString(result)));
            }
            result = nvmlDeviceGetTemperatureThreshold(m_device, NVML_TEMPERATURE_THRESHOLD_SLOWDOWN, &m_slowdownTempThreshold);
            if (NVML_SUCCESS != result) {
                LOG_W(QString("Failed to get slowdown temperature for device %1: %2").arg(i).arg(nvmlErrorString(result)));
            }

            result = nvmlDeviceGetPowerManagementLimitConstraints(m_device, &m_powerLimitMin, &m_powerLimitMax);
            if (NVML_SUCCESS != result) {
                LOG_W(QString("Failed to get power limit constraints for device %1: %2").arg(i).arg(nvmlErrorString(result)));
            }

            result = nvmlDeviceGetMaxPcieLinkGeneration(m_device, &m_pciGenerationMax);
            if (NVML_SUCCESS != result){
                LOG_W(QString("Failed to get PCIe generation max for device %1: %2").arg(i).arg(nvmlErrorString(result)));
            }

            result = nvmlDeviceGetMaxPcieLinkWidth(m_device, &m_pciWidthMax);
            if (NVML_SUCCESS != result) {
                LOG_W(QString("Failed to get PCIe width max for device %1: %2").arg(i).arg(nvmlErrorString(result)));
            }

            // Get GPU clock offset
            result = nvmlDeviceGetGpcClkMinMaxVfOffset(m_device, &m_minGpuOffset, &m_maxGpuOffset);
            if (NVML_SUCCESS != result) {
                LOG_W(QString("Failed to get GPU clock offset for device %1: %2").arg(i).arg(nvmlErrorString(result)));
            }

            // Get Memory clock offset
            result = nvmlDeviceGetMemClkMinMaxVfOffset(m_device, &m_minMemOffset, &m_maxMemOffset);
            if (NVML_SUCCESS != result) {
                LOG_W(QString("Failed to get Memory clock offset for device %1: %2").arg(i).arg(nvmlErrorString(result)));
            }

            /*
             * Runtime power status of the PCI device, a suspended GPU is not queried
             */
            nvmlPciInfo_t pci;
            result = nvmlDeviceGetPciInfo(m_device, &pci);
            if (NVML_SUCCESS == result) {
                m_runtimeStatusPath = std::filesystem::path("/sys/bus/pci/devices") / QString::asprintf("%04x:%02x:%02x.0",pci.domain,pci.bus,pci.device).toStdString() / "power/runtime_status";
                LOG_D(QString("NVIDIA GPU runtime status: ").append(QString::fromStdString(m_runtimeStatusPath.string())));
            }
            else {
                LOG_W(QString("Failed to get PCI info for device %1: %2, GPU is always queried").arg(i).arg(nvmlErrorString(result)));
            }

            // Last known clock offsets
            int offset = 0;
            if (nvmlDeviceGetGpcClkVfOffset(m_device, &offset) == NVML_SUCCESS) {
                m_gpuOffset = offset;
            }
            if (nvmlDeviceGetMemClkVfOffset(m_device, &offset) == NVML_SUCCESS) {
                m_memOffset = offset;
            }

            m_GPUName = QString(name);
            break;
        }

        if(m_device == nullptr)
        {
            THROW_EXCEPTION(exception_T,ERROR_NVML_DEVICE_COUNT_FAILED, "No NVIDIA GPU found");
        }

    } catch(exception_T& ex)
    {
        m_device = nullptr;

        if(initialized && nvmlShutdown() != NVML_SUCCESS)
        {
            LOG_W("NVML shutdown failed");
        }

        m_lastFailedOpen = clock_T::now();

        /*
         * Retried by requests (GUI polls), only the first failure is a warning
         */
        if(!m_openFailureLogged)
        {
            m_openFailureLogged = true;

            if(absent)
            {
                LOG_I(QString("NVIDIA GPU not available: %1").arg(ex.what()));
            }
            else
            {
                LOG_W(QString("DataProviderNvidiaNvml open failed: %1").arg(ex.what()));
            }
        }
        else
        {
            LOG_T(QString("DataProviderNvidiaNvml open failed: %1").arg(ex.what()));
        }

        return false;
    }

    const bool first = !m_hasGpu || std::exchange(m_removedSinceOpen,false);

    m_hasGpu            = true;
    m_openFailureLogged = false;
    m_lastFailedOpen.reset();
    m_lastUse           = clock_T::now();

    LOG_D(QString("NVIDIA NVML opened: ").append(m_GPUName));

    if(first && m_opened)
    {
        m_opened();
    }

    return true;
}

bool DataProviderNvidiaNvml::probe()
{
    if(m_hasGpu && !m_removedSinceOpen)
    {
        return true;
    }

    if(m_released && m_released())
    {
        return false;
    }

    return open();
}

void DataProviderNvidiaNvml::close()
{
    if(m_device == nullptr)
    {
        return;
    }

    /*
     * Handle is not valid after the shutdown even if the shutdown failed
     */
    m_device = nullptr;

    if(nvmlShutdown() != NVML_SUCCESS){
        LOG_W("NVML shutdown failed");
    }
    else {
        LOG_T("NVML shutdown successful");
    }
}

void DataProviderNvidiaNvml::clean()
{
    if(m_idleTimerId != -1)
    {
        killTimer(m_idleTimerId);
        m_idleTimerId = -1;
    }

    if(m_statisticsTimerId != -1)
    {
        killTimer(m_statisticsTimerId);
        m_statisticsTimerId = -1;
    }

    m_samples.clear();
    m_powerHistory.clear();

    cleanUp();
}

void DataProviderNvidiaNvml::cleanUp()
{
    close();

    m_hasGpu = false;
    m_runtimeStatusPath.clear();
    m_gpuOffset.reset();
    m_memOffset.reset();
    m_lastFailedOpen.reset();
    m_openFailureLogged = false;
}

}
