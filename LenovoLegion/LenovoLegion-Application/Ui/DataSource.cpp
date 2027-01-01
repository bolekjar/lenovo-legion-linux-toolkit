// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "DataSource.h"
#include "FieldModel.h"
#include "Reflection.h"

#include "../DataProvider.h"

#include "../LenovoLegion-PrepareBuild/DaemonSettings.pb.h"
#include "../LenovoLegion-PrepareBuild/MessageRegistry.pb.h"
#include "SettingsDescription.h"
#include "../LenovoLegion-PrepareBuild/Notification.pb.h"
#include "../LenovoLegion-PrepareBuild/UiOptions.pb.h"

#include <Core/LoggerHolder.h>

#include <QDateTime>
#include <QThreadPool>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <utility>

#include <google/protobuf/descriptor.h>

namespace LenovoLegionGui {

using namespace google::protobuf;

namespace {

/*
 * Message fields with the option atomic which have a change are sent as a whole:
 * the state from the daemon with the changes of the user (the kernel accepts only the whole fan curve)
 */
void completeAtomic(const Message& state,Message& changes)
{
    const Descriptor* descriptor = changes.GetDescriptor();
    const auto*       reflection = changes.GetReflection();

    for(int i = 0; i < descriptor->field_count(); ++i)
    {
        const FieldDescriptor* field = descriptor->field(i);

        if(field->is_repeated() || field->cpp_type() != FieldDescriptor::CPPTYPE_MESSAGE || !reflection->HasField(changes,field))
        {
            continue;
        }

        const Message& stateField = state.GetReflection()->GetMessage(state,field);
        Message*       changed    = reflection->MutableMessage(&changes,field);

        if(field->options().GetExtension(legion::ui::field).atomic())
        {
            std::unique_ptr<Message> whole(stateField.New());

            whole->CopyFrom(stateField);
            whole->MergeFrom(*changed);
            changed->CopyFrom(*whole);
        }
        else
        {
            completeAtomic(stateField,*changed);
        }
    }
}

}

DataProvider*     DataSource::s_dataProvider = nullptr;
bool              DataSource::s_connected    = true;
QSet<DataSource*> DataSource::s_dataSources;
QHash<int,QString>     DataSource::s_providers;
QHash<QString,QString> DataSource::s_notLoaded;
bool                   DataSource::s_providersKnown = false;

DataSourceHub *DataSourceHub::instance()
{
    static DataSourceHub hub;

    return &hub;
}

void DataSourceHub::beginWrite(const QString &dataType)
{
    ++m_writes;
    m_writeType = dataType;

    emit writesChanged();
}

void DataSourceHub::endWrite()
{
    m_writes = std::max(0,m_writes - 1);

    emit writesChanged();
}

DataSource::DataSource(QObject *parent) :
    QObject(parent),
    m_dataTypeValue(-1),
    m_autoApply(false),
    m_timer(new QTimer(this))
{
    connect(m_timer,&QTimer::timeout,this,&DataSource::reloadAsync);

    connect(this,&DataSource::messageChanged,DataSourceHub::instance(),[this]() { emit DataSourceHub::instance()->sourceChanged(this); });
    connect(this,&DataSource::dataTypeChanged,DataSourceHub::instance(),[this]() { emit DataSourceHub::instance()->sourceChanged(this); });

    s_dataSources.insert(this);
}

DataSource::~DataSource()
{
    s_dataSources.remove(this);

    emit DataSourceHub::instance()->sourceRemoved(this);

    /*
     * A periodic request still running in the worker thread uses the DataProvider and the communication thread:
     * it is finished before the data source (and then the DataProviderManager, Application::~Application) is gone.
     * Only the request is waited for, not its continuation (GUI thread, not called for a deleted data source).
     */
    m_timer->stop();
    m_request.waitForFinished();

    /*
     * A write still running: finished the same way (its continuation is not called), not counted any more
     */
    if(m_writing)
    {
        m_write.waitForFinished();
        DataSourceHub::instance()->endWrite();
    }
}

QList<DataSource *> DataSource::sources()
{
    return s_dataSources.values();
}

void DataSource::setDataProvider(DataProvider *dataProvider)
{
    s_dataProvider = dataProvider;
}

void DataSource::reloadAll()
{
    for(auto* source : std::as_const(s_dataSources))
    {
        source->refresh();
    }
}

void DataSource::reloadForNotification(int action)
{
    const EnumValueDescriptor* value = legion::messages::Notification::Action_descriptor()->FindValueByNumber(action);
    const QString              types = value != nullptr ? QString::fromStdString(value->options().GetExtension(legion::ui::reload)) : QString();

    /*
     * No or a wrong annotation: all data sources, nothing is missed
     */
    if(types.isEmpty() || !reloadDataTypes(types,QString("Notification ").append(QString::fromUtf8(value->name().data(),static_cast<qsizetype>(value->name().size()))).append(" (legion.ui.reload)")))
    {
        reloadAll();
    }
}

void DataSource::reloadDataType(int dataType)
{
    const EnumValueDescriptor* value = legion::messages::DataType_descriptor()->FindValueByNumber(dataType);

    if(value == nullptr)
    {
        reloadAll();
        return;
    }

    QString types = QString::fromStdString(std::string(value->name()));

    const std::string after = value->options().GetExtension(legion::ui::reload_after_set);

    if(!after.empty())
    {
        types.append(',').append(QString::fromStdString(after));
    }

    if(!reloadDataTypes(types,QString("Data changed ").append(QString::fromStdString(std::string(value->name())))))
    {
        reloadAll();
    }
}

bool DataSource::reloadDataTypes(const QString &types, const QString &origin)
{
    QSet<int> dataTypes;

    for(const QString& name : types.split(',',Qt::SkipEmptyParts))
    {
        const EnumValueDescriptor* dataType = legion::messages::DataType_descriptor()->FindValueByName(name.trimmed().toStdString());

        if(dataType == nullptr)
        {
            LOG_W(QString(origin).append(": unknown data type ").append(name.trimmed()));
            return false;
        }

        dataTypes.insert(dataType->number());
    }

    for(auto* source : std::as_const(s_dataSources))
    {
        if(dataTypes.contains(source->m_dataTypeValue))
        {
            source->refresh();
        }
    }

    return true;
}

void DataSource::refresh()
{
    if(interval() > 0)
    {
        reloadAsync();
    }
    else
    {
        reload();   // in the worker thread while a write runs
    }
}

QString DataSource::dataType() const
{
    return m_dataType;
}

void DataSource::setDataType(const QString &dataType)
{
    if(dataType == m_dataType)
    {
        return;
    }

    m_dataType      = dataType;
    m_dataTypeValue = -1;
    m_available     = false;
    m_hardwareAbsent = false;
    m_platform      = "generic";
    m_availableFrom.clear();
    m_unavailableReason.clear();
    m_module.clear();

    for(auto& [path,field] : m_fields)
    {
        delete field;
    }

    m_fields.clear();
    m_message.reset();
    m_changes.reset();

    /*
     * Message of the data type from (legion.ui.message) of the DataType value
     */
    const EnumValueDescriptor* value = legion::messages::DataType_descriptor()->FindValueByName(dataType.toStdString());

    if(value == nullptr)
    {
        setLastError(QString("Unknown data type ").append(dataType));
    }
    else
    {
        const std::string  name       = value->options().GetExtension(legion::ui::message);
        const Descriptor*  descriptor = DescriptorPool::generated_pool()->FindMessageTypeByName(name);

        if(descriptor == nullptr)
        {
            setLastError(QString("Data type ").append(dataType).append(" has no message (legion.ui.message)"));
        }
        else
        {
            const Message* prototype = MessageFactory::generated_factory()->GetPrototype(descriptor);

            m_dataTypeValue = value->number();
            m_platform      = value->options().GetExtension(legion::ui::platform) == legion::ui::PLATFORM_LENOVO ? "lenovo" : "generic";
            m_availableFrom     = QString::fromStdString(value->options().GetExtension(legion::ui::available_from));
            m_unavailableReason = QString::fromStdString(value->options().GetExtension(legion::ui::unavailable_reason));
            m_module            = QString::fromStdString(value->options().GetExtension(legion::ui::module));
            m_message.reset(prototype->New());
            m_changes.reset(prototype->New());
        }
    }

    updateRequestData();

    emit dataTypeChanged();

    /*
     * The first load at once (in the GUI thread): the bindings of the page (e.g. range and value of a slider) get the
     * data together, a value is not clamped by an empty range
     */
    reload();
}

bool DataSource::autoApply() const
{
    return m_autoApply;
}

void DataSource::setAutoApply(bool autoApply)
{
    if(autoApply != m_autoApply)
    {
        m_autoApply = autoApply;
        emit autoApplyChanged();
    }
}

bool DataSource::dirty() const
{
    return m_changes != nullptr && m_changes->ByteSizeLong() > 0;
}

namespace {

/*
 * Set leaf fields of a message (a repeated scalar field is one field)
 */
int changedFields(const Message& message)
{
    std::vector<const FieldDescriptor*> fields;
    message.GetReflection()->ListFields(message,&fields);

    int count = 0;

    for(const FieldDescriptor* field : fields)
    {
        if(field->cpp_type() != FieldDescriptor::CPPTYPE_MESSAGE || field->is_map())
        {
            ++count;
        }
        else if(field->is_repeated())
        {
            for(int i = 0; i < message.GetReflection()->FieldSize(message,field); ++i)
            {
                count += changedFields(message.GetReflection()->GetRepeatedMessage(message,field,i));
            }
        }
        else
        {
            count += changedFields(message.GetReflection()->GetMessage(message,field));
        }
    }

    return count;
}

}

int DataSource::changeCount() const
{
    return m_changes != nullptr ? changedFields(*m_changes) : 0;
}

bool DataSource::valid() const
{
    return m_message != nullptr;
}

bool DataSource::available() const
{
    return m_available;
}

bool DataSource::hardwareAbsent() const
{
    return m_hardwareAbsent;
}

bool DataSource::answered() const
{
    return m_revision > 0;
}

QString DataSource::platform() const
{
    return m_platform;
}

QString DataSource::moduleError() const
{
    return m_moduleError;
}

QString DataSource::lastError() const
{
    return m_lastError;
}

int DataSource::revision() const
{
    return m_revision;
}

void DataSource::setConnected(bool connected)
{
    s_connected = connected;

    if(connected)
    {
        loadProviders();
    }
    else
    {
        s_providers.clear();
        s_notLoaded.clear();
        s_providersKnown = false;
    }
}

void DataSource::loadProviders()
{
    s_providers.clear();
    s_notLoaded.clear();
    s_providersKnown = false;

    if(s_dataProvider == nullptr)
    {
        return;
    }

    legion::messages::ModuleList list;

    try {
        const QByteArray data = s_dataProvider->getData(static_cast<quint8>(legion::messages::DataType::MODULES));

        if(!list.ParseFromArray(data.constData(),static_cast<int>(data.size())))
        {
            LOG_W("DataSource: invalid list of the data providers of the daemon, all data types are requested");
            return;
        }
    }
    catch(const std::exception& ex)
    {
        /*
         * Older daemon without the list: every data type is requested as before
         */
        LOG_D(QString("DataSource: no list of the data providers of the daemon (").append(ex.what()).append("), all data types are requested"));
        return;
    }

    for(const auto& module : list.modules())
    {
        if(module.state() == legion::messages::ModuleList::Module::STATE_NOT_LOADED)
        {
            s_notLoaded.insert(QString::fromStdString(std::string(module.name())),QString::fromStdString(std::string(module.error())));
            continue;
        }

        if(!module.has_data_type())
        {
            continue;
        }

        const int     dataType = static_cast<int>(module.data_type());
        const QString name     = QString::fromStdString(std::string(module.name()));

        if(module.state() == legion::messages::ModuleList::Module::STATE_RUNNING)
        {
            s_providers.insert(dataType,QString());
        }
        else if(!s_providers.contains(dataType))
        {
            s_providers.insert(dataType,QString("Daemon module ").append(name).append(" failed: ").append(QString::fromStdString(std::string(module.error()))));
        }
    }

    s_providersKnown = true;

    LOG_D(QString("DataSource: daemon provides ").append(QString::number(s_providers.size())).append(" data types"));
}

bool DataSource::skipNotProvided()
{
    if(!s_providersKnown || m_dataTypeValue == legion::messages::DataType::MODULES)
    {
        return false;
    }

    const auto it     = s_providers.constFind(m_dataTypeValue);
    QString    reason = it != s_providers.constEnd() ? it.value() : QString();

    /*
     * Not in the list: the module file is missing or was not loaded ((legion.ui.module) names the module)
     */
    if(it == s_providers.constEnd())
    {
        const QString file = QString("libDaemonModule").append(m_module).append(".so");

        if(m_module.isEmpty())
        {
            reason = "No daemon module provides these data";
        }
        else if(s_notLoaded.contains(file))
        {
            reason = QString("Daemon module ").append(m_module).append(" is not loaded: ").append(s_notLoaded.value(file));
        }
        else
        {
            reason = QString("Daemon module ").append(m_module).append(" is not installed (").append(file).append(" is missing in the modules directory of the daemon)");
        }
    }

    if(reason.isEmpty())
    {
        if(!m_moduleError.isEmpty())
        {
            m_moduleError.clear();
            emit lastErrorChanged();
        }

        return false;
    }

    /*
     * Quietly (no failed signal, no log on every period), the same as not connected
     */
    if(m_available || m_lastError != reason || m_moduleError != reason)
    {
        m_available   = false;
        m_lastError   = reason;
        m_moduleError = reason;
        emit lastErrorChanged();

        ++m_revision;
        emit messageChanged();
    }

    return true;
}

bool DataSource::skipNotConnected()
{
    if(s_connected)
    {
        return false;
    }

    static const QString NOT_CONNECTED = "Not connected to the daemon";

    /*
     * Quietly (no failed signal, no log), changed only once
     */
    if(m_available || m_lastError != NOT_CONNECTED)
    {
        m_available = false;
        m_lastError = NOT_CONNECTED;
        emit lastErrorChanged();

        ++m_revision;
        emit messageChanged();
    }

    return true;
}

void DataSource::logFailure(const QString &what, const QString &error) const
{
    const QString text = QString("DataSource ").append(m_dataType).append(": ").append(what).append(" failed: ").append(error);

    if(error == m_lastError)
    {
        LOG_D(text);
    }
    else
    {
        LOG_E(text);
    }
}

void DataSource::reload()
{
    /*
     * The daemon answers after the write which runs now: the GUI does not wait for it
     */
    if(DataSourceHub::instance()->writes() > 0)
    {
        reloadAsync();
        return;
    }

    /*
     * A read in the background runs: its older answer would come after this one and replace it (e.g. the modes written
     * quickly one after another by tuned), it reads again when it is done
     */
    if(m_reloading)
    {
        m_reloadAgain = true;
        return;
    }

    if(s_dataProvider == nullptr || m_message == nullptr || skipNotConnected() || skipNotProvided())
    {
        return;
    }

    try {
        parse(s_dataProvider->getData(static_cast<quint8>(m_dataTypeValue),m_requestData));
    }
    catch(const DataProvider::exception_T& ex)
    {
        if(ex.errcodeInfo().value() == DataProvider::ERROR_CODES::NOT_AVAILABLE)
        {
            setNotAvailable(ex.what());
        }
        else
        {
            logFailure("reload",ex.what());
            setLastError(ex.what());
            m_available = false;
        }
    }
    catch(const std::exception& ex)
    {
        logFailure("reload",ex.what());
        setLastError(ex.what());
        m_available = false;
    }

    ++m_revision;
    emit messageChanged();
}

void DataSource::reloadAsync()
{
    /*
     * Asked while a request runs (e.g. after a write): read again when it is done, the newer state is not missed
     */
    if(m_reloading)
    {
        m_reloadAgain = true;
        return;
    }

    if(s_dataProvider == nullptr || m_message == nullptr || skipNotConnected() || skipNotProvided())
    {
        return;
    }

    m_reloading = true;

    const quint8     dataType = static_cast<quint8>(m_dataTypeValue);
    const QByteArray request  = m_requestData;

    /*
     * Context object: the continuation is not called when the data source is deleted
     */
    m_request = QtConcurrent::run([dataType,request]() -> RequestResult {
        try {
            return { RequestResult::OK, s_dataProvider->getData(dataType,request) };
        }
        catch(const DataProvider::exception_T& ex)
        {
            return { ex.errcodeInfo().value() == DataProvider::ERROR_CODES::NOT_AVAILABLE ? RequestResult::NOT_AVAILABLE : RequestResult::ERROR, QByteArray(ex.what()) };
        }
        catch(const std::exception& ex)
        {
            return { RequestResult::ERROR, QByteArray(ex.what()) };
        }
    });

    m_request.then(this,[this](const RequestResult& result) {
        m_reloading = false;

        if(result.status == RequestResult::OK)
        {
            parse(result.data);
        }
        else if(result.status == RequestResult::NOT_AVAILABLE)
        {
            setNotAvailable(QString::fromUtf8(result.data));
        }
        else
        {
            logFailure("periodic reload",QString::fromUtf8(result.data));
            setLastError(QString::fromUtf8(result.data));
            m_available = false;
        }

        ++m_revision;
        emit messageChanged();

        if(std::exchange(m_reloadAgain,false))
        {
            reloadAsync();
        }
    });
}

void DataSource::setNotAvailable(const QString &reason)
{
    /*
     * The daemon answered that the data are not available on this machine (e.g. Intel MSR on an AMD CPU): a state of
     * the hardware like a missing available_from field, not an error (no failed signal, the reason is shown)
     */
    m_available      = false;
    m_hardwareAbsent = true;

    if(reason != m_lastError)
    {
        m_lastError = reason;
        emit lastErrorChanged();
    }
}

void DataSource::parse(const QByteArray &data)
{
    m_available      = m_message->ParseFromArray(data.constData(),static_cast<int>(data.size()));
    m_hardwareAbsent = false;

    if(!m_available)
    {
        setLastError("Invalid data from the daemon");
        return;
    }

    m_receivedAt = QDateTime::currentMSecsSinceEpoch();

    /*
     * Data without the field of (legion.ui.available_from): a state of the hardware (e.g. no NVIDIA GPU), not an
     * error, the reason is shown by the groups without the failed signal (no notification on every load)
     */
    if(!m_availableFrom.isEmpty())
    {
        const auto fields    = Reflection::resolve(m_message->GetDescriptor(),m_availableFrom);
        const bool available = !fields.empty() && Reflection::has(*m_message,fields);
        const QString reason = m_unavailableReason.isEmpty() ? QString("The hardware is not available") : m_unavailableReason;

        QString error = m_lastError;

        if(!available)
        {
            m_available      = false;
            m_hardwareAbsent = true;
            error            = reason;
        }
        else if(error == reason)
        {
            error.clear();      // the hardware came back
        }

        if(error != m_lastError)
        {
            m_lastError = error;
            emit lastErrorChanged();
        }
    }
}

int DataSource::interval() const
{
    return m_timer->interval();
}

void DataSource::setInterval(int interval)
{
    if(interval == m_timer->interval() && m_timer->isActive() == (interval > 0))
    {
        return;
    }

    m_timer->stop();
    m_timer->setInterval(interval);

    if(interval > 0)
    {
        m_timer->start();
    }

    emit intervalChanged();
}

void DataSource::apply()
{
    if(s_dataProvider == nullptr || !dirty())
    {
        return;
    }

    /*
     * A write runs: the changes (also the ones made meanwhile) are sent by one apply when it is done
     */
    if(m_writing)
    {
        m_applyPending = true;
        return;
    }

    completeAtomic(*m_message,*m_changes);

    std::string data;

    if(!m_changes->SerializeToString(&data))
    {
        setLastError("Serialize of the changes failed");
        return;
    }

    /*
     * The changes stay shown while they are written (cleared in writeDone)
     */
    startWrite({ QByteArray(data.data(),static_cast<qsizetype>(data.size())), false, QJSValue(), {} });
}

QThreadPool* DataSource::writePool()
{
    /*
     * One thread for all writes: they reach the daemon in the order they were started, also of different data types
     * (a fix of the power assistant: the Custom mode, then the limits which need it)
     */
    static QThreadPool pool;

    if(pool.maxThreadCount() != 1)
    {
        pool.setMaxThreadCount(1);
        pool.setExpiryTimeout(-1);
    }

    return &pool;
}

void DataSource::startWrite(Write write)
{
    const quint8     dataType = static_cast<quint8>(m_dataTypeValue);
    const QByteArray data     = write.data;

    m_writing = true;
    emit writingChanged();

    DataSourceHub::instance()->beginWrite(m_dataType);

    m_write = QtConcurrent::run(writePool(),[dataType,data]() -> RequestResult {
        try {
            return { RequestResult::OK, s_dataProvider->setData(dataType,data) };
        }
        catch(const std::exception& ex)
        {
            return { RequestResult::ERROR, QByteArray(ex.what()) };
        }
    });

    /*
     * Context object: the continuation is not called when the data source is deleted (the destructor waits)
     */
    m_write.then(this,[this,write](const RequestResult& result) { writeDone(write,result); });
}

void DataSource::writeDone(const Write &write, const RequestResult &result)
{
    m_writing = false;
    DataSourceHub::instance()->endWrite();
    emit writingChanged();

    const bool ok = result.status == RequestResult::OK;

    if(ok)
    {
        setLastError({});
    }
    else
    {
        LOG_E(QString("DataSource ").append(m_dataType).append(write.command ? ": command failed: " : ": apply failed: ").append(QString::fromUtf8(result.data)));
        setLastError(QString::fromUtf8(result.data));
    }

    if(write.command)
    {
        /*
         * A message is the new data (PROFILES), an empty response (RGB_CONTROLLER) or an error: the data are read again
         */
        if(ok && !result.data.isEmpty())
        {
            parse(result.data);
        }
        else if(ok)
        {
            reload();
        }

        reloadAfterSet();

        ++m_revision;
        emit messageChanged();

        if(write.done.isCallable())
        {
            QJSValue(write.done).call({ QJSValue(ok) });
        }
    }
    else
    {
        /*
         * The changes were sent once, the state is read again (also after an error, the real state is shown); the
         * changes made meanwhile stay for the next apply
         */
        if(!m_applyPending)
        {
            m_changes->Clear();
        }

        /*
         * Other sources of the same data type (e.g. power profile panel and power page) show the new state too
         */
        for(auto* source : std::as_const(s_dataSources))
        {
            if(source == this || source->m_dataTypeValue == m_dataTypeValue)
            {
                source->reload();
            }
        }

        reloadAfterSet();
    }

    startNextWrite();
}

void DataSource::startNextWrite()
{
    if(m_writing)
    {
        return;
    }

    if(!m_writes.empty())
    {
        Write next = std::move(m_writes.front());

        m_writes.pop_front();
        startWrite(std::move(next));
        return;
    }

    if(std::exchange(m_applyPending,false))
    {
        apply();
    }
}

void DataSource::reloadAfterSet() const
{
    const EnumValueDescriptor* value = legion::messages::DataType_descriptor()->FindValueByNumber(m_dataTypeValue);
    const QString              types = value != nullptr ? QString::fromStdString(value->options().GetExtension(legion::ui::reload_after_set)) : QString();

    if(!types.isEmpty())
    {
        reloadDataTypes(types,QString("DataSource ").append(m_dataType).append(" (legion.ui.reload_after_set)"));
    }
}

void DataSource::applyValues(const QVariantMap &values)
{
    if(m_message == nullptr)
    {
        return;
    }

    m_changes->Clear();

    for(auto it = values.cbegin(); it != values.cend(); ++it)
    {
        FieldModel* model = field(it.key());

        if(model == nullptr)
        {
            LOG_W(QString("DataSource ").append(m_dataType).append(": preset has unknown field ").append(it.key()));
            continue;
        }

        Reflection::write(*m_changes,Reflection::resolve(m_message->GetDescriptor(),it.key()),model->toStored(it.value()));
    }

    if(dirty())
    {
        apply();
    }
    else
    {
        ++m_revision;
        emit messageChanged();
    }
}

void DataSource::setValues(const QVariantMap &values)
{
    beginChanges();

    for(auto it = values.cbegin(); it != values.cend(); ++it)
    {
        FieldModel* model = field(it.key());

        if(model == nullptr)
        {
            LOG_W(QString("DataSource ").append(m_dataType).append(": preset has unknown field ").append(it.key()));
            continue;
        }

        /*
         * Not supported fields (e.g. not supported voltage planes) are not filled in
         */
        if(model->visible())
        {
            model->setValue(it.value());
        }
    }

    endChanges();
}

void DataSource::cancel()
{
    if(m_changes != nullptr)
    {
        m_changes->Clear();
        ++m_revision;
        emit messageChanged();
    }
}

QStringList DataSource::fieldPaths() const
{
    QStringList paths;

    if(m_message != nullptr)
    {
        Reflection::leafPaths(m_message->GetDescriptor(),{},paths);
    }

    return paths;
}

FieldModel *DataSource::field(const QString &path)
{
    const auto it = m_fields.find(path);

    if(it != m_fields.end())
    {
        return it->second;
    }

    if(m_message == nullptr)
    {
        return nullptr;
    }

    auto fields = Reflection::resolve(m_message->GetDescriptor(),path);

    if(fields.empty())
    {
        LOG_W(QString("DataSource ").append(m_dataType).append(": unknown field ").append(path));
        return nullptr;
    }

    auto* model = new FieldModel(*this,path,Reflection::descriptors(fields));

    model->setParent(this);
    m_fields.emplace(path,model);

    return model;
}

QVariant DataSource::value(const QString &path) const
{
    if(m_message == nullptr)
    {
        return {};
    }

    const auto fields = Reflection::resolve(m_message->GetDescriptor(),path);

    if(fields.empty())
    {
        return {};
    }

    if(Reflection::has(*m_changes,fields))
    {
        return Reflection::read(*m_changes,fields);
    }

    return Reflection::read(*m_message,fields);
}

bool DataSource::present(const QString &path) const
{
    if(m_message == nullptr)
    {
        return false;
    }

    const auto fields = Reflection::resolve(m_message->GetDescriptor(),path);

    return !fields.empty() && Reflection::has(*m_message,fields);
}

QVariant DataSource::daemonValue(const QString &path) const
{
    if(m_message == nullptr)
    {
        return {};
    }

    const auto fields = Reflection::resolve(m_message->GetDescriptor(),path);

    return fields.empty() ? QVariant() : Reflection::read(*m_message,fields);
}

void DataSource::clearChange(const QString &path)
{
    if(m_changes == nullptr)
    {
        return;
    }

    const auto fields = Reflection::resolve(m_message->GetDescriptor(),path);

    if(!fields.empty() && Reflection::has(*m_changes,fields))
    {
        Reflection::clear(*m_changes,fields);

        if(m_batchDepth > 0)
        {
            m_batchChanged = true;
            return;
        }

        ++m_revision;
        emit messageChanged();
    }
}

void DataSource::setValue(const QString &path, const QVariant &value, bool force)
{
    if(m_message == nullptr)
    {
        return;
    }

    const auto fields = Reflection::resolve(m_message->GetDescriptor(),path);

    if(fields.empty())
    {
        return;
    }

    /*
     * Value in the type of the field (QML sends int for uint32, ...)
     */
    std::unique_ptr<Message> probe(m_message->New());

    Reflection::write(*probe,fields,value);

    const QVariant normalized = Reflection::read(*probe,fields);

    if(!force && this->value(path) == normalized)
    {
        return;
    }

    /*
     * Back to the value from the daemon: no change
     */
    if(!force && Reflection::has(*m_message,fields) && Reflection::read(*m_message,fields) == normalized)
    {
        Reflection::clear(*m_changes,fields);
    }
    else
    {
        Reflection::write(*m_changes,fields,normalized);
    }

    if(m_batchDepth > 0)
    {
        m_batchChanged = true;
    }
    else if(m_autoApply)
    {
        apply();
    }
    else
    {
        ++m_revision;
        emit messageChanged();
    }
}

bool DataSource::sendCommand(const QVariantMap &values,const QJSValue& done)
{
    if(s_dataProvider == nullptr || m_message == nullptr)
    {
        return false;
    }

    const EnumValueDescriptor* type = legion::messages::DataType_descriptor()->FindValueByNumber(m_dataTypeValue);
    const Descriptor*          descriptor = type != nullptr ? DescriptorPool::generated_pool()->FindMessageTypeByName(type->options().GetExtension(legion::ui::command)) : nullptr;

    if(descriptor == nullptr)
    {
        setLastError(QString("Data type ").append(m_dataType).append(" has no command (legion.ui.command)"));
        return false;
    }

    const std::unique_ptr<Message> command = buildMessage(descriptor,values);

    std::string data;

    if(!command->SerializeToString(&data))
    {
        setLastError("Serialize of the command failed");
        return false;
    }

    QStringList fields = values.keys();

    fields.sort();

    Write write { QByteArray(data.data(),static_cast<qsizetype>(data.size())), true, done, fields };

    /*
     * In the order of the user: after the write which runs now; a newer value of the same fields replaces the waiting
     * one (latestCommandOnly)
     */
    if(m_writing && m_latestCommandOnly && !m_writes.empty() && m_writes.back().fields == write.fields)
    {
        m_writes.back() = std::move(write);
    }
    else if(m_writing)
    {
        m_writes.push_back(std::move(write));
    }
    else
    {
        startWrite(std::move(write));
    }

    return true;
}

void DataSource::setLatestCommandOnly(bool latest)
{
    if(latest != m_latestCommandOnly)
    {
        m_latestCommandOnly = latest;
        emit latestCommandOnlyChanged();
    }
}

void DataSource::reloadAllSources()
{
    reloadAll();
}

void DataSource::beginChanges()
{
    ++m_batchDepth;
}

void DataSource::endChanges()
{
    if(m_batchDepth == 0 || --m_batchDepth > 0 || !m_batchChanged)
    {
        return;
    }

    m_batchChanged = false;

    if(m_autoApply)
    {
        apply();
    }
    else
    {
        ++m_revision;
        emit messageChanged();
    }
}

bool DataSource::modified(const QString &path) const
{
    if(m_changes == nullptr)
    {
        return false;
    }

    const auto fields = Reflection::resolve(m_message->GetDescriptor(),path);

    return !fields.empty() && Reflection::has(*m_changes,fields);
}

QVariant DataSource::data(const QString &field) const
{
    if(m_message == nullptr)
    {
        return {};
    }

    const FieldDescriptor* descriptor = m_message->GetDescriptor()->FindFieldByName(field.toStdString());

    if(descriptor == nullptr)
    {
        LOG_W(QString("DataSource ").append(m_dataType).append(": message has unknown field ").append(field));
        return {};
    }

    return Reflection::toVariant(*m_message,descriptor);
}

QVariantList DataSource::repeatedValues(const QString &path) const
{
    if(m_message == nullptr)
    {
        return {};
    }

    const auto fields = Reflection::resolve(m_message->GetDescriptor(),path);

    if(!fields.empty() && !fields.back().field->is_repeated() && fields.back().field->cpp_type() == FieldDescriptor::CPPTYPE_STRING)
    {
        QVariantList values;

        for(const auto& value : value(path).toString().split(' ',Qt::SkipEmptyParts))
        {
            values.append(value);
        }

        return values;
    }

    return Reflection::repeatedValues(*m_message,fields);
}

QVariantMap DataSource::describeSaved(const QString &path) const
{
    QVariantMap result;

    if(m_message == nullptr)
    {
        return result;
    }

    const Reflection::FieldPath fieldPath = Reflection::resolve(m_message->GetDescriptor(),path);
    const Message*              parent    = Reflection::parent(*m_message,fieldPath);

    if(parent == nullptr || !fieldPath.back().field->is_repeated() || fieldPath.back().field->cpp_type() != FieldDescriptor::CPPTYPE_MESSAGE)
    {
        return result;
    }

    const google::protobuf::Reflection* reflection = parent->GetReflection();

    for(int index = 0; index < reflection->FieldSize(*parent,fieldPath.back().field); ++index)
    {
        const Message&    saved      = reflection->GetRepeatedMessage(*parent,fieldPath.back().field,index);
        const Descriptor* descriptor = saved.GetDescriptor();

        const FieldDescriptor* group    = descriptor->FindFieldByName("group");
        const FieldDescriptor* dataType = descriptor->FindFieldByName("data_type");
        const FieldDescriptor* bytes    = descriptor->FindFieldByName("message");

        if(group == nullptr || dataType == nullptr || bytes == nullptr)
        {
            continue;
        }

        /*
         * The message of the data type (legion.ui.message)
         */
        const EnumValueDescriptor* type = legion::messages::DataType_descriptor()->FindValueByNumber(static_cast<int>(saved.GetReflection()->GetUInt32(saved,dataType)));

        if(type == nullptr)
        {
            continue;
        }

        const Descriptor* messageType = DescriptorPool::generated_pool()->FindMessageTypeByName(type->options().GetExtension(legion::ui::message));

        if(messageType == nullptr)
        {
            continue;
        }

        std::unique_ptr<Message> message(MessageFactory::generated_factory()->GetPrototype(messageType)->New());
        const std::string        data = saved.GetReflection()->GetString(saved,bytes);

        if(!message->ParseFromString(data))
        {
            continue;
        }

        const QStringList lines = SettingsDescription::describe(*message);

        if(!lines.isEmpty())
        {
            result.insert(QString::fromStdString(saved.GetReflection()->GetString(saved,group)),lines);
        }
    }

    return result;
}

int DataSource::count(const QString &path) const
{
    if(m_message == nullptr)
    {
        return 0;
    }

    return Reflection::count(*m_message,Reflection::resolve(m_message->GetDescriptor(),path));
}

const Descriptor *DataSource::descriptor() const
{
    return m_message != nullptr ? m_message->GetDescriptor() : nullptr;
}

void DataSource::setLastError(const QString &error)
{
    if(error != m_lastError)
    {
        m_lastError = error;
        emit lastErrorChanged();
    }

    if(!error.isEmpty())
    {
        emit failed(error);
    }
}

std::unique_ptr<Message> DataSource::buildMessage(const Descriptor *descriptor, const QVariantMap &values) const
{
    std::unique_ptr<Message> message(MessageFactory::generated_factory()->GetPrototype(descriptor)->New());

    for(auto it = values.cbegin(); it != values.cend(); ++it)
    {
        QVariant value = it.value();

        /*
         * Whole message / repeated field (RGB_CONTROLLER led_group_effects): object or array of the values
         */
        if(value.typeId() == QMetaType::QVariantList || value.typeId() == QMetaType::QVariantMap)
        {
            QStringList unknown;
            Reflection::fromVariant(*message,QVariantMap{ { it.key(), value } },&unknown);

            for(const auto& name : unknown)
            {
                LOG_W(QString("DataSource ").append(m_dataType).append(": message has unknown field ").append(name));
            }

            continue;
        }

        const auto fields = Reflection::resolve(descriptor,it.key());

        if(fields.empty())
        {
            LOG_W(QString("DataSource ").append(m_dataType).append(": message has unknown field ").append(it.key()));
            continue;
        }

        /*
         * Enum value by name ("LOAD")
         */
        const FieldDescriptor* leaf = fields.back().field;

        if(leaf->cpp_type() == FieldDescriptor::CPPTYPE_ENUM && value.typeId() == QMetaType::QString)
        {
            const EnumValueDescriptor* enumValue = leaf->enum_type()->FindValueByName(value.toString().toStdString());

            if(enumValue == nullptr)
            {
                LOG_W(QString("DataSource ").append(m_dataType).append(": unknown enum value ").append(value.toString()));
                continue;
            }

            value = enumValue->number();
        }

        Reflection::write(*message,fields,value);
    }

    return message;
}

QVariantMap DataSource::request() const
{
    return m_requestValues;
}

void DataSource::setRequest(const QVariantMap &request)
{
    if(request == m_requestValues)
    {
        return;
    }

    m_requestValues = request;
    updateRequestData();

    emit requestChanged();

    reload();
}

/*
 * Request message of GET from the values (also when the data type is set after the request)
 */
void DataSource::updateRequestData()
{
    m_requestData.clear();

    if(m_requestValues.isEmpty() || m_dataTypeValue < 0)
    {
        return;
    }

    const EnumValueDescriptor* type       = legion::messages::DataType_descriptor()->FindValueByNumber(m_dataTypeValue);
    const Descriptor*          descriptor = type != nullptr ? DescriptorPool::generated_pool()->FindMessageTypeByName(type->options().GetExtension(legion::ui::request)) : nullptr;

    if(descriptor == nullptr)
    {
        setLastError(QString("Data type ").append(m_dataType).append(" has no request (legion.ui.request)"));
        return;
    }

    std::string data;

    if(buildMessage(descriptor,m_requestValues)->SerializeToString(&data))
    {
        m_requestData = QByteArray(data.data(),static_cast<qsizetype>(data.size()));
    }
}

}
