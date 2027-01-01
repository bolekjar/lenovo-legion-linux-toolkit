// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "DataProviderProfiles.h"
#include "DaemonSettingsManager.h"
#include "DataProviderManager.h"
#include "DataProviderAutomation.h"

#include "../LenovoLegion-PrepareBuild/Profiles.pb.h"
#include "../LenovoLegion-PrepareBuild/Notification.pb.h"
#include "../Modules/ModuleDataProviderAdapter.h"

#include <Core/LoggerHolder.h>

#include <algorithm>
#include <initializer_list>
#include <iterator>

namespace LenovoLegionDaemon {

DataProviderProfiles::DataProviderProfiles(DataProviderManager* dataProviderManager) :
    DataProvider(dataProviderManager, dataType),
    m_dataProviderManager(dataProviderManager)
{}

QByteArray DataProviderProfiles::serializeAndGetData()
{
    legion::messages::Profiles profiles;
    QByteArray                 byteArray;

    LOG_T(__PRETTY_FUNCTION__);

    profiles.set_active(DaemonSettingsManager::getInstance().activeProfile().toStdString());

    for(const auto& saved : DaemonSettingsManager::getInstance().profiles())
    {
        auto* profile = profiles.add_profiles();

        profile->set_name(saved.name.toStdString());
        profile->set_description(saved.description.toStdString());
        profile->set_saved_at(saved.savedAt);
        profile->set_power_profile(static_cast<uint32_t>(saved.powerProfile));
        profile->set_keep(saved.keep);

        for(const auto& skipped : DaemonSettingsManager::getInstance().lastSkipped(saved.name))
        {
            profile->add_skipped(skipped.toStdString());
        }

        const auto check = DaemonSettingsManager::getInstance().profileCheck(m_dataProviderManager,saved.name);

        for(const auto& incompatible : check.incompatible)
        {
            profile->add_incompatible(incompatible.toStdString());
        }

        for(const auto& group : check.groups)
        {
            auto* item = profile->add_saved();

            item->set_group(group.group.toStdString());
            item->set_data_type(group.dataType);
            item->set_message(group.message.toStdString());
        }

        for(const auto& group : saved.contents)
        {
            profile->add_contents(group.toStdString());
        }
    }

    byteArray.resize(profiles.ByteSizeLong());
    if(!profiles.SerializeToArray(byteArray.data(), byteArray.size()))
    {
        THROW_EXCEPTION(exception_T, ERROR_CODES::SERIALIZE_ERROR, "Serialize of data message error !");
    }

    return byteArray;
}

QByteArray DataProviderProfiles::deserializeAndSetData(const QByteArray& data)
{
    legion::messages::ProfileCommand command;

    LOG_T(__PRETTY_FUNCTION__);

    if(!command.ParseFromArray(data.data(), data.size()))
    {
        THROW_EXCEPTION(exception_T, DataProvider::ERROR_CODES::INVALID_DATA, "Parse of data message error !");
    }

    const QString name = QString::fromStdString(std::string(command.name()));

    switch(command.action())
    {
    case legion::messages::ProfileCommand::SAVE:
        DaemonSettingsManager::getInstance().saveProfile(m_dataProviderManager,name,QString::fromStdString(std::string(command.description())),
                                                         command.has_keep() ? std::optional<bool>(command.keep()) : std::nullopt);
        notify(legion::messages::Notification::PROFILES_CHANGED);
        break;
    case legion::messages::ProfileCommand::LOAD:
        DaemonSettingsManager::getInstance().loadProfile(m_dataProviderManager,name);
        notify(legion::messages::Notification::PROFILE_LOADED,name);
        break;
    case legion::messages::ProfileCommand::DELETE:
        DaemonSettingsManager::getInstance().deleteProfile(name);

        /*
         * The rules of the automatic switching do not keep a deleted profile
         */
        if(auto* automation = dynamic_cast<DataProviderAutomation*>(&m_dataProviderManager->getDataProvider(DataProviderAutomation::dataType)))
        {
            automation->profileDeleted(name);
        }

        notify(legion::messages::Notification::PROFILES_CHANGED);
        break;
    default:
        THROW_EXCEPTION(exception_T, DataProvider::ERROR_CODES::INVALID_DATA, QString("Unknown profile command ").append(QString::number(command.action())).append(" !").toStdString().c_str());
    }

    return serializeAndGetData();
}

void DataProviderProfiles::init()
{
    /*
     * The clients read the profiles again (the active one in the status bar)
     */
    DaemonSettingsManager::getInstance().setActiveChangedCallback([this] {
        notify(legion::messages::Notification::PROFILE_ACTIVE_CHANGED);
    });
}

void DataProviderProfiles::notify(legion::messages::Notification::Action action,const QString& profile)
{
    legion::messages::Notification notification;

    notification.set_action(action);

    if(!profile.isEmpty())
    {
        notification.set_profile(profile.toStdString());
    }

    QByteArray payload;

    payload.resize(notification.ByteSizeLong());

    if(notification.SerializeToArray(payload.data(),payload.size()))
    {
        emit DataProvider::notification(payload);
    }
}

void DataProviderProfiles::clean()
{
    DaemonSettingsManager::getInstance().setActiveChangedCallback({});
}

namespace {

/*
 * The notifications which change what a saved profile can set now (DaemonSettingsManager::profileCheck): the drivers,
 * the power source, the CPUs and their ranges (turbo, the governor of the EPP, also changed by another program), the
 * voltage offsets, the GPUs. The changes of the values (the power mode, the fans, the keys, the profiles) do not.
 */
constexpr legion::messages::Notification::Action PROFILE_CHECK_CHANGES[] = {
    legion::messages::Notification::LENOVO_DRIVER_ADDED,
    legion::messages::Notification::LENOVO_DRIVER_REMOVED,
    legion::messages::Notification::POWER_ADAPTER_LOW_WATTAGE,
    legion::messages::Notification::CPU_X_LIST_RELOADED,
    legion::messages::Notification::CPU_PSTATE_CHANGED,
    legion::messages::Notification::CPU_AMD_PSTATE_CHANGED,
    legion::messages::Notification::CPU_FREQUENCY_CHANGED,
    legion::messages::Notification::CPU_OFFSET_CHANGED,
    legion::messages::Notification::DGPU_PRESENCE_CHANGED,
    legion::messages::Notification::NVIDIA_GPU_AVAILABLE,
    legion::messages::Notification::DGPU_NOT_BACK_CHANGED,
    legion::messages::Notification::IGPU_FREQUENCY_CHANGED,
};

/*
 * The changes found by the modules (their periodic reads, the events of the kernel: also of another program or of the
 * firmware, e.g. power-profiles-daemon writes the EPP): the data types compared with the active profile, the same as
 * after a change of a client (the active profile cleared when they do not match it)
 */
struct ProfileCompareChange
{
    legion::messages::Notification::Action            action;
    std::initializer_list<legion::messages::DataType> types;
    const char*                                       kept;     // set back by a profile which keeps its settings (the text for
                                                                // the user), nullptr: changed mostly by the firmware (the
                                                                // power limits and the fans of a power mode) or by the
                                                                // exclusive power mode control (the power mode)
};

const ProfileCompareChange PROFILE_COMPARE_CHANGES[] = {
    { legion::messages::Notification::THERMAL_MODE_CHANGE,    { legion::messages::DataType::POWER_PROFILE },                                 nullptr },
    { legion::messages::Notification::CPU_PSTATE_CHANGED,     { legion::messages::DataType::CPU_PSTATE },                                    "the CPU power state (energy performance preference, turbo)" },
    { legion::messages::Notification::CPU_AMD_PSTATE_CHANGED, { legion::messages::DataType::CPU_AMD_PSTATE },                                "the CPU power state (energy performance preference, boost)" },
    { legion::messages::Notification::CPU_FREQUENCY_CHANGED,  { legion::messages::DataType::CPU_FREQUENCY },                                 "the CPU frequency limits" },
    { legion::messages::Notification::CPU_OFFSET_CHANGED,     { legion::messages::DataType::CPU_INTEL_MSR },                                 "the CPU voltage offsets" },
    { legion::messages::Notification::POWER_CONTROL_CHANGED,  { legion::messages::DataType::CPU_POWER, legion::messages::DataType::GPU_POWER }, nullptr },
    { legion::messages::Notification::FAN_CURVE_CHANGED,      { legion::messages::DataType::FAN_CURVE, legion::messages::DataType::FAN_OPTION }, nullptr },
};

}

void DataProviderProfiles::providerNotification(const QByteArray &payload)
{
    legion::messages::Notification notification;

    if(!notification.ParseFromArray(payload.data(),payload.size()))
    {
        return;
    }

    if(std::find(std::begin(PROFILE_CHECK_CHANGES),std::end(PROFILE_CHECK_CHANGES),notification.action()) != std::end(PROFILE_CHECK_CHANGES))
    {
        DaemonSettingsManager::getInstance().invalidateProfileChecks(QString::fromStdString(std::string(legion::messages::Notification::Action_Name(notification.action()))));
    }

    const auto change = std::find_if(std::begin(PROFILE_COMPARE_CHANGES),std::end(PROFILE_COMPARE_CHANGES),
                                     [&notification](const ProfileCompareChange& known) { return known.action == notification.action(); });

    DaemonSettingsManager& settings = DaemonSettingsManager::getInstance();

    /*
     * Not while a profile or the saved settings are applied: the state is written half, the load sets the active
     * profile itself at its end (the periodic reads and the kernel events come also meanwhile)
     */
    if(change == std::end(PROFILE_COMPARE_CHANGES) || settings.applying())
    {
        return;
    }

    // The settings of the active profile not applied at its load ("CPUFrequency: CPU16 ... (CPU is offline)")
    const QStringList skipped = settings.lastSkipped(settings.activeProfile());

    for(const legion::messages::DataType type : change->types)
    {
        try
        {
            auto* module = dynamic_cast<ModuleDataProviderAdapter*>(&m_dataProviderManager->getDataProvider(type));

            if(module == nullptr)
            {
                continue;
            }

            // A module with a setting not applied never matches the profile: not compared (a change of a client is)
            const QString prefix = QString(module->info().name).append(": ");

            if(std::any_of(skipped.begin(),skipped.end(),[&prefix](const QString& setting) { return setting.startsWith(prefix); }))
            {
                LOG_T(QString("Profiles: ").append(module->info().name).append(" not compared with the active profile, settings of it not applied at its load"));
                continue;
            }

            // Not a change of a client: also of another program or of the firmware (logged as info when it leaves)
            settings.moduleChanged(m_dataProviderManager,*module,true,change->kept);
        }
        catch(...)
        {
            // No module of the data type
        }
    }
}

}
