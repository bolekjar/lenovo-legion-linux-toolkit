// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2027
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDataProviderPowerConfig.h"

#include <KitLog.h>

#include <vector>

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
 * Other programs which change what the toolkit sets (no fix: their configuration is the user's): their units (a service
 * with its program, a timer without it), found when one runs or, if enabled is enough, is only enabled (TLP runs once
 * at the start and on a change of the power source, intel-undervolt once at the start, a timer starts its service);
 * a conflict when they change it always, a warning when their configuration decides
 */
struct Unit {
    const char* name;      // the unit (without .service)
    const char* program;   // its process, none for a timer or a oneshot service
};

struct Other {
    const char*                         id;
    legion::messages::PowerConfig_State state;
    std::vector<Unit>                   units;
    bool                                enabledIsEnough;
    const char*                         title;
    const char*                         detail;
    const char*                         advice;
};

const std::vector<Other> OTHERS = {
    { "tuned", WARNING, { { "tuned", "tuned" } }, false,
      "tuned may change the energy performance preference, the governor and the power mode",
      "The profile of tuned sets the power settings of the CPU (e.g. energy_performance_preference, the governor) and "
      "tuned-ppd follows the power mode (sysfs_acpi_monitor): they replace the settings of the profiles of the toolkit.",
      "Keep the exclusive power mode control on; set sysfs_acpi_monitor=false in /etc/tuned/ppd.conf and use a tuned "
      "profile without the [cpu] settings, or stop tuned (sudo systemctl disable --now tuned tuned-ppd)." },
    { "tlp", WARNING, { { "tlp", "tlp" } }, true,
      "TLP sets the power settings of the CPU",
      "At the start and on every change of the power source TLP sets the governor, the energy performance preference "
      "and the turbo (CPU_SCALING_GOVERNOR_*, CPU_ENERGY_PERF_POLICY_*, CPU_BOOST_* of /etc/tlp.conf): they replace "
      "the settings of the profiles of the toolkit.",
      "Leave the CPU_* settings of /etc/tlp.conf unset, or stop TLP (sudo systemctl disable --now tlp)." },
    { "tlp-pd", WARNING, { { "tlp-pd", "tlp-pd" } }, false,
      "tlp-pd switches the power settings of the CPU with its power profile",
      "tlp-pd takes the place of power-profiles-daemon (the power profile of the desktop): on every change of its "
      "profile it sets the power mode (PLATFORM_PROFILE_ON_*, refused by the exclusive power mode control) and the "
      "governor, the energy performance preference and the turbo of the TLP profile (CPU_* of /etc/tlp.conf): they "
      "replace the settings of the profiles of the toolkit.",
      "Leave the CPU_* and PLATFORM_PROFILE_* settings of /etc/tlp.conf unset, or stop tlp-pd "
      "(sudo systemctl disable --now tlp-pd)." },
    { "auto-cpufreq", CONFLICT, { { "auto-cpufreq", "auto-cpufreq" } }, false,
      "auto-cpufreq changes the power settings of the CPU all the time",
      "auto-cpufreq sets the governor, the energy performance preference and the turbo by the load and the power "
      "source: they replace the settings of the profiles of the toolkit.",
      "Stop auto-cpufreq (sudo systemctl disable --now auto-cpufreq) to let the toolkit set them." },
    { "auto-epp", CONFLICT, { { "auto-epp", "auto-epp" } }, false,
      "auto-epp changes the energy performance preference",
      "auto-epp sets the energy performance preference by the power source: it replaces the one of the profiles of the toolkit.",
      "Stop auto-epp (sudo systemctl disable --now auto-epp) to let the toolkit set it." },
    { "watt", CONFLICT, { { "watt", "watt" }, { "superfreq", "superfreq" } }, false,
      "watt changes the power settings of the CPU all the time",
      "watt (formerly superfreq) sets the governor, the energy performance preference, the turbo and the frequencies by "
      "the load and the power source: they replace the settings of the profiles of the toolkit.",
      "Stop watt (sudo systemctl disable --now watt) to let the toolkit set them." },
    { "system76-power", CONFLICT, { { "system76-power", "system76-power" } }, false,
      "system76-power changes the power mode and the power settings of the CPU",
      "system76-power takes the place of power-profiles-daemon (the power profile of the desktop): it sets the power "
      "mode (refused by the exclusive power mode control) and the settings of intel_pstate (the performance range, "
      "the turbo) of its profile: they replace the settings of the profiles of the toolkit.",
      "Stop system76-power (sudo systemctl disable --now system76-power) and switch the power mode with the toolkit." },
    { "laptop-mode-tools", WARNING, { { "laptop-mode", "" } }, true,
      "laptop-mode-tools may set the power settings of the CPU",
      "On every change of the power source laptop-mode-tools sets the governor and the frequencies of the CPU "
      "(CONTROL_CPU_FREQUENCY of /etc/laptop-mode/conf.d/cpufreq.conf): they replace the settings of the profiles of the toolkit.",
      "Set CONTROL_CPU_FREQUENCY=0 in /etc/laptop-mode/conf.d/cpufreq.conf, or stop laptop-mode-tools "
      "(sudo systemctl disable --now laptop-mode)." },
    { "cpupower", WARNING, { { "cpupower", "" } }, true,
      "cpupower sets the power settings of the CPU at the start",
      "The service of cpupower sets the governor and the frequencies of /etc/default/cpupower (/etc/sysconfig/cpupower) "
      "at the start of the system: they may replace the settings of the profile loaded by the toolkit.",
      "Disable the service (sudo systemctl disable cpupower) and keep the settings in a profile of the toolkit." },
    { "thermald", WARNING, { { "thermald", "thermald" } }, false,
      "thermald may lower the power limits of the CPU",
      "thermald lowers the power limits of the CPU (RAPL PL1, PL2) by its temperatures and the thermal tables of the "
      "firmware, and sets its own ones back when it stops: they replace the power limits of the toolkit. The firmware of "
      "the notebook cools the CPU itself.",
      "Stop thermald (sudo systemctl disable --now thermald) to keep the power limits of the toolkit." },
    { "throttled", CONFLICT, { { "throttled", "throttled.py" }, { "lenovo_fix", "lenovo_fix.py" } }, false,
      "throttled rewrites the power limits and the voltage offsets of the CPU",
      "Every few seconds throttled writes the power limits (PL1, PL2), the temperature target (TCC offset) and the "
      "undervolt of /etc/throttled.conf to the registers of the CPU (MSR, MCHBAR): they replace the CPU power and the "
      "voltage offsets of the toolkit.",
      "Stop throttled (sudo systemctl disable --now throttled) and set them with the toolkit." },
    { "intel-undervolt", CONFLICT, { { "intel-undervolt", "" }, { "intel-undervolt-loop", "intel-undervolt" } }, true,
      "intel-undervolt sets the voltage offsets of the CPU",
      "intel-undervolt writes the undervolt (and the power limits, the TCC offset) of /etc/intel-undervolt.conf to the "
      "registers of the CPU (MSR) at the start and after the suspend: they replace the voltage offsets of the toolkit.",
      "Disable intel-undervolt (sudo systemctl disable --now intel-undervolt intel-undervolt-loop) and set them with the toolkit." },
    { "legiond", CONFLICT, { { "legiond", "legiond" }, { "legiond-onresume", "" }, { "legiond-cpuset.timer", "" } }, true,
      "legiond of LenovoLegionLinux changes the fan curves and the settings of the CPU",
      "On every change of the power mode and the power source legiond writes its fan curve presets, and its timer "
      "runs the undervolt and ryzenadj of /etc/legion_linux/legiond.ini every 30 s: they replace the fan curves, the "
      "voltage offsets and the power limits of the toolkit.",
      "Disable legiond (sudo systemctl disable --now legiond legiond-onresume legiond-cpuset.timer)." },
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
        QStringList found;     // the units found: "legiond: running", "legiond-cpuset.timer: enabled"

        for(const Unit& unit : other.units)
        {
            const auto service = system.service(unit.name,unit.program);

            if(service.m_running)
            {
                found << QString("%1: running").arg(unit.name);
            }
            else if(other.enabledIsEnough && service.m_enabled)
            {
                found << QString("%1: enabled").arg(unit.name);
            }
        }

        if(!found.isEmpty())
        {
            add(config,other.id,other.state,other.title,QString(other.detail).append('\n').append(found.join('\n')),other.advice,{});
        }
    }
}

}
