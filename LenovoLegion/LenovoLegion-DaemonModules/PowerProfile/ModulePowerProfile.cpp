// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDataProviderPowerProfile.h"

#include <ModuleEntry.h>
#include <ProviderModule.h>

#include <Drivers/SysFsDriverLegionEvents.h>
#include <Drivers/SysFsDriverLegionGameZone.h>
#include <Drivers/SysFsDriverLegionOther.h>
#include <Drivers/SysFsDriverPowerSuplyBattery0.h>
#include <Drivers/SysFsDriverPowerProfilesDaemon.h>

#include <KitLog.h>

#include <QSet>

#include <PowerProfile.pb.h>

#include <ctime>
#include <unistd.h>

namespace LenovoLegionDaemon::Kit {

/*
 * Power profile (thermal mode, Legion WMI gamezone/other). Owns notification THERMAL_MODE_CHANGE
 * (Legion WMI event, e.g. Fn+Q), its settings are restored first.
 *
 * power-profiles-daemon sets the power mode of the firmware to its last profile at its start, which is after the daemon
 * (the daemon is before the display manager, power-profiles-daemon after multi-user.target): when it is enabled and does
 * not run yet at the start of the daemon, its start is awaited (PPD_WAIT, checked every PPD_CHECK) and the power mode set
 * by the daemon written again PPD_SETTLE later. A change by the keys (Fn+Q) before it is kept.
 *
 * The source of every change: the firmware reports every change by its thermal mode event (0xE7, also the writes of the
 * daemon), the kernel module records the process of the last write (smart_fan/last_writer, recorded before the event can
 * be read). A write not used yet, of the current mode, at most WRITER_WINDOW old is the source: the daemon or another
 * program (its name), otherwise the keys (Fn+Q) or the firmware (the power adapter). THERMAL_MODE_CHANGE carries the
 * source (an older kernel module: unknown).
 *
 * A power mode set by another program (power-profiles-daemon for a desktop, tuned) is told to the user
 * (POWER_MODE_CHANGED_EXTERNALLY with its name, the agent offers the previous mode again), it is not changed back. The
 * changes by other programs are told once EXTERNAL_SETTLE after the last one (tuned puts 'balanced' back before it sets
 * the new profile, the profile left is found by the time of the change): not when the mode is the one before them, not
 * when the daemon or the keys changed the mode meanwhile, not while power-profiles-daemon is awaited.
 *
 * Exclusive control (PowerModeOwner of the daemon): the kernel module refuses the changes by other programs and tells
 * them by a uevent, logged always and told to the user once per program per run of the daemon (POWER_MODE_REFUSED).
 */
class ModulePowerProfile : public ProviderModule
{
public:

    explicit ModulePowerProfile(Module::IModuleHost& host) :
        ProviderModule(host)
    {
        drivers().addDriver(std::make_unique<SysFsDriverLegionGameZone>());
        drivers().addDriver(std::make_unique<SysFsDriverLegionOther>());
        drivers().addDriver(std::make_unique<SysFsDriverLegionEvents>());
        drivers().addDriver(std::make_unique<SysFsDriverPowerSuplyBattery0>());   // power adapter: profiles which need it
        drivers().addDriver(std::make_unique<SysFsDriverPowerProfilesDaemon>());

        auto provider = std::make_unique<SysFsDataProviderPowerProfile>(&drivers());

        m_powerProfile = provider.get();

        setProvider(std::move(provider));
    }

    static constexpr std::chrono::milliseconds PPD_CHECK{1000};
    static constexpr std::chrono::milliseconds PPD_SETTLE{3000};
    static constexpr std::chrono::seconds      PPD_WAIT{90};
    static constexpr std::chrono::milliseconds EXTERNAL_SETTLE{3000};
    static constexpr std::chrono::milliseconds WRITER_WINDOW{1000};

    void init() override
    {
        ProviderModule::init();

        m_lastSeen = m_powerProfile->currentMode();

        if(const auto ppd = drivers().find<SysFsDriverPowerProfilesDaemon>())
        {
            if(ppd->enabled() && !ppd->running())
            {
                LOG_I("power-profiles-daemon is not running yet: the power mode is set again after its start");

                m_ppdChecks = static_cast<int>(std::chrono::milliseconds(PPD_WAIT) / PPD_CHECK);
                m_ppdTimer  = host().addTimer(PPD_CHECK,[this] { checkPpd(); });

                /*
                 * The profiles of the automation wait: power-profiles-daemon sets its mode at its start, the limits of
                 * the Custom mode of a profile applied meanwhile would be refused (the kernel takes them in Custom only)
                 */
                host().holdAutomation(true);
            }
        }

        if(const auto gameZone = drivers().find<SysFsDriverLegionGameZone>(); gameZone && !gameZone->smartFan().writersSupported())
        {
            LOG_W("The kernel module lenovo_legion does not record the writers of the power mode (older module): the changes by other programs are not told");
        }
    }

    void clean() override
    {
        cancelPpd();
        cancelExternal();

        ProviderModule::clean();
    }

    SettingsPolicy settingsPolicy() const override
    {
        return { .persistent = true, .order = 0, .customOnly = false };
    }

protected:

    void onDriverEvent(const SysFsDriver::SubsystemEvent& event) override
    {
        if(event.m_driverName == SysFsDriverLegionEvents::DRIVER_NAME && event.m_action == SysFsDriver::SubsystemEvent::Action::CHANGED &&
           eventType(event) == SysFsDriverLegionEvents::LegionVmiEventType::LEGION_WMI_EVENT_THERMAL_MODE)
        {
            thermalModeChanged();
        }
        else if(event.m_driverName == SysFsDriverLegionGameZone::DRIVER_NAME && event.m_action == SysFsDriver::SubsystemEvent::Action::DRIVER_SPECIFIC &&
                event.m_DriverSpecificEventType == SysFsDriverLegionGameZone::POWER_MODE_REFUSED)
        {
            powerModeRefused(event.m_DriverSpecificEventValue);
        }
    }

    std::optional<legion::messages::Notification> notificationFor(const SysFsDriver::SubsystemEvent& event) override
    {
        if(event.m_driverName == SysFsDriverLegionEvents::DRIVER_NAME && event.m_action == SysFsDriver::SubsystemEvent::Action::CHANGED &&
           eventType(event) == SysFsDriverLegionEvents::LegionVmiEventType::LEGION_WMI_EVENT_THERMAL_MODE)
        {
            // Fn+Q before power-profiles-daemon started: the mode of the keys is kept
            if(m_ppdTimer.has_value() && !m_ppdStarted)
            {
                m_powerProfile->forgetRequested();
            }

            // The source found by onDriverEvent
            auto message = notification(legion::messages::Notification::THERMAL_MODE_CHANGE);

            message.set_power_mode_source(m_source);

            if(m_source == legion::messages::Notification::POWER_MODE_SOURCE_OTHER_PROGRAM)
            {
                message.set_power_mode_writer(m_sourceWriter.toStdString());
            }

            return message;
        }

        return {};
    }

    QByteArray readSettings(const Module::ISettingsStorage& storage) override
    {
        legion::messages::PowerProfile profile;

        if (storage.contains("PowerProfile"))       profile.set_current_value(static_cast<legion::messages::PowerProfile::Profiles>(storage.value("PowerProfile").toUInt()));
        if (storage.contains("custom_fnq_enabled")) profile.mutable_custom_fnq_enabled()->set_current_value(storage.value("custom_fnq_enabled").toBool());

        return serialize(profile);
    }

    void writeSettings(Module::ISettingsStorage& storage,const QByteArray& message) override
    {
        const auto profile = parse<legion::messages::PowerProfile>(message);

        if (profile.has_current_value())       storage.setValue("PowerProfile", static_cast<quint32>(profile.current_value()));
        if (profile.has_custom_fnq_enabled())  storage.setValue("custom_fnq_enabled", profile.custom_fnq_enabled().current_value());
    }

private:

    using Source = legion::messages::Notification::PowerModeSource;

    void checkPpd()
    {
        if(m_ppdStarted)
        {
            // PPD_SETTLE after its start: its profile is set
            if((m_ppdSettle -= PPD_CHECK) <= std::chrono::milliseconds::zero())
            {
                // The mode restored before the profiles of the automation are released
                if(m_powerProfile->restoreRequested())
                {
                    LOG_I("The power mode set by power-profiles-daemon at its start replaced by the restored one");
                }

                cancelPpd();
            }

            return;
        }

        const auto ppd = drivers().find<SysFsDriverPowerProfilesDaemon>();

        if(ppd && ppd->running())
        {
            m_ppdStarted = true;
            m_ppdSettle  = PPD_SETTLE;
        }
        else if(--m_ppdChecks <= 0)
        {
            LOG_I("power-profiles-daemon did not start, the power mode stays");
            cancelPpd();
        }
    }

    /*
     * The thermal mode event: its source (m_source, m_sourceWriter), the changes by other programs collected
     */
    void thermalModeChanged()
    {
        const std::optional<ThermalMode> current  = m_powerProfile->currentMode();
        const std::optional<ThermalMode> previous = current.has_value() ? std::exchange(m_lastSeen,current) : m_lastSeen;

        m_source       = current.has_value() ? sourceOf(*current) : legion::messages::Notification::POWER_MODE_SOURCE_UNKNOWN;
        m_sourceWriter = m_source == legion::messages::Notification::POWER_MODE_SOURCE_OTHER_PROGRAM ? m_writer.comm : QString();

        if(!current.has_value() || !previous.has_value() || *previous == *current)
        {
            return;
        }

        switch(m_source)
        {
        case legion::messages::Notification::POWER_MODE_SOURCE_OTHER_PROGRAM:
            LOG_I(QString("The power mode was set by %1 (%2): %3 -> %4").arg(m_writer.comm).arg(m_writer.tgid).arg(static_cast<int>(*previous)).arg(static_cast<int>(*current)));

            if(!m_externalTimer.has_value())
            {
                m_externalFrom = *previous;
            }

            m_externalWriter = m_writer.comm;

            restartExternal();
            break;
        case legion::messages::Notification::POWER_MODE_SOURCE_DAEMON:
        case legion::messages::Notification::POWER_MODE_SOURCE_KEYS_OR_FIRMWARE:
            LOG_D(QString("Power mode %1 -> %2 by %3").arg(static_cast<int>(*previous)).arg(static_cast<int>(*current))
                      .arg(m_source == legion::messages::Notification::POWER_MODE_SOURCE_DAEMON ? "the daemon" : "the keys or the firmware"));

            // The mode is not the one of the other programs any more
            if(m_externalTimer.has_value())
            {
                LOG_I(QString("The power mode set by %1 replaced meanwhile: not told").arg(m_externalWriter));
                cancelExternal();
            }
            break;
        default:
            break;
        }
    }

    /*
     * The source of the change to the current mode: the last write of the kernel module when it is not used yet, of the
     * current mode and at most WRITER_WINDOW old (one write explains one event)
     */
    Source sourceOf(ThermalMode current)
    {
        const auto gameZone = drivers().find<SysFsDriverLegionGameZone>();

        if(!gameZone || !gameZone->smartFan().writersSupported())
        {
            return legion::messages::Notification::POWER_MODE_SOURCE_UNKNOWN;
        }

        const auto writer = gameZone->smartFan().lastWriter();
        const auto now    = bootTimeNs();

        if(!writer.has_value() || writer->timeNs == m_writer.timeNs || writer->mode != current || writer->timeNs > now ||
           std::chrono::nanoseconds(now - writer->timeNs) > WRITER_WINDOW)
        {
            return legion::messages::Notification::POWER_MODE_SOURCE_KEYS_OR_FIRMWARE;
        }

        m_writer = *writer;

        return writer->tgid == getpid() ? legion::messages::Notification::POWER_MODE_SOURCE_DAEMON :
                                          legion::messages::Notification::POWER_MODE_SOURCE_OTHER_PROGRAM;
    }

    /*
     * A change by another program refused by the kernel module ("<mode> <name of the program>")
     */
    void powerModeRefused(const QString& value)
    {
        const qsizetype separator = value.indexOf(' ');
        const int       mode      = value.left(separator).toInt();
        const QString   program   = separator < 0 ? QString() : value.mid(separator + 1);

        LOG_I(QString("The power mode %1 by %2 refused: the daemon controls the power mode (exclusive power mode control)").arg(mode).arg(program));

        if(m_refusedTold.contains(program))
        {
            return;
        }

        m_refusedTold.insert(program);

        auto message = notification(legion::messages::Notification::POWER_MODE_REFUSED);

        message.set_power_mode(static_cast<uint32_t>(mode));
        message.set_power_mode_writer(program.toStdString());

        notify(message);
    }

    // CLOCK_BOOTTIME of the writers of the kernel module
    static quint64 bootTimeNs()
    {
        timespec time{};

        clock_gettime(CLOCK_BOOTTIME,&time);

        return static_cast<quint64>(time.tv_sec) * 1000000000ULL + static_cast<quint64>(time.tv_nsec);
    }

    void restartExternal()
    {
        if(m_externalTimer.has_value())
        {
            host().removeTimer(*m_externalTimer);
        }

        m_externalTimer = host().addTimer(EXTERNAL_SETTLE,[this] {
            const ThermalMode from   = m_externalFrom;
            const QString     writer = m_externalWriter;

            cancelExternal();
            tellExternal(from,writer);
        });
    }

    void cancelExternal()
    {
        if(m_externalTimer.has_value())
        {
            host().removeTimer(*m_externalTimer);
            m_externalTimer.reset();
        }
    }

    // EXTERNAL_SETTLE after the last change by another program
    void tellExternal(ThermalMode from,const QString& writer)
    {
        const std::optional<ThermalMode> current = m_powerProfile->currentMode();

        if(!current.has_value())
        {
            return;
        }

        if(*current == from)
        {
            LOG_I(QString("The power mode set by %1 is back at %2: not told").arg(writer).arg(static_cast<int>(from)));
            return;
        }

        if(m_ppdTimer.has_value())
        {
            LOG_D(QString("Power mode %1 -> %2 by %3 while power-profiles-daemon is awaited: not told").arg(static_cast<int>(from)).arg(static_cast<int>(*current)).arg(writer));
            return;
        }

        LOG_I(QString("The power mode was set by %1: %2 -> %3 (not changed back, the user is told)").arg(writer).arg(static_cast<int>(from)).arg(static_cast<int>(*current)));

        auto message = notification(legion::messages::Notification::POWER_MODE_CHANGED_EXTERNALLY);

        message.set_power_mode(static_cast<int>(*current));
        message.set_previous_power_mode(static_cast<int>(from));
        message.set_power_mode_source(legion::messages::Notification::POWER_MODE_SOURCE_OTHER_PROGRAM);
        message.set_power_mode_writer(writer.toStdString());

        notify(message);
    }

    void cancelPpd()
    {
        if(m_ppdTimer.has_value())
        {
            host().removeTimer(*m_ppdTimer);
            m_ppdTimer.reset();

            host().holdAutomation(false);
        }
    }

    using Writer = SysFsDriverLegionGameZone::GameZone::SmartFan::Writer;

    SysFsDataProviderPowerProfile*  m_powerProfile = nullptr;
    std::optional<Module::TimerId>  m_ppdTimer;
    int                             m_ppdChecks  = 0;
    bool                            m_ppdStarted = false;
    std::chrono::milliseconds       m_ppdSettle{0};
    std::optional<ThermalMode>      m_lastSeen;         // the power mode at the last thermal mode event
    Writer                          m_writer;           // the last write used as the source of an event
    Source                          m_source = legion::messages::Notification::POWER_MODE_SOURCE_UNKNOWN;  // of the last event
    QString                         m_sourceWriter;     // of the last event by another program
    std::optional<Module::TimerId>  m_externalTimer;    // the changes by other programs are told
    ThermalMode                     m_externalFrom = ThermalMode::Balanced;    // the mode before them
    QString                         m_externalWriter;   // the last of them
    QSet<QString>                   m_refusedTold;      // the programs refused told to the user (once per run)
};

}

LEGION_KIT_MODULE(LenovoLegionDaemon::Kit::ModulePowerProfile,"PowerProfile","1.0",LenovoLegionDaemon::Kit::SysFsDataProviderPowerProfile::dataType,"PowerProfileData")
