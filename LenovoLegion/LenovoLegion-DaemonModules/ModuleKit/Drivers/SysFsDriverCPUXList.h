// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "../SysFsDriver.h"

#include <QStringList>

#include <optional>
#include <string_view>
#include <vector>


#include <optional>


namespace LenovoLegionDaemon::Kit {

class SysFsDriverCPUXList : public SysFsDriver
{
public:

    /*
     * The view of the driver (ModulesDesign.md 2.7): every CPU (thread) with its online state, its cpufreq policy (kHz)
     * and its topology. The cpufreq files are re-created when the scaling driver changes and the policy of an offline
     * CPU is inactive: the values throw when they can not be read, the optional ones are empty then.
     */
    class CPUXList {
    public:

        class CPU {
        public:
            explicit CPU(const SysFsDriver::DescriptorType& descriptor);

            // CPU0 has no online file: it can not be switched off, it is always online
            bool                canGoOffline() const { return !m_online.empty(); }
            bool                online() const;
            std::optional<bool> optionalOnline() const;         // empty when it can not be read
            void                setOnline(bool online) const;

            bool                   hasBaseFreq() const { return !m_baseFreq.empty(); }      // intel_pstate
            quint32                baseFreq() const;
            std::optional<quint32> optionalBaseFreq() const;
            quint32                infoMinFreq() const;         // the range of the hardware
            quint32                infoMaxFreq() const;
            std::optional<quint32> optionalInfoMinFreq() const;
            std::optional<quint32> optionalInfoMaxFreq() const;
            quint32                scalingCurFreq() const;
            quint32                scalingMinFreq() const;
            quint32                scalingMaxFreq() const;
            void                   setScalingMinFreq(quint32 khz) const;
            void                   setScalingMaxFreq(quint32 khz) const;

            std::optional<QString>     scalingGovernor() const;
            void                       setScalingGovernor(std::string_view governor) const;
            std::optional<QStringList> availableGovernors() const;

            // The topology (all its files), core / die / cluster / package ids
            bool    hasTopology() const { return m_hasTopology; }
            quint32 coreId() const;
            quint32 dieId() const;
            quint32 clusterId() const;
            quint32 physicalPackageId() const;

        private:
            std::filesystem::path m_online;
            std::filesystem::path m_baseFreq;
            std::filesystem::path m_infoMinFreq;
            std::filesystem::path m_infoMaxFreq;
            std::filesystem::path m_scalingCurFreq;
            std::filesystem::path m_scalingMinFreq;
            std::filesystem::path m_scalingMaxFreq;
            std::filesystem::path m_scalingGovernor;
            std::filesystem::path m_availableGovernors;
            bool                  m_hasTopology = false;
            std::filesystem::path m_coreId;
            std::filesystem::path m_dieId;
            std::filesystem::path m_clusterId;
            std::filesystem::path m_physicalPackageId;
        };

        explicit CPUXList(const SysFsDriver::DescriptorsInVectorType& descriptorsInVector)
        {
            for(const auto& descriptor : descriptorsInVector)
            {
                m_cpus.emplace_back(descriptor);
            }
        }

        // By the CPU number
        const std::vector<CPU>& cpus() const { return m_cpus; }

    private:
        std::vector<CPU> m_cpus;
    };

    using View = CPUXList;

public:

    SysFsDriverCPUXList();


    ~SysFsDriverCPUXList() override = default;


    /*
     * Init Driver
     */
    virtual void init() override;


    virtual void handleKernelEvent(const KernelEvent::Event& event) override;

    /*
     * Only the directory of the CPUs: their files come and go (online state, scaling driver)
     */
    void validate() const override;


    /*
     * Driver name, system driver __ prefix is used to mark  system driver no modprobe loadable
     */
    static constexpr const char* DRIVER_NAME =  "processor";
};

}
