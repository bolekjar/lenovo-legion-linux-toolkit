// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <Core/ExceptionBuilder.h>

#include "../LenovoLegion-PrepareBuild/DaemonSettings.pb.h"
#include "ProfileKeeper.h"

#include <QString>
#include <QStringList>

#include <set>

#include <chrono>
#include <functional>
#include <optional>
#include <utility>
#include <vector>
#include <optional>
#include <map>

namespace LenovoLegionDaemon {

class DataProviderManager;
class ModuleDataProviderAdapter;

class DaemonSettingsManager
{
public:
    DEFINE_EXCEPTION(DaemonSettingsManager);

    enum ERROR_CODES : int {
        LOAD_ERROR      = -1,
        SAVE_ERROR      = -2,
        PROFILE_ERROR   = -3
    };

    static constexpr qsizetype MAX_PROFILE_NAME_LENGTH = 64;

    // Singleton instance access
    static DaemonSettingsManager& getInstance();

    // Delete copy constructor and assignment operator
    DaemonSettingsManager(const DaemonSettingsManager&) = delete;
    DaemonSettingsManager& operator=(const DaemonSettingsManager&) = delete;

    // Load all settings from storage
    void loadAllSettings(DataProviderManager* dataProviderManager);

    /*
     * Drivers of the modules came after the start (a kernel module or a device registered later): their settings applied
     * again when the saved settings are applied at the start, of the active profile, otherwise the saved ones; the
     * clients read the data types again (DATA_CHANGED). Nothing before loadAllSettings (it applies them).
     */
    void applyAfterHardware(DataProviderManager* dataProviderManager,const std::set<ModuleDataProviderAdapter*>& modules);

    // Settings are applied now (saved settings, a profile): a driver coming meanwhile gets them already
    bool applying() const { return m_applying; }

    // Save all settings to storage
    void saveAllSettings(DataProviderManager* dataProviderManager);
    void saveAllSettingsOnExit(DataProviderManager* dataProviderManager);

    /*
     * Daemon modules with persistent settings, sorted by their settings order
     */
    static std::vector<ModuleDataProviderAdapter*> persistentModules(DataProviderManager* dataProviderManager);

    /*
     * Saved profiles (name, description, time of the save, groups of the modules), a profile is the same as the saved settings of the modules in its own groups
     */
    struct Profile
    {
        QString     name;
        QString     description;
        quint64     savedAt = 0;    // Unix time (s), 0 = unknown
        QStringList contents;       // settings groups of the modules
        int         powerProfile = 0;   // saved power profile (PowerProfile.Profiles), 0 = none
        bool        keep = false;       // keep its settings (Profiles.Profile.keep)
    };

    std::vector<Profile> profiles();

    bool profileExists(const QString& name);

    /*
     * Power profile set now (PowerProfile.Profiles), UNKNOWN when it can not be read
     */
    static int activePowerProfile(DataProviderManager* dataProviderManager);

    /*
     * The power profile (PowerProfile.Profiles) needs the charger now (on the battery: PowerProfile.ac_required_profiles)
     */
    static bool acRequired(DataProviderManager* dataProviderManager,int powerProfile);

    /*
     * Saved power profile of a profile (PowerProfile.Profiles), UNKNOWN without it
     */
    static int savedPowerProfile(const QString& name);
    // keep: keep its settings (Profiles.Profile.keep), not given: the one of the profile saved before (false for a new one)
    void saveProfile(DataProviderManager* dataProviderManager,const QString& name,const QString& description,std::optional<bool> keep = std::nullopt);
    /*
     * The settings of the profile not applied (not settable now: "CPUFrequency: CPU16 scaling_max_freq (CPU is
     * offline)"), kept for lastSkipped() until another profile is loaded
     */
    QStringList loadProfile(DataProviderManager* dataProviderManager,const QString& name);

    /*
     * The settings not applied at the load of the profile when it is the last loaded one (another load replaces them:
     * they depend on the moment of the load, e.g. the charger), otherwise empty
     */
    QStringList lastSkipped(const QString& name) const;

    /*
     * The settings of the profile which can not be set now, checked without applying them, the same as its load would
     * report them: the custom only modules only in a profile with the Custom mode, all their settings when the Custom
     * mode needs the charger (on the battery); the conditions which the profile changes itself are not checked
     */
    QStringList checkProfile(DataProviderManager* dataProviderManager,const QString& name);

    /*
     * The settings of the profile as the messages of the modules (shown to the user)
     */
    struct SavedGroup
    {
        QString    group;       // settings group of the module (Profile::contents)
        quint8     dataType;
        QByteArray message;
    };

    std::vector<SavedGroup> savedGroups(DataProviderManager* dataProviderManager,const QString& name);

    /*
     * The checks of a saved profile for the clients (checkProfile: what its load would not set now, savedGroups: its
     * saved values), computed when read and kept until something they depend on changes (invalidateProfileCheck: the
     * profile saved or deleted; invalidateProfileChecks: hardware came, clientSet, the notifications of
     * DataProviderProfiles). They are computed with the full power adapter state (acRequired of the Custom mode):
     * another state computes them again, the level of the battery does not. The load of a profile does not use them
     * (lastSkipped).
     */
    struct ProfileCheck
    {
        QStringList             incompatible;
        std::vector<SavedGroup> groups;
    };

    ProfileCheck profileCheck(DataProviderManager* dataProviderManager,const QString& name);
    void         invalidateProfileChecks(const QString& reason);
    void         invalidateProfileCheck(const QString& name);   // only this profile (saved, deleted)

    /*
     * A client set a data type (socket, D-Bus): the checks are dropped when its values change what the values of
     * another data type can be set to (CLIENT_SETS_CHANGING_CHECKS: the governor and the EPP, SMT and the CPUs, the GPU
     * mode and the NVIDIA GPU), not after the limits, the fans, the lights, ...
     */
    void         clientSet(quint8 dataType);

    /*
     * A module skipped a value of a request (IModuleHost::reportSkipped): collected while the saved settings or a profile
     * are applied (true), otherwise false
     */
    bool reportSkipped(const QString& module,const QString& field,const QString& reason);

    /*
     * The values a module skipped while the action ran (e.g. a set request of D-Bus: out of the range, not supported
     * now), "Module: field (reason)"; inside a load of the settings or a profile they belong to it (empty here)
     */
    QStringList collectSkipped(const std::function<void ()>& action);

    /*
     * The active profile: the profile loaded (or saved) last while the settings still match it, empty = none. A change
     * by a client or by the hardware (Fn+Q) which does not match it clears it (moduleChanged), the callback tells it
     * (notification PROFILE_ACTIVE_CHANGED).
     */
    QString activeProfile() const;
    void    setActiveChangedCallback(std::function<void()> callback);

    /*
     * The module was changed: the active profile is cleared when its saved settings of the module (only the fields of
     * the profile) differ from the current state. outside: not by a client (a change the module found, e.g. of another
     * program): the clear is logged as info with the differences and the suspected programs (the diagnostics tell why
     * the profile was left).
     * A profile with keep sets its kept settings (KEPT_SETTINGS) back when one of them was changed outside: all of them
     * in the order of the load (the governor and the turbo before the frequency limits, which the kernel limits by
     * them), at most ProfileKeeper::MAX_RESTORES times within its WINDOW (PROFILE_SETTINGS_RESTORED the first time of
     * the module); it is left when they can not be set back or are changed again and again (PROFILE_NOT_KEPT)
     */
    void moduleChanged(DataProviderManager* dataProviderManager,ModuleDataProviderAdapter& module,bool outside = false);

    /*
     * The differences of the state of the module from the profile (only the fields of the profile), empty: it matches,
     * nothing: not compared (no settings of the module in the profile, the state not readable)
     */
    std::optional<QString> profileDifferences(ModuleDataProviderAdapter& module,const QString& profileName);

    /*
     * The active profile cleared by a change of the power mode (moduleChanged of the power profile module) at most
     * within ago, empty otherwise (none, another profile active since then, deleted): offered again when another
     * program set the power mode (POWER_MODE_CHANGED_EXTERNALLY is told EXTERNAL_SETTLE after the change)
     */
    QString profileLeftByPowerMode(std::chrono::milliseconds within) const;

    /*
     * A request of a client (the GUI, D-Bus) to a module of the Custom mode only (SettingsPolicy::customOnly: the power
     * limits, the fan curve) while another power mode is set: why it is refused, empty when it may be set (also when
     * the power mode is not known)
     */
    static QString customOnlyRefused(DataProviderManager* dataProviderManager,ModuleDataProviderAdapter& module);

    /*
     * The programs found by the check of the power configuration (POWER_CONFIG, not OK) which change the settings of
     * the toolkit: the probable writers of a change outside of the application (which process wrote a file of sysfs is
     * not known), empty without them
     */
    static QStringList suspectedPrograms(DataProviderManager* dataProviderManager);
    void deleteProfile(const QString& name);

    // Load individual setting types
    void loadDaemonSettings();

    // Save individual setting types
    void saveDaemonSettings();

    // Access daemon settings
    const legion::messages::DaemonSettings& getDaemonSettings() const;
    void setDaemonSettings(const legion::messages::DaemonSettings& settings);

    // Check if settings should be saved on exit
    bool shouldSaveOnExit() const;

private:

    // PROFILE_SETTINGS_RESTORED / PROFILE_NOT_KEPT (Notification.Action) of the profile, kept: what (reason), the suspected programs
    void notifyKeep(DataProviderManager* dataProviderManager,int action,const QString& profile,const char* kept,const QStringList& programs);
    DaemonSettingsManager();

    /*
     * Settings of the modules in the order of their policy, prefix selects the saved settings (empty) or a profile
     */
    /*
     * The skipped settings are collected and logged as one summary (what: "Saved settings", "Profile \"Gaming\"")
     */
    // only: the modules applied (all without it)
    QStringList applyModuleSettings(DataProviderManager* dataProviderManager,const QString& prefix,const QString& what,
                                    const std::set<ModuleDataProviderAdapter*>* only = nullptr);
    void storeModuleSettings(DataProviderManager* dataProviderManager,const QString& prefix);

    static void checkProfileName(const QString& name);
    ~DaemonSettingsManager() = default;

    legion::messages::DaemonSettings m_daemonSettings;

    void setActiveProfile(const QString& name);

    std::optional<QStringList>       m_skipped;        // collected while settings are applied or checked
    bool                             m_settingsLoaded = false;   // loadAllSettings done
    bool                             m_applying       = false;   // applyModuleSettings runs
    std::optional<QString>           m_activeProfile;  // read from the settings at the first use
    std::map<QString,QString>        m_activeBefore;   // internal profile (the state before an application) -> the active
                                                       // profile when it was saved
    std::function<void()>            m_activeChanged;
    QString                          m_lastProfile;    // the last loaded profile
    ProfileKeeper                    m_keeper;         // the restores of the active profile which keeps its settings
    QString                          m_leftByPowerMode;   // the active profile cleared by a change of the power mode
    std::chrono::steady_clock::time_point m_leftAt;     // when
    QStringList                      m_lastSkipped;    // its settings not applied
    std::map<QString,ProfileCheck>   m_profileChecks;  // profileCheck by the name of the profile
    std::optional<bool>              m_checksAcRequired;   // acRequired of the Custom mode when they were computed
};

}
