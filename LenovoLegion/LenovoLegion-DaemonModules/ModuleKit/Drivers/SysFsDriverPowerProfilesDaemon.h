// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "../SysFsDriver.h"

namespace LenovoLegionDaemon::Kit {

/*
 * power-profiles-daemon (or tuned-ppd with its interface): at its start it sets the power mode of the firmware through
 * platform_profile to its last profile. The daemon starts before it (before the display manager), so the power mode
 * restored by the daemon is set again after it started.
 */
class SysFsDriverPowerProfilesDaemon : public SysFsDriver
{
public:

    // The view of the driver (ModulesDesign.md 2.7)
    class Ppd {
    public:

        explicit Ppd(const SysFsDriver::DescriptorType& descriptor) :
            m_proc(descriptor.value("proc")),
            m_systemdEtc(descriptor.value("systemd_etc"))
        {}

        bool enabled() const;   // its service is linked to a target (systemctl enable)
        bool running() const;   // its process runs

    private:

        const std::filesystem::path m_proc;         // /proc
        const std::filesystem::path m_systemdEtc;   // /etc/systemd/system, empty path without it
    };

    using View = Ppd;

public:

    explicit SysFsDriverPowerProfilesDaemon();
    ~SysFsDriverPowerProfilesDaemon() override = default;

    void init() override;

    // /etc/systemd/system is optional (without systemd it is never enabled)
    QSet<QString> requiredKeys() const override { return { "proc" }; }

public:

    static constexpr const char* DRIVER_NAME =  "__system_power_profiles_daemon__";
};

}
