// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */

#include "SysFsDriverLegionLighting.h"

#include "../FileIO.h"
#include "../KitLog.h"

namespace LenovoLegionDaemon::Kit {

SysFsDriverLegionLighting::SysFsDriverLegionLighting() : SysFsDriver(DRIVER_NAME,"/sys/class/legion-firmware-attributes/legion-wmi-lighting-0/attributes/",{SUBSYSTEM,{"EVENT_TYPE","EVENT_VALUE"}},MODULE_NAME)
{}


void SysFsDriverLegionLighting::init()
{
    LOG_T(__PRETTY_FUNCTION__);

    clean();

    for(const char* feature : {"logo_light","ports_light","keyboard_backlight"})
    {
        const std::filesystem::path path = std::filesystem::path(m_path).append(feature);

        if(std::filesystem::exists(path))
        {
            LOG_D(QString("Found Legion firmware light in path: ") + path.c_str());

            m_descriptor[QString(feature) + "_current_value"] = std::filesystem::path(path).append("current_value");
            m_descriptor[QString(feature) + "_supported"]     = std::filesystem::path(path).append("supported");

            if(std::filesystem::exists(std::filesystem::path(path).append("max_value")))
            {
                m_descriptor[QString(feature) + "_max_value"] = std::filesystem::path(path).append("max_value");
            }
        }
    }
}

void SysFsDriverLegionLighting::handleKernelEvent(const KernelEvent::Event &event)
{
    /*
     * The subsystem (class) is shared by all firmware attribute devices of the Lenovo driver
     */
    if(event.m_sysName != SYS_NAME)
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
            .m_driverName = DRIVER_NAME,
            .m_action = SubsystemEvent::Action::CHANGED,
            .m_DriverSpecificEventType = event.m_properties.value("EVENT_TYPE", ""),
            .m_DriverSpecificEventValue = event.m_properties.value("EVENT_VALUE", "")
        });
    }
}


bool SysFsDriverLegionLighting::Lighting::Light::supported() const { return FileIO::read(m_supported).toUShort() == 1; }
bool SysFsDriverLegionLighting::Lighting::Light::enabled() const   { return FileIO::read(m_current_value).toUShort() == 1; }

void SysFsDriverLegionLighting::Lighting::Light::setEnabled(bool enabled) const
{
    FileIO::write(m_current_value,enabled);
}

quint32 SysFsDriverLegionLighting::Lighting::Backlight::level() const
{
    return FileIO::read(m_current_value).toUInt();
}

void SysFsDriverLegionLighting::Lighting::Backlight::setLevel(quint32 level) const
{
    FileIO::write(m_current_value,level);
}

std::optional<quint32> SysFsDriverLegionLighting::Lighting::Backlight::maxLevel() const
{
    const auto max = m_max_value.empty() ? std::nullopt : FileIO::readOptional(m_max_value);

    return max ? std::optional<quint32>(max->trimmed().toUInt()) : std::nullopt;
}

}
