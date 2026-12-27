// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDriverIntelPowercapRapl.h"

#include "../KitLog.h"
#include <SysFs.h>
#include "../FileIO.h"

namespace LenovoLegionDaemon::Kit {


SysFsDriverIntelPowercapRapl::SysFsDriverIntelPowercapRapl() : SysFsDriver(DRIVER_NAME,"/sys/class/powercap/",{"powercap",{}}) {}

void SysFsDriverIntelPowercapRapl::init()
{
    LOG_T(__PRETTY_FUNCTION__);

    clean();

    /*
     * The package domains (the keys of the MMIO one with the prefix mmio_), the files of a constraint only when the
     * kernel has it
     */
    for(const auto& [domain,prefix] : std::initializer_list<std::pair<const char*,QString>> { { "intel-rapl:0", "" }, { "intel-rapl-mmio:0", "mmio_" } })
    {
        const std::filesystem::path path = std::filesystem::path(m_path).append(domain);

        if(!std::filesystem::exists(path))
        {
            LOG_T(QString("Intel Powercap RAPL domain not found: ") + path.c_str());
            continue;
        }

        LOG_D(QString("Found Intel Powercap RAPL domain in path: ") + path.c_str());

        for(const auto& [constraint,name] : std::initializer_list<std::pair<const char*,const char*>> { { "constraint_0_", "ltp_" }, { "constraint_1_", "stp_" },
                                                                                                         { "constraint_2_", "pp_" } })
        {
            for(const char* file : {"max_power_uw","time_window_us","name","power_limit_uw"})
            {
                if(const std::filesystem::path constraintFile = std::filesystem::path(path).append(std::string(constraint).append(file));
                   std::filesystem::exists(constraintFile))
                {
                    m_descriptor[prefix + name + file] = constraintFile;
                }
            }
        }

        m_descriptor[prefix + "max_energy_range"]  = std::filesystem::path(path).append("max_energy_range_uj");
        m_descriptor[prefix + "powercapCPUEnergy"] = std::filesystem::path(path).append("energy_uj");
        m_descriptor[prefix + "enabled"]           = std::filesystem::path(path).append("enabled");
    }
}

void SysFsDriverIntelPowercapRapl::handleKernelEvent(const KernelEvent::Event &event)
{
    LOG_D(__PRETTY_FUNCTION__ + QString(": Kernel event received ACTION=") + event.m_action + ", DRIVER=" + event.m_driver + ", SYSNAME=" + event.m_sysName + ", SUBSYSTEM=" + event.m_subSystem + ", DEVPATH=" + event.m_devPath);

    if(m_blockKernelEvent)
    {
        LOG_T(QString("Kernel event blocked for driver: ") + m_name);
        return;
    }

    if(event.m_sysName == "intel-rapl:0")
    {
        init();
        validate();

        emit kernelEvent({
            .m_driverName = DRIVER_NAME,
            .m_action = SubsystemEvent::Action::RELOADED,
            .m_DriverSpecificEventType = "reloaded",
            .m_DriverSpecificEventValue = {}
        });
    }
}



namespace {

bool writeValue(const std::filesystem::path& path,quint64 value,QString& error)
{
    if(path.empty())
    {
        error = "the file is not available";
        return false;
    }

    std::error_code                  ec;
    const std::filesystem::perms     original = std::filesystem::status(path,ec).permissions();
    const bool                       readOnly = !ec && (original & std::filesystem::perms::owner_write) == std::filesystem::perms::none;

    if(readOnly)
    {
        std::filesystem::permissions(path,std::filesystem::perms::owner_write,std::filesystem::perm_options::add,ec);

        if(ec)
        {
            error = QString(path.c_str()).append(": write permission not added: ").append(QString::fromStdString(ec.message()));
            return false;
        }
    }

    QString    writeError;
    const bool written = Module::SysFs::write(path,static_cast<qint64>(value),&writeError);

    if(!written)
    {
        error = QString(path.c_str()).append(" = ").append(QString::number(value)).append(": ").append(writeError);
    }

    if(readOnly)
    {
        std::filesystem::permissions(path,original,std::filesystem::perm_options::replace,ec);

        if(ec)
        {
            LOG_E(QString(path.c_str()).append(": read-only permissions not restored: ").append(QString::fromStdString(ec.message())));
        }
    }

    return written;
}

std::optional<quint64> optionalNumber(const std::filesystem::path& path)
{
    bool       ok    = false;
    const auto text  = path.empty() ? std::nullopt : FileIO::readOptional(path);
    const auto value = text ? text->trimmed().toULongLong(&ok) : 0;

    return ok ? std::optional<quint64>(value) : std::nullopt;
}

}

bool SysFsDriverIntelPowercapRapl::Rapl::Constraint::setPowerLimitUw(quint64 microwatts,QString& error) const
{
    return writeValue(m_power_limit_uw,microwatts,error);
}

bool SysFsDriverIntelPowercapRapl::Rapl::Constraint::setTimeWindowUs(quint64 microseconds,QString& error) const
{
    return writeValue(m_time_window_us,microseconds,error);
}

quint64 SysFsDriverIntelPowercapRapl::Rapl::Domain::energy() const
{
    return FileIO::read(m_energy_uj).toULongLong();
}

std::optional<quint64> SysFsDriverIntelPowercapRapl::Rapl::Domain::optionalEnergy() const
{
    return optionalNumber(m_energy_uj);
}

std::optional<quint64> SysFsDriverIntelPowercapRapl::Rapl::Domain::maxEnergyRange() const
{
    return optionalNumber(m_max_energy_range_uj);
}

std::optional<bool> SysFsDriverIntelPowercapRapl::Rapl::Domain::enabled() const
{
    return m_enabled.empty() ? std::nullopt : std::optional<bool>(FileIO::read(m_enabled).trimmed() == "1");
}

bool SysFsDriverIntelPowercapRapl::Rapl::Domain::enable(QString& error) const
{
    return writeValue(m_enabled,1,error);
}

}
