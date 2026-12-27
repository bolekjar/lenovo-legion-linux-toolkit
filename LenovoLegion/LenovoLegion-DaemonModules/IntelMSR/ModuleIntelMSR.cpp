// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "ModuleIntelMSR.h"

#include <SysFs.h>

#include <CpuIntelMSR.pb.h>
#include <MessageRegistry.pb.h>
#include <Notification.pb.h>

#include <QFile>

#include <algorithm>
#include <array>
#include <string_view>

namespace LenovoLegionDaemon::Modules::IntelMSR {

using namespace LenovoLegionDaemon::Module;
using legion::messages::CpuIntelMSR;

namespace {

/*
 * Device and kernel module
 */
constexpr const char* SYSFS_PATH        = "/sys/class/legion-intel-msr/legion-intel-msr-0/attributes/";
constexpr const char* SUBSYSTEM         = "legion-intel-msr";
constexpr const char* KERNEL_MODULE     = "legion_intel_msr";   // separate module, independent of the Lenovo driver

constexpr const char* MODULE_SUBSYSTEM  = "module";

/*
 * Voltage planes, in the order they are written (the same as before the module)
 */
struct Plane
{
    const char* m_name;                                                         // plane: sysfs <name>_offset, settings key <name>_offset
    bool                                (CpuIntelMSR::*m_has)()      const;
    const CpuIntelMSR::VoltageSettings& (CpuIntelMSR::*m_settings)() const;
    CpuIntelMSR::VoltageSettings*       (CpuIntelMSR::*m_mutable)();
    void                                (CpuIntelMSR::*m_clear)();
};

const std::array<Plane,5> PLANES {{
    { "analogio", &CpuIntelMSR::has_analogio, &CpuIntelMSR::analogio, &CpuIntelMSR::mutable_analogio, &CpuIntelMSR::clear_analogio },
    { "cache",    &CpuIntelMSR::has_cache,    &CpuIntelMSR::cache,    &CpuIntelMSR::mutable_cache,    &CpuIntelMSR::clear_cache    },
    { "cpu",      &CpuIntelMSR::has_cpu,      &CpuIntelMSR::cpu,      &CpuIntelMSR::mutable_cpu,      &CpuIntelMSR::clear_cpu      },
    { "gpu",      &CpuIntelMSR::has_gpu,      &CpuIntelMSR::gpu,      &CpuIntelMSR::mutable_gpu,      &CpuIntelMSR::clear_gpu      },
    { "uncore",   &CpuIntelMSR::has_uncore,   &CpuIntelMSR::uncore,   &CpuIntelMSR::mutable_uncore,   &CpuIntelMSR::clear_uncore   },
}};

QString offsetKey(const Plane& plane)
{
    return QString(plane.m_name).append("_offset");
}

/*
 * States of a plane by the kernel module (attribute status)
 */
constexpr const char* STATUS_LOCKED       = "locked";
constexpr const char* STATUS_NOT_VERIFIED = "not_verified";

/*
 * The device of the kernel module legion_intel_msr and the CPU: all I/O of the module (the same rule as the views of
 * the drivers of ModuleKit, ModulesDesign.md 2.7; this module uses the SDK only). The values throw when they can not
 * be read (SysFs::read).
 */
class IntelMsrDevice
{
public:

    /*
     * A voltage plane: attributes/<plane>_offset/<file> (the same structure as the firmware attributes), the values in
     * uV
     */
    class Plane
    {
    public:
        explicit Plane(std::filesystem::path directory) : m_directory(std::move(directory)) {}

        qint32 minValue() const  { return SysFs::read(m_directory / "min_value").toInt(); }        // the maximal undervolt (negative)
        qint32 maxValue() const  { return SysFs::read(m_directory / "max_value").toInt(); }        // the maximal overvolt
        qint32 offset() const    { return SysFs::read(m_directory / "current_value").toInt(); }
        bool   supported() const { return SysFs::read(m_directory / "supported").toUShort() == 1; }

        // OC lock of the CPU or a write the CPU ignored
        bool locked() const { return SysFs::read(m_directory / "locked").toUShort() == 1; }

        // Why the plane is (not) offered ("locked", "not_verified" ...), empty for an older kernel module without it
        std::optional<QString> status() const { return SysFs::readOptional(m_directory / "status"); }

        // false with the error: the kernel module reads the offset back, a write the CPU ignored is refused (EIO)
        bool setOffset(qint32 offset,QString& error) const { return SysFs::write(m_directory / "current_value",offset,&error); }

    private:
        std::filesystem::path m_directory;
    };

    explicit IntelMsrDevice(std::filesystem::path root,std::filesystem::path cpuinfo = "/proc/cpuinfo") :
        m_root(std::move(root)),
        m_cpuinfo(std::move(cpuinfo))
    {}

    // The kernel module is loaded (its device)
    bool exists() const { return SysFs::exists(m_root); }

    const std::filesystem::path& path() const { return m_root; }

    Plane plane(const char* name) const { return Plane(m_root / (std::string(name) + "_offset")); }

    // The model name of the CPU (/proc/cpuinfo), empty when it is not known
    QString cpuModelName() const
    {
        QFile file(QString::fromStdString(m_cpuinfo.string()));

        if(!file.open(QIODevice::ReadOnly))
        {
            return {};
        }

        for(const QByteArray& line : file.readAll().split('\n'))
        {
            if(line.startsWith("model name"))
            {
                return QString::fromUtf8(line.mid(line.indexOf(':') + 1)).trimmed();
            }
        }

        return {};
    }

private:
    std::filesystem::path m_root;
    std::filesystem::path m_cpuinfo;
};

/*
 * Why a plane is not offered (status of the kernel module)
 */
QString statusReason(std::string_view status)
{
    if(status == STATUS_LOCKED)
    {
        return "locked by the BIOS";
    }

    if(status == STATUS_NOT_VERIFIED)
    {
        return "not verified on this CPU";
    }

    return "not supported";
}

/*
 * Offset read back from MSR is not exact (1/1024 V units), e.g. -49804 uV for -50 mV.
 * Round away from zero to whole mV (value in uV) before saving.
 */
qint32 roundToMillivolts(qint32 offsetUv)
{
    return ((offsetUv > 0 ? offsetUv + 999 : offsetUv - 999) / 1000) * 1000;
}

template<class Message>
QByteArray serialize(const Message& message)
{
    QByteArray bytes;

    bytes.resize(static_cast<qsizetype>(message.ByteSizeLong()));

    if(!message.SerializeToArray(bytes.data(),static_cast<int>(bytes.size())))
    {
        throw Error("IntelMSR: serialize of data message error !");
    }

    return bytes;
}


class ModuleIntelMSR : public IModule
{
public:

    ModuleIntelMSR(IModuleHost& host,const std::filesystem::path& sysfsPath) :
        m_host(host),
        m_device(sysfsPath)
    {}

    void init() override
    {
        m_host.addKernelEventFilter({ SUBSYSTEM,        { "EVENT_TYPE", "EVENT_VALUE" } });
        m_host.addKernelEventFilter({ MODULE_SUBSYSTEM, {} });

        detect();
    }

    void clean() override
    {
        m_available = false;
    }

    bool isAvailable() const override
    {
        return m_available;
    }

    QByteArray get(const QByteArray&) override
    {
        /*
         * Kernel module not loaded (e.g. an AMD CPU): not available, not an empty message (the GUI shows the voltage
         * offsets as not available)
         */
        if(!m_available)
        {
            throw NotAvailable(std::string("IntelMSR: kernel module ").append(KERNEL_MODULE).append(" is not loaded"));
        }

        const CpuIntelMSR state = readState();

        /*
         * No plane offered: not available with the reason (the GUI shows it instead of the offsets)
         */
        if(const QString reason = unavailableReason(state); !reason.isEmpty())
        {
            throw NotAvailable(QString("IntelMSR: ").append(reason).toStdString());
        }

        return serialize(state);
    }

    QByteArray set(const QByteArray& request) override
    {
        if(request.isEmpty())
        {
            m_host.logger().debug("IntelMSR: empty set request, skipping");
            return {};
        }

        CpuIntelMSR message;

        if(!message.ParseFromArray(request.constData(),static_cast<int>(request.size())))
        {
            throw Error("IntelMSR: parse of data message error !");
        }

        /*
         * Offsets which were not applied are reported to the client (error response), e.g. undervolting
         * locked in the BIOS: the kernel module reads the offset back and returns EIO
         */
        const QStringList errors = apply(message);

        if(!errors.isEmpty())
        {
            /*
             * The format of the messages for the client (the notifications of the GUI): the headline, the items ("- "),
             * the explanation
             */
            throw Error(QString("Not applied\n- ").append(errors.join("\n- ")).append("\nUndervolting is probably disabled in the BIOS.").toStdString());
        }

        return {};
    }

    void onKernelEvent(const KernelEvent& event) override
    {
        if(event.m_subSystem == MODULE_SUBSYSTEM)
        {
            if(event.m_sysName == KERNEL_MODULE)
            {
                if(event.m_action == "add")
                {
                    detect();
                }

                if(event.m_action == "remove")
                {
                    m_host.logger().debug("IntelMSR: kernel module removed");
                    m_available = false;
                }

                /*
                 * Clients read the voltage offsets again (available / not available)
                 */
                if(event.m_action == "add" || event.m_action == "remove")
                {
                    legion::messages::Notification notification;

                    notification.set_action(legion::messages::Notification::CPU_OFFSET_CHANGED);

                    m_host.notify(serialize(notification));
                }
            }

            return;
        }

        if(event.m_subSystem == SUBSYSTEM && event.m_action == "change")
        {
            legion::messages::Notification notification;

            notification.set_action(legion::messages::Notification::CPU_OFFSET_CHANGED);

            m_host.notify(serialize(notification));
        }
    }

    SettingsPolicy settingsPolicy() const override
    {
        return { .persistent = true, .order = 90, .customOnly = false };
    }

    void loadSettings(const ISettingsStorage& storage) override
    {
        const CpuIntelMSR message = savedMessage(storage);

        if(message.ByteSizeLong() == 0)
        {
            m_host.logger().debug("IntelMSR: no saved settings, skipping");
            return;
        }

        apply(message);
    }

    void checkSettings(const ISettingsStorage& storage) override
    {
        CpuIntelMSR message = savedMessage(storage);

        if(message.ByteSizeLong() == 0)
        {
            return;
        }

        if(!m_available)
        {
            skip(Origin::CHECK,"voltage offsets","the driver legion-intel-msr is not available");
            return;
        }

        settable(message,Origin::CHECK);
    }

    QByteArray savedSettings(const ISettingsStorage& storage) override
    {
        const CpuIntelMSR message = savedMessage(storage);
        std::string       data;

        if(message.ByteSizeLong() == 0 || !message.SerializeToString(&data))
        {
            return {};
        }

        return QByteArray(data.data(),static_cast<qsizetype>(data.size()));
    }

    void saveSettings(ISettingsStorage& storage) override
    {
        /*
         * Device not available or plane not settable -> nothing is saved, saved settings stay unchanged
         */
        CpuIntelMSR message = readState();

        for(const auto& plane : PLANES)
        {
            if((message.*plane.m_has)() && (message.*plane.m_settings)().has_offset())
            {
                (message.*plane.m_mutable)()->set_offset(roundToMillivolts((message.*plane.m_settings)().offset()));
            }
        }

        settable(message,Origin::STATE);

        for(const auto& plane : PLANES)
        {
            if((message.*plane.m_has)())
            {
                storage.setValue(offsetKey(plane),(message.*plane.m_settings)().offset());
            }
        }
    }

private:

    /*
     * The saved offsets of the planes (empty message without them)
     */
    static CpuIntelMSR savedMessage(const ISettingsStorage& storage)
    {
        CpuIntelMSR message;

        for(const auto& plane : PLANES)
        {
            if(storage.contains(offsetKey(plane)))
            {
                (message.*plane.m_mutable)()->set_offset(storage.value(offsetKey(plane)).toInt());
            }
        }

        return message;
    }

    void detect()
    {
        m_available = m_device.exists();

        m_host.logger().debug(QString("IntelMSR: device ").append(QString::fromStdString(m_device.path().string())).append(m_available ? " found" : " not found"));
    }

    /*
     * Current state, empty message if the device is not available
     */
    CpuIntelMSR readState() const
    {
        CpuIntelMSR message;

        if(!m_available)
        {
            m_host.logger().debug("IntelMSR: device not available");
            return message;
        }

        for(const auto& plane : PLANES)
        {
            CpuIntelMSR::VoltageSettings* settings = (message.*plane.m_mutable)();
            const auto                    device   = m_device.plane(plane.m_name);

            // limits in uV: min_value is the maximal undervolt (negative), max_value the maximal overvolt
            settings->set_max_overvolt(static_cast<quint32>(std::max(0,device.maxValue())));
            settings->set_max_undervolt(static_cast<quint32>(std::max(0,-device.minValue())));
            settings->set_offset(device.offset());
            settings->set_supported(device.supported());

            // OC lock of the CPU or a write the CPU ignored
            settings->set_locked(device.locked());

            // Why the plane is (not) offered (an older driver without the attribute: not known)
            if(const auto status = device.status(); status.has_value())
            {
                settings->set_status(status->toStdString());
            }
        }

        return message;
    }

    /*
     * Why no plane is offered, empty when one is (or an older kernel module tells no states): locked by the BIOS before
     * not verified on the CPU model
     */
    QString unavailableReason(const CpuIntelMSR& state) const
    {
        bool known    = false;
        bool locked   = false;
        bool verified = true;

        for(const auto& plane : PLANES)
        {
            const auto& settings = (state.*plane.m_settings)();

            if(settings.supported())
            {
                return {};
            }

            known    |= !settings.status().empty();
            locked   |= settings.status() == STATUS_LOCKED;
            verified &= settings.status() != STATUS_NOT_VERIFIED;
        }

        if(!known)
        {
            return {};
        }

        if(locked)
        {
            return "Undervolting is locked by the BIOS of this notebook: the CPU does not allow voltage offsets";
        }

        if(!verified)
        {
            const QString model = m_device.cpuModelName();

            return QString("Undervolting is not verified on this CPU yet").append(model.isEmpty() ? QString() : QString(" (%1)").arg(model))
                   .append(". The kernel module parameter allow_unverified=1 of legion_intel_msr offers it at your own risk.");
        }

        return "The CPU has no voltage offsets";
    }

    /*
     * Only offsets which can be set: plane supported, offset within <-max_undervolt,max_overvolt> (uV).
     * The same rules for set requests (skipped offset is a warning) and for saving of the settings (current state).
     */
    /*
     * Origin of the message checked by settable() (as DataProvider::Origin of the module kit)
     */
    enum class Origin
    {
        REQUEST,    // set request (client, saved settings, profile)
        STATE,      // current state (saving of the settings)
        CHECK       // saved settings checked without applying them (checkSettings)
    };

    void settable(CpuIntelMSR& message,Origin origin) const
    {
        const CpuIntelMSR current = readState();

        for(const auto& plane : PLANES)
        {
            if(!(message.*plane.m_has)())
            {
                continue;
            }

            CpuIntelMSR::VoltageSettings* settings = (message.*plane.m_mutable)();

            settings->clear_max_overvolt();
            settings->clear_max_undervolt();
            settings->clear_supported();
            settings->clear_locked();
            settings->clear_status();

            if(!settings->has_offset())
            {
                (message.*plane.m_clear)();
                continue;
            }

            const auto&   state = (current.*plane.m_settings)();
            const qint32  min   = -static_cast<qint32>(state.max_undervolt());
            const qint32  max   = static_cast<qint32>(state.max_overvolt());
            const QString field = QString(plane.m_name).append(" offset ").append(QString::number(settings->offset() / 1000)).append(" mV");

            if(!(current.*plane.m_has)() || !state.supported())
            {
                /*
                 * The default offset of a plane which is not offered (e.g. saved before it was not offered): nothing to
                 * apply, not reported
                 */
                if(settings->offset() == 0)
                {
                    m_host.logger().debug(QString(field).append(" skipped (").append(statusReason(state.status())).append(')'));
                }
                else
                {
                    skip(origin,field,statusReason(state.status()));
                }

                (message.*plane.m_clear)();
            }
            else if(state.locked() && settings->offset() != state.offset())
            {
                skip(origin,field,"locked in the BIOS");
                (message.*plane.m_clear)();
            }
            else if(settings->offset() < min || settings->offset() > max)
            {
                skip(origin,field,QString("range <%1,%2> mV").arg(min / 1000).arg(max / 1000));
                (message.*plane.m_clear)();
            }
        }
    }

    /*
     * A skipped offset: reported to the framework (summary of a load, a check of a profile), otherwise a warning for a
     * request and debug for the state
     */
    void skip(Origin origin,const QString& field,const QString& reason) const
    {
        const QString message = QString(field).append(" is not settable (").append(reason).append("), skipped");

        if(origin == Origin::STATE)
        {
            m_host.logger().debug(message);
        }
        else if(m_host.reportSkipped(field,reason) || origin == Origin::CHECK)
        {
            m_host.logger().debug(message);
        }
        else
        {
            m_host.logger().warning(message);
        }
    }

    /*
     * Errors of the offsets which were not written (also logged); while the saved settings or a profile are applied they
     * are reported to the framework too (summary, partly applied profile), a failed plane does not stop the others
     */
    QStringList apply(CpuIntelMSR message)
    {
        if(!m_available)
        {
            m_host.logger().error("IntelMSR: device not available, request is ignored !");
            m_host.reportSkipped("voltage offsets","the driver legion-intel-msr is not available");
            return { "IntelMSR: device not available" };
        }

        QStringList errors;

        settable(message,Origin::REQUEST);

        /*
         * Own kernel events are not delivered to the client
         */
        KernelEventBlocker blocker(m_host);

        for(const auto& plane : PLANES)
        {
            if(!(message.*plane.m_has)() || !(message.*plane.m_settings)().has_offset())
            {
                continue;
            }

            QString error;

            if(!m_device.plane(plane.m_name).setOffset((message.*plane.m_settings)().offset(),error))
            {
                const qint32 offset = (message.*plane.m_settings)().offset();

                m_host.logger().error(QString("IntelMSR: unable to set ").append(plane.m_name).append(" offset ").append(QString::number(offset)).append(" : ").append(error));

                /*
                 * The offset is checked before (supported plane, range), the kernel module reads it back after the write:
                 * a failed write means that the CPU ignored it, usually undervolting disabled in the BIOS
                 */
                errors.append(QString("CPU voltage offset ").append(plane.m_name).append(' ').append(QString::number(offset / 1000)).append(" mV was not applied (")
                              .append(error).append(')'));

                m_host.reportSkipped(QString(plane.m_name).append(" offset ").append(QString::number(offset / 1000)).append(" mV"),
                                     QString("write failed: ").append(error).append(", undervolting is probably disabled in the BIOS"));
            }
        }

        return errors;
    }

private:

    IModuleHost&         m_host;
    const IntelMsrDevice m_device;
    bool                 m_available = false;
};


const Info INFO {
    .abiVersion       = ABI_VERSION,
    .name             = "IntelMSR",
    .version          = "1.0",
    .legacyDataType   = legion::messages::DataType::CPU_INTEL_MSR,
    .settingsGroup    = "IntelMSRData",
    .requiredServices = nullptr
};

}


const Info* info()
{
    return &INFO;
}

IModule* create(IModuleHost& host)
{
    return create(host,SYSFS_PATH);
}

IModule* create(IModuleHost& host,const std::filesystem::path& sysfsPath)
{
    return new ModuleIntelMSR(host,sysfsPath);
}

void destroy(IModule* module)
{
    delete module;
}

}


/*
 * Exported entry points of the module (.so), everything else is hidden
 */
LEGION_MODULE_DECLARE_ENTRY_POINTS

const LenovoLegionDaemon::Module::Info* legion_module_info()
{
    return LenovoLegionDaemon::Modules::IntelMSR::info();
}

LenovoLegionDaemon::Module::IModule* legion_module_create(LenovoLegionDaemon::Module::IModuleHost& host)
{
    return LenovoLegionDaemon::Modules::IntelMSR::create(host);
}

void legion_module_destroy(LenovoLegionDaemon::Module::IModule* module)
{
    LenovoLegionDaemon::Modules::IntelMSR::destroy(module);
}
