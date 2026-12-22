// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDriverGPURuntimePM.h"
#include "../KitLog.h"

#include <SysFs.h>

#include <QFile>

#include <map>
#include <set>

#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace LenovoLegionDaemon::Kit {

SysFsDriverGPURuntimePM::SysFsDriverGPURuntimePM() : SysFsDriver(DRIVER_NAME,"/sys/bus/pci/devices",{}) {}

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
        m_descriptor["nvidia_information"] = std::filesystem::path("/proc/driver/nvidia/gpus") / device.filename() / "information";
        m_descriptor["drm"]            = device / "drm";
        m_descriptor["proc"]           = "/proc";

        if(std::filesystem::exists(device / "power" / "runtime_active_time") && std::filesystem::exists(device / "power" / "runtime_suspended_time"))
        {
            m_descriptor["runtime_active_time"]    = device / "power" / "runtime_active_time";
            m_descriptor["runtime_suspended_time"] = device / "power" / "runtime_suspended_time";
        }

        LOG_D(QString("Discrete NVIDIA GPU found: ") + device.c_str());
        break;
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

    QFile information(QString::fromStdString(nvidiaInformation.string()));

    if(information.open(QIODevice::ReadOnly))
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

    for(const auto& entry : std::filesystem::directory_iterator(drm,error))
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
            result[status.st_rdev] = file.filename().string();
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

std::vector<SysFsDriverGPURuntimePM::Process> SysFsDriverGPURuntimePM::RuntimePM::processes() const
{
    std::vector<Process> result;

    const std::map<dev_t,std::string> files = gpuDeviceFiles(m_nvidiaInformation,m_drm);

    if(files.empty())
    {
        return result;
    }

    const std::string self = std::to_string(::getpid());
    std::error_code   error;

    for(const auto& process : std::filesystem::directory_iterator(m_proc,error))
    {
        const std::string pid = process.path().filename().string();

        if(pid.empty() || pid.find_first_not_of("0123456789") != std::string::npos || pid == self)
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
                devices.insert(file->second);
            }
        }

        if(devices.empty())
        {
            continue;
        }

        Process entry;

        entry.m_pid     = static_cast<quint32>(std::stoul(pid));
        entry.m_devices = std::vector<std::string>(devices.begin(),devices.end());

        std::error_code exeError;
        entry.m_name = std::filesystem::read_symlink(process.path() / "exe",exeError).filename().string();

        if(exeError || entry.m_name.empty())
        {
            entry.m_name = Module::SysFs::readOptional(process.path() / "comm").value_or(QString()).trimmed().toStdString();
        }

        // an executable replaced by an update: "name (deleted)"
        if(const auto deleted = entry.m_name.rfind(" (deleted)"); deleted != std::string::npos && deleted + 10 == entry.m_name.size())
        {
            entry.m_name.resize(deleted);
        }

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
