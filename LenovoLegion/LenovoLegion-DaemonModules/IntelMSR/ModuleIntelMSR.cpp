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

#include <algorithm>
#include <array>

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
        m_sysfsPath(sysfsPath)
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

        return serialize(readState());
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
            throw Error(errors.join("; ").toStdString());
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

    /*
     * Attribute of the plane: attributes/<plane>_offset/<file> (the same structure as the firmware attributes)
     */
    std::filesystem::path attribute(const Plane& plane,const char* file) const
    {
        return m_sysfsPath / (std::string(plane.m_name) + "_offset") / file;
    }

    void detect()
    {
        m_available = SysFs::exists(m_sysfsPath);

        m_host.logger().debug(QString("IntelMSR: device ").append(QString::fromStdString(m_sysfsPath.string())).append(m_available ? " found" : " not found"));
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

            // limits in uV: min_value is the maximal undervolt (negative), max_value the maximal overvolt
            settings->set_max_overvolt(static_cast<quint32>(std::max(0,SysFs::read(attribute(plane,"max_value")).toInt())));
            settings->set_max_undervolt(static_cast<quint32>(std::max(0,-SysFs::read(attribute(plane,"min_value")).toInt())));
            settings->set_offset(SysFs::read(attribute(plane,"current_value")).toInt());
            settings->set_supported(SysFs::read(attribute(plane,"supported")).toUShort() == 1);

            // OC lock of the CPU or a write the CPU ignored (an older driver without the attribute: not known)
            settings->set_locked(SysFs::read(attribute(plane,"locked")).toUShort() == 1);
        }

        return message;
    }

    /*
     * Write offsets present in the message. Failed write is only logged, the client re-reads the values.
     */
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
                skip(origin,field,"not supported");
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

            if(!SysFs::write(attribute(plane,"current_value"),(message.*plane.m_settings)().offset(),&error))
            {
                const qint32 offset = (message.*plane.m_settings)().offset();

                m_host.logger().error(QString("IntelMSR: unable to set ").append(plane.m_name).append(" offset ").append(QString::number(offset)).append(" : ").append(error));

                /*
                 * The offset is checked before (supported plane, range), the kernel module reads it back after the write:
                 * a failed write means that the CPU ignored it, usually undervolting disabled in the BIOS
                 */
                errors.append(QString("CPU voltage offset ").append(plane.m_name).append(' ').append(QString::number(offset / 1000)).append(" mV was not applied (")
                              .append(error).append("): undervolting is probably disabled in the BIOS"));

                m_host.reportSkipped(QString(plane.m_name).append(" offset ").append(QString::number(offset / 1000)).append(" mV"),
                                     QString("write failed: ").append(error).append(", undervolting is probably disabled in the BIOS"));
            }
        }

        return errors;
    }

private:

    IModuleHost&                m_host;
    const std::filesystem::path m_sysfsPath;
    bool                        m_available = false;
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
