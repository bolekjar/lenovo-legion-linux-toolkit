// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDriverGPURuntimePM.h"
#include "../FileIO.h"
#include "../KitLog.h"

#include <SysFs.h>

#include <QFile>
#include <QRegularExpression>

#include <algorithm>
#include <map>
#include <set>

#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace LenovoLegionDaemon::Kit {

// The PCI device (plugged out and in by the firmware: GPU mode iGPU only) and its DRM nodes (nvidia_drm)
SysFsDriverGPURuntimePM::SysFsDriverGPURuntimePM() : SysFsDriver(DRIVER_NAME,"/sys/bus/pci/devices",{"pci",{}})
{
    addKernelEventFilter({"drm",{}});
}

void SysFsDriverGPURuntimePM::init()
{
    LOG_D(__PRETTY_FUNCTION__);

    clean();

    std::error_code error;

    for(const auto& entry : std::filesystem::directory_iterator(m_path,error))
    {
        const std::filesystem::path device = entry.path();

        /*
         * Display controller (class 0x03xxxx) of NVIDIA with the runtime power management of the PCI core
         */
        if(Module::SysFs::readOptional(device / "vendor") != QString("0x10de") || !Module::SysFs::readOptional(device / "class").value_or(QString()).startsWith("0x03") ||
           !std::filesystem::exists(device / "power" / "control"))
        {
            continue;
        }

        m_descriptor["device"]         = device;
        m_descriptor["control"]        = device / "power" / "control";
        m_descriptor["runtime_status"] = device / "power" / "runtime_status";

        if(std::filesystem::exists(device / "power" / "runtime_active_time") && std::filesystem::exists(device / "power" / "runtime_suspended_time"))
        {
            m_descriptor["runtime_active_time"]    = device / "power" / "runtime_active_time";
            m_descriptor["runtime_suspended_time"] = device / "power" / "runtime_suspended_time";
        }

        /*
         * The device files of the GPU exist only while the NVIDIA driver is loaded (the GPU without it is still managed
         * by power/control): its information of the NVIDIA driver (/dev/nvidiaN), the DRM nodes of nvidia_drm. The
         * driver is initialized again when they come or go (handleKernelEvent).
         */
        if(const auto information = std::filesystem::path("/proc/driver/nvidia/gpus") / device.filename() / "information"; std::filesystem::exists(information))
        {
            m_descriptor["nvidia_information"] = information;
        }

        if(std::filesystem::exists(device / "drm"))
        {
            m_descriptor["drm"] = device / "drm";
        }

        m_descriptor["proc"] = "/proc";

        LOG_D(QString("Discrete NVIDIA GPU found: ") + device.c_str());
        return;
    }

    setNotAvailable("No discrete NVIDIA GPU on the PCI bus (switched off in the BIOS, the GPU mode iGPU only or removed)");
}

void SysFsDriverGPURuntimePM::handleKernelEvent(const KernelEvent::Event &event)
{
    LOG_D(__PRETTY_FUNCTION__ + QString(": Kernel event received ACTION=") + event.m_action + ", DRIVER=" + event.m_driver + ", SYSNAME=" + event.m_sysName + ", SUBSYSTEM=" + event.m_subSystem + ", DEVPATH=" + event.m_devPath);

    if(m_blockKernelEvent)
    {
        LOG_T(QString("Kernel event blocked for driver: ") + m_name);
        return;
    }

    if(event.m_action != "add" && event.m_action != "remove")
    {
        return;
    }

    const QString address = m_descriptor.contains("device") ? QString::fromStdString(m_descriptor.value("device").filename().string()) : QString();

    /*
     * The GPU found again:
     *  - pci: the GPU plugged out by the firmware (GPU mode iGPU only, it is not used) or in (Hybrid); a PCI device added
     *    while no GPU is known may be it,
     *  - drm: a DRM node of the GPU came or went (nvidia_drm loaded / unloaded), its device files.
     */
    const bool pci = event.m_subSystem == "pci" && (address.isEmpty() ? event.m_action == "add" : event.m_sysName == address);
    const bool drm = event.m_subSystem == "drm" && !address.isEmpty() && event.m_devPath.contains(QString("/").append(address).append("/drm/"));

    if(pci || drm)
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

/*
 * Device files of the GPU by their device number: /dev/nvidiaN of the NVIDIA driver and the DRM nodes of the PCI device.
 * Read for every request, the NVIDIA driver may be loaded later than the daemon.
 */
std::map<dev_t,std::string> gpuDeviceFiles(const std::filesystem::path& nvidiaInformation,const std::filesystem::path& drm)
{
    std::vector<std::filesystem::path> files;

    // empty paths: the NVIDIA driver (nvidia_drm) is not loaded
    QFile information(QString::fromStdString(nvidiaInformation.string()));

    if(!nvidiaInformation.empty() && information.open(QIODevice::ReadOnly))
    {
        for(const QByteArray& line : information.readAll().split('\n'))
        {
            if(line.startsWith("Device Minor:"))
            {
                bool ok = false;
                const uint minor = line.mid(13).trimmed().toUInt(&ok);

                if(ok)
                {
                    files.push_back(std::filesystem::path("/dev") / ("nvidia" + std::to_string(minor)));
                }
            }
        }
    }

    std::error_code error;

    for(const auto& entry : drm.empty() ? std::filesystem::directory_iterator() : std::filesystem::directory_iterator(drm,error))
    {
        const std::string name = entry.path().filename().string();

        if(name.starts_with("card") || name.starts_with("renderD"))
        {
            files.push_back(std::filesystem::path("/dev/dri") / name);
        }
    }

    std::map<dev_t,std::string> result;

    for(const auto& file : files)
    {
        struct stat status;

        if(::stat(file.c_str(),&status) == 0 && S_ISCHR(status.st_mode))
        {
            result[status.st_rdev] = file.string();
        }
    }

    return result;
}

/*
 * The name of the process: the executable, the command name when it is not readable
 */
std::string processName(const std::filesystem::path& process)
{
    std::error_code exeError;
    std::string     name = std::filesystem::read_symlink(process / "exe",exeError).filename().string();

    if(exeError || name.empty())
    {
        name = Module::SysFs::readOptional(process / "comm").value_or(QString()).trimmed().toStdString();
    }

    // an executable replaced by an update: "name (deleted)"
    if(const auto deleted = name.rfind(" (deleted)"); deleted != std::string::npos && deleted + 10 == name.size())
    {
        name.resize(deleted);
    }

    return name;
}

/*
 * Time of the boot (btime of /proc/stat), seconds since the epoch
 */
quint64 bootTime(const std::filesystem::path& proc)
{
    QFile stat(QString::fromStdString((proc / "stat").string()));

    if(stat.open(QIODevice::ReadOnly))
    {
        for(const QByteArray& line : stat.readAll().split('\n'))
        {
            if(line.startsWith("btime "))
            {
                return line.mid(6).trimmed().toULongLong();
            }
        }
    }

    return 0;
}

/*
 * The variables of the environment which choose the GPU (PRIME render offload of NVIDIA, Mesa), the rest of the
 * environment is not read out (it may contain secrets)
 */
std::vector<std::string> offloadVariables(const std::filesystem::path& process)
{
    static const QList<QByteArray> NAMES = {
        "__NV_PRIME_RENDER_OFFLOAD", "__NV_PRIME_RENDER_OFFLOAD_PROVIDER", "__GLX_VENDOR_LIBRARY_NAME",
        "__EGL_VENDOR_LIBRARY_FILENAMES", "__VK_LAYER_NV_optimus", "DRI_PRIME", "MESA_VK_DEVICE_SELECT"
    };

    std::vector<std::string> result;
    QFile                    environment(QString::fromStdString((process / "environ").string()));

    if(!environment.open(QIODevice::ReadOnly))
    {
        return result;
    }

    for(const QByteArray& variable : environment.readAll().split('\0'))
    {
        const qsizetype equals = variable.indexOf('=');

        if(equals > 0 && NAMES.contains(variable.left(equals)))
        {
            result.push_back(variable.toStdString());
        }
    }

    return result;
}

std::string userName(uid_t uid)
{
    struct passwd  entry;
    struct passwd* found = nullptr;
    char           buffer[1024];

    if(::getpwuid_r(uid,&entry,buffer,sizeof(buffer),&found) == 0 && found != nullptr)
    {
        return found->pw_name;
    }

    return std::to_string(uid);
}

}

QString SysFsDriverGPURuntimePM::RuntimePM::runtimeStatus() const
{
    return FileIO::read(m_status).trimmed();
}

bool SysFsDriverGPURuntimePM::RuntimePM::suspended() const
{
    const QString status = FileIO::readOptional(m_status).value_or(QString()).trimmed();

    return status == "suspended" || status == "suspending";
}

bool SysFsDriverGPURuntimePM::RuntimePM::autoSuspend() const
{
    return FileIO::read(m_control).trimmed() == "auto";
}

void SysFsDriverGPURuntimePM::RuntimePM::setAutoSuspend(bool on) const
{
    FileIO::write(m_control,std::string_view(on ? "auto" : "on"));
}

std::optional<std::pair<quint64,quint64>> SysFsDriverGPURuntimePM::RuntimePM::runtimeTimes() const
{
    if(!hasRuntimeTimes())
    {
        return std::nullopt;
    }

    bool active = false;
    bool suspended = false;

    const quint64 activeMs    = FileIO::readOptional(m_activeTime).value_or(QString()).trimmed().toULongLong(&active);
    const quint64 suspendedMs = FileIO::readOptional(m_suspendedTime).value_or(QString()).trimmed().toULongLong(&suspended);

    return active && suspended ? std::optional<std::pair<quint64,quint64>>({ activeMs, suspendedMs }) : std::nullopt;
}

std::vector<std::string> SysFsDriverGPURuntimePM::RuntimePM::deviceFiles() const
{
    std::vector<std::string> result;

    for(const auto& [device,file] : gpuDeviceFiles(m_nvidiaInformation,m_drm))
    {
        result.push_back(file);
    }

    std::sort(result.begin(),result.end());

    return result;
}

std::vector<SysFsDriverGPURuntimePM::Process> SysFsDriverGPURuntimePM::RuntimePM::processes(bool includeSelf) const
{
    std::vector<Process> result;

    const std::map<dev_t,std::string> files = gpuDeviceFiles(m_nvidiaInformation,m_drm);

    if(files.empty())
    {
        return result;
    }

    const std::string self  = std::to_string(::getpid());
    const quint64     boot  = bootTime(m_proc);
    const long        ticks = ::sysconf(_SC_CLK_TCK);
    std::error_code   error;

    for(const auto& process : std::filesystem::directory_iterator(m_proc,error))
    {
        const std::string pid = process.path().filename().string();

        if(pid.empty() || pid.find_first_not_of("0123456789") != std::string::npos || (pid == self && !includeSelf))
        {
            continue;
        }

        std::set<std::string> devices;
        std::error_code       fdError;

        for(const auto& fd : std::filesystem::directory_iterator(process.path() / "fd",fdError))
        {
            /*
             * Only the links to /dev are stat'ed: stat of another file (FUSE, NFS) could block. The link is the path in
             * the mount namespace of the process, also /dev/... in a sandbox (Flatpak binds /dev); the device number
             * decides.
             */
            std::error_code linkError;
            const std::string target = std::filesystem::read_symlink(fd.path(),linkError).string();

            if(linkError || !target.starts_with("/dev/"))
            {
                continue;
            }

            struct stat status;

            if(::stat(fd.path().c_str(),&status) != 0 || !S_ISCHR(status.st_mode))
            {
                continue;
            }

            if(const auto file = files.find(status.st_rdev); file != files.end())
            {
                devices.insert(std::filesystem::path(file->second).filename().string());
            }
        }

        if(devices.empty())
        {
            continue;
        }

        Process entry;

        entry.m_pid     = static_cast<quint32>(std::stoul(pid));
        entry.m_devices = std::vector<std::string>(devices.begin(),devices.end());

        entry.m_name = processName(process.path());

        std::error_code exeError;
        entry.m_executable = std::filesystem::read_symlink(process.path() / "exe",exeError).string();

        if(exeError)
        {
            entry.m_executable.clear();
        }

        /*
         * /proc/<pid>/stat: the fields after the command name in parentheses (it may contain spaces), the 4th is the
         * parent, the 22nd the start in clock ticks after the boot
         */
        if(const auto stat = Module::SysFs::readOptional(process.path() / "stat"); stat.has_value())
        {
            const QStringList fields = stat->mid(stat->lastIndexOf(')') + 2).split(' ',Qt::SkipEmptyParts);

            if(fields.size() > 19)
            {
                entry.m_parentPid = fields[1].toUInt();

                if(boot > 0 && ticks > 0)
                {
                    entry.m_startTime = boot + fields[19].toULongLong() / static_cast<quint64>(ticks);
                }
            }
        }

        if(entry.m_parentPid > 0)
        {
            entry.m_parentName = processName(m_proc / std::to_string(entry.m_parentPid));
        }

        /*
         * The unit of the cgroup (v2: "0::/user.slice/.../app.slice/app-flatpak-com.spotify.Client-1234.scope")
         */
        if(const auto cgroup = Module::SysFs::readOptional(process.path() / "cgroup"); cgroup.has_value())
        {
            for(const QString& line : cgroup->split('\n',Qt::SkipEmptyParts))
            {
                if(line.startsWith("0::"))
                {
                    const QString unit = line.section('/',-1);

                    entry.m_unit = unit.toStdString();

                    static const QRegularExpression FLATPAK("^app-flatpak-(.+)-\\d+\\.scope$");

                    if(const auto match = FLATPAK.match(unit); match.hasMatch())
                    {
                        entry.m_flatpakId = match.captured(1).toStdString();
                    }
                }
            }
        }

        entry.m_offload = offloadVariables(process.path());

        struct stat owner;

        if(::stat(process.path().c_str(),&owner) == 0)
        {
            entry.m_user = userName(owner.st_uid);
        }

        result.push_back(std::move(entry));
    }

    return result;
}

}
