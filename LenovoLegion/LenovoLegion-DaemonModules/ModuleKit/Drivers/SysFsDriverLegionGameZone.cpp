// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */

#include "SysFsDriverLegionGameZone.h"
#include "../FileIO.h"

#include "../KitLog.h"

#include <SysFs.h>

#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QTextStream>

#include <algorithm>
#include <vector>

#include <unistd.h>



namespace LenovoLegionDaemon::Kit {

SysFsDriverLegionGameZone::SysFsDriverLegionGameZone() : SysFsDriver(DRIVER_NAME,"/sys/class/legion-firmware-attributes/legion-wmi-gamezone-0/attributes/",{"wmi",{"EVENT_TYPE","EVENT_VALUE","LEGION_REFUSED","LEGION_REFUSED_PID","LEGION_REFUSED_MODE"}},MODULE_NAME)
{
    // The dGPU removed from the PCI bus by the firmware (iGPU only) and plugged in again
    addKernelEventFilter({"pci",{}});
}


void SysFsDriverLegionGameZone::init()
{
    LOG_T(__PRETTY_FUNCTION__);

    clean();

    std::filesystem::path path = std::filesystem::path(m_path).append("smart_fan");
    if(std::filesystem::exists(path))
    {
        LOG_D(QString("Found Legion Game Zone smart fan driver in path: ") + path.c_str());

        m_descriptor["smart_fan_current_value"] = std::filesystem::path(path).append("current_value");
        m_descriptor["smart_fan_display_name"] = std::filesystem::path(path).append("display_name");
        m_descriptor["smart_fan_supported"] = std::filesystem::path(path).append("supported");
        m_descriptor["smart_fan_extreme_supported"] = std::filesystem::path(path).append("extreme_supported");

        // The writers of the thermal mode (an older kernel module has not them)
        if(std::filesystem::exists(std::filesystem::path(path).append("last_writer")))
        {
            m_descriptor["smart_fan_owner"] = std::filesystem::path(path).append("owner");
            m_descriptor["smart_fan_last_writer"] = std::filesystem::path(path).append("last_writer");
            m_descriptor["smart_fan_last_refused"] = std::filesystem::path(path).append("last_refused");
        }
    }

    path = std::filesystem::path(m_path).append("disable_tp");
    if(std::filesystem::exists(path))
    {
        LOG_D(QString("Found Legion Game Zone disable tp driver in path: ") + path.c_str());

        m_descriptor["disable_tp_current_value"] = std::filesystem::path(path).append("current_value");
        m_descriptor["disable_tp_display_name"] = std::filesystem::path(path).append("display_name");
        m_descriptor["disable_tp_supported"] = std::filesystem::path(path).append("supported");
    }

    path = std::filesystem::path(m_path).append("disable_win_key");
    if(std::filesystem::exists(path))
    {
        LOG_D(QString("Found Legion Game Zone disable win key driver in path: ") + path.c_str());

        m_descriptor["disable_win_key_current_value"] = std::filesystem::path(path).append("current_value");
        m_descriptor["disable_win_key_display_name"] = std::filesystem::path(path).append("display_name");
        m_descriptor["disable_win_key_supported"] = std::filesystem::path(path).append("supported");
    }

    path = std::filesystem::path(m_path).append("gsync");
    if(std::filesystem::exists(path))
    {
        LOG_D(QString("Found Legion Game Zone gsync driver in path: ") + path.c_str());

        m_descriptor["gsync_current_value"] = std::filesystem::path(path).append("current_value");
        m_descriptor["gsync_display_name"] = std::filesystem::path(path).append("display_name");
        m_descriptor["gsync_supported"] = std::filesystem::path(path).append("supported");
    }

    path = std::filesystem::path(m_path).append("igpu_mode");
    if(std::filesystem::exists(path))
    {
        LOG_D(QString("Found Legion Game Zone igpu mode driver in path: ") + path.c_str());

        m_descriptor["igpu_mode_current_value"] = std::filesystem::path(path).append("current_value");
        m_descriptor["igpu_mode_display_name"] = std::filesystem::path(path).append("display_name");
        m_descriptor["igpu_mode_supported"] = std::filesystem::path(path).append("supported");
    }

    /*
     * dGPU of the firmware and its PCI device (none: switched off in the BIOS, GPU Working Mode: Integrated; the BIOS
     * changes it only with a restart)
     */
    path = std::filesystem::path(m_path).append("gpu").append("dgpu_hwid");
    if(std::filesystem::exists(path))
    {
        static const QRegularExpression pattern("VEN_([0-9A-Fa-f]{4})&DEV_([0-9A-Fa-f]{4})");

        const auto match = pattern.match(Module::SysFs::readOptional(path).value_or(QString()));

        if(match.hasMatch())
        {
            const QString vendor = QString("0x").append(match.captured(1)).toLower();
            const QString device = QString("0x").append(match.captured(2)).toLower();

            m_descriptor["dgpu_hwid"] = path;

            if(const auto notify = std::filesystem::path(m_path).append("gpu").append("notify_dgpu_satus"); std::filesystem::exists(notify))
            {
                m_descriptor["dgpu_notify"] = notify;
            }

            std::error_code error;

            for(const auto& entry : std::filesystem::directory_iterator("/sys/bus/pci/devices",error))
            {
                if(Module::SysFs::readOptional(entry.path() / "vendor").value_or(QString()).trimmed().toLower() == vendor &&
                   Module::SysFs::readOptional(entry.path() / "device").value_or(QString()).trimmed().toLower() == device)
                {
                    m_descriptor["dgpu_device"] = entry.path();
                    break;
                }
            }

            LOG_D(QString("Legion Game Zone dGPU %1:%2 ").arg(vendor,device).append(m_descriptor.contains("dgpu_device") ? "on the PCI bus" : "not on the PCI bus (switched off in the BIOS or removed by the firmware)"));
        }
    }

    path = std::filesystem::path(m_path).append("other");
    if(std::filesystem::exists(path))
    {
        LOG_D(QString("Found Legion Game Zone other driver in path: ") + path.c_str());

        m_descriptor["other_get_power_charge_mode"] = std::filesystem::path(path).append("get_power_charge_mode");
        m_descriptor["other_get_thermal_mode"] = std::filesystem::path(path).append("get_thermal_mode");
        m_descriptor["other_is_ac_fit_for_oc"] = std::filesystem::path(path).append("is_ac_fit_for_oc");

        if(std::filesystem::exists(std::filesystem::path(path).append("set_light_control_owner")))
        {
            m_descriptor["other_set_light_control_owner"] = std::filesystem::path(path).append("set_light_control_owner");
        }
    }
}

void SysFsDriverLegionGameZone::handleKernelEvent(const KernelEvent::Event &event)
{
    LOG_D(__PRETTY_FUNCTION__ + QString(": Kernel event received ACTION=") + event.m_action + ", DRIVER=" + event.m_driver + ", SYSNAME=" + event.m_sysName + ", SUBSYSTEM=" + event.m_subSystem + ", DEVPATH=" + event.m_devPath);

    if(m_blockKernelEvent)
    {
        LOG_T(QString("Kernel event blocked for driver: ") + m_name);
        return;
    }


    /*
     * A device added to / removed from the PCI bus: the dGPU of the firmware found again, its presence changed is the
     * event of the driver (DRIVER_SPECIFIC "dgpu_presence": "1" on the bus, "0" not)
     */
    if(event.m_subSystem == "pci")
    {
        if((event.m_action == "add" || event.m_action == "remove") && m_descriptor.contains("dgpu_hwid"))
        {
            const bool present = m_descriptor.contains("dgpu_device");

            init();

            if(const bool now = m_descriptor.contains("dgpu_device"); now != present)
            {
                LOG_I(QString("Legion Game Zone: the dGPU ").append(now ? "is on the PCI bus again" : "was removed from the PCI bus"));

                emit kernelEvent({
                    .m_driverName = DRIVER_NAME,
                    .m_action = SubsystemEvent::Action::DRIVER_SPECIFIC,
                    .m_DriverSpecificEventType = "dgpu_presence",
                    .m_DriverSpecificEventValue = now ? "1" : "0"
                });
            }
        }

        return;
    }

    if(event.m_driver == DRIVER_NAME)
    {
        LOG_T(QString("Handling kernel event for driver: ") + m_name);

        if(event.m_action == "bind")
        {
            init();
        }

        if(event.m_action == "unbind")
        {
            clean();
        }

        /*
         * A change of the thermal mode by another process refused (the daemon owns it): the event of the driver
         * (DRIVER_SPECIFIC "power_mode_refused": "<mode> <pid> <name of the process>", pid 0 from an older module)
         */
        if(event.m_action == "change" && !event.m_properties.value("LEGION_REFUSED").isEmpty())
        {
            emit kernelEvent({
                .m_driverName = DRIVER_NAME,
                .m_action = SubsystemEvent::Action::DRIVER_SPECIFIC,
                .m_DriverSpecificEventType = POWER_MODE_REFUSED,
                .m_DriverSpecificEventValue = QString("%1 %2 %3").arg(event.m_properties.value("LEGION_REFUSED_MODE"),
                                                                      QString::number(event.m_properties.value("LEGION_REFUSED_PID").toInt()),
                                                                      event.m_properties.value("LEGION_REFUSED"))
            });
        }
    }
}

bool SysFsDriverLegionGameZone::GameZone::Attribute::supported() const
{
    return !m_supported.empty() && FileIO::read(m_supported).trimmed().toUShort() > 0;
}

int SysFsDriverLegionGameZone::GameZone::Attribute::value() const
{
    return FileIO::read(m_current_value).trimmed().toInt();
}

std::optional<int> SysFsDriverLegionGameZone::GameZone::Attribute::optionalValue() const
{
    if(m_current_value.empty())
    {
        return std::nullopt;
    }

    bool      ok    = false;
    const int value = FileIO::readOptional(m_current_value).value_or(QString()).trimmed().toInt(&ok);

    return ok ? std::optional<int>(value) : std::nullopt;
}

void SysFsDriverLegionGameZone::GameZone::Attribute::set(int value) const
{
    FileIO::write(m_current_value,static_cast<qint32>(value));
}

std::optional<ThermalMode> SysFsDriverLegionGameZone::GameZone::SmartFan::optionalMode() const
{
    const auto mode = m_attribute.optionalValue();

    return mode ? std::optional<ThermalMode>(static_cast<ThermalMode>(*mode)) : std::nullopt;
}

bool SysFsDriverLegionGameZone::GameZone::SmartFan::extremeSupported() const
{
    return FileIO::read(m_extreme_supported).trimmed().toUShort() == 1;
}

void SysFsDriverLegionGameZone::GameZone::SmartFan::setMode(ThermalMode mode) const
{
    try
    {
        m_attribute.set(static_cast<int>(mode));
    }
    catch(...)
    {
        // EBUSY of the kernel module: told with the owner instead of "Device or resource busy"
        if(const auto current = owner(); current.has_value() && current->tgid != getpid())
        {
            THROW_EXCEPTION(DataProvider::exception_T,FileIO::WRITE_ERROR,QString("The power mode is controlled by %1 (%2), it holds /dev/legion-power-mode")
                                                                          .arg(current->comm).arg(current->tgid).toStdString());
        }

        throw;
    }
}

std::optional<SysFsDriverLegionGameZone::GameZone::SmartFan::Owner> SysFsDriverLegionGameZone::GameZone::SmartFan::owner() const
{
    if(m_owner.empty())
    {
        return std::nullopt;
    }

    // "<tgid> <comm>", an empty line without an owner (the name may contain spaces)
    const QString   text      = FileIO::readOptional(m_owner).value_or(QString()).trimmed();
    const qsizetype separator = text.indexOf(' ');
    bool            ok        = false;
    Owner           current;

    current.tgid = text.left(separator).toInt(&ok);
    current.comm = separator < 0 ? QString() : text.mid(separator + 1);

    return ok && current.tgid > 0 ? std::optional<Owner>(current) : std::nullopt;
}

std::optional<SysFsDriverLegionGameZone::GameZone::SmartFan::Writer> SysFsDriverLegionGameZone::GameZone::SmartFan::readWriter(const std::filesystem::path& path)
{
    if(path.empty())
    {
        return std::nullopt;
    }

    // "<tgid> <boottime ns> <mode> <comm>", an empty line without a writer (the name may contain spaces)
    const QStringList parts = FileIO::readOptional(path).value_or(QString()).trimmed().split(' ');

    if(parts.size() < 4)
    {
        return std::nullopt;
    }

    bool   tgidOk = false;
    bool   timeOk = false;
    bool   modeOk = false;
    Writer writer;

    writer.tgid   = parts.at(0).toInt(&tgidOk);
    writer.timeNs = parts.at(1).toULongLong(&timeOk);
    writer.mode   = static_cast<ThermalMode>(parts.at(2).toInt(&modeOk));
    writer.comm   = parts.mid(3).join(' ');

    return tgidOk && timeOk && modeOk && writer.tgid > 0 ? std::optional<Writer>(writer) : std::nullopt;
}

std::optional<int> SysFsDriverLegionGameZone::GameZone::Other::powerChargeMode() const
{
    if(m_power_charge_mode.empty())
    {
        return std::nullopt;
    }

    const std::optional<QString> mode = FileIO::readOptional(m_power_charge_mode);

    return mode ? std::optional<int>(mode->toUShort()) : std::nullopt;
}

ThermalMode SysFsDriverLegionGameZone::GameZone::Other::thermalMode() const
{
    return static_cast<ThermalMode>(FileIO::read(m_thermal_mode).toUShort());
}

std::optional<bool> SysFsDriverLegionGameZone::GameZone::Other::acFitForOc() const
{
    if(m_ac_fit_for_oc.empty())
    {
        return std::nullopt;
    }

    const std::optional<QString> fit = FileIO::readOptional(m_ac_fit_for_oc);

    return fit ? std::optional<bool>(fit->toUInt() != 0) : std::nullopt;
}

void SysFsDriverLegionGameZone::GameZone::Other::setLightControlOwner(bool application) const
{
    FileIO::write(m_light_control_owner,application);
}

bool SysFsDriverLegionGameZone::GameZone::IGPUMode::supported() const
{
    return !m_supported.empty() && FileIO::readOptional(m_supported).value_or(QString()).trimmed().toUShort() > 0;
}

std::optional<int> SysFsDriverLegionGameZone::GameZone::IGPUMode::current() const
{
    if(m_current_value.empty())
    {
        return std::nullopt;
    }

    bool       ok   = false;
    const int  mode = FileIO::readOptional(m_current_value).value_or(QString()).trimmed().toInt(&ok);

    return ok ? std::optional<int>(mode) : std::nullopt;
}

void SysFsDriverLegionGameZone::GameZone::IGPUMode::set(int mode) const
{
    FileIO::write(m_current_value,static_cast<qint32>(mode));
}

std::optional<PciAddress> SysFsDriverLegionGameZone::GameZone::Dgpu::address() const
{
    return m_device.empty() ? std::nullopt : PciAddress::parse(m_device.filename().string());
}

bool SysFsDriverLegionGameZone::GameZone::Dgpu::withoutSubsystem() const
{
    return known() && FileIO::readOptional(m_hwid).value_or(QString()).toUpper().contains("SUBSYS_FFFFFFFF");
}

void SysFsDriverLegionGameZone::GameZone::Dgpu::notify(bool present) const
{
    FileIO::write(m_notify,std::string_view(present ? "1" : "0"));
}

SysFsDriverLegionGameZone::GameZone::Dgpu::Removal SysFsDriverLegionGameZone::GameZone::Dgpu::remove(const QString& label,std::chrono::milliseconds timeout,QString &error) const
{
    const std::optional<PciAddress> gpu = address();

    if(!gpu)
    {
        error = "The dGPU is not on the PCI bus";
        return Removal::FAILED;
    }

    /*
     * The functions of the slot (the GPU and its HDMI audio), the audio function first (the highest function)
     */
    std::vector<std::pair<PciAddress,std::filesystem::path>> functions;
    std::error_code                                          listError;

    for(const auto& entry : std::filesystem::directory_iterator(m_device.parent_path(),listError))
    {
        if(const auto function = PciAddress::parse(entry.path().filename().string());
           function && function->sameSlot(*gpu) && std::filesystem::exists(entry.path() / "remove"))
        {
            functions.emplace_back(*function,entry.path());
        }
    }

    std::sort(functions.begin(),functions.end(),[](const auto& a,const auto& b) { return a.first > b.first; });

    if(functions.empty())
    {
        error = "The functions of the dGPU are not found";
        return Removal::FAILED;
    }

    QString removals;

    for(const auto& function : functions)
    {
        removals.append(QString(" '%1/remove'").arg(QString::fromStdString(function.second.string())));
    }

    /*
     * The NVIDIA modules unloaded (those loaded), the functions removed; every step to the journal. Exit 1: the driver
     * in use. The result is the modules left loaded, not the exit code of modprobe: modprobe -r unloads the soft
     * dependencies too and fails on one in use (CachyOS: softdep nvidia pre: i915), the NVIDIA modules unloaded.
     */
    const QString script = QString(
        "log() { logger -t lenovo-legion-daemon \"$LABEL: $*\"; }\n"
        "loaded() { for m in nvidia_drm nvidia_modeset nvidia_uvm nvidia; do [ -d /sys/module/$m ] && echo $m; done; }\n"
        "modules=$(loaded)\n"
        "if [ -n \"$modules\" ]; then\n"
        "  out=$(modprobe -r $modules 2>&1)\n"
        "  left=$(echo $(loaded))\n"
        "  if [ -n \"$left\" ]; then log \"the NVIDIA driver is in use ($left), the dGPU is not removed: $out\"; exit 1; fi\n"
        "  [ -n \"$out\" ] && log \"the NVIDIA driver unloaded: $out\"\n"
        "fi\n"
        "for f in%1; do echo 1 > \"$f\" && log \"$(basename $(dirname $f)) removed from the PCI bus\"; done\n").arg(removals);

    /*
     * On the heap: a hung process is left with its object (the destructor of QProcess would kill and wait for it)
     */
    auto* process = new QProcess();

    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert("LABEL",label);
    process->setProcessEnvironment(environment);
    process->setProcessChannelMode(QProcess::MergedChannels);
    process->start("/bin/sh",{ "-c", script });

    if(!process->waitForStarted())
    {
        error = QString("The removal of the dGPU can not be started: ").append(process->errorString());
        delete process;
        return Removal::FAILED;
    }

    if(!process->waitForFinished(static_cast<int>(timeout.count())))
    {
        error = QString("The removal of the dGPU did not end in %1 s (PID %2)").arg(timeout.count() / 1000).arg(process->processId());
        return Removal::HUNG;
    }

    const bool inUse = process->exitStatus() == QProcess::NormalExit && process->exitCode() == 1;

    delete process;

    return inUse ? Removal::IN_USE : Removal::DONE;
}

bool SysFsDriverLegionGameZone::GameZone::Dgpu::driverUnloadHung()
{
    for(const char* module : { "nvidia_drm", "nvidia_modeset", "nvidia_uvm", "nvidia" })
    {
        if(Module::SysFs::readOptional(std::filesystem::path("/sys/module") / module / "initstate").value_or(QString()).trimmed() == "going")
        {
            return true;
        }
    }

    return false;
}

bool SysFsDriverLegionGameZone::GameZone::Dgpu::rescan(QString &error)
{
    QFile file("/sys/bus/pci/rescan");

    if(!file.open(QIODevice::WriteOnly) || file.write("1") != 1)
    {
        error = "The PCI bus can not be scanned again";
        return false;
    }

    return true;
}

}
