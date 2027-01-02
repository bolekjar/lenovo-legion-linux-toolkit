// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "Settings.h"
#include "DaemonSettingsManager.h"

#include "DataProviderManager.h"
#include "Modules/ModuleDataProviderAdapter.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QMap>
#include <QScopeGuard>

#include "../LenovoLegion-PrepareBuild/CPUOptions.pb.h"
#include "../LenovoLegion-PrepareBuild/MessageRegistry.pb.h"
#include "../LenovoLegion-PrepareBuild/Notification.pb.h"
#include "../LenovoLegion-PrepareBuild/UiOptions.pb.h"

#include <google/protobuf/descriptor.h>
#include <google/protobuf/dynamic_message.h>
#include <google/protobuf/util/message_differencer.h>

#include <algorithm>
#include <optional>

#include <Core/LoggerHolder.h>

namespace LenovoLegionDaemon {

DaemonSettingsManager& DaemonSettingsManager::getInstance()
{
    static DaemonSettingsManager instance;
    return instance;
}

DaemonSettingsManager::DaemonSettingsManager() : m_daemonSettings{}
{
}

void DaemonSettingsManager::loadAllSettings(DataProviderManager* dataProviderManager)
{
    LOG_T("DaemonSettingsManager::loadAllSettings - start");
    
    // Always load daemon settings first
    loadDaemonSettings();

    m_settingsLoaded = true;
    
    // Check if hardware settings should be applied on start
    if (!m_daemonSettings.apply_settings_on_start()) {
        LOG_D("DaemonSettingsManager::loadAllSettings - apply_settings_on_start is disabled, skipping hardware settings load");

        /*
         * Devices without memory (SettingsPolicy::deviceMemory): their saved state is loaded, not applied
         */
        for (auto* module : persistentModules(dataProviderManager)) {
            module->loadState();
        }
        return;
    }
    
    LOG_T("DaemonSettingsManager::loadAllSettings - applying saved hardware settings");

    applyModuleSettings(dataProviderManager,{},"Saved settings");

    LOG_T("DaemonSettingsManager::loadAllSettings - complete");
}

bool DaemonSettingsManager::reportSkipped(const QString &module, const QString &field, const QString &reason)
{
    if (!m_skipped.has_value()) {
        return false;
    }

    m_skipped->append(QString(module).append(": ").append(field).append(" (").append(reason).append(')'));
    return true;
}

QStringList DaemonSettingsManager::collectSkipped(const std::function<void ()> &action)
{
    if (m_skipped.has_value()) {
        action();
        return {};
    }

    m_skipped = QStringList();

    auto reset = qScopeGuard([this] { m_skipped.reset(); });

    // The time of every module in the debug log
    QElapsedTimer total;
    QStringList   times;

    total.start();

    action();

    return *m_skipped;
}

QStringList DaemonSettingsManager::lastSkipped(const QString &name) const
{
    return name == m_lastProfile ? m_lastSkipped : QStringList();
}

void DaemonSettingsManager::applyAfterHardware(DataProviderManager* dataProviderManager,const std::set<ModuleDataProviderAdapter*>& modules)
{
    if (modules.empty()) {
        return;
    }

    invalidateProfileChecks("hardware came after the start");

    if (!m_settingsLoaded) {
        return;
    }

    QStringList names;

    for (auto* module : modules) {
        names.append(module->info().name);
    }

    names.sort();

    if (!m_daemonSettings.apply_settings_on_start()) {
        LOG_D(QString("DaemonSettingsManager::applyAfterHardware - not applied (apply_settings_on_start is disabled): ").append(names.join(", ")));
        return;
    }

    const QString active = activeProfile();
    const QString source = active.isEmpty() ? QString("the saved settings") : QString("profile \"").append(active).append('"');

    LOG_I(QString("Hardware came after the start (%1): %2 applied again").arg(names.join(", "),source));

    applyModuleSettings(dataProviderManager,active.isEmpty() ? QString() : SettingsProfiles::prefix(active),
                        QString("Settings after the hardware came (").append(names.join(", ")).append(')'),&modules);

    /*
     * The clients read the data again (the notifications of the modules came before the settings were applied)
     */
    for (auto* module : modules) {
        legion::messages::Notification notification;

        notification.set_action(legion::messages::Notification::DATA_CHANGED);
        notification.set_data_type(module->m_dataType);

        emit dataProviderManager->providerNotification(QByteArray::fromStdString(notification.SerializeAsString()));
    }
}

QStringList DaemonSettingsManager::applyModuleSettings(DataProviderManager* dataProviderManager,const QString& prefix,const QString& what,
                                                       const std::set<ModuleDataProviderAdapter*>* only)
{
    /*
     * The values the modules can not set now (a CPU offline, no NVIDIA GPU, ...) are expected after a change of the
     * hardware: collected and logged as one summary, not a warning per value
     */
    m_skipped  = QStringList();
    m_applying = true;

    /*
     * The time of every module in the debug log (a profile is applied while the client waits)
     */
    QElapsedTimer total;
    QStringList   times;

    total.start();

    auto summary = qScopeGuard([this,&what,&total,&times] {
        m_applying = false;

        LOG_D(QString("%1: applied in %2 ms (%3)").arg(what).arg(total.elapsed()).arg(times.join(", ")));

        if (!m_skipped->isEmpty()) {
            QMap<QString,int> modules;

            for (const QString& skipped : std::as_const(*m_skipped)) {
                ++modules[skipped.section(':',0,0)];
            }

            QStringList counts;

            for (auto it = modules.cbegin(); it != modules.cend(); ++it) {
                counts.append(QString("%1: %2").arg(it.key()).arg(it.value()));
            }

            LOG_I(QString("%1: %2 settings not applied now (%3), see the debug log").arg(what).arg(m_skipped->size()).arg(counts.join(", ")));
        }

        m_skipped.reset();
    });

    // Load power profile first to check if CUSTOM mode is saved
    legion::messages::PowerProfile savedProfile;
    SettingsLoaderPowerProfiles(prefix).loadPowerProfile(savedProfile);
    bool isCustomProfile = savedProfile.current_value() &&
                          savedProfile.current_value() == legion::messages::PowerProfile_Profiles_POWER_PROFILE_CUSTOM;
    
    if (isCustomProfile) {
        LOG_D("DaemonSettingsManager::loadAllSettings - CUSTOM power profile detected, will load custom settings");
    } else {
        LOG_D("DaemonSettingsManager::loadAllSettings - Non-CUSTOM power profile, will skip custom-only settings");
    }
    
    /*
     * Daemon modules in the order of their settings policy (PowerProfile first),
     * custom only modules (FanCurve, CPUPower, GPUPower) only when CUSTOM power profile is saved
     */
    std::optional<bool> customActive;

    for (auto* module : persistentModules(dataProviderManager)) {

        if (only != nullptr && !only->contains(module)) {
            continue;
        }

        if (module->settingsPolicy().customOnly && !isCustomProfile) {
            LOG_D(QString("DaemonSettingsManager::loadAllSettings - skipping ").append(module->info().name).append(" (not CUSTOM profile)"));
            continue;
        }

        /*
         * The saved CUSTOM mode may not be set (it needs the charger, skipped on the battery): the custom only settings
         * only in the active CUSTOM mode, checked after the power profile was applied (it is the first module)
         */
        if (module->settingsPolicy().customOnly) {

            if (!customActive.has_value()) {
                customActive = activePowerProfile(dataProviderManager) == legion::messages::PowerProfile_Profiles_POWER_PROFILE_CUSTOM;
            }

            if (!*customActive) {
                LOG_D(QString("DaemonSettingsManager::loadAllSettings - skipping ").append(module->info().name).append(" (CUSTOM profile not active, e.g. on the battery)"));
                m_skipped->append(QString(module->info().name).append(": all settings (the Custom mode is not active, it needs the charger)"));
                continue;
            }
        }

        LOG_T(QString("DaemonSettingsManager::loadAllSettings - ").append(module->info().name));

        /*
         * A module which failed (an exception, e.g. a value refused by the firmware) is a part not applied too
         */
        QElapsedTimer timer;

        timer.start();

        if (!module->loadSettings(prefix)) {
            m_skipped->append(QString(module->info().name).append(": settings (").append(module->lastSettingsError()).append(')'));
        }

        times.append(QString("%1 %2 ms").arg(module->info().name).arg(timer.elapsed()));
    }

    return *m_skipped;
}

bool DaemonSettingsManager::acRequired(DataProviderManager* dataProviderManager,int powerProfile)
{
    try {
        const QByteArray data = dataProviderManager->getDataProvider(legion::messages::DataType::POWER_PROFILE).serializeAndGetData();

        legion::messages::PowerProfile profile;

        if (profile.ParseFromArray(data.data(),data.size())) {
            return std::find(profile.ac_required_profiles().begin(),profile.ac_required_profiles().end(),powerProfile) != profile.ac_required_profiles().end();
        }
    } catch (...) {
        LOG_D("DaemonSettingsManager - the power profile can not be read");
    }

    return false;
}

int DaemonSettingsManager::activePowerProfile(DataProviderManager* dataProviderManager)
{
    try {
        const QByteArray data = dataProviderManager->getDataProvider(legion::messages::DataType::POWER_PROFILE).serializeAndGetData();

        legion::messages::PowerProfile profile;

        if (profile.ParseFromArray(data.data(),data.size())) {
            return profile.current_value();
        }
    } catch (...) {
        LOG_D("DaemonSettingsManager - the power profile can not be read");
    }

    return legion::messages::PowerProfile_Profiles_POWER_PROFILE_UNKNOWN;
}

QStringList DaemonSettingsManager::suspectedPrograms(DataProviderManager* dataProviderManager)
{
    QStringList result;

    try {
        const QByteArray data = dataProviderManager->getDataProvider(legion::messages::DataType::POWER_CONFIG).serializeAndGetData();

        legion::messages::PowerConfig config;

        if (config.ParseFromArray(data.data(),data.size())) {
            for (const auto& check : config.checks()) {
                if (check.state() != legion::messages::PowerConfig_State_STATE_OK) {
                    // The id of the check is the program, power-profiles-daemon by its CPU driver
                    result.append(check.id() == "ppd-cpu-driver" ? QString("power-profiles-daemon") : QString::fromStdString(check.id()));
                }
            }
        }
    } catch (...) {
        LOG_D("DaemonSettingsManager - the power configuration can not be read");
    }

    return result;
}

QString DaemonSettingsManager::customOnlyRefused(DataProviderManager* dataProviderManager, ModuleDataProviderAdapter& module)
{
    if (!module.settingsPolicy().customOnly) {
        return {};
    }

    const int mode = activePowerProfile(dataProviderManager);

    if (mode == legion::messages::PowerProfile_Profiles_POWER_PROFILE_CUSTOM || mode == legion::messages::PowerProfile_Profiles_POWER_PROFILE_UNKNOWN) {
        return {};
    }

    const auto* value = legion::messages::PowerProfile::Profiles_descriptor()->FindValueByNumber(mode);
    const QString name = value != nullptr ? QString::fromStdString(std::string(value->name())).remove("POWER_PROFILE_").toLower() : QString::number(mode);

    return QString(module.info().name).append(": set only in the Custom power mode (now ").append(name).append(')');
}

void DaemonSettingsManager::saveAllSettings(DataProviderManager* dataProviderManager)
{
    LOG_D("DaemonSettingsManager::saveAllSettings - start");

    saveDaemonSettings();

    storeModuleSettings(dataProviderManager,{});

    LOG_D("DaemonSettingsManager::saveAllSettings - complete");
}

void DaemonSettingsManager::storeModuleSettings(DataProviderManager* dataProviderManager,const QString& prefix)
{
    for (auto* module : persistentModules(dataProviderManager)) {
        LOG_T(QString("DaemonSettingsManager::saveAllSettings - ").append(module->info().name));
        module->saveSettings(prefix);
    }
}

std::vector<DaemonSettingsManager::Profile> DaemonSettingsManager::profiles()
{
    SettingsProfiles     settings;
    std::vector<Profile> profiles;

    for (const auto& name : settings.names()) {

        /*
         * Internal profiles of the daemon (the state before an application of the automatic switching)
         */
        if (name.startsWith("__")) {
            continue;
        }

        profiles.push_back({ name, settings.description(name), settings.savedAt(name), settings.contents(name), savedPowerProfile(name), settings.keep(name) });
    }

    return profiles;
}

int DaemonSettingsManager::savedPowerProfile(const QString &name)
{
    legion::messages::PowerProfile profile;

    SettingsLoaderPowerProfiles(SettingsProfiles::prefix(name)).loadPowerProfile(profile);

    return profile.current_value();
}

bool DaemonSettingsManager::profileExists(const QString &name)
{
    return SettingsProfiles().exists(name);
}

void DaemonSettingsManager::saveProfile(DataProviderManager* dataProviderManager,const QString& name,const QString& description,std::optional<bool> keep)
{
    checkProfileName(name);

    LOG_D(QString("DaemonSettingsManager::saveProfile - ").append(name));

    /*
     * Overwrite: values of the old profile which are not settable now must not stay in the profile
     */
    {
        SettingsProfiles settings;

        // Not given (D-Bus, an older client): the one of the profile saved before
        const bool keepSettings = keep.value_or(settings.exists(name) && settings.keep(name));

        settings.remove(name);
        settings.setDescription(name,description);
        settings.setKeep(name,keepSettings);
        settings.setSavedAt(name,static_cast<quint64>(QDateTime::currentSecsSinceEpoch()));
    }

    storeModuleSettings(dataProviderManager,SettingsProfiles::prefix(name));

    invalidateProfileCheck(name);

    /*
     * The current settings are the profile now (the internal one remembers the active profile to come back to)
     */
    if (name.startsWith("__")) {
        m_activeBefore[name] = activeProfile();
    } else {
        setActiveProfile(name);
    }

    /*
     * The profile has the current settings now, nothing of the last load is missing in it
     */
    if (name == m_lastProfile) {
        m_lastSkipped.clear();
    }
}

QStringList DaemonSettingsManager::loadProfile(DataProviderManager* dataProviderManager,const QString& name)
{
    checkProfileName(name);

    if (!SettingsProfiles().exists(name)) {
        THROW_EXCEPTION(exception_T,ERROR_CODES::PROFILE_ERROR,QString("Profile ").append(name).append(" does not exist !").toStdString().c_str());
    }

    LOG_D(QString("DaemonSettingsManager::loadProfile - ").append(name));

    const QStringList skipped = applyModuleSettings(dataProviderManager,SettingsProfiles::prefix(name),QString("Profile \"").append(name).append('"'));

    m_lastProfile = name;
    m_lastSkipped = skipped;

    /*
     * The internal profile of the state before an application: the profile active then is active again
     */
    setActiveProfile(name.startsWith("__") ? m_activeBefore[name] : name);

    return skipped;
}

QStringList DaemonSettingsManager::checkProfile(DataProviderManager* dataProviderManager,const QString& name)
{
    if (!SettingsProfiles().exists(name) || m_skipped.has_value()) {
        return {};
    }

    const bool isCustomProfile = savedPowerProfile(name) == legion::messages::PowerProfile_Profiles_POWER_PROFILE_CUSTOM;
    const bool customBlocked   = isCustomProfile && acRequired(dataProviderManager,legion::messages::PowerProfile_Profiles_POWER_PROFILE_CUSTOM);

    m_skipped = QStringList();

    auto reset = qScopeGuard([this] { m_skipped.reset(); });

    // The time of every module in the debug log
    QElapsedTimer total;
    QStringList   times;

    total.start();

    for (auto* module : persistentModules(dataProviderManager)) {

        if (module->settingsPolicy().customOnly && !isCustomProfile) {
            continue;
        }

        /*
         * The load skips the custom only settings when the Custom mode is not set (on the battery)
         */
        if (module->settingsPolicy().customOnly && customBlocked) {
            if (!module->savedSettings(SettingsProfiles::prefix(name)).isEmpty()) {
                m_skipped->append(QString(module->info().name).append(": all settings (the Custom mode is not active, it needs the charger)"));
            }
            continue;
        }

        QElapsedTimer timer;

        timer.start();

        module->checkSettings(SettingsProfiles::prefix(name));

        times.append(QString("%1 %2 ms").arg(module->info().name).arg(timer.elapsed()));
    }

    LOG_D(QString("DaemonSettingsManager::checkProfile - %1: %2 ms (%3)").arg(name).arg(total.elapsed()).arg(times.join(", ")));

    if (!m_skipped->isEmpty()) {
        LOG_D(QString("DaemonSettingsManager::checkProfile - ").append(name).append(": ").append(m_skipped->join("; ")));
    }

    return *m_skipped;
}

std::vector<DaemonSettingsManager::SavedGroup> DaemonSettingsManager::savedGroups(DataProviderManager* dataProviderManager,const QString& name)
{
    std::vector<SavedGroup> groups;

    if (!SettingsProfiles().exists(name)) {
        return groups;
    }

    for (auto* module : persistentModules(dataProviderManager)) {

        const QByteArray message = module->savedSettings(SettingsProfiles::prefix(name));

        if (!message.isEmpty()) {
            groups.push_back({ module->settingsGroup(), module->m_dataType, message });
        }
    }

    return groups;
}

DaemonSettingsManager::ProfileCheck DaemonSettingsManager::profileCheck(DataProviderManager* dataProviderManager,const QString& name)
{
    const bool acRequiredNow = acRequired(dataProviderManager,legion::messages::PowerProfile_Profiles_POWER_PROFILE_CUSTOM);

    if (m_checksAcRequired.has_value() && *m_checksAcRequired != acRequiredNow) {
        invalidateProfileChecks("another power source");
    }

    m_checksAcRequired = acRequiredNow;

    if (const auto it = m_profileChecks.find(name); it != m_profileChecks.end()) {
        return it->second;
    }

    QElapsedTimer timer;

    timer.start();

    ProfileCheck check { checkProfile(dataProviderManager,name), savedGroups(dataProviderManager,name) };

    LOG_D(QString("DaemonSettingsManager - checks of the profile \"%1\" computed in %2 ms").arg(name).arg(timer.elapsed()));

    /*
     * Settings applied now (checkProfile checks nothing then): not kept
     */
    if (m_skipped.has_value()) {
        return check;
    }

    return m_profileChecks.insert_or_assign(name,std::move(check)).first->second;
}

void DaemonSettingsManager::invalidateProfileChecks(const QString& reason)
{
    if (m_profileChecks.empty()) {
        return;
    }

    LOG_D(QString("DaemonSettingsManager - checks of the profiles computed again (").append(reason).append(')'));

    m_profileChecks.clear();
}

void DaemonSettingsManager::invalidateProfileCheck(const QString& name)
{
    m_profileChecks.erase(name);
}

namespace {

/*
 * The data types whose values change what the values of another one can be set to (DaemonSettingsManager::clientSet)
 */
constexpr legion::messages::DataType CLIENT_SETS_CHANGING_CHECKS[] = {
    legion::messages::DataType::CPU_OPTIONS,        // the threads, the governor (EPP)
    legion::messages::DataType::CPU_SMT,            // the threads
    legion::messages::DataType::CPU_PSTATE,         // turbo, the mode: the ranges of the frequencies, EPP
    legion::messages::DataType::CPU_AMD_PSTATE,
    legion::messages::DataType::OTHER_GPU_SWITCH,   // the GPU mode: the NVIDIA GPU
    legion::messages::DataType::GPU_CONFIG,
};

}

void DaemonSettingsManager::clientSet(quint8 dataType)
{
    if (std::find(std::begin(CLIENT_SETS_CHANGING_CHECKS),std::end(CLIENT_SETS_CHANGING_CHECKS),dataType) != std::end(CLIENT_SETS_CHANGING_CHECKS)) {
        invalidateProfileChecks(QString("a set of ").append(QString::fromStdString(std::string(legion::messages::DataType_Name(static_cast<legion::messages::DataType>(dataType))))));
    }
}

QString DaemonSettingsManager::activeProfile() const
{
    if (!m_activeProfile.has_value()) {
        const QString saved = SettingsProfiles().active();

        // const: the cache of the saved value
        const_cast<DaemonSettingsManager*>(this)->m_activeProfile = SettingsProfiles().exists(saved) ? saved : QString();
    }

    return *m_activeProfile;
}

void DaemonSettingsManager::setActiveChangedCallback(std::function<void ()> callback)
{
    m_activeChanged = std::move(callback);
}

void DaemonSettingsManager::setActiveProfile(const QString &name)
{
    if (activeProfile() == name) {
        return;
    }

    LOG_D(QString("DaemonSettingsManager - active profile: ").append(name.isEmpty() ? QString("none") : name));

    m_activeProfile = name;
    SettingsProfiles().setActive(name);

    // The restores of the profile which keeps its settings counted again for another one
    m_keeper.reset();

    if (!name.isEmpty()) {
        m_leftByPowerMode.clear();
    }

    if (m_activeChanged) {
        m_activeChanged();
    }
}

namespace {

/*
 * The settings a profile which keeps its settings sets back (the text for the user): the ones other programs change
 * (power-profiles-daemon, tuned, TLP), not the power limits and the fans (the firmware sets them with the power mode),
 * not the power mode (the exclusive power mode control)
 */
constexpr std::pair<legion::messages::DataType,const char*> KEPT_SETTINGS[] = {
    { legion::messages::DataType::CPU_OPTIONS,    "the CPU governor" },
    { legion::messages::DataType::CPU_PSTATE,     "the CPU power state (energy performance preference, turbo)" },
    { legion::messages::DataType::CPU_AMD_PSTATE, "the CPU power state (energy performance preference, boost)" },
    { legion::messages::DataType::CPU_FREQUENCY,  "the CPU frequency limits" },
    { legion::messages::DataType::CPU_INTEL_MSR,  "the CPU voltage offsets" },
};

const char* keptSettings(quint8 dataType)
{
    for (const auto& [type,what] : KEPT_SETTINGS) {
        if (type == dataType) {
            return what;
        }
    }

    return nullptr;
}

}

void DaemonSettingsManager::moduleChanged(DataProviderManager* dataProviderManager,ModuleDataProviderAdapter& module,bool outside)
{
    const QString active = activeProfile();

    if (active.isEmpty() || !module.settingsPolicy().persistent || module.m_dataType == legion::messages::DataType::POWER_STATISTICS) {
        return;
    }

    const std::optional<QString> differences = profileDifferences(module,active);

    if (!differences.has_value() || differences->isEmpty()) {
        return;
    }

    /*
     * A profile which keeps its settings: all its kept settings set back (the same way as a load of the profile, in its
     * order: the governor and the turbo before the frequency limits), the profile stays when they match it then
     */
    const char* kept = keptSettings(module.m_dataType);

    // The probable writers of a change outside (not of the power mode: its writer is known)
    const QStringList programs = outside && module.m_dataType != legion::messages::DataType::POWER_PROFILE ? suspectedPrograms(dataProviderManager) : QStringList();
    const QString     probably = programs.isEmpty() ? QString() : QString(", probably by ").append(programs.join(", "));

    if (outside && kept != nullptr && !active.startsWith("__") && SettingsProfiles().keep(active)) {
        const QString name = module.info().name;

        if (!m_keeper.mayRestore("kept settings")) {
            LOG_W(QString("Profile ").append(active).append(": ").append(name).append(" keeps being changed outside of the application (")
                  .append(*differences).append(probably).append("), its settings are not kept any more"));
            notifyKeep(dataProviderManager,legion::messages::Notification::PROFILE_NOT_KEPT,active,kept,programs);
        } else {
            // Without the modules with a setting not applied at the load (a CPU offline): they never match the profile
            const QStringList                    skipped = lastSkipped(active);
            std::set<ModuleDataProviderAdapter*> group;

            for (auto* candidate : persistentModules(dataProviderManager)) {
                const QString prefix = QString(candidate->info().name).append(": ");

                if (keptSettings(candidate->m_dataType) != nullptr &&
                    std::none_of(skipped.begin(),skipped.end(),[&prefix](const QString& setting) { return setting.startsWith(prefix); })) {
                    group.insert(candidate);
                }
            }

            applyModuleSettings(dataProviderManager,SettingsProfiles::prefix(active),QString("Profile \"").append(active).append("\": restore of its kept settings"),&group);

            QStringList notMatching;

            for (auto* member : group) {
                if (const auto after = profileDifferences(*member,active); after.has_value() && !after->isEmpty()) {
                    notMatching.append(QString(member->info().name).append(" (").append(*after).append(')'));
                }
            }

            if (notMatching.isEmpty()) {
                LOG_I(QString("Profile ").append(active).append(": ").append(name).append(" changed outside of the application, restored (")
                      .append(*differences).append(probably).append(')'));

                if (m_keeper.firstRestore(name)) {
                    notifyKeep(dataProviderManager,legion::messages::Notification::PROFILE_SETTINGS_RESTORED,active,kept,programs);
                }
                return;
            }

            LOG_W(QString("Profile ").append(active).append(": ").append(name).append(" changed outside of the application can not be set back: ")
                  .append(notMatching.join(", ")).append(probably));
        }
    }

    if (outside) {
        LOG_I(QString("Active profile ").append(active).append(" left: ").append(module.info().name)
              .append(" changed outside of the application (").append(*differences).append(probably).append(')'));
    } else {
        LOG_D(QString("DaemonSettingsManager - ").append(module.info().name).append(" does not match the active profile ").append(active)
              .append(": ").append(*differences));
    }

    if (module.m_dataType == legion::messages::DataType::POWER_PROFILE && !active.startsWith("__")) {
        m_leftByPowerMode = active;
        m_leftAt          = std::chrono::steady_clock::now();
    }

    setActiveProfile({});
}

std::optional<QString> DaemonSettingsManager::profileDifferences(ModuleDataProviderAdapter& module,const QString& profileName)
{
    const QByteArray saved = module.savedSettings(SettingsProfiles::prefix(profileName));

    if (saved.isEmpty()) {
        return std::nullopt;
    }

    /*
     * The message of the data type (legion.ui.message), only the fields of the profile are compared (PARTIAL), the
     * collection of the statistics is a preference, not a setting of the hardware
     */
    const google::protobuf::EnumValueDescriptor* type = legion::messages::DataType_descriptor()->FindValueByNumber(module.m_dataType);
    const google::protobuf::Descriptor*          descriptor = type != nullptr ? google::protobuf::DescriptorPool::generated_pool()->FindMessageTypeByName(type->options().GetExtension(legion::ui::message)) : nullptr;

    if (descriptor == nullptr) {
        return std::nullopt;
    }

    const google::protobuf::Message*         prototype = google::protobuf::MessageFactory::generated_factory()->GetPrototype(descriptor);
    std::unique_ptr<google::protobuf::Message> profile(prototype->New());
    std::unique_ptr<google::protobuf::Message> current(prototype->New());

    try {
        const QByteArray state = module.serializeAndGetData();

        if (!profile->ParseFromArray(saved.data(),saved.size()) || !current->ParseFromArray(state.data(),state.size())) {
            return std::nullopt;
        }
    } catch (...) {
        return std::nullopt;
    }

    google::protobuf::util::MessageDifferencer differencer;

    differencer.set_scope(google::protobuf::util::MessageDifferencer::PARTIAL);

    if (const auto* statistics = descriptor->FindFieldByName("statistics_enabled")) {
        differencer.IgnoreField(statistics);
    }

    std::string differences;

    differencer.ReportDifferencesToString(&differences);

    if (differencer.Compare(*profile,*current)) {
        return QString();
    }

    // Not empty also when the differencer told nothing
    const QString text = QString::fromStdString(differences).simplified().left(300);

    return text.isEmpty() ? QString("differs") : text;
}

void DaemonSettingsManager::notifyKeep(DataProviderManager* dataProviderManager,int action,const QString& profile,const char* kept,const QStringList& programs)
{
    if (dataProviderManager == nullptr) {
        return;
    }

    legion::messages::Notification notification;

    notification.set_action(static_cast<legion::messages::Notification_Action>(action));
    notification.set_profile(profile.toStdString());
    notification.set_reason(kept);

    for (const QString& program : programs) {
        notification.add_programs(program.toStdString());
    }

    emit dataProviderManager->providerNotification(QByteArray::fromStdString(notification.SerializeAsString()));
}

QString DaemonSettingsManager::profileLeftByPowerMode(std::chrono::milliseconds within) const
{
    if (m_leftByPowerMode.isEmpty() || std::chrono::steady_clock::now() - m_leftAt > within) {
        return {};
    }

    return m_leftByPowerMode;
}

void DaemonSettingsManager::deleteProfile(const QString& name)
{
    checkProfileName(name);

    LOG_D(QString("DaemonSettingsManager::deleteProfile - ").append(name));

    SettingsProfiles().remove(name);

    invalidateProfileCheck(name);

    if (name == m_lastProfile) {
        m_lastProfile.clear();
        m_lastSkipped.clear();
    }

    if (name == m_leftByPowerMode) {
        m_leftByPowerMode.clear();
    }

    if (name == activeProfile()) {
        setActiveProfile({});
    }
}

void DaemonSettingsManager::checkProfileName(const QString& name)
{
    /*
     * Name is a settings group, slash and backslash would create nested groups
     */
    if (name.trimmed().isEmpty() || name != name.trimmed() || name.size() > MAX_PROFILE_NAME_LENGTH || name.contains('/') || name.contains('\\')) {
        THROW_EXCEPTION(exception_T,ERROR_CODES::PROFILE_ERROR,QString("Invalid profile name \"").append(name).append("\" !").toStdString().c_str());
    }
}

std::vector<ModuleDataProviderAdapter*> DaemonSettingsManager::persistentModules(DataProviderManager* dataProviderManager)
{
    std::vector<ModuleDataProviderAdapter*> modules;

    dataProviderManager->forEachDataProviderDo([&modules](DataProvider& provider) {
        auto* module = dynamic_cast<ModuleDataProviderAdapter*>(&provider);

        if (module != nullptr && module->settingsPolicy().persistent) {
            modules.push_back(module);
        }
    });

    std::stable_sort(modules.begin(),modules.end(),[](const ModuleDataProviderAdapter* a,const ModuleDataProviderAdapter* b) {
        return a->settingsPolicy().order < b->settingsPolicy().order;
    });

    return modules;
}

void DaemonSettingsManager::saveAllSettingsOnExit(DataProviderManager *dataProviderManager)
{
    LOG_T("DaemonSettingsManager::saveAllSettingsOnExit - start");

    if (!shouldSaveOnExit()) {
        LOG_D("DaemonSettingsManager::saveAllSettingsOnExit - save disabled by user settings");
        return;
    }

    saveAllSettings(dataProviderManager);

    LOG_T("DaemonSettingsManager::saveAllSettingsOnExit - complete");
}

void DaemonSettingsManager::loadDaemonSettings()
{
    LOG_T("DaemonSettingsManager::loadDaemonSettings");
    SettingsLoaderDaemonSettings loader;
    loader.loadDaemonSettings(m_daemonSettings);
    
    // Apply debug and trace logging levels immediately after loading
    bj::framework::Logger::SEVERITY_BITSET severity;
    
    // Always include base levels
    severity = bj::framework::Logger::SEVERITY_BITSET()
             .set(bj::framework::Logger::ERROR)
             .set(bj::framework::Logger::WARNING)
             .set(bj::framework::Logger::INFO);
    
    // Add debug if enabled
    if(m_daemonSettings.debug_logging())
    {
        LOG_D("Debug logging enabled from settings");
        severity.set(bj::framework::Logger::DEBUG);
    }
    
    // Add trace if enabled
    if(m_daemonSettings.trace_logging())
    {
        LOG_D("Trace logging enabled from settings");
        severity.set(bj::framework::Logger::TRACE);
    }
    
    LoggerHolder::getInstance().setSeverity(severity);
}

void DaemonSettingsManager::saveDaemonSettings()
{
    LOG_D("DaemonSettingsManager::saveDaemonSettings");
    SettingsSaverDaemonSettings saver;
    saver.saveDaemonSettings(m_daemonSettings);
}

const legion::messages::DaemonSettings& DaemonSettingsManager::getDaemonSettings() const
{
    return m_daemonSettings;
}

void DaemonSettingsManager::setDaemonSettings(const legion::messages::DaemonSettings& settings)
{
    m_daemonSettings = settings;
}

bool DaemonSettingsManager::shouldSaveOnExit() const
{
    return m_daemonSettings.save_settings_on_exit();
}

}
