// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "../SysFsDriver.h"


namespace LenovoLegionDaemon::Kit {

class SysFsDriverCPUInfo : public SysFsDriver
{
public:

    /*
     * The view of the driver (ModulesDesign.md 2.7): the modalias of the CPUs, the package of CPU 0 and its caches;
     * the values throw when they can not be read
     */
    class CPUInfo {
    public:

        class Cache {
        public:
            explicit Cache(const SysFsDriver::DescriptorType& descriptor) :
                m_level(descriptor.value("cache_level")),
                m_type(descriptor.value("cache_type")),
                m_size(descriptor.value("cache_size"))
            {}

            quint32 level() const;
            QString type() const;     // "Data", "Instruction", "Unified"
            QString size() const;     // "48K"

        private:
            const std::filesystem::path m_level;
            const std::filesystem::path m_type;
            const std::filesystem::path m_size;
        };

        CPUInfo(const SysFsDriver::DescriptorType& descriptor,const SysFsDriver::DescriptorsInVectorType& caches);

        QString modalias() const;           // "cpu:type:x86,ven0000fam0006mod00C6:feature:,..."
        int     packageId() const;

        const std::vector<Cache>& caches() const { return m_caches; }

    private:
        const std::filesystem::path m_modalias;
        const std::filesystem::path m_package_id;
        std::vector<Cache>          m_caches;
    };

    using View = CPUInfo;

public:

    explicit SysFsDriverCPUInfo();
    ~SysFsDriverCPUInfo() override = default;


    void init() override;

public:

    /*
     * Driver name, system driver __ prefix is used to mark  system driver no modprobe loadable
     */
    static constexpr const char* DRIVER_NAME =  "__system_cpu_info__";
};

}
