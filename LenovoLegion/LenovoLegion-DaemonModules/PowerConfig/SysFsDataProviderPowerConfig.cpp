// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2027
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDataProviderPowerConfig.h"

#include <KitLog.h>

#include <QRegularExpression>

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
 * The settings of TLP which change what the toolkit and its profiles set (the CPU, the power mode, the frequency of the
 * Intel iGPU, PCIe ASPM), for every power source: the fix sets them empty in the drop-in of the toolkit (an empty value
 * disables also the intrinsic default of TLP), the files read after it (/etc/tlp.conf) may set them again
 */
constexpr const char* TLP_SETTINGS[] = {
    "CPU_DRIVER_OPMODE", "CPU_SCALING_GOVERNOR", "CPU_SCALING_MIN_FREQ", "CPU_SCALING_MAX_FREQ", "CPU_ENERGY_PERF_POLICY",
    "CPU_MIN_PERF", "CPU_MAX_PERF", "CPU_BOOST", "CPU_HWP_DYN_BOOST", "PLATFORM_PROFILE",
    "INTEL_GPU_MIN_FREQ", "INTEL_GPU_MAX_FREQ", "INTEL_GPU_BOOST_FREQ", "PCIE_ASPM"
};

constexpr const char* TLP_SOURCES[] = { "_ON_AC", "_ON_BAT", "_ON_SAV" };

// A setting of TLP of the table (NAME_ON_AC)
bool tlpSetting(const QString& name)
{
    for(const char* setting : TLP_SETTINGS)
    {
        for(const char* source : TLP_SOURCES)
        {
            if(name == QString(setting).append(source))
            {
                return true;
            }
        }
    }

    return false;
}

// The settings of the table set (not empty) in the files: "file:line: NAME=value"
QStringList tlpSettingsSet(const std::vector<std::filesystem::path>& files)
{
    static const QRegularExpression SETTING("^\\s*([A-Z0-9_]+)\\s*=\\s*(.*?)\\s*$");

    QStringList result;

    for(const auto& file : files)
    {
        const QStringList lines = SysFsDriverPowerConfig::Config::lines(file);

        for(qsizetype index = 0; index < lines.size(); ++index)
        {
            const auto match = SETTING.match(lines.at(index));

            if(match.hasMatch() && tlpSetting(match.captured(1)) && match.captured(2) != "\"\"" && !match.captured(2).isEmpty())
            {
                result << QString("%1:%2: %3").arg(QString::fromStdString(file.string())).arg(index + 1).arg(lines.at(index).trimmed());
            }
        }
    }

    return result;
}

/*
 * The plugins of tuned which change what the toolkit and its profiles set (cpu: the governor, the energy performance
 * preference, the turbo; acpi: the power mode): their instances disabled in the tuned profiles of the toolkit
 */
constexpr const char* TUNED_PLUGINS[] = { "cpu", "acpi" };

// The instances of TUNED_PLUGINS of the tuned profile and of the profiles it includes (the chain limited: a loop)
void tunedInstances(const SysFsDriverPowerConfig::Config& system,const QString& name,QStringList& result,int depth = 0)
{
    const auto profile = depth < 10 ? system.tunedProfile(name) : std::nullopt;

    if(!profile)
    {
        return;
    }

    for(const QString& include : profile->includes)
    {
        tunedInstances(system,include,result,depth + 1);
    }

    for(const auto& [instance,type] : profile->instances)
    {
        if(std::find(std::begin(TUNED_PLUGINS),std::end(TUNED_PLUGINS),type) != std::end(TUNED_PLUGINS) && !result.contains(instance))
        {
            result << instance;
        }
    }
}

/*
 * tuned and the profiles it uses: the ones of ppd.conf (tuned-ppd: the power profiles of the desktop) and the active
 * ones, their names without TUNED_PREFIX, the ones which are not the profiles of the toolkit (not prefixed, or its
 * file missing)
 */
struct Tuned {
    bool                  running = false;
    std::filesystem::path ppdConf;          // tuned-ppd uses it, empty otherwise
    QStringList           ppdLines;
    QStringList           active;
    QStringList           profiles;
    QStringList           notOwn;
};

std::filesystem::path tunedOwnProfile(const SysFsDriverPowerConfig::Config& system,const QString& base)
{
    const auto custom = system.tunedCustomProfiles();

    return custom.empty() ? std::filesystem::path() : custom / QString(SysFsDriverPowerConfig::TUNED_PREFIX).append(base).toStdString() / "tuned.conf";
}

Tuned tuned(const SysFsDriverPowerConfig::Config& system)
{
    Tuned result;

    result.running = system.service("tuned","tuned").m_running;

    if(const auto ppd = system.service("tuned-ppd","tuned-ppd"); ppd.m_running || ppd.m_enabled)
    {
        result.ppdConf = system.tunedPpdConf();
    }

    if(!result.ppdConf.empty())
    {
        result.ppdLines = SysFsDriverPowerConfig::Config::lines(result.ppdConf);

        // Without the empty line after the last line break (written back the same)
        if(!result.ppdLines.isEmpty() && result.ppdLines.last().isEmpty())
        {
            result.ppdLines.removeLast();
        }
    }

    result.active = system.tunedActive();

    for(const QString& name : SysFsDriverPowerConfig::Config::ppdProfiles(result.ppdLines) + result.active)
    {
        const bool    prefixed = name.startsWith(SysFsDriverPowerConfig::TUNED_PREFIX);
        const QString base     = prefixed ? name.mid(QString(SysFsDriverPowerConfig::TUNED_PREFIX).size()) : name;

        if(!result.profiles.contains(base))
        {
            result.profiles << base;
        }

        if((!prefixed || !SysFsDriverPowerConfig::Config::ownFile(tunedOwnProfile(system,base))) && !result.notOwn.contains(name))
        {
            result.notOwn << name;
        }
    }

    return result;
}

/*
 * The governors of GameMode ([general] desiredgov while a game runs, defaultgov after it) set in its files: "file:line:
 * desiredgov=performance"; only the ones other than GAMEMODE_GOVERNOR when notPowersave (they change the governor)
 */
constexpr const char* GAMEMODE_GOVERNOR = "powersave";   // the one of intel_pstate / amd_pstate active with the EPP

QStringList gameModeGovernors(const std::vector<std::filesystem::path>& files,bool notPowersave)
{
    static const QRegularExpression GOVERNOR("^\\s*(desiredgov|defaultgov)\\s*=\\s*(\\S*)");

    QStringList result;

    for(const auto& file : files)
    {
        const QStringList lines = SysFsDriverPowerConfig::Config::lines(file);

        for(qsizetype index = 0; index < lines.size(); ++index)
        {
            if(const auto match = GOVERNOR.match(lines.at(index)); match.hasMatch() && (!notPowersave || match.captured(2) != GAMEMODE_GOVERNOR))
            {
                result << QString("%1:%2: %3").arg(QString::fromStdString(file.string())).arg(index + 1).arg(lines.at(index).trimmed());
            }
        }
    }

    return result;
}

// TLP in use: its service enabled or run (it runs once at the start), or tlp-pd running
bool tlpUsed(const SysFsDriverPowerConfig::Config& system)
{
    const auto tlp = system.service("tlp","tlp");

    return tlp.m_enabled || tlp.m_running || system.service("tlp-pd","tlp-pd").m_running;
}

/*
 * Other programs which change what the toolkit sets: their units (a service with its program, a timer without it),
 * found when one runs or, if enabled is enough, is only enabled (TLP runs once at the start and on a change of the power
 * source, intel-undervolt once at the start, a timer starts its service); a conflict when they change it always, a
 * warning when their configuration decides. A fix stops the units found (recorded, Undo starts them again): the
 * programs which only change the settings of the toolkit; none for the ones which the desktop needs (system76-power).
 * TLP and tuned have their own checks (their configuration: they keep running for the power profile of the desktop).
 */
struct Unit {
    const char* name;            // the unit (without .service)
    const char* program;         // its process, none for a timer or a oneshot service
    bool        mask = false;    // started by D-Bus (the power profiles of the desktop): a fix masks it, disabled it would start again
};

constexpr bool ENABLED = true;   // found when only enabled
constexpr bool RUNNING = false;  // found when it runs
constexpr bool FIX     = true;
constexpr bool NO_FIX  = false;

struct Other {
    const char*                         id;
    legion::messages::PowerConfig_State state;
    std::vector<Unit>                   units;
    bool                                enabledIsEnough;
    bool                                fix;
    const char*                         title;
    const char*                         detail;
    const char*                         advice;
};

const std::vector<Other> OTHERS = {
    { "auto-cpufreq", CONFLICT, { { "auto-cpufreq", "auto-cpufreq" } }, RUNNING, FIX,
      "auto-cpufreq changes the power settings of the CPU all the time",
      "auto-cpufreq sets the governor, the energy performance preference and the turbo by the load and the power "
      "source: they replace the settings of the profiles of the toolkit.",
      "Stop auto-cpufreq (sudo systemctl disable --now auto-cpufreq) to let the toolkit set them." },
    { "auto-epp", CONFLICT, { { "auto-epp", "auto-epp" } }, RUNNING, FIX,
      "auto-epp changes the energy performance preference",
      "auto-epp sets the energy performance preference by the power source: it replaces the one of the profiles of the toolkit.",
      "Stop auto-epp (sudo systemctl disable --now auto-epp) to let the toolkit set it." },
    { "watt", CONFLICT, { { "watt", "watt" }, { "superfreq", "superfreq" } }, RUNNING, FIX,
      "watt changes the power settings of the CPU all the time",
      "watt (formerly superfreq) sets the governor, the energy performance preference, the turbo and the frequencies by "
      "the load and the power source: they replace the settings of the profiles of the toolkit.",
      "Stop watt (sudo systemctl disable --now watt) to let the toolkit set them." },
    { "system76-power", CONFLICT, { { "system76-power", "system76-power", true } }, RUNNING, NO_FIX,
      "system76-power changes the power mode and the power settings of the CPU",
      "system76-power takes the place of power-profiles-daemon (the power profile of the desktop): it sets the power "
      "mode (refused by the exclusive power mode control) and the settings of intel_pstate (the performance range, "
      "the turbo) of its profile: they replace the settings of the profiles of the toolkit.",
      "Stop system76-power (sudo systemctl disable --now system76-power) and switch the power mode with the toolkit." },
    { "laptop-mode-tools", WARNING, { { "laptop-mode", "" } }, ENABLED, NO_FIX,
      "laptop-mode-tools may set the power settings of the CPU",
      "On every change of the power source laptop-mode-tools sets the governor and the frequencies of the CPU "
      "(CONTROL_CPU_FREQUENCY of /etc/laptop-mode/conf.d/cpufreq.conf): they replace the settings of the profiles of the toolkit.",
      "Set CONTROL_CPU_FREQUENCY=0 in /etc/laptop-mode/conf.d/cpufreq.conf, or stop laptop-mode-tools "
      "(sudo systemctl disable --now laptop-mode)." },
    { "cpupower", WARNING, { { "cpupower", "" } }, ENABLED, FIX,
      "cpupower sets the power settings of the CPU at the start",
      "The service of cpupower sets the governor and the frequencies of /etc/default/cpupower (/etc/sysconfig/cpupower) "
      "at the start of the system: they may replace the settings of the profile loaded by the toolkit.",
      "Disable the service (sudo systemctl disable cpupower) and keep the settings in a profile of the toolkit." },
    { "thermald", WARNING, { { "thermald", "thermald" } }, RUNNING, FIX,
      "thermald may lower the power limits of the CPU",
      "thermald lowers the power limits of the CPU (RAPL PL1, PL2) by its temperatures and the thermal tables of the "
      "firmware, and sets its own ones back when it stops: they replace the power limits of the toolkit. The firmware of "
      "the notebook cools the CPU itself.",
      "Stop thermald (sudo systemctl disable --now thermald) to keep the power limits of the toolkit." },
    { "throttled", CONFLICT, { { "throttled", "throttled.py" }, { "lenovo_fix", "lenovo_fix.py" } }, RUNNING, FIX,
      "throttled rewrites the power limits and the voltage offsets of the CPU",
      "Every few seconds throttled writes the power limits (PL1, PL2), the temperature target (TCC offset) and the "
      "undervolt of /etc/throttled.conf to the registers of the CPU (MSR, MCHBAR): they replace the CPU power and the "
      "voltage offsets of the toolkit.",
      "Stop throttled (sudo systemctl disable --now throttled) and set them with the toolkit." },
    { "intel-undervolt", CONFLICT, { { "intel-undervolt", "" }, { "intel-undervolt-loop", "intel-undervolt" } }, ENABLED, FIX,
      "intel-undervolt sets the voltage offsets of the CPU",
      "intel-undervolt writes the undervolt (and the power limits, the TCC offset) of /etc/intel-undervolt.conf to the "
      "registers of the CPU (MSR) at the start and after the suspend: they replace the voltage offsets of the toolkit.",
      "Disable intel-undervolt (sudo systemctl disable --now intel-undervolt intel-undervolt-loop) and set them with the toolkit." },
    { "legiond", CONFLICT, { { "legiond", "legiond" }, { "legiond-onresume", "" }, { "legiond-cpuset.timer", "" } }, ENABLED, FIX,
      "legiond of LenovoLegionLinux changes the fan curves and the settings of the CPU",
      "On every change of the power mode and the power source legiond writes its fan curve presets, and its timer "
      "runs the undervolt and ryzenadj of /etc/legion_linux/legiond.ini every 30 s: they replace the fan curves, the "
      "voltage offsets and the power limits of the toolkit.",
      "Disable legiond (sudo systemctl disable --now legiond legiond-onresume legiond-cpuset.timer)." },
};

// A unit of another program found: running, or enabled when that is enough
struct FoundUnit {
    const Unit*                      unit;
    SysFsDriverPowerConfig::Service  service;
};

std::vector<FoundUnit> foundUnits(const Other& other,const SysFsDriverPowerConfig::Config& system)
{
    std::vector<FoundUnit> result;

    for(const Unit& unit : other.units)
    {
        const auto service = system.service(unit.name,unit.program);

        if(service.m_running || (other.enabledIsEnough && service.m_enabled))
        {
            result.push_back({ &unit, service });
        }
    }

    return result;
}

// The unit of the table (its program), none for another one
const Unit* knownUnit(const std::string& unit)
{
    for(const Other& other : OTHERS)
    {
        for(const Unit& known : other.units)
        {
            if(SysFsDriverPowerConfig::unitName(known.name) == unit)
            {
                return &known;
            }
        }
    }

    return nullptr;
}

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

        const Fixes fixes = this->fixes(system);

        checkPowerProfilesDaemon(config,system,fixes);
        checkTlp(config,system,fixes);
        checkTuned(config,system,fixes);
        checkGameMode(config,system,fixes);
        checkOthers(config,system,fixes);

        for(const auto& [id,undo] : undos(system))
        {
            auto* change = config.add_changes();

            change->set_id(id);
            change->set_title(undo.title.toStdString());

            for(const QString& step : undo.steps)
            {
                change->add_undo(step.toStdString());
            }
        }
    }

    return serializeMessage(config);
}

QByteArray SysFsDataProviderPowerConfig::deserializeAndSetData(const QByteArray &data)
{
    const auto command = parseMessage<legion::messages::PowerConfigCommand>(data);

    LOG_T(__PRETTY_FUNCTION__);

    if((command.apply_fixes_size() == 0 && command.undo_changes_size() == 0) || !m_sysFsDriverManager->isLoaded(SysFsDriverPowerConfig::DRIVER_NAME))
    {
        return {};
    }

    /*
     * The fixes and the undos of the state now (the system may have changed since the GUI showed it): only the ones
     * still possible
     */
    const auto  system = m_sysFsDriverManager->view<SysFsDriverPowerConfig>();
    QStringList errors;

    auto run = [&errors](const auto& ids,const auto& possible,const char* what) {
        for(const auto& id : ids)
        {
            const auto action = possible.find(id);

            if(action == possible.end())
            {
                continue;
            }

            LOG_I(QString("Power configuration: %1 of %2: %3").arg(what,QString::fromStdString(id),action->second.steps.join("; ")));

            if(QString error; !action->second.apply(error))
            {
                LOG_W(QString("Power configuration: %1 of %2 failed: %3").arg(what,QString::fromStdString(id),error));
                errors << error;
            }
        }
    };

    run(command.apply_fixes(),fixes(system),"fix");
    run(command.undo_changes(),undos(system),"undo");

    // The record without the changes not in effect any more (the user enabled a service again himself)
    const Undos inEffect = undos(system);

    for(const auto& change : system.changes())
    {
        if(QString error; !inEffect.contains(change.action + ":" + change.unit) && !system.forget(change,error))
        {
            LOG_W(QString("Power configuration: ").append(error));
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

    /*
     * TLP (and tlp-pd) with the settings of the table empty in the drop-in of the toolkit: it keeps its other power
     * savings (and the power profile of the desktop by tlp-pd)
     */
    if(const auto dropIn = system.tlpDropIn(); tlpUsed(system) && !dropIn.empty() && !std::filesystem::exists(dropIn))
    {
        QStringList lines = {
            QString("# %1: TLP leaves the power settings which the toolkit and its profiles set (the CPU, the power mode,").arg(SysFsDriverPowerConfig::MARKER),
            "# the frequency of the Intel iGPU, PCIe ASPM): an empty value disables also the default of TLP. The settings of",
            "# /etc/tlp.conf take precedence. Remove this file and run \"sudo tlp start\" to undo."
        };

        for(const char* setting : TLP_SETTINGS)
        {
            for(const char* source : TLP_SOURCES)
            {
                lines << QString("%1%2=\"\"").arg(setting,source);
            }
        }

        QStringList steps = { QString("Write %1: the power settings of the CPU, the power mode, the iGPU frequency and PCIe ASPM "
                                      "empty (TLP leaves them)").arg(QString::fromStdString(dropIn.string())),
                              "Apply the settings of TLP (tlp start)",
                              "Load your profile again to set them" };

        if(const QStringList set = tlpSettingsSet(system.tlpAfterDropIn()); !set.isEmpty())
        {
            steps << QString("Still set after it (comment them out yourself): %1").arg(set.join(", "));
        }

        result["tlp"] = { steps, [system,dropIn,lines](QString& error) {
            return system.writeFile(dropIn,lines,error) && system.run("tlp",{ "start" },error);
        } };
    }

    /*
     * tuned with the profiles of the toolkit: the profiles it uses without the instances of TUNED_PLUGINS (included), in
     * ppd.conf for tuned-ppd (it keeps the power profile of the desktop) and active; the profiles of tuned all found
     */
    if(const Tuned state = tuned(system); state.running && !state.notOwn.isEmpty() && !system.tunedCustomProfiles().empty() &&
       std::all_of(state.profiles.begin(),state.profiles.end(),[&system](const QString& base) { return system.tunedProfile(base).has_value(); }))
    {
        QStringList                                               steps;
        std::vector<std::pair<std::filesystem::path,QStringList>> profiles;

        for(const QString& base : state.profiles)
        {
            QStringList instances;

            tunedInstances(system,base,instances);

            const auto  file  = tunedOwnProfile(system,base);
            QStringList lines = {
                QString("# %1: the tuned profile %2 without the power settings which the toolkit and its profiles set").arg(SysFsDriverPowerConfig::MARKER,base),
                "# (its plugins cpu and acpi: the governor, the energy performance preference, the turbo, the power mode).",
                "# Written by the fix of Power Configuration, removed by its Undo.",
                "[main]",
                QString("summary=%1 without the CPU settings and the power mode (Lenovo Legion Linux Toolkit)").arg(base),
                QString("include=%1").arg(base)
            };

            for(const QString& instance : instances)
            {
                lines << "" << QString("[%1]").arg(instance) << "enabled=false";
            }

            steps << QString("Write %1: %2 without %3").arg(QString::fromStdString(file.string()),base,
                                                          instances.isEmpty() ? QString("changes") : instances.join(", "));
            profiles.emplace_back(file,lines);
        }

        QStringList active;

        for(const QString& name : state.active)
        {
            active << (name.startsWith(SysFsDriverPowerConfig::TUNED_PREFIX) ? name : QString(SysFsDriverPowerConfig::TUNED_PREFIX).append(name));
        }

        const QStringList ppdLines = SysFsDriverPowerConfig::Config::ppdWithPrefix(state.ppdLines,true);

        if(!state.ppdConf.empty())
        {
            steps << QString("Use them for the power profiles of the desktop in %1 (%2 prefixed)")
                         .arg(QString::fromStdString(state.ppdConf.string()),SysFsDriverPowerConfig::TUNED_PREFIX)
                  << "Restart tuned-ppd (systemctl try-restart tuned-ppd)";
        }

        if(active != state.active && !active.isEmpty())
        {
            steps << QString("Switch tuned to %1 (tuned-adm profile %1)").arg(active.join(' '));
        }

        steps << "Load your profile again to set them";

        result["tuned"] = { steps, [system,profiles,state,ppdLines,active](QString& error) {
            for(const auto& [file,lines] : profiles)
            {
                if(!system.writeFile(file,lines,error))
                {
                    return false;
                }
            }

            if(!state.ppdConf.empty() && (!system.writeFile(state.ppdConf,ppdLines,error) || !system.systemctl({ "try-restart", "tuned-ppd.service" },error)))
            {
                return false;
            }

            return active == state.active || active.isEmpty() || system.run("tuned-adm",QStringList{ "profile" } + active,error);
        } };
    }

    /*
     * GameMode with the configuration of the system of the toolkit (none yet): the governor GAMEMODE_GOVERNOR while a
     * game runs and after it, only with the energy performance preference (the governor keeps it then)
     */
    if(const auto conf = system.gameModeConf(); system.gameModeInstalled() && !conf.empty() && !std::filesystem::exists(conf) && !system.eppDriver().empty())
    {
        const QStringList lines = {
            QString("; %1: GameMode keeps the governor %2 while a game runs (the energy performance preference of the").arg(SysFsDriverPowerConfig::MARKER,GAMEMODE_GOVERNOR),
            "; profile stays), the toolkit and its profiles set the power settings. Written by the fix of Power Configuration,",
            "; removed by its Undo. The gamemode.ini of the users (~/.config) take precedence.",
            "[general]",
            QString("desiredgov=%1").arg(GAMEMODE_GOVERNOR),
            QString("defaultgov=%1").arg(GAMEMODE_GOVERNOR)
        };

        QStringList steps = { QString("Write %1: desiredgov and defaultgov %2 (GameMode keeps the governor and the energy performance "
                                      "preference of the profile)").arg(QString::fromStdString(conf.string()),GAMEMODE_GOVERNOR),
                              "Start the game again: GameMode reads it at the start of a game" };

        if(const QStringList users = gameModeGovernors(system.gameModeUserConfs(),true); !users.isEmpty())
        {
            steps << QString("Still set by the users (their files take precedence, change them yourself): %1").arg(users.join(", "));
        }

        result["gamemode"] = { steps, [system,conf,lines](QString& error) { return system.writeFile(conf,lines,error); } };
    }

    /*
     * The other programs with a fix: their units found stopped (masked when D-Bus starts them, disabled when enabled)
     * and recorded for the undo
     */
    for(const Other& other : OTHERS)
    {
        const auto found = foundUnits(other,system);

        if(!other.fix || found.empty())
        {
            continue;
        }

        QStringList                                 steps;
        std::vector<SysFsDriverPowerConfig::Change> changes;

        for(const auto& [unit,service] : found)
        {
            const QString name = QString::fromStdString(SysFsDriverPowerConfig::unitName(unit->name));

            if(unit->mask)
            {
                steps << QString("Stop and mask %1 (systemctl mask --now %1): the desktop can not start it again").arg(name);
                changes.push_back({ SysFsDriverPowerConfig::MASKED, name.toStdString() });
            }
            else if(service.m_enabled)
            {
                steps << QString("Stop and disable %1 (systemctl disable --now %1)").arg(name);
                changes.push_back({ SysFsDriverPowerConfig::DISABLED, name.toStdString() });
            }
            else
            {
                steps << QString("Stop %1 (systemctl stop %1)").arg(name);
                changes.push_back({ SysFsDriverPowerConfig::STOPPED, name.toStdString() });
            }
        }

        steps << "Undo of Power Configuration starts it again";

        result[other.id] = { steps, [system,changes](QString& error) {
            for(const auto& change : changes)
            {
                const QString     unit      = QString::fromStdString(change.unit);
                const QStringList arguments = change.action == SysFsDriverPowerConfig::MASKED   ? QStringList{ "mask", "--now", unit } :
                                              change.action == SysFsDriverPowerConfig::DISABLED ? QStringList{ "disable", "--now", unit } :
                                                                                                  QStringList{ "stop", unit };

                if(!system.systemctl(arguments,error) || !system.record(change,error))
                {
                    return false;
                }
            }

            return true;
        } };
    }

    return result;
}

SysFsDataProviderPowerConfig::Undos SysFsDataProviderPowerConfig::undos(const SysFsDriverPowerConfig::Config& system) const
{
    Undos result;

    // The recorded changes still in effect (a service enabled or started again by the user is not undone)
    for(const auto& change : system.changes())
    {
        const Unit*   known   = knownUnit(change.unit);
        const auto    service = system.service(change.unit,known != nullptr ? known->program : "");
        const QString unit    = QString::fromStdString(change.unit);
        bool          inEffect;
        Undo          undo;
        QStringList   arguments;

        if(change.action == SysFsDriverPowerConfig::MASKED)
        {
            inEffect   = system.masked(change.unit);
            undo.title = QString("%1 masked").arg(unit);
            undo.steps = { QString("Unmask %1 (systemctl unmask %1): the desktop starts it again when it needs it").arg(unit) };
            arguments  = { "unmask", unit };
        }
        else if(change.action == SysFsDriverPowerConfig::DISABLED)
        {
            inEffect   = service.m_installed && !service.m_enabled;
            undo.title = QString("%1 disabled").arg(unit);
            undo.steps = { QString("Enable and start %1 (systemctl enable --now %1)").arg(unit) };
            arguments  = { "enable", "--now", unit };
        }
        else
        {
            // Without its program (a oneshot service) it is not known whether it runs again
            inEffect   = service.m_installed && (known == nullptr || *known->program == '\0' || !service.m_running);
            undo.title = QString("%1 stopped").arg(unit);
            undo.steps = { QString("Start %1 (systemctl start %1)").arg(unit) };
            arguments  = { "start", unit };
        }

        if(!inEffect)
        {
            continue;
        }

        undo.apply = [system,change,arguments](QString& error) {
            return system.systemctl(arguments,error) && system.forget(change,error);
        };

        result[change.action + ":" + change.unit] = undo;
    }

    /*
     * The tuned profiles of the toolkit (the fix of tuned): ppd.conf without the prefix (tuned-ppd restarted), tuned
     * switched back to the profiles they include, then they are removed (not while tuned uses them)
     */
    if(const Tuned state = tuned(system); !system.tunedOwnProfiles().empty() ||
       SysFsDriverPowerConfig::Config::ppdWithPrefix(state.ppdLines,false) != state.ppdLines ||
       std::any_of(state.active.begin(),state.active.end(),[](const QString& name) { return name.startsWith(SysFsDriverPowerConfig::TUNED_PREFIX); }))
    {
        const auto        own      = system.tunedOwnProfiles();
        const QStringList ppdLines = SysFsDriverPowerConfig::Config::ppdWithPrefix(state.ppdLines,false);
        QStringList       active;
        QStringList       steps;

        for(const QString& name : state.active)
        {
            active << (name.startsWith(SysFsDriverPowerConfig::TUNED_PREFIX) ? name.mid(QString(SysFsDriverPowerConfig::TUNED_PREFIX).size()) : name);
        }

        if(ppdLines != state.ppdLines)
        {
            steps << QString("Use the profiles of tuned again in %1 (%2 removed)").arg(QString::fromStdString(state.ppdConf.string()),SysFsDriverPowerConfig::TUNED_PREFIX)
                  << "Restart tuned-ppd (systemctl try-restart tuned-ppd)";
        }

        if(active != state.active)
        {
            steps << QString("Switch tuned to %1 (tuned-adm profile %1)").arg(active.join(' '));
        }

        for(const auto& directory : own)
        {
            steps << QString("Remove %1").arg(QString::fromStdString(directory.string()));
        }

        steps << "tuned changes the power settings of the CPU and the power mode again";

        Undo undo;

        undo.title = "tuned uses its profiles without the power settings of the toolkit (profiles of the toolkit)";
        undo.steps = steps;
        undo.apply = [system,state,ppdLines,active,own](QString& error) {
            if(ppdLines != state.ppdLines && (!system.writeFile(state.ppdConf,ppdLines,error) || !system.systemctl({ "try-restart", "tuned-ppd.service" },error)))
            {
                return false;
            }

            if(active != state.active && state.running && !system.run("tuned-adm",QStringList{ "profile" } + active,error))
            {
                return false;
            }

            for(const auto& directory : own)
            {
                std::error_code removed;

                if(!system.removeFile(directory / "tuned.conf",error))
                {
                    return false;
                }

                std::filesystem::remove(directory,removed);
            }

            return true;
        };

        result["profiles:tuned"] = undo;
    }

    // The configuration of GameMode (the fix of gamemode): the governor performance for the games again
    if(const auto conf = system.gameModeConf(); !conf.empty() && SysFsDriverPowerConfig::Config::ownFile(conf))
    {
        result["file:gamemode"] = {
            { { QString("Remove %1").arg(QString::fromStdString(conf.string())),
                "GameMode switches the governor to performance for the games again" },
              [system,conf](QString& error) { return system.removeFile(conf,error); } },
            QString("GameMode keeps the governor %1 (%2 of the toolkit)").arg(GAMEMODE_GOVERNOR,QString::fromStdString(conf.string())) };
    }

    // The drop-in of TLP (the fix of tlp): TLP sets them again (tlp start when it is installed)
    if(const auto dropIn = system.tlpDropIn(); !dropIn.empty() && SysFsDriverPowerConfig::Config::ownFile(dropIn))
    {
        const bool installed = system.service("tlp","tlp").m_installed || system.service("tlp-pd","tlp-pd").m_installed;

        result["drop-in:tlp"] = {
            { { QString("Remove %1").arg(QString::fromStdString(dropIn.string())),
                "Apply the settings of TLP again (tlp start): it changes the power settings of the CPU again" },
              [system,dropIn,installed](QString& error) {
                  return system.removeFile(dropIn,error) && (!installed || system.run("tlp",{ "start" },error));
              } },
            "TLP leaves the power settings of the toolkit (a drop-in of the toolkit)" };
    }

    // The drop-in of power-profiles-daemon (the fix of ppd-cpu-driver)
    if(const auto dropIn = system.dropIn(PPD); !dropIn.empty())
    {
        result[std::string("drop-in:").append(PPD)] = {
            { { QString("Remove %1").arg(QString::fromStdString(dropIn.string())),
                "Reload the units of systemd (systemctl daemon-reload)",
                "Restart power-profiles-daemon when it runs (systemctl try-restart power-profiles-daemon): it changes the "
                "energy performance preference again" },
              [system](QString& error) {
                  return system.removeDropIn(PPD,error) && system.systemctl({ "try-restart", QString(PPD).append(".service") },error);
              } },
            "power-profiles-daemon runs with its CPU drivers blocked (a drop-in of the toolkit)" };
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

void SysFsDataProviderPowerConfig::checkTlp(legion::messages::PowerConfig& config,const SysFsDriverPowerConfig::Config& system,const Fixes& fixes)
{
    if(!tlpUsed(system))
    {
        return;
    }

    const bool    pd     = system.service("tlp-pd","tlp-pd").m_running;
    const auto    dropIn = system.tlpDropIn();
    const QString name   = pd ? "TLP (tlp-pd)" : "TLP";

    if(!dropIn.empty() && SysFsDriverPowerConfig::Config::ownFile(dropIn))
    {
        const QStringList set = tlpSettingsSet(system.tlpAfterDropIn());

        if(set.isEmpty())
        {
            add(config,"tlp",OK,QString("%1 leaves the power settings of the toolkit").arg(name),
                QString("Its settings of the CPU, the power mode, the iGPU frequency and PCIe ASPM are empty in %1.").arg(QString::fromStdString(dropIn.string())),
                {},fixes);
        }
        else
        {
            add(config,"tlp",WARNING,QString("%1 still changes power settings of the toolkit").arg(name),
                QString("The files read after the drop-in of the toolkit (%1) set them again, they take precedence:\n%2")
                    .arg(QString::fromStdString(dropIn.string()),set.join('\n')),
                "Comment these lines out (#), then apply them: sudo tlp start.",fixes);
        }
        return;
    }

    QString detail = QString("At the start, on every change of the power source%1 TLP sets the governor, the energy performance "
                             "preference, the turbo, the power mode, the iGPU frequency and PCIe ASPM (also by its defaults when "
                             "/etc/tlp.conf does not set them): they replace the settings of the profiles of the toolkit.")
                         .arg(pd ? " and of the power profile of the desktop (tlp-pd)" : "");

    if(const QStringList set = tlpSettingsSet(system.tlpAfterDropIn()); !set.isEmpty())
    {
        detail.append('\n').append(set.join('\n'));
    }

    add(config,"tlp",WARNING,QString("%1 sets the power settings of the CPU").arg(name),detail,
        fixes.contains("tlp") ? "Let TLP keep its other power savings without them: the fix sets them empty in a drop-in of the toolkit."
                              : "Set the CPU_*, PLATFORM_PROFILE_*, INTEL_GPU_*_FREQ_* and PCIE_ASPM_* settings of /etc/tlp.conf to \"\", or stop TLP.",
        fixes);
}

void SysFsDataProviderPowerConfig::checkTuned(legion::messages::PowerConfig& config,const SysFsDriverPowerConfig::Config& system,const Fixes& fixes)
{
    const Tuned state = tuned(system);

    if(!state.running)
    {
        return;
    }

    QStringList found = { QString("active: %1").arg(state.active.isEmpty() ? QString("none") : state.active.join(' ')) };

    if(!state.ppdConf.empty())
    {
        found << QString("%1: %2").arg(QString::fromStdString(state.ppdConf.string()),SysFsDriverPowerConfig::Config::ppdProfiles(state.ppdLines).join(", "));
    }

    if(state.notOwn.isEmpty())
    {
        add(config,"tuned",OK,"tuned leaves the power settings of the toolkit",
            QString("Its profiles are the ones of the toolkit without the plugins cpu and acpi (the governor, the energy performance "
                    "preference, the power mode).\n%1").arg(found.join('\n')),{},fixes);
        return;
    }

    add(config,"tuned",WARNING,"tuned changes the energy performance preference, the governor and the power mode",
        QString("Its profiles set the power settings of the CPU (the plugin cpu: energy_performance_preference, the governor) and the "
                "power mode (the plugin acpi), also at every power profile of the desktop (tuned-ppd): they replace the settings of "
                "the profiles of the toolkit.\n%1").arg(found.join('\n')),
        fixes.contains("tuned") ? "Let tuned keep its other settings and the power profile of the desktop: the fix uses its profiles without "
                                  "the plugins cpu and acpi (profiles of the toolkit which include them)."
                                : "Use tuned profiles without the [cpu] and [acpi] settings (include= the profile, enabled=false), or stop tuned "
                                  "(sudo systemctl disable --now tuned tuned-ppd).",
        fixes);
}

void SysFsDataProviderPowerConfig::checkGameMode(legion::messages::PowerConfig& config,const SysFsDriverPowerConfig::Config& system,const Fixes& fixes)
{
    const auto conf = system.gameModeConf();

    if(!system.gameModeInstalled() || conf.empty())
    {
        return;
    }

    /*
     * The governors other than powersave of the configuration of the system and of the users; it keeps the governor
     * when the configuration of the system sets desiredgov (the default of GameMode without it: performance)
     */
    const QStringList set   = gameModeGovernors({ conf },true) + gameModeGovernors(system.gameModeUserConfs(),true);
    const bool        keeps = SysFsDriverPowerConfig::Config::ownFile(conf) || !gameModeGovernors({ conf },false).filter("desiredgov").isEmpty();

    if(keeps && set.isEmpty())
    {
        add(config,"gamemode",OK,"GameMode keeps the governor of the toolkit",
            QString("%1 sets desiredgov %2: the energy performance preference of the profile stays while a game runs.")
                .arg(QString::fromStdString(conf.string()),GAMEMODE_GOVERNOR),{},fixes);
        return;
    }

    QString detail = "While a game runs GameMode sets the governor performance (desiredgov, its default), the energy performance "
                     "preference is then performance too; after it GameMode sets its defaultgov back, not the preference: they "
                     "replace the settings of the profiles of the toolkit, a profile which keeps its settings is left.";

    if(!set.isEmpty())
    {
        detail.append('\n').append(set.join('\n'));
    }

    add(config,"gamemode",WARNING,"GameMode switches the governor to performance while a game runs",detail,
        fixes.contains("gamemode") ? QString("Let GameMode keep the governor: the fix writes %1 with the governor %2.").arg(QString::fromStdString(conf.string()),GAMEMODE_GOVERNOR)
                                   : QString("Set desiredgov and defaultgov in [general] of %1 (and of ~/.config/gamemode.ini) to the governor of your "
                                             "profile (%2 with the energy performance preference).").arg(QString::fromStdString(conf.string()),GAMEMODE_GOVERNOR),
        fixes);
}

void SysFsDataProviderPowerConfig::checkOthers(legion::messages::PowerConfig& config,const SysFsDriverPowerConfig::Config& system,const Fixes& fixes)
{
    for(const Other& other : OTHERS)
    {
        QStringList found;     // the units found: "legiond: running", "legiond-cpuset.timer: enabled"

        for(const auto& [unit,service] : foundUnits(other,system))
        {
            found << QString("%1: %2").arg(unit->name,service.m_running ? "running" : "enabled");
        }

        if(!found.isEmpty())
        {
            add(config,other.id,other.state,other.title,QString(other.detail).append('\n').append(found.join('\n')),other.advice,fixes);
        }
    }
}

}
