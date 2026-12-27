// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "ModuleDataProviderAdapter.h"
#include "ModuleHost.h"
#include "ModuleSettingsStorage.h"

#include <Core/LoggerHolder.h>

#include <limits>

namespace LenovoLegionDaemon {

ModuleDataProviderAdapter::ModuleDataProviderAdapter(const Definition &definition, SysFsDriverManager *sysFsDriverManager, QObject *parent) :
    DataProvider(parent,checkInfo(definition.m_info != nullptr ? definition.m_info() : nullptr)),
    m_info(definition.m_info()),
    m_destroy(definition.m_destroy),
    m_host(new ModuleHost(m_info->name,sysFsDriverManager,this)),
    m_module(nullptr),
    m_state(State::CREATED)
{
    if(definition.m_create == nullptr || definition.m_destroy == nullptr)
    {
        THROW_EXCEPTION(exception_T,ERROR_CODES::INVALID_MODULE,QString("Module ").append(m_info->name).append(" has no create/destroy function !").toStdString().c_str());
    }

    m_module = definition.m_create(*m_host);

    if(m_module == nullptr)
    {
        THROW_EXCEPTION(exception_T,ERROR_CODES::INVALID_MODULE,QString("Module ").append(m_info->name).append(" was not created !").toStdString().c_str());
    }

    m_host->setModule(m_module);

    connect(m_host,&ModuleHost::notification,this,&DataProvider::notification);

    /*
     * A change the framework does not see (e.g. a key of the device), the module of a device without memory saves it
     */
    connect(m_host,&ModuleHost::saveSettingsRequested,this,[this] {
        if(settingsPolicy().deviceMemory)
        {
            saveSettings({});
        }
    });

    connect(m_host,&ModuleHost::hardwareAppeared,this,[this] {
        if(s_hardwareHandler)
        {
            s_hardwareHandler(*this);
        }
    });

    connect(m_host,&ModuleHost::automationHeld,this,[this](bool hold) {
        if(s_automationHoldHandler)
        {
            s_automationHoldHandler(*this,hold);
        }
    });

    LOG_D(QString("Module ").append(m_info->name).append(" version=").append(m_info->version).append(" created, dataType=").append(QString::number(m_dataType)));
}

void ModuleDataProviderAdapter::setHardwareHandler(std::function<void(ModuleDataProviderAdapter&)> handler)
{
    s_hardwareHandler = std::move(handler);
}

void ModuleDataProviderAdapter::setAutomationHoldHandler(std::function<void(ModuleDataProviderAdapter&,bool)> handler)
{
    s_automationHoldHandler = std::move(handler);
}

const Module::Info &ModuleDataProviderAdapter::info() const
{
    return *m_info;
}

bool ModuleDataProviderAdapter::running() const
{
    return m_state == State::RUNNING;
}

QString ModuleDataProviderAdapter::error() const
{
    switch(m_state)
    {
    case State::RUNNING: return {};
    case State::CREATED: return "not initialized";
    case State::FAILED:  return m_host->lastError().isEmpty() ? QString("initialization failed") : m_host->lastError();
    }

    return {};
}

Module::IModule::SettingsPolicy ModuleDataProviderAdapter::settingsPolicy() const
{
    Module::IModule::SettingsPolicy policy {};

    if(m_state == State::RUNNING)
    {
        m_host->callModule("settings policy",[this,&policy] { policy = m_module->settingsPolicy(); });
    }

    if(m_state != State::RUNNING)
    {
        policy.persistent = false;
    }

    return policy;
}

ModuleDataProviderAdapter::~ModuleDataProviderAdapter()
{
    m_host->setModule(nullptr);
    m_host->release();

    if(m_module != nullptr)
    {
        m_destroy(m_module);
        m_module = nullptr;
    }
}

QByteArray ModuleDataProviderAdapter::serializeAndGetData()
{
    return serializeAndGetData({});
}

QByteArray ModuleDataProviderAdapter::serializeAndGetData(const QByteArray &data)
{
    checkRunning();

    return m_module->get(data);
}

QByteArray ModuleDataProviderAdapter::deserializeAndSetData(const QByteArray &data)
{
    checkRunning();

    QByteArray result = m_module->set(data);

    /*
     * The device keeps no state: every change is saved at once (also without "save settings on exit")
     */
    if(settingsPolicy().deviceMemory)
    {
        saveSettings({});
    }

    return result;
}

void ModuleDataProviderAdapter::init()
{
    clean();

    if(m_host->callModule("init",[this] { m_module->init(); }))
    {
        m_state = State::RUNNING;
        LOG_D(QString("Module ").append(m_info->name).append(" is running, available=").append(m_module->isAvailable() ? "true" : "false"));
    }
    else
    {
        m_state = State::FAILED;
        m_host->release();
        LOG_E(QString("Module ").append(m_info->name).append(" initialization failed, module is disabled !"));
    }
}

void ModuleDataProviderAdapter::clean()
{
    if(m_state == State::RUNNING)
    {
        m_host->callModule("clean",[this] { m_module->clean(); });
    }

    m_host->release();

    m_state = State::CREATED;
}

void ModuleDataProviderAdapter::loadSettings()
{
    loadSettings({});
}

void ModuleDataProviderAdapter::saveSettings()
{
    saveSettings({});
}

bool ModuleDataProviderAdapter::loadSettings(const QString &prefix)
{
    if(!settingsPolicy().persistent)
    {
        return true;
    }

    bool loaded;

    {
        ModuleSettingsStorage storage(QString(prefix).append(settingsGroup()));

        loaded = m_host->callModule("load settings",[this,&storage] { m_module->loadSettings(storage); });
    }

    /*
     * A loaded profile is the new state of a device without memory (kept after a restart of the daemon)
     */
    if(!prefix.isEmpty() && settingsPolicy().deviceMemory)
    {
        saveSettings({});
    }

    return loaded;
}

void ModuleDataProviderAdapter::checkSettings(const QString &prefix)
{
    if(!settingsPolicy().persistent)
    {
        return;
    }

    ModuleSettingsStorage storage(QString(prefix).append(settingsGroup()));

    m_host->callModule("check settings",[this,&storage] { m_module->checkSettings(storage); });
}

QByteArray ModuleDataProviderAdapter::savedSettings(const QString &prefix)
{
    QByteArray message;

    if(!settingsPolicy().persistent)
    {
        return message;
    }

    ModuleSettingsStorage storage(QString(prefix).append(settingsGroup()));

    m_host->callModule("saved settings",[this,&storage,&message] { message = m_module->savedSettings(storage); });

    return message;
}

QString ModuleDataProviderAdapter::lastSettingsError() const
{
    return m_host->lastError();
}

void ModuleDataProviderAdapter::loadState()
{
    if(!settingsPolicy().persistent || !settingsPolicy().deviceMemory)
    {
        return;
    }

    ModuleSettingsStorage storage(settingsGroup());

    m_host->callModule("load state",[this,&storage] { m_module->loadState(storage); });
}

void ModuleDataProviderAdapter::saveSettings(const QString &prefix)
{
    if(!settingsPolicy().persistent)
    {
        return;
    }

    ModuleSettingsStorage storage(QString(prefix).append(settingsGroup()));

    m_host->callModule("save settings",[this,&storage] { m_module->saveSettings(storage); });
}

quint8 ModuleDataProviderAdapter::checkInfo(const Module::Info *info)
{
    if(info == nullptr || info->name == nullptr || info->version == nullptr)
    {
        THROW_EXCEPTION(exception_T,ERROR_CODES::INVALID_MODULE,"Module has no valid info !");
    }

    if(info->abiVersion != Module::ABI_VERSION)
    {
        THROW_EXCEPTION(exception_T,ERROR_CODES::INVALID_MODULE,QString("Module ").append(info->name).append(" has ABI version ").append(QString::number(info->abiVersion)).append(", expected ").append(QString::number(Module::ABI_VERSION)).append(" !").toStdString().c_str());
    }

    /*
     * Dynamic data types are not supported yet (LIST_MODULES)
     */
    if(info->legacyDataType < 0 || info->legacyDataType > std::numeric_limits<quint8>::max())
    {
        THROW_EXCEPTION(exception_T,ERROR_CODES::INVALID_MODULE,QString("Module ").append(info->name).append(" has no valid legacy data type !").toStdString().c_str());
    }

    return static_cast<quint8>(info->legacyDataType);
}

void ModuleDataProviderAdapter::checkRunning() const
{
    if(m_state != State::RUNNING)
    {
        throw Module::Error(std::string("Module ").append(m_info->name).append(" is not running !"));
    }
}

QString ModuleDataProviderAdapter::settingsGroup() const
{
    return m_info->settingsGroup != nullptr ? QString(m_info->settingsGroup) : QString(m_info->name);
}

}
