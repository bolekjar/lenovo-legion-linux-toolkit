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

#include <string_view>
#include <vector>


namespace LenovoLegionDaemon::Kit {

class SysFsDriverCPU : public SysFsDriver
{

public:

    /*
     * The view of the driver (ModulesDesign.md 2.7): the CPUs of the system and the SMT control
     */
    class CPU {
    public:
        explicit CPU(const SysFsDriver::DescriptorType& descriptor) :
            m_online(descriptor.value("online")),
            m_possible(descriptor.value("possible")),
            m_smtActive(descriptor.value("smtActive")),
            m_smtControl(descriptor.value("smtControl"))
        {}

        // CPUs online and scheduled / allocated resources and can be brought online (cpu_possible_mask); throw
        std::vector<CpuList::Range> online() const;
        std::vector<CpuList::Range> possible() const;

        /*
         * SMT (the kernel without CONFIG_HOTPLUG_SMT has no smt directory): the methods throw DRIVER_NOT_AVAILABLE
         * without it; control "on", "off", "forceoff", "notsupported", "notimplemented"
         */
        bool    hasSmt() const { return !m_smtActive.empty() && !m_smtControl.empty(); }
        QString smtControl() const;
        bool    smtActive() const;
        void    setSmtControl(std::string_view control) const;

    private:
        void requireSmt() const;

        const std::filesystem::path m_online;
        const std::filesystem::path m_possible;
        const std::filesystem::path m_smtActive;
        const std::filesystem::path m_smtControl;
    };

    using View = CPU;

public:

    SysFsDriverCPU();


    ~SysFsDriverCPU() override = default;


    /*
     * Init Driver
     */
    virtual void init() override;


    /*
     * Driver name, system driver __ prefix is used to mark  system driver no modprobe loadable
     */
    static constexpr const char* DRIVER_NAME = "__system_cpu__";

private:

};

}
