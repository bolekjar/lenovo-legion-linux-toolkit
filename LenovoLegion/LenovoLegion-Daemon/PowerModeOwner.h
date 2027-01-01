// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2027
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "../LenovoLegion-PrepareBuild/DaemonSettings.pb.h"

#include <QPointer>
#include <QString>

#include <chrono>

class QTimer;

namespace LenovoLegionDaemon {

class DataProviderManager;

/*
 * Exclusive control of the power mode (DaemonSettings exclusive_power_mode): the daemon holds /dev/legion-power-mode of
 * the kernel module lenovo_legion open, only it changes the power mode by software then (the other programs get EBUSY,
 * the kernel module tells them by a uevent: ModulePowerProfile); Fn+Q and the firmware are not restricted. The file is
 * closed when the setting is switched off, by the kernel when the daemon ends (also a crash). O_CLOEXEC: the programs
 * started by the daemon (the commands of the profiles) do not inherit it.
 *
 * Held by another process (root only: e.g. a second daemon): told with its name (smart_fan/owner), the daemon can not
 * change the power mode then (the kernel module refuses its writes too); opened again every BUSY_RETRY until it is
 * released.
 */
class PowerModeOwner
{
public:

    using State = legion::messages::DaemonSettings::ExclusivePowerModeState;

    static constexpr const char* DEVICE = "/dev/legion-power-mode";
    static constexpr const char* OWNER  = "/sys/class/legion-firmware-attributes/legion-wmi-gamezone-0/attributes/smart_fan/owner";

    static constexpr std::chrono::milliseconds BUSY_RETRY{5000};

    static PowerModeOwner& getInstance();

    PowerModeOwner(const PowerModeOwner&)            = delete;
    PowerModeOwner& operator=(const PowerModeOwner&) = delete;

    /*
     * The file opened / closed by the setting (again when the device was missing: lenovo_legion loaded later); a change
     * of the state logged and told to the clients (DATA_CHANGED DAEMON_SETTINGS; the last dataProviderManager given)
     */
    void update(DataProviderManager* dataProviderManager = nullptr);

    State   state() const { return m_state; }
    QString error() const { return m_error; }

private:

    PowerModeOwner() = default;
    ~PowerModeOwner();

    void closeDevice();

    // Held by another process: opened again later
    void retryLater(bool busy);

    // "<name> (<pid>)" of the owner of the device, empty when it is not known
    static QString ownerName();

    int     m_fd    = -1;
    State   m_state = legion::messages::DaemonSettings::EXCLUSIVE_POWER_MODE_OFF;
    QString m_error;
    bool    m_stateKnown = false;   // the state was logged once

    DataProviderManager* m_dataProviderManager = nullptr;
    QPointer<QTimer>     m_retry;           // child of the application: deleted with it
};

}
