// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "ProtocolProcessor.h"
#include "ProtocolParser.h"
#include "Message.h"
#include "DataProviderManager.h"
#include "DaemonSettingsManager.h"
#include "Modules/ModuleDataProviderAdapter.h"

#include "../LenovoLegion-PrepareBuild/MessageRegistry.pb.h"

#include <QElapsedTimer>
#include <QScopeGuard>

#include <ModuleTypes.h>

#include <Core/LoggerHolder.h>

#include <QCoreApplication>


namespace LenovoLegionDaemon {

ProtocolProcessor::ProtocolProcessor(DataProviderManager* dataProviderManager,QLocalSocket* clientSocket,QObject* parent) :
    ProtocolProcessorBase(clientSocket,parent),
    m_dataProviderManager(dataProviderManager)
{
    m_incompleteMessageTimer.setSingleShot(true);
    m_incompleteMessageTimer.setInterval(INCOMPLETE_MESSAGE_TIMEOUT);

    connect(&m_incompleteMessageTimer,&QTimer::timeout,this,[this]() {
        if(isRunning() && m_clientSocket->bytesAvailable() > 0)
        {
            dropClient(QString("Incomplete message for %1 s (%2 bytes)").arg(INCOMPLETE_MESSAGE_TIMEOUT.count()).arg(m_clientSocket->bytesAvailable()));
        }
    });
}

ProtocolProcessor::~ProtocolProcessor()
{
}

void ProtocolProcessor::stop()
{
    LOG_T("ProtocolProcessor stopped !");

    m_incompleteMessageTimer.stop();

    ProtocolProcessorBase::stop();
}

void ProtocolProcessor::start()
{
    LOG_T("ProtocolProcessor started !");

    ProtocolProcessorBase::start();
}

void ProtocolProcessor::readyReadHandler()
{

    if(!isRunning())
    {
        LOG_W("ProtocolProcessor is stopped, message will not be processed !");
        return;
    }
    
    if(!m_dataProviderManager)
    {
        LOG_W("ProtocolProcessor: DataProviderManager is null, message will not be processed !");
        return;
    }

    /*
     * Process all complete messages, incomplete one waits for the next readyRead (no blocking of the event loop)
     */
    bool parsed = false;

    while(isRunning() && ProtocolParser::tryParseMessage(*m_clientSocket,[this,&parsed](const MessageHeader& header,const QByteArray& data ){

        parsed = true;

        LOG_T(QString("Message header was readed: header.m_type= ").append(QString::number(header.m_type)).append(", header.m_dataType=").append(QString::number(header.m_dataType)).append(", header.m_dataLength=").append(QString::number(header.m_dataLength)));

        switch (header.m_type) {
        case MessageHeader::GET_DATA_REQUEST:
        case MessageHeader::SET_DATA_REQUEST:
            processRequest(header,data);
            break;
        case MessageHeader::GET_DATA_RESPONSE:
        case MessageHeader::SET_DATA_RESPONSE:
        case MessageHeader::NOTIFICATION:
        case MessageHeader::ERROR_RESPONSE:
        case MessageHeader::NOT_AVAILABLE_RESPONSE:
            break;
        default:
                LOG_W(QString("Unkonow message type(").append(QString::number(header.m_type)).append(")"));
            break;
        }

        LOG_T(QString("Message received: done !"));
    }));

    /*
     * Rest of an incomplete message: the timer runs from its first bytes (restarted only by a new message, more bytes
     * of the same message do not extend it)
     */
    if(!isRunning() || m_clientSocket->bytesAvailable() == 0)
    {
        m_incompleteMessageTimer.stop();
    }
    else if(parsed || !m_incompleteMessageTimer.isActive())
    {
        m_incompleteMessageTimer.start();
    }
}

void ProtocolProcessor::processRequest(const MessageHeader &header, const QByteArray &data)
{
    QString error;

    /*
     * Exception must not leave this method, the client would be disconnected (ProtocolProcessorBase::readyReadHandlerSlot)
     */
    try {
        DataProvider& dataProvider = m_dataProviderManager->getDataProvider(header.m_dataType);

        if(header.m_type == MessageHeader::GET_DATA_REQUEST)
        {
            sendMessage(MessageHeader::GET_DATA_RESPONSE,header.m_dataType,data.size() > 0 ? dataProvider.serializeAndGetData(data) : dataProvider.serializeAndGetData());
        }
        else
        {
            /*
             * A change of a setting by a client: the active profile is cleared when it does not match any more (also
             * after an error, a part may be set)
             */
            /*
             * The time of every part of the request in the debug log (the client waits for the response)
             */
            QElapsedTimer timer;
            qint64        checkMs = 0;
            qint64        setMs   = 0;

            timer.start();

            /*
             * The power limits and the fan curve only in the Custom mode (the same as the saved settings and profiles)
             */
            if(auto* module = dynamic_cast<ModuleDataProviderAdapter*>(&dataProvider))
            {
                if(const QString refused = DaemonSettingsManager::customOnlyRefused(m_dataProviderManager,*module); !refused.isEmpty())
                {
                    throw std::runtime_error(refused.toStdString());
                }
            }

            checkMs = timer.restart();

            auto changed = qScopeGuard([this,&dataProvider,&header,&timer,&checkMs,&setMs] {
                if(auto* module = dynamic_cast<ModuleDataProviderAdapter*>(&dataProvider))
                {
                    DaemonSettingsManager::getInstance().moduleChanged(m_dataProviderManager,*module);

                    // A value may change what another one can be set to (the governor: EPP, SMT: the CPUs, the GPU mode)
                    DaemonSettingsManager::getInstance().invalidateProfileChecks(QString("a set of a client"));
                }

                emit m_dataProviderManager->dataSet(header.m_dataType);

                const qint64 afterMs = timer.elapsed();

                LOG_D(QString("Set %1: %2 ms (custom mode check %3 ms, set %4 ms, active profile and clients %5 ms)")
                          .arg(QString::fromStdString(std::string(legion::messages::DataType_Name(static_cast<legion::messages::DataType>(header.m_dataType)))))
                          .arg(checkMs + setMs + afterMs).arg(checkMs).arg(setMs).arg(afterMs));
            });

            const QByteArray response = dataProvider.deserializeAndSetData(data);

            setMs = timer.restart();

            sendMessage(MessageHeader::SET_DATA_RESPONSE,header.m_dataType,response);
        }

        return;
    }
    catch(const bj::framework::exception::Exception& ex)
    {
        LOG_E(bj::framework::exception::ExceptionBuilder::print(ex).c_str());
        error = QString::fromStdString(ex.descriptionInfo().value());

        if(error.isEmpty())
        {
            error = "Unknown error !";
        }
    }
    catch(const Module::NotAvailable& ex)
    {
        /*
         * Expected state of the machine (e.g. Intel MSR on an AMD CPU): the client shows the data as not available
         */
        LOG_D(QString("Request type=").append(QString::number(header.m_type)).append(", dataType=").append(QString::number(header.m_dataType))
              .append(": not available, sending not available response: ").append(QString::fromUtf8(ex.what())));
        sendMessage(MessageHeader::NOT_AVAILABLE_RESPONSE,header.m_dataType,QByteArray(ex.what()));
        return;
    }
    catch(const std::exception& ex)
    {
        LOG_E(bj::framework::exception::ExceptionBuilder::print(__FILE__,__PRETTY_FUNCTION__,__LINE__,1,ex).c_str());
        error = QString::fromUtf8(ex.what());
    }
    catch(...)
    {
        LOG_E(bj::framework::exception::ExceptionBuilder::print(__FILE__,__PRETTY_FUNCTION__,__LINE__,1,"Unknown error !").c_str());
        error = "Unknown error !";
    }

    LOG_E(QString("Request type=").append(QString::number(header.m_type)).append(", dataType=").append(QString::number(header.m_dataType)).append(" failed, sending error response: ").append(error));

    sendMessage(MessageHeader::ERROR_RESPONSE,header.m_dataType,error.toUtf8());
}

void ProtocolProcessor::sendMessage(MessageHeader::Type type, quint8 dataType, const QByteArray &payload)
{
    m_clientSocket->write(
        ProtocolParser::parseMessage(
            MessageHeader {
                .m_type         = type,
                .m_dataType     = dataType,
                .m_dataLength   = payload.length()
            },
            payload
            )
        );
}

}
