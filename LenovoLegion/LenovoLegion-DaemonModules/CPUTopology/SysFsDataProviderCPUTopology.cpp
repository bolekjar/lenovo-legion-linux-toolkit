// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */

#include "SysFsDataProviderCPUTopology.h"
#include <Drivers/SysFsDriverCPUCore.h>
#include <Drivers/SysFsDriverCPUAtom.h>
#include <Drivers/SysFsDriverCPU.h>


#include <CPUTopology.pb.h>


#include <KitLog.h>


namespace LenovoLegionDaemon::Kit {

namespace {

/*
 * The ranges of a CPU list (CpuList) in the message
 */
void addRanges(const std::vector<CpuList::Range>& list, google::protobuf::RepeatedPtrField<legion::messages::CPUTopology::ActiveCPUsRange>* ranges)
{
    for(const auto& range : list)
    {
        legion::messages::CPUTopology::ActiveCPUsRange* activeRange = ranges->Add();

        activeRange->set_cpu_min(range.first);
        activeRange->set_cpu_max(range.last);
    }
}

}

SysFsDataProviderCPUTopology::SysFsDataProviderCPUTopology(SysFsDriverManager* sysFsDriverManager) : SysFsDataProvider(sysFsDriverManager,dataType) {}



QByteArray SysFsDataProviderCPUTopology::serializeAndGetData()
{
    legion::messages::CPUTopology     cpuTopologyData;
    QByteArray                        byteArray;

    LOG_T(__PRETTY_FUNCTION__);

    try {
        const auto cpu = m_sysFsDriverManager->view<SysFsDriverCPU>();

        /*
         * P- and E-cores only on a hybrid Intel CPU (/sys/devices/cpu_core, cpu_atom), not on AMD or older Intel CPUs
         */
        if(const auto core = m_sysFsDriverManager->find<SysFsDriverCPUCore>())
        {
            addRanges(core->cpus(),cpuTopologyData.mutable_active_cpus_core());
        }

        if(const auto atom = m_sysFsDriverManager->find<SysFsDriverCPUAtom>())
        {
            addRanges(atom->cpus(),cpuTopologyData.mutable_active_cpus_atom());
        }

        addRanges(cpu.online(),cpuTopologyData.mutable_active_cpus());

        /*
         * Possible CPUs: from the first to the last one
         */
        google::protobuf::RepeatedPtrField<legion::messages::CPUTopology::ActiveCPUsRange> possible;

        addRanges(cpu.possible(),&possible);

        if(!possible.empty())
        {
            cpuTopologyData.mutable_possible_cpus()->set_cpu_min(possible.Get(0).cpu_min());

            for (const auto& range : possible) {
                cpuTopologyData.mutable_possible_cpus()->set_cpu_min(std::min(cpuTopologyData.possible_cpus().cpu_min(),range.cpu_min()));
                cpuTopologyData.mutable_possible_cpus()->set_cpu_max(std::max(cpuTopologyData.possible_cpus().cpu_max(),range.cpu_max()));
            }
        }
    } catch(SysFsDriver::exception_T& ex)
    {
        if(ex.errcodeInfo().value() == SysFsDriver::ERROR_CODES::DRIVER_NOT_AVAILABLE)
        {
            LOG_D(QString(__PRETTY_FUNCTION__) + "- Driver not available");
            cpuTopologyData.Clear();
        }
        else
        {
            throw;
        }
    }

    byteArray.resize(cpuTopologyData.ByteSizeLong());
    if(!cpuTopologyData.SerializeToArray(byteArray.data(),byteArray.size()))
    {
        THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::SERIALIZE_ERROR,"Serialize of data message error !");
    }

    return byteArray;
}

QByteArray SysFsDataProviderCPUTopology::deserializeAndSetData(const QByteArray &)
{
    return {};
}


}
