// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDriver.h"

namespace LenovoLegionDaemon::Kit {

SysFsDriver::SysFsDriver(const QString& name,const std::filesystem::path& path,const KernelEvent::Filter& filter,QString module) :
    m_name(name),
    m_path(path),
    m_module(module.isEmpty() ? name : module)
{
    addKernelEventFilter(filter);
}

void SysFsDriver::addKernelEventFilter(const KernelEvent::Filter &filter)
{
    if(!filter.m_subSystem.isEmpty())
    {
        m_filters.push_back(filter);
    }
}

void SysFsDriver::clean()
{
    m_descriptor.clear();
    m_descriptorsInVector.clear();
    m_notAvailableReason.clear();
}

void SysFsDriver::setNotAvailable(const QString& reason)
{
    m_descriptor.clear();
    m_descriptorsInVector.clear();
    m_notAvailableReason = reason;
}

bool SysFsDriver::isLoaded() const
{
    return !m_descriptor.empty() || !m_descriptorsInVector.empty();
}

QSet<QString> SysFsDriver::requiredKeys() const
{
    const QList<QString> keys = m_descriptor.keys();

    return QSet<QString>(keys.cbegin(),keys.cend());
}

void SysFsDriver::validate() const
{
    /*
     * Not there (an expected state, not an error): nothing to check
     */
    if(!m_notAvailableReason.isEmpty())
    {
        return;
    }

    for (const QString& key : requiredKeys()) {
        if(!m_descriptor.contains(key))
        {
            THROW_EXCEPTION(exception_T,ERROR_CODES::VALIDATION_ERROR,std::string("Driver ").append(m_name.toStdString()).append(": ").append(key.toStdString()).append(" not found"));
        }

        if(const std::filesystem::path path = m_descriptor.value(key); !std::filesystem::exists(path))
        {
            THROW_EXCEPTION(exception_T,ERROR_CODES::VALIDATION_ERROR,std::string("Driver not found in path: ").append(path.string()));
        }
    }

    for (const auto& descriptor : m_descriptorsInVector) {
        for (const auto& path : descriptor) {
            if(!std::filesystem::exists(path))
            {
                THROW_EXCEPTION(exception_T,ERROR_CODES::VALIDATION_ERROR,std::string("Driver not found in path: ").append(path.string()));
            }
        }
    }
}

void SysFsDriver::handleKernelEvent(const KernelEvent::Event &)
{}

void SysFsDriver::blockKernelEvent(bool block)
{
    m_blockKernelEvent = block;
}

void SysFsDriver::setEventSink(EventSink sink)
{
    m_sink = std::move(sink);
}

void SysFsDriver::kernelEvent(const SubsystemEvent &event)
{
    if(m_sink)
    {
        m_sink(event);
    }
}

const SysFsDriver::DescriptorsInVectorType &SysFsDriver::descriptorsInVector() const
{
    if(m_descriptorsInVector.empty())
    {
        THROW_EXCEPTION(exception_T,ERROR_CODES::DRIVER_NOT_AVAILABLE,"Driver " + m_name.toStdString() + " is not loaded !");
    }

    for (const auto& descriptor : m_descriptorsInVector) {

        if(descriptor.isEmpty())
        {
            THROW_EXCEPTION(exception_T,ERROR_CODES::DRIVER_NOT_AVAILABLE,"Driver " + m_name.toStdString() + " is not loaded !");
        }
    }

    return m_descriptorsInVector;
}

const SysFsDriver::DescriptorType &SysFsDriver::desriptor() const
{
    if(m_descriptor.empty())
    {
        THROW_EXCEPTION(exception_T,ERROR_CODES::DRIVER_NOT_AVAILABLE,"Driver " + m_name.toStdString() + " is not loaded !");
    }

    return m_descriptor;
}

}
