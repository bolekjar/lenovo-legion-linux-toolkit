// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2027
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDataProviderPowerConfig.h"

#include <KitLog.h>

namespace LenovoLegionDaemon::Kit {

namespace {

constexpr auto OK       = legion::messages::PowerConfig_State_STATE_OK;
constexpr auto WARNING  = legion::messages::PowerConfig_State_STATE_WARNING;
constexpr auto CONFLICT = legion::messages::PowerConfig_State_STATE_CONFLICT;

constexpr const char* PPD = "power-profiles-daemon";

// The CPU drivers of power-profiles-daemon which write the EPP, blocked by the fix
constexpr const char* PPD_CPU_DRIVERS[] = { "intel_pstate", "amd_pstate" };

// power-profiles-daemon started with --block-driver of the driver ("--block-driver=x" or "--block-driver x")
bool blocked(const QStringList& arguments,const std::string& driver)
{
    const QString name = QString::fromStdString(driver);

    for(qsizetype index = 0; index < arguments.size(); ++index)
    {
        if(arguments.at(index) == QString("--block-driver=").append(name) ||
           (arguments.at(index) == "--block-driver" && index + 1 < arguments.size() && arguments.at(index + 1) == name))
        {
            return true;
        }
    }

    return false;
}

/*
 * Other programs which set the power settings of the CPU (no fix: their configuration is the user's): the service, its
 * program, running or only enabled is enough (TLP runs once at the start and on a change of the power source)
 */
struct Other {
    const char* id;
    const char* service;
    const char* program;
    bool        enabledIsEnough;
    const char* title;
    const char* detail;
    const char* advice;
};

constexpr Other OTHERS[] = {
    { "tuned", "tuned", "tuned", false,
      "tuned may change the energy performance preference, the governor and the power mode",
      "The profile of tuned sets the power settings of the CPU (e.g. energy_performance_preference, the governor) and "
      "tuned-ppd follows the power mode (sysfs_acpi_monitor): they replace the settings of the profiles of the toolkit.",
      "Keep the exclusive power mode control on; set sysfs_acpi_monitor=false in /etc/tuned/ppd.conf and use a tuned "
      "profile without the [cpu] settings, or stop tuned (sudo systemctl disable --now tuned tuned-ppd)." },
    { "tlp", "tlp", "tlp", true,
      "TLP sets the power settings of the CPU",
      "At the start and on every change of the power source TLP sets the governor, the energy performance preference "
      "and the turbo (CPU_SCALING_GOVERNOR_*, CPU_ENERGY_PERF_POLICY_*, CPU_BOOST_* of /etc/tlp.conf): they replace "
      "the settings of the profiles of the toolkit.",
      "Leave the CPU_* settings of /etc/tlp.conf unset, or stop TLP (sudo systemctl disable --now tlp)." },
    { "auto-cpufreq", "auto-cpufreq", "auto-cpufreq", false,
      "auto-cpufreq changes the power settings of the CPU all the time",
      "auto-cpufreq sets the governor, the energy performance preference and the turbo by the load and the power "
      "source: they replace the settings of the profiles of the toolkit.",
      "Stop auto-cpufreq (sudo systemctl disable --now auto-cpufreq) to let the toolkit set them." },
};

}

SysFsDataProviderPowerConfig::SysFsDataProviderPowerConfig(SysFsDriverManager* sysFsDriverManager) : SysFsDataProvider(sysFsDriverManager,dataType) {}

QByteArray SysFsDataProviderPowerConfig::serializeAndGetData()
{
    legion::messages::PowerConfig config;

    LOG_T(__PRETTY_FUNCTION__);

    if(const auto found = m_sysFsDriverManager->find<SysFsDriverPowerConfig>())
    {
        const auto& system = *found;

        config.set_checked(true);

        checkPowerProfilesDaemon(config,system,fixes(system));
        checkOthers(config,system);
    }

    return serializeMessage(config);
}

QByteArray SysFsDataProviderPowerConfig::deserializeAndSetData(const QByteArray &data)
{
    const auto command = parseMessage<legion::messages::PowerConfigCommand>(data);

    LOG_T(__PRETTY_FUNCTION__);

    if(command.apply_fixes_size() == 0 || !m_sysFsDriverManager->isLoaded(SysFsDriverPowerConfig::DRIVER_NAME))
    {
        return {};
    }

    // The fixes of the state now (the system may have changed since the GUI showed it): only the ones still possible
    const auto  system   = m_sysFsDriverManager->view<SysFsDriverPowerConfig>();
    const Fixes possible = fixes(system);
    QStringList errors;

    for(const auto& id : command.apply_fixes())
    {
        const auto fix = possible.find(id);

        if(fix == possible.end())
        {
            continue;
        }

        LOG_I(QString("Power configuration: fix of %1: %2").arg(QString::fromStdString(id),fix->second.steps.join("; ")));

        if(QString error; !fix->second.apply(error))
        {
            LOG_W(QString("Power configuration: fix of %1 failed: %2").arg(QString::fromStdString(id),error));
            errors << error;
        }
    }

    if(!errors.isEmpty())
    {
        THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::INVALID_DATA,errors.join("; ").toStdString());
    }

    return {};
}

SysFsDataProviderPowerConfig::Fixes SysFsDataProviderPowerConfig::fixes(const SysFsDriverPowerConfig::Config& system) const
{
    Fixes result;

    /*
     * power-profiles-daemon started with its CPU drivers blocked by a drop-in of the toolkit (its program from its unit):
     * it changes then only the power mode, which the exclusive power mode control refuses or tells
     */
    const auto ppd = system.service(PPD,PPD);
    const auto exec = system.execStart(PPD);

    if(ppd.m_running && !system.eppDriver().empty() && !blocked(ppd.m_arguments,system.eppDriver()) && !exec.empty())
    {
        QString command = QString::fromStdString(exec);

        for(const char* driver : PPD_CPU_DRIVERS)
        {
            command.append(" --block-driver=").append(driver);
        }

        const QStringList lines = {
            "# Lenovo Legion Linux Toolkit: power-profiles-daemon does not change the energy performance preference (EPP)",
            "# of the CPU, the toolkit and its profiles set it. Remove this file and restart power-profiles-daemon to undo.",
            "[Service]",
            "ExecStart=",
            QString("ExecStart=").append(command)
        };

        const QString dropIn = QString("/etc/systemd/system/%1.service.d/%2").arg(PPD,SysFsDriverPowerConfig::DROP_IN);

        result["ppd-cpu-driver"] = {
            { QString("Write %1: ExecStart=%2").arg(dropIn,command),
              "Reload the units of systemd (systemctl daemon-reload)",
              "Restart power-profiles-daemon (systemctl restart power-profiles-daemon)",
              "Load your profile again to set its energy performance preference" },
            [system,lines](QString& error) {
                return system.writeDropIn(PPD,lines,error) && system.systemctl({ "restart", QString(PPD).append(".service") },error);
            } };
    }

    return result;
}

void SysFsDataProviderPowerConfig::add(legion::messages::PowerConfig& config,const char* id,State state,const QString& title,const QString& detail,
                                       const QString& advice,const Fixes& fixes)
{
    auto* check = config.add_checks();

    check->set_id(id);
    check->set_state(state);
    check->set_title(title.toStdString());
    check->set_detail(detail.toStdString());

    if(!advice.isEmpty())
    {
        check->set_advice(advice.toStdString());
    }

    if(const auto fix = fixes.find(id); fix != fixes.end() && state != OK)
    {
        for(const QString& step : fix->second.steps)
        {
            check->add_fix(step.toStdString());
        }
    }
}

void SysFsDataProviderPowerConfig::checkPowerProfilesDaemon(legion::messages::PowerConfig& config,const SysFsDriverPowerConfig::Config& system,const Fixes& fixes)
{
    const auto ppd = system.service(PPD,PPD);

    if(!ppd.m_installed && !ppd.m_running)
    {
        return;
    }

    const std::string driver = system.eppDriver();
    const QString     dropIn = QString::fromStdString(system.dropIn(PPD).string());

    if(!ppd.m_running)
    {
        add(config,"ppd-cpu-driver",OK,"power-profiles-daemon does not run","It does not change the power settings of the CPU.",{},fixes);
        return;
    }

    if(driver.empty())
    {
        add(config,"ppd-cpu-driver",OK,"power-profiles-daemon does not change the energy performance preference",
            "The scaling driver of the CPU has no energy performance preference in its active mode (intel_pstate, amd_pstate).",{},fixes);
        return;
    }

    if(blocked(ppd.m_arguments,driver))
    {
        add(config,"ppd-cpu-driver",OK,"power-profiles-daemon does not change the energy performance preference",
            QString("Its CPU driver %1 is blocked (--block-driver)").append(dropIn.isEmpty() ? QString(".") : QString(" by %1; remove it and restart "
                    "power-profiles-daemon to undo.").arg(dropIn)).arg(QString::fromStdString(driver)),{},fixes);
        return;
    }

    add(config,"ppd-cpu-driver",CONFLICT,"power-profiles-daemon changes the energy performance preference",
        QString("Its CPU driver %1 writes the energy performance preference (EPP) of its profile (e.g. power for power-saver): it replaces the "
                "EPP of the profiles of the toolkit, also when the exclusive power mode control refuses its power mode (it sets its previous "
                "profile again).\n%2 %3").arg(QString::fromStdString(driver),QString::fromStdString(system.execStart(PPD)),ppd.m_arguments.join(' ')).trimmed(),
        fixes.contains("ppd-cpu-driver") ? "Let it change only the power mode: the fix starts it with its CPU drivers blocked (--block-driver)."
                                         : "Start power-profiles-daemon with --block-driver=" + QString::fromStdString(driver) + " (a drop-in of its service), or stop it.",
        fixes);
}

void SysFsDataProviderPowerConfig::checkOthers(legion::messages::PowerConfig& config,const SysFsDriverPowerConfig::Config& system)
{
    for(const Other& other : OTHERS)
    {
        const auto service = system.service(other.service,other.program);

        if(service.m_running || (other.enabledIsEnough && service.m_enabled))
        {
            add(config,other.id,WARNING,other.title,other.detail,other.advice,{});
        }
    }
}

}
