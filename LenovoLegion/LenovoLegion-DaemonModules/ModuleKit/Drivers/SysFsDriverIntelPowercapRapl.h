// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "../SysFsDriver.h"

#include <optional>

namespace LenovoLegionDaemon::Kit {


class SysFsDriverIntelPowercapRapl : public SysFsDriver
{

public:

    /*
     * The view of the driver (ModulesDesign.md 2.7): the package domain of the powercap RAPL, by the MSR (intel-rapl:0,
     * also AMD) and by the MMIO of the processor (intel-rapl-mmio:0, Intel)
     */
    class Rapl {
    public:

        /*
         * A constraint of a domain (constraint_<n>_*): its files only when the kernel has the constraint. The writes
         * are unbuffered and return the result of the kernel store (a limit locked by the BIOS refuses the value); the
         * udev rule 99-rapl-readonly.rules makes the limits read-only (0440): sysfs refuses to open a file without any
         * write bit even for root, so the owner write bit is added only for the write and the permissions are restored.
         */
        class Constraint {
        public:
            Constraint(const SysFsDriver::DescriptorType& descriptor,const QString& prefix) :
                m_power_limit_uw(descriptor.value(prefix + "power_limit_uw")),
                m_time_window_us(descriptor.value(prefix + "time_window_us"))
            {}

            bool exists() const { return !m_power_limit_uw.empty(); }

            // false with the error (also without the file)
            bool setPowerLimitUw(quint64 microwatts,QString& error) const;
            bool setTimeWindowUs(quint64 microseconds,QString& error) const;

        private:
            const std::filesystem::path m_power_limit_uw;
            const std::filesystem::path m_time_window_us;
        };

        class Domain {
        public:
            Domain(const SysFsDriver::DescriptorType& descriptor,const QString& prefix) :
                m_longTerm(descriptor,prefix + "ltp_"),
                m_shortTerm(descriptor,prefix + "stp_"),
                m_peak(descriptor,prefix + "pp_"),
                m_energy_uj(descriptor.value(prefix + "powercapCPUEnergy")),
                m_max_energy_range_uj(descriptor.value(prefix + "max_energy_range")),
                m_enabled(descriptor.value(prefix + "enabled"))
            {}

            // PL1 (constraint 0), PL2 (constraint 1), peak (constraint 2)
            const Constraint& longTerm() const  { return m_longTerm; }
            const Constraint& shortTerm() const { return m_shortTerm; }
            const Constraint& peak() const      { return m_peak; }

            // The energy counter (µJ, wraps at the maximal range): energy() throws when it can not be read
            quint64                energy() const;
            std::optional<quint64> optionalEnergy() const;
            std::optional<quint64> maxEnergyRange() const;

            // The domain is enabled, empty without the file; throws when it can not be read
            std::optional<bool> enabled() const;
            bool                enable(QString& error) const;

        private:
            const Constraint            m_longTerm;
            const Constraint            m_shortTerm;
            const Constraint            m_peak;
            const std::filesystem::path m_energy_uj;
            const std::filesystem::path m_max_energy_range_uj;
            const std::filesystem::path m_enabled;
        };

        explicit Rapl(const SysFsDriver::DescriptorType& descriptor) :
            m_package(descriptor,""),
            m_mmio(descriptor,"mmio_")
        {}

        const Domain& package() const { return m_package; }      // intel-rapl:0
        const Domain& mmio() const    { return m_mmio; }         // intel-rapl-mmio:0

    private:
        const Domain m_package;
        const Domain m_mmio;
    };

    using View = Rapl;

public:

    SysFsDriverIntelPowercapRapl();


    ~SysFsDriverIntelPowercapRapl() override = default;


    /*
     * Init Driver
     */
    virtual void init() override;

    /*
     * Handle kernel event
     */
    virtual void handleKernelEvent(const KernelEvent::Event &event) override;


    /*
     * Driver name, system driver __ prefix is used to mark  system driver no modprobe loadable
     */
    static constexpr const char* DRIVER_NAME =  "intel-rapl";
};

}
