// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */

#include "SysFsDataProviderCPUOptions.h"
#include <Drivers/SysFsDriverCPUXList.h>



#include <CPUOptions.pb.h>

#include <KitLog.h>
#include <QScopeGuard>
#include <QCoreApplication>
#include <QStringList>

namespace LenovoLegionDaemon::Kit {

SysFsDataProviderCPUOptions::SysFsDataProviderCPUOptions(SysFsDriverManager* sysFsDriverManager) : SysFsDataProvider(sysFsDriverManager,dataType) {}



QByteArray SysFsDataProviderCPUOptions::serializeAndGetData()
{
    legion::messages::CPUOptions       cpuOption;
    QByteArray                         byteArray;

    LOG_T(__PRETTY_FUNCTION__);

    try {
        const auto cpuXlist = m_sysFsDriverManager->view<SysFsDriverCPUXList>();

        for(size_t i = 0; i < cpuXlist.cpus().size() ; ++i)
        {
            const auto&                         cpu  = cpuXlist.cpus()[i];
            legion::messages::CPUOptions::CPUX* cpux = cpuOption.add_cpus();

            cpux->set_cpu_online(cpu.online());

            if(cpux->cpu_online())
            {

                /*
                 * The cpufreq files are re-created when the scaling driver changes (intel_pstate passive <-> active):
                 * a thread which can not be read now is sent without the governor, the others are read
                 */
                if(const auto available = cpu.availableGovernors(); available.has_value())
                {
                    cpux->set_available_governors(available->join(' ').toStdString());
                }

                if(const auto governor = cpu.scalingGovernor(); governor.has_value())
                {
                    cpux->set_governor(governor->toStdString());
                }

                if(!cpu.hasTopology())
                {
                    LOG_D(QString(__PRETTY_FUNCTION__) + QString("- CPU %1: topology not available").arg(i));
                    continue;
                }

                cpux->set_cpu_core_id(cpu.coreId());
                cpux->set_die_id(cpu.dieId());
                cpux->set_cluster_id(cpu.clusterId());
                cpux->set_physical_package_id(cpu.physicalPackageId());
            }
        }
    } catch(SysFsDriver::exception_T& ex)
    {
        if(ex.errcodeInfo().value() == SysFsDriver::ERROR_CODES::DRIVER_NOT_AVAILABLE)
        {
            LOG_D(QString(__PRETTY_FUNCTION__) + "- Driver not available");
            cpuOption.Clear();
        }
        else
        {
            throw;
        }
    }


    byteArray.resize(cpuOption.ByteSizeLong());
    if(!cpuOption.SerializeToArray(byteArray.data(),byteArray.size()))
    {
        THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::SERIALIZE_ERROR,"Serialize of data message error !");
    }

    return byteArray;
}

QByteArray SysFsDataProviderCPUOptions::deserializeAndSetData(const QByteArray &data)
{
    const auto                    cpuXlist = m_sysFsDriverManager->view<SysFsDriverCPUXList>();
    legion::messages::CPUOptions  cpuOptions;

    LOG_T(__PRETTY_FUNCTION__);

    // The own writes are not a change of the watched state
    auto remember = qScopeGuard([this] { rememberWatched(); });

    if(!cpuOptions.ParseFromArray(data.data(),data.size()))
    {
        THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::INVALID_DATA,"Parse of data message error !");
    }

    settable(cpuOptions,Origin::REQUEST);

    // Skip if no CPUs in message
    if(cpuOptions.cpus_size() == 0) {
        LOG_D("SysFsDataProviderCPUOptions::deserializeAndSetData - no CPUs in message, skipping");
        return {};
    }

    m_sysFsDriverManager->blockKernelEvent(SysFsDriverCPUXList::DRIVER_NAME,true);
    auto cleanup =  qScopeGuard([this] { m_sysFsDriverManager->blockKernelEvent(SysFsDriverCPUXList::DRIVER_NAME,false); });

    /*
     * A CPU refused by the kernel does not stop the others
     */
    WriteBatch batch(*this);

    for (int i = 0 ; i < cpuOptions.cpus_size() ;++i)
    {
        if(i >= static_cast<int>(cpuXlist.cpus().size()))
        {
            LOG_W(QString(__PRETTY_FUNCTION__) + "- core_id=" + QString::number(i) + QString( " out of range !"));
            break;
        }

        if(cpuOptions.cpus().at(i).has_cpu_online())
        {
            batch.run(QString("CPU%1 online").arg(i),[&] { cpuXlist.cpus()[i].setOnline(cpuOptions.cpus().at(i).cpu_online()); });
        }

        if(cpuOptions.cpus().at(i).has_governor())
        {
            batch.run(QString("CPU%1 scaling_governor").arg(i),[&] { cpuXlist.cpus()[i].setScalingGovernor(cpuOptions.cpus().at(i).governor()); });
        }
    }


    m_sysFsDriverManager->processAllUdevEvents(100);
    m_sysFsDriverManager->refreshDriver(SysFsDriverCPUXList::DRIVER_NAME);

    batch.finish();
    return {};
}

QByteArray SysFsDataProviderCPUOptions::settableData(const QByteArray &data, Origin origin)
{
    return settableMessage<legion::messages::CPUOptions>(data,[this,origin](legion::messages::CPUOptions& options) { settable(options,origin); });
}

void SysFsDataProviderCPUOptions::settable(legion::messages::CPUOptions &options, Origin origin) const
{
    const auto cpuXlist = m_sysFsDriverManager->view<SysFsDriverCPUXList>();

    const int cpuCount = static_cast<int>(cpuXlist.cpus().size());

    if(options.cpus_size() > cpuCount)
    {
        skipField(origin,QString("CPUs ").append(QString::number(cpuCount)).append("..").append(QString::number(options.cpus_size() - 1)),QString("only ").append(QString::number(cpuCount)).append(" CPUs present"));
        options.mutable_cpus()->DeleteSubrange(cpuCount,options.cpus_size() - cpuCount);
    }

    /*
     * Governors are the same for all CPUs of the scaling driver, the list of an offline CPU can not be read
     */
    std::optional<QStringList> availableGovernors;

    for(const auto& cpu : cpuXlist.cpus())
    {
        if(const auto governors = cpu.availableGovernors())
        {
            availableGovernors = governors;
            break;
        }
    }

    for(int i = 0; i < options.cpus_size(); ++i)
    {
        legion::messages::CPUOptions::CPUX* cpux = options.mutable_cpus(i);
        const auto&                         cpu  = cpuXlist.cpus().at(i);
        const QString                       name = QString("CPU").append(QString::number(i));

        cpux->clear_available_governors();
        cpux->clear_cpu_core_id();
        cpux->clear_die_id();
        cpux->clear_physical_package_id();
        cpux->clear_cluster_id();

        /*
         * CPU without online attribute (CPU0) is always online
         */
        if(cpux->has_cpu_online() && !cpu.canGoOffline())
        {
            if(!cpux->cpu_online())
            {
                skipField(origin,QString(name).append(" online=0"),"CPU can not be switched off");
            }

            cpux->clear_cpu_online();
        }

        if(!cpux->has_governor())
        {
            continue;
        }

        const QString governor = QString::fromStdString(std::string(cpux->governor())).trimmed();

        /*
         * Governor of a CPU which is switched off by the same message is meaningless (not logged)
         */
        if(governor.isEmpty() || (cpux->has_cpu_online() && !cpux->cpu_online()))
        {
            cpux->clear_governor();
        }
        else if(!cpux->has_cpu_online() && !cpu.optionalOnline().value_or(false))
        {
            /*
             * Offline now, the CPU may be switched on before by the other settings (a check does not know it)
             */
            if(origin != Origin::CHECK)
            {
                skipField(origin,QString(name).append(" governor=").append(governor),"CPU is offline");
            }

            cpux->clear_governor();
        }
        else if(!availableGovernors.has_value() || !availableGovernors->contains(governor))
        {
            skipField(origin,QString(name).append(" governor=").append(governor),QString("available governors: ").append(availableGovernors.value_or(QStringList()).join(' ')));
            cpux->clear_governor();
        }
        else
        {
            cpux->set_governor(governor.toStdString());
        }
    }
}


void SysFsDataProviderCPUOptions::init()
{
    watchChanges(CHECK_INTERVAL,[this] { return governors(); });
}

void SysFsDataProviderCPUOptions::clean()
{
    stopWatching();
}

std::unique_ptr<legion::messages::CPUOptions> SysFsDataProviderCPUOptions::governors() const
{
    if(!m_sysFsDriverManager->isLoaded(SysFsDriverCPUXList::DRIVER_NAME))
    {
        return nullptr;
    }

    auto       options  = std::make_unique<legion::messages::CPUOptions>();
    const auto cpuXlist = m_sysFsDriverManager->view<SysFsDriverCPUXList>();

    for(const auto& cpu : cpuXlist.cpus())
    {
        auto* cpux = options->add_cpus();

        cpux->set_cpu_online(cpu.online());

        if(cpu.online())
        {
            cpux->set_governor(cpu.scalingGovernor().value_or(QString()).toStdString());
        }
    }

    return options;
}

}
