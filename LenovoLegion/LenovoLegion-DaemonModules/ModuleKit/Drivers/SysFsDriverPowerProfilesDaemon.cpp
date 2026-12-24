// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDriverPowerProfilesDaemon.h"
#include "../KitLog.h"

namespace LenovoLegionDaemon::Kit {

namespace {

// The services and their executables (the command name is cut to 15 characters: the executable decides)
const std::pair<const char*,const char*> DAEMONS[] = {
    { "power-profiles-daemon.service", "power-profiles-daemon" },
    { "tuned-ppd.service",             "tuned-ppd" }
};

}

SysFsDriverPowerProfilesDaemon::SysFsDriverPowerProfilesDaemon() : SysFsDriver(DRIVER_NAME,"/proc",{}) {}

void SysFsDriverPowerProfilesDaemon::init()
{
    LOG_D(__PRETTY_FUNCTION__);

    clean();

    m_descriptor["proc"] = m_path;

    if(std::filesystem::is_directory("/etc/systemd/system"))
    {
        m_descriptor["systemd_etc"] = "/etc/systemd/system";
    }
}

bool SysFsDriverPowerProfilesDaemon::Ppd::enabled() const
{
    if(m_systemdEtc.empty())
    {
        return false;
    }

    std::error_code error;

    for(const auto& entry : std::filesystem::directory_iterator(m_systemdEtc,error))
    {
        if(!entry.path().filename().string().ends_with(".wants"))
        {
            continue;
        }

        for(const auto& [service,executable] : DAEMONS)
        {
            if(std::filesystem::exists(entry.path() / service))
            {
                return true;
            }
        }
    }

    return false;
}

bool SysFsDriverPowerProfilesDaemon::Ppd::running() const
{
    std::error_code error;

    for(const auto& process : std::filesystem::directory_iterator(m_proc,error))
    {
        const std::string pid = process.path().filename().string();

        if(pid.empty() || pid.find_first_not_of("0123456789") != std::string::npos)
        {
            continue;
        }

        std::error_code   linkError;
        const std::string name = std::filesystem::read_symlink(process.path() / "exe",linkError).filename().string();

        for(const auto& [service,executable] : DAEMONS)
        {
            if(!linkError && name == executable)
            {
                return true;
            }
        }
    }

    return false;
}

}
