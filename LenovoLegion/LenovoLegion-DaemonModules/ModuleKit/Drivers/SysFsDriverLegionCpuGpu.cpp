// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */

#include "SysFsDriverLegionCpuGpu.h"

#include "../FileIO.h"
#include "../KitLog.h"

namespace LenovoLegionDaemon::Kit {

SysFsDriverLegionCpuGpu::SysFsDriverLegionCpuGpu(const char* driverName,const char* sysName) :
    SysFsDriver(driverName,std::filesystem::path("/sys/class/legion-firmware-attributes/").append(sysName).append("attributes/"),{SUBSYSTEM,{"EVENT_TYPE","EVENT_VALUE"}},MODULE_NAME),
    m_sysName(sysName)
{}


void SysFsDriverLegionCpuGpu::init()
{
    LOG_T(__PRETTY_FUNCTION__);

    clean();

    if(!std::filesystem::is_directory(m_path))
    {
        return;
    }

    /*
     * Only the limits supported by the firmware are registered by the kernel driver, default_value is optional
     */
    for(const auto& entry : std::filesystem::directory_iterator(m_path))
    {
        if(!entry.is_directory())
        {
            continue;
        }

        const QString limit = QString::fromStdString(entry.path().filename().string());

        LOG_D(QString("Found Legion CPU / GPU method limit in path: ") + entry.path().c_str());

        for(const char* file : {"current_value","default_value","min_value","max_value","scalar_increment","supported"})
        {
            const std::filesystem::path path = std::filesystem::path(entry.path()).append(file);

            if(std::filesystem::exists(path))
            {
                m_descriptor[limit + "_" + file] = path;
            }
        }
    }
}

void SysFsDriverLegionCpuGpu::handleKernelEvent(const KernelEvent::Event &event)
{
    /*
     * The subsystem (class) is shared by all firmware attribute devices of the Lenovo driver
     */
    if(event.m_sysName != m_sysName)
    {
        return;
    }

    LOG_D(__PRETTY_FUNCTION__ + QString(": Kernel event received ACTION=") + event.m_action + ", SYSNAME=" + event.m_sysName + ", SUBSYSTEM=" + event.m_subSystem + ", DEVPATH=" + event.m_devPath);

    if(event.m_action == "add")
    {
        init();
        return;
    }

    if(event.m_action == "remove")
    {
        clean();
        return;
    }

    if(m_blockKernelEvent)
    {
        LOG_T(QString("Kernel event blocked for driver: ") + m_name);
        return;
    }

    if(event.m_action == "change")
    {
        emit kernelEvent({
            .m_driverName = m_name,
            .m_action = SubsystemEvent::Action::CHANGED,
            .m_DriverSpecificEventType = event.m_properties.value("EVENT_TYPE", ""),
            .m_DriverSpecificEventValue = event.m_properties.value("EVENT_VALUE", "")
        });
    }
}


namespace {

std::optional<quint32> optionalNumber(const std::filesystem::path& path)
{
    const auto value = path.empty() ? std::nullopt : FileIO::readOptional(path);

    return value ? std::optional<quint32>(value->trimmed().toUInt()) : std::nullopt;
}

}

quint32 SysFsDriverLegionCpuGpu::CpuGpu::Limit::value() const             { return FileIO::read(m_current_value).toUInt(); }
std::optional<quint32> SysFsDriverLegionCpuGpu::CpuGpu::Limit::optionalValue() const { return optionalNumber(m_current_value); }
quint32 SysFsDriverLegionCpuGpu::CpuGpu::Limit::minValue() const          { return FileIO::read(m_min_value).toUInt(); }
quint32 SysFsDriverLegionCpuGpu::CpuGpu::Limit::maxValue() const          { return FileIO::read(m_max_value).toUInt(); }
quint32 SysFsDriverLegionCpuGpu::CpuGpu::Limit::step() const              { return FileIO::read(m_scalar_increment).toUInt(); }
std::optional<quint32> SysFsDriverLegionCpuGpu::CpuGpu::Limit::optionalStep() const  { return optionalNumber(m_scalar_increment); }
quint32 SysFsDriverLegionCpuGpu::CpuGpu::Limit::capability() const        { return FileIO::read(m_supported).toUInt(); }

void SysFsDriverLegionCpuGpu::CpuGpu::Limit::set(quint32 value) const
{
    FileIO::write(m_current_value,value);
}

std::map<ThermalMode,quint32> SysFsDriverLegionCpuGpu::CpuGpu::Limit::defaults() const
{
    std::map<ThermalMode,quint32> defaults;

    if(m_default_value.empty())
    {
        return defaults;
    }

    const QString text = FileIO::read(m_default_value);

    if(!text.contains('='))
    {
        defaults[ThermalMode::Custom] = text.toUInt();
    }

    for(const QString& pair : text.split(',',Qt::SkipEmptyParts))
    {
        const auto modeValue = pair.split('=');
        bool       modeOk    = false;
        bool       valueOk   = false;

        if(modeValue.size() != 2)
        {
            continue;
        }

        const int     mode  = modeValue.at(0).trimmed().toInt(&modeOk);
        const quint32 value = modeValue.at(1).trimmed().toUInt(&valueOk);

        if(modeOk && valueOk)
        {
            defaults[static_cast<ThermalMode>(mode)] = value;
        }
    }

    return defaults;
}

}
