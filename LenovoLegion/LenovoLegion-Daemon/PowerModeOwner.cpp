// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2027
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "PowerModeOwner.h"
#include "DaemonSettingsManager.h"
#include "DataProviderManager.h"

#include "../LenovoLegion-PrepareBuild/MessageRegistry.pb.h"
#include "../LenovoLegion-PrepareBuild/Notification.pb.h"

#include <Core/LoggerHolder.h>

#include <QCoreApplication>
#include <QFile>
#include <QTimer>

#include <cerrno>
#include <cstring>

#include <fcntl.h>
#include <unistd.h>

namespace LenovoLegionDaemon {

PowerModeOwner& PowerModeOwner::getInstance()
{
    static PowerModeOwner instance;

    return instance;
}

PowerModeOwner::~PowerModeOwner()
{
    closeDevice();
}

void PowerModeOwner::update(DataProviderManager* dataProviderManager)
{
    using legion::messages::DaemonSettings;

    if(dataProviderManager != nullptr)
    {
        m_dataProviderManager = dataProviderManager;
    }

    State   state = DaemonSettings::EXCLUSIVE_POWER_MODE_OFF;
    QString error;

    if(!DaemonSettingsManager::getInstance().getDaemonSettings().exclusive_power_mode())
    {
        closeDevice();
    }
    else if(m_fd >= 0)
    {
        state = DaemonSettings::EXCLUSIVE_POWER_MODE_OWNED;
    }
    else if((m_fd = ::open(DEVICE,O_RDONLY | O_CLOEXEC)) >= 0)
    {
        state = DaemonSettings::EXCLUSIVE_POWER_MODE_OWNED;
    }
    else
    {
        const int code = errno;

        switch(code)
        {
        case ENOENT:
        case ENODEV:
        case ENXIO:
            state = DaemonSettings::EXCLUSIVE_POWER_MODE_NO_DEVICE;
            error = QString("%1 does not exist: the kernel module lenovo_legion is not loaded or is of an older version "
                            "(restart the computer after an update)").arg(DEVICE);
            break;
        case EBUSY:
        {
            const QString owner = ownerName();

            state = DaemonSettings::EXCLUSIVE_POWER_MODE_BUSY;
            error = QString("%1 is held by %2: the daemon can not change the power mode while it runs").arg(DEVICE,owner.isEmpty() ? QString("another process") : owner);
            break;
        }
        default:
            state = DaemonSettings::EXCLUSIVE_POWER_MODE_FAILED;
            error = QString("%1 can not be opened: %2").arg(DEVICE,strerror(code));
            break;
        }
    }

    retryLater(state == DaemonSettings::EXCLUSIVE_POWER_MODE_BUSY);

    // The first state logged also when it is the default one (the start with the control switched off)
    if(m_stateKnown && state == m_state && error == m_error)
    {
        return;
    }

    m_stateKnown = true;
    m_state      = state;
    m_error = error;

    switch(state)
    {
    case DaemonSettings::EXCLUSIVE_POWER_MODE_OFF:
        LOG_I("Exclusive power mode control off: other programs may change the power mode");
        break;
    case DaemonSettings::EXCLUSIVE_POWER_MODE_OWNED:
        LOG_I(QString("Exclusive power mode control: %1 held, other programs can not change the power mode").arg(DEVICE));
        break;
    default:
        LOG_W(QString("Exclusive power mode control not active: ").append(error));
        break;
    }

    if(m_dataProviderManager != nullptr)
    {
        legion::messages::Notification notification;

        notification.set_action(legion::messages::Notification::DATA_CHANGED);
        notification.set_data_type(legion::messages::DataType::DAEMON_SETTINGS);

        emit m_dataProviderManager->providerNotification(QByteArray::fromStdString(notification.SerializeAsString()));
    }
}

void PowerModeOwner::retryLater(bool busy)
{
    if(!busy)
    {
        if(m_retry != nullptr)
        {
            m_retry->stop();
        }

        return;
    }

    if(m_retry == nullptr)
    {
        m_retry = new QTimer(QCoreApplication::instance());
        m_retry->setInterval(BUSY_RETRY);

        QObject::connect(m_retry,&QTimer::timeout,m_retry,[this] { update(); });
    }

    if(!m_retry->isActive())
    {
        m_retry->start();
    }
}

QString PowerModeOwner::ownerName()
{
    QFile file(OWNER);

    if(!file.open(QIODevice::ReadOnly))
    {
        return {};
    }

    // "<tgid> <comm>", an empty line without an owner (the name may contain spaces)
    const QString   text      = QString::fromUtf8(file.readAll()).trimmed();
    const qsizetype separator = text.indexOf(' ');

    return separator > 0 ? QString("%1 (%2)").arg(text.mid(separator + 1),text.left(separator)) : QString();
}

void PowerModeOwner::closeDevice()
{
    if(m_fd >= 0)
    {
        ::close(m_fd);
        m_fd = -1;
    }
}

}
