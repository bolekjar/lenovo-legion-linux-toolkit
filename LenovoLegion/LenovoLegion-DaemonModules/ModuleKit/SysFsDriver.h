// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

/*
 * Sysfs driver of a daemon module (internal part of the module, not shared at runtime).
 * Same interface as the daemon SysFsDriver, without QObject: kernelEvent() is a plain method
 * ("emit kernelEvent(...)" still works, emit is an empty Qt macro) delivered to the owning module.
 */

#include "KitException.h"
#include "KitLog.h"

#include <ModuleTypes.h>

#include <QMap>
#include <QSet>
#include <QString>
#include <QVector>

#include <filesystem>
#include <functional>

namespace LenovoLegionDaemon::Kit {

class SysFsDriver
{
public:

    using exception_T = DriverException;

    enum ERROR_CODES : int {
        VALIDATION_ERROR     = -1,
        DRIVER_NOT_AVAILABLE = -2,
    };

    using DescriptorType              = QMap<QString,std::filesystem::path>;
    using DescriptorsInVectorType     = QVector<DescriptorType>;

    struct KernelEvent
    {
        using Filter = Module::KernelEvent::Filter;
        using Event  = Module::KernelEvent;
    };

    struct SubsystemEvent
    {
        enum Action : int
        {
            RELOADED        = 0,
            CHANGED         = 1,
            DRIVER_SPECIFIC = 2
        };

        QString m_driverName;
        Action  m_action;
        QString m_DriverSpecificEventType;
        QString m_DriverSpecificEventValue;
    };

    using EventSink = std::function<void(const SubsystemEvent& event)>;

public:

    SysFsDriver(const QString & name,const std::filesystem::path& path,const KernelEvent::Filter& filter = KernelEvent::Filter(),QString module = QString());
    virtual ~SysFsDriver() = default;

    SysFsDriver(const SysFsDriver&)            = delete;
    SysFsDriver& operator=(const SysFsDriver&) = delete;

    virtual void init() = 0;
    virtual void clean();
    virtual bool isLoaded()         const;
    virtual void validate()         const;

    /*
     * The keys of the descriptor validate() checks (in the descriptor and existing), by default all of them; a driver with
     * optional parts tells only the required ones, its view asks for the others (ModulesDesign.md 2.7)
     */
    virtual QSet<QString> requiredKeys() const;

    /*
     * Why the driver is not available, empty when it was found (or a driver which does not tell it): set by init() when
     * the hardware or the kernel driver is not there, an expected state, not an error (e.g. the dGPU switched off in the
     * BIOS); validate() checks nothing then, the manager logs it as debug. clean() removes it.
     */
    const QString& notAvailableReason() const { return m_notAvailableReason; }
    virtual void handleKernelEvent(const KernelEvent::Event& event);
    virtual void blockKernelEvent(bool block);

    virtual const DescriptorType& desriptor() const;
    virtual const DescriptorsInVectorType& descriptorsInVector() const;

    /*
     * Receiver of driver events (set by SysFsDriverManager)
     */
    void setEventSink(EventSink sink);

protected:

    /*
     * Driver event, delivered to the module
     */
    void kernelEvent(const SubsystemEvent& event);

    /*
     * Kernel events of another subsystem too (e.g. the PCI device and its DRM nodes), in the constructor of the driver
     */
    void addKernelEventFilter(const KernelEvent::Filter& filter);

    // init(): the hardware or the kernel driver is not there (the descriptor stays empty), why
    void setNotAvailable(const QString& reason);

protected:

    DescriptorType          m_descriptor;
    DescriptorsInVectorType m_descriptorsInVector;
    bool                    m_blockKernelEvent = false;

public:

    const QString               m_name;
    const std::filesystem::path m_path;
    /*
     * Subsystems of the kernel events (handleKernelEvent): the filter of the constructor and the added ones
     */
    const QVector<KernelEvent::Filter>& filters() const { return m_filters; }
    const QString               m_module;

private:

    EventSink                   m_sink;
    QVector<KernelEvent::Filter> m_filters;
    QString                     m_notAvailableReason;
};

}
