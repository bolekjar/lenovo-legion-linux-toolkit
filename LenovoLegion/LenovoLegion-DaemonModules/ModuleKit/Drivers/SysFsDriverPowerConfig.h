// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2027
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "../SysFsDriver.h"

#include <QString>
#include <QStringList>

#include <optional>
#include <string>
#include <vector>

namespace LenovoLegionDaemon::Kit {

/*
 * Configuration of the system for the power settings of the CPU, read for the check of the configuration
 * (POWER_CONFIG): the other programs which change what the toolkit sets (power-profiles-daemon with its CPU driver, tuned,
 * TLP and its configuration, thermald, throttled, ...) and the scaling driver of the CPU. Only facts, the evaluation is the data provider's. The files are
 * read at every request (a program installed, started or configured while the daemon runs).
 */
class SysFsDriverPowerConfig : public SysFsDriver
{
public:

    /*
     * A service of systemd and its process
     */
    struct Service {
        bool        m_installed = false;   // the unit file exists
        bool        m_enabled   = false;   // linked to a target (systemctl enable)
        bool        m_running   = false;   // its process runs
        QStringList m_arguments;           // of the running process (without the program)
    };

    /*
     * A change of the system made by a fix of the toolkit, in its record (CHANGES, one "<action> <unit>" per line, read
     * by lenovo-legion-cleanup.sh at the removal of the toolkit)
     */
    struct Change {
        std::string action;    // DISABLED, STOPPED, MASKED
        std::string unit;      // with its suffix (auto-cpufreq.service)

        bool operator==(const Change&) const = default;
    };

    static constexpr const char* DISABLED = "disabled";   // was enabled: disabled and stopped (undo: enabled and started)
    static constexpr const char* STOPPED  = "stopped";    // ran, not enabled: stopped (undo: started)
    static constexpr const char* MASKED   = "masked";     // started by D-Bus: masked and stopped (undo: unmasked)

    // The unit of a service name (without a suffix: .service)
    static std::string unitName(const std::string& name);

    /*
     * A profile of tuned (tuned.conf): the profiles it includes and its instances of the plugins (name, plugin type:
     * type= or the name of the section)
     */
    struct TunedProfile {
        std::filesystem::path                    file;
        QStringList                              includes;
        std::vector<std::pair<QString,QString>>  instances;
    };

    class Config {
    public:
        explicit Config(const SysFsDriver::DescriptorType& descriptor);

        /*
         * The service (name without .service, another unit with its suffix, e.g. legiond-cpuset.timer) and its
         * process: the name of the program in its command line (the file of the program or of the script of an
         * interpreter, e.g. /usr/sbin/tuned run by python3), no process without the program
         */
        Service service(const std::string& name,const std::string& program) const;

        /*
         * The scaling driver of the CPU which takes the energy performance preference: "intel_pstate" or
         * "amd_pstate" in their active mode, empty otherwise
         */
        std::string eppDriver() const;

        // The program of ExecStart of the unit file of the service (e.g. /usr/lib/power-profiles-daemon), empty without it
        std::string execStart(const std::string& name) const;

        /*
         * The drop-in of the toolkit of the service (/etc/systemd/system/<name>.service.d/DROP_IN) and its lines,
         * empty without it
         */
        std::filesystem::path dropIn(const std::string& name) const;
        QStringList           dropInLines(const std::string& name) const;

        /*
         * The drop-in of the toolkit of TLP (/etc/tlp.d/DROP_IN, it need not exist), empty without /etc/tlp.d (TLP
         * before 1.3), and the files of TLP read after it (their settings take precedence): the drop-ins sorted after
         * it, /etc/tlp.conf last
         */
        std::filesystem::path              tlpDropIn() const;
        std::vector<std::filesystem::path> tlpAfterDropIn() const;

        /*
         * tuned: a profile by its name (the custom ones of /etc/tuned first, /etc/tuned/profiles and /etc/tuned/<name>
         * of the older versions, then /usr/lib/tuned), nothing without it; the directory of the custom profiles of the
         * installed version (/etc/tuned/profiles when the profiles of tuned are in /usr/lib/tuned/profiles), empty
         * without tuned; the active profiles (/etc/tuned/active_profile, separated by spaces); its ppd.conf (tuned-ppd)
         */
        std::optional<TunedProfile> tunedProfile(const QString& name) const;
        std::filesystem::path       tunedCustomProfiles() const;
        QStringList                 tunedActive() const;
        std::filesystem::path       tunedPpdConf() const;

        // The tuned profiles of the toolkit (their directories: TUNED_PREFIX, the file with its MARKER)
        std::vector<std::filesystem::path> tunedOwnProfiles() const;

        /*
         * The tuned profiles of ppd.conf (the values of its sections [profiles] and [battery]), and its lines with them
         * with (prefixed) or without TUNED_PREFIX (the values prefixed once, the other lines kept)
         */
        static QStringList ppdProfiles(const QStringList& lines);
        static QStringList ppdWithPrefix(const QStringList& lines,bool prefixed);

        /*
         * GameMode: installed (gamemoded), its configuration of the system (/etc/gamemode.ini, it need not exist) and
         * the ones of the users (~/.config/gamemode.ini in /home, they take precedence)
         */
        bool                               gameModeInstalled() const;
        std::filesystem::path              gameModeConf() const;
        std::vector<std::filesystem::path> gameModeUserConfs() const;

        // The lines of a file, a file of the toolkit (its MARKER)
        static QStringList lines(const std::filesystem::path& path);
        static bool        ownFile(const std::filesystem::path& path);

        /*
         * Fixes (as root), false with the error: a file of the toolkit written (readable by all as every configuration,
         * its directory created) or removed, the drop-in of the toolkit of a service written or removed (the units
         * read again by systemd), a program run (systemctl, tlp)
         */
        bool writeFile(const std::filesystem::path& path,const QStringList& lines,QString& error) const;
        bool removeFile(const std::filesystem::path& path,QString& error) const;
        bool writeDropIn(const std::string& name,const QStringList& lines,QString& error) const;
        bool removeDropIn(const std::string& name,QString& error) const;
        bool run(const QString& program,const QStringList& arguments,QString& error) const;
        bool systemctl(const QStringList& arguments,QString& error) const { return run("systemctl",arguments,error); }

        // The unit masked (linked to /dev/null in /etc/systemd/system)
        bool masked(const std::string& unit) const;

        /*
         * The record of the changes: read (the lines it does not know skipped), a change added once, removed (the
         * record rewritten without it), false with the error
         */
        std::vector<Change> changes() const;
        bool                record(const Change& change,QString& error) const;
        bool                forget(const Change& change,QString& error) const;

    private:

        const std::filesystem::path              m_proc;         // /proc
        const std::filesystem::path              m_cpu;          // /sys/devices/system/cpu
        const std::filesystem::path              m_systemdEtc;   // /etc/systemd/system (the services enabled, the drop-ins)
        const std::vector<std::filesystem::path> m_systemdUnits; // the unit directories of systemd, /etc first
        const std::filesystem::path              m_changes;      // the record of the changes (CHANGES)
        const std::filesystem::path              m_tlpConf;      // /etc/tlp.conf
        const std::filesystem::path              m_tlpDropIns;   // /etc/tlp.d
        const std::filesystem::path              m_tunedEtc;     // /etc/tuned
        const std::filesystem::path              m_tunedLib;     // /usr/lib/tuned
        const std::filesystem::path              m_gameModed;    // /usr/bin/gamemoded
        const std::filesystem::path              m_gameModeConf; // /etc/gamemode.ini
        const std::filesystem::path              m_home;         // /home

        bool writeChanges(const std::vector<Change>& changes,QString& error) const;
    };

    using View = Config;

    explicit SysFsDriverPowerConfig();
    ~SysFsDriverPowerConfig() override = default;

    void init() override;

    /*
     * Only /proc and the CPU: the files of the other programs (tuned, TLP, GameMode, the record of the changes) need not
     * exist, the checks tell what they find
     */
    QSet<QString> requiredKeys() const override { return { "proc", "cpu" }; }

    static constexpr const char* DRIVER_NAME = "__system_power_config__";

    // The file of the drop-in of the toolkit in <name>.service.d, /etc/tlp.d
    static constexpr const char* DROP_IN = "90-lenovo-legion.conf";

    // The tuned profiles of the toolkit: the name of the profile they include with it (lenovo-legion-balanced)
    static constexpr const char* TUNED_PREFIX = "lenovo-legion-";

    // Every file of the toolkit has it (lenovo-legion-cleanup.sh removes only them)
    static constexpr const char* MARKER = "Lenovo Legion Linux Toolkit";

    // The record of the changes of the system (the data directory of the daemon, lenovo-legion-cleanup.sh reads it)
    static constexpr const char* CHANGES = "/var/lib/lenovo-legion/system-changes";
};

}
