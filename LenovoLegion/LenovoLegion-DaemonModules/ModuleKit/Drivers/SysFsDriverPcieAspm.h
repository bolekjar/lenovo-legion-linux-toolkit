// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "../SysFsDriver.h"

#include <QStringList>

#include <string_view>

namespace LenovoLegionDaemon::Kit {

/*
 * PCIe ASPM policy of the kernel: /sys/module/pcie_aspm/parameters/policy ("[default] performance powersave ...")
 */
class SysFsDriverPcieAspm : public SysFsDriver
{
public:

    // The view of the driver (ModulesDesign.md 2.7)
    class Aspm {
    public:

        struct Policies {
            QString     current;        // the one in brackets, empty without it
            QStringList available;
        };

        explicit Aspm(const SysFsDriver::DescriptorType& descriptor) :
            m_policy(descriptor.value("policy"))
        {}

        // "[default] performance powersave powersupersave": the current one in brackets; throws when it can not be read
        Policies policies() const;

        void setPolicy(std::string_view policy) const;

        /*
         * The kernel allows to change the policy: the current one written again (no change), refused (EPERM) when the
         * BIOS keeps the control of ASPM (ACPI FADT) or with pcie_aspm=off
         */
        bool changeable() const;

    private:

        const std::filesystem::path m_policy;
    };

    using View = Aspm;

public:

    explicit SysFsDriverPcieAspm();
    ~SysFsDriverPcieAspm() override = default;

    void init() override;

public:

    static constexpr const char* DRIVER_NAME =  "__system_pcie_aspm__";
};

}
