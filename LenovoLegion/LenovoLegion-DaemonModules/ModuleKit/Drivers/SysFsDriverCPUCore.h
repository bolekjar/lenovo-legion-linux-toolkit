// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "../SysFsDriver.h"
#include "../CpuList.h"

#include <optional>
#include <vector>



namespace LenovoLegionDaemon::Kit {


class SysFsDriverCPUCore : public SysFsDriver
{

public:

    /*
     * The view of the driver (ModulesDesign.md 2.7), also of SysFsDriverCPUAtom: the CPUs of the P-cores (cpu_core) or
     * of the E-cores (cpu_atom) of a hybrid Intel CPU
     */
    class CPUs {
    public:
        explicit CPUs(const SysFsDriver::DescriptorType& descriptor) :
            m_cpus(descriptor.value("cpus"))
        {}

        // Throws when it can not be read; optionalCpus() is empty then
        std::vector<CpuList::Range>                cpus() const;
        std::optional<std::vector<CpuList::Range>> optionalCpus() const;

    private:
        const std::filesystem::path m_cpus;
    };

    using View = CPUs;

public:

    SysFsDriverCPUCore();


    ~SysFsDriverCPUCore() override = default;


    /*
     * Init Driver
     */
    virtual void init() override;


    /*
     * Driver name, system driver __ prefix is used to mark  system driver no modprobe loadable
     */
    static constexpr const char* DRIVER_NAME =  "__cpu_core__";
};

}
