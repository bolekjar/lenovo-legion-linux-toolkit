// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDriverGpuConfig.h"
#include "../KitLog.h"

#include <SysFs.h>

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>
#include <set>

namespace LenovoLegionDaemon::Kit {

SysFsDriverGpuConfig::SysFsDriverGpuConfig() : SysFsDriver(DRIVER_NAME,"/proc",{}) {}

namespace {

/*
 * Directories of the configuration: the lists in the order of their precedence, the administrator's (/etc) before the
 * packages' (/usr/lib, /lib)
 */
const std::pair<const char*,std::vector<std::filesystem::path>> DIRECTORY_LISTS[] = {
    { "modprobe",      { "/etc/modprobe.d", "/run/modprobe.d", "/usr/lib/modprobe.d", "/lib/modprobe.d" } },
    { "udev",          { "/etc/udev/rules.d", "/run/udev/rules.d", "/usr/lib/udev/rules.d", "/lib/udev/rules.d" } },
    { "vulkan_icd",    { "/etc/vulkan/icd.d", "/usr/share/vulkan/icd.d", "/usr/local/share/vulkan/icd.d" } },
    { "egl_vendor",    { "/etc/glvnd/egl_vendor.d", "/usr/share/glvnd/egl_vendor.d" } },
    { "environment_d", { "/etc/environment.d", "/run/environment.d", "/usr/lib/environment.d" } },
    { "systemd_units", { "/etc/systemd/system", "/usr/lib/systemd/system", "/lib/systemd/system" } }
};

const std::pair<const char*,std::filesystem::path> DIRECTORIES[] = {
    { "etc",         "/etc" },
    { "usr_bin",     "/usr/bin" },
    { "usr_sbin",    "/usr/sbin" },
    { "sys_module",  "/sys/module" },
    { "systemd_etc", "/etc/systemd/system" }
};

}

void SysFsDriverGpuConfig::init()
{
    LOG_D(__PRETTY_FUNCTION__);

    clean();

    /*
     * The directories which exist now (the descriptor is validated); the files in them are read at every request
     */
    m_descriptor["proc"] = m_path;

    for(const auto& [key,path] : DIRECTORIES)
    {
        if(std::filesystem::is_directory(path))
        {
            m_descriptor[key] = path;
        }
    }

    for(const auto& [prefix,paths] : DIRECTORY_LISTS)
    {
        int                              index = 0;
        std::set<std::filesystem::path>  seen;      // /lib is a link to /usr/lib on merged systems: once

        for(const auto& path : paths)
        {
            std::error_code error;

            if(std::filesystem::is_directory(path) && seen.insert(std::filesystem::canonical(path,error)).second)
            {
                m_descriptor[QString(prefix).append(QString::number(index++))] = path;
            }
        }
    }
}

std::vector<std::filesystem::path> SysFsDriverGpuConfig::Config::directories(const SysFsDriver::DescriptorType& descriptor,const QString& prefix)
{
    std::vector<std::filesystem::path> result;

    for(int index = 0; descriptor.contains(prefix + QString::number(index)); ++index)
    {
        result.push_back(descriptor.value(prefix + QString::number(index)));
    }

    return result;
}

namespace {

/*
 * Files of a directory with the suffix, sorted (a missing directory: none)
 */
std::vector<std::filesystem::path> files(const std::filesystem::path& directory,const std::string& suffix)
{
    std::vector<std::filesystem::path> result;
    std::error_code                    error;

    for(const auto& entry : std::filesystem::directory_iterator(directory,error))
    {
        if(entry.path().filename().string().ends_with(suffix))
        {
            result.push_back(entry.path());
        }
    }

    std::sort(result.begin(),result.end());

    return result;
}

/*
 * Lines of the file matching the expression, without the comments
 */
std::vector<SysFsDriverGpuConfig::Line> matchingLines(const std::filesystem::path& file,const QRegularExpression& expression)
{
    std::vector<SysFsDriverGpuConfig::Line> result;

    const auto content = Module::SysFs::readOptional(file);

    if(!content.has_value())
    {
        return result;
    }

    const QStringList lines = content->split('\n');

    for(qsizetype i = 0; i < lines.size(); ++i)
    {
        const QString line = lines[i].trimmed();

        if(!line.startsWith('#') && expression.match(line).hasMatch())
        {
            const std::string path = file.string();

            result.push_back({ path, static_cast<int>(i + 1), line.toStdString(), path.starts_with("/etc/") || path.starts_with("/run/") });
        }
    }

    return result;
}

bool processRuns(const std::filesystem::path& proc,const std::set<QString>& names)
{
    std::error_code error;

    for(const auto& process : std::filesystem::directory_iterator(proc,error))
    {
        const std::string pid = process.path().filename().string();

        if(!pid.empty() && pid.find_first_not_of("0123456789") == std::string::npos &&
           names.contains(Module::SysFs::readOptional(process.path() / "comm").value_or(QString())))
        {
            return true;
        }
    }

    return false;
}

/*
 * A file of a directory of the descriptor exists (an empty path: the directory does not exist)
 */
bool exists(const std::filesystem::path& directory,const std::filesystem::path& file)
{
    return !directory.empty() && std::filesystem::exists(directory / file);
}

void addExisting(std::vector<std::string>& result,const std::filesystem::path& directory,std::initializer_list<const char*> files)
{
    for(const char* file : files)
    {
        if(exists(directory,file))
        {
            result.push_back((directory / file).string());
        }
    }
}

void addExisting(std::vector<std::string>& result,const std::vector<std::filesystem::path>& directories,std::initializer_list<const char*> files)
{
    for(const auto& directory : directories)
    {
        addExisting(result,directory,files);
    }
}

}

std::vector<SysFsDriverGpuConfig::Manager> SysFsDriverGpuConfig::Config::managers() const
{
    std::vector<Manager> result;

    /*
     * supergfxd (asus-linux supergfxctl): its daemon, configuration and generated modprobe file
     */
    Manager supergfxd;
    supergfxd.m_name = "supergfxd";

    supergfxd.m_installed = exists(m_usrBin,"supergfxd") || exists(m_usrBin,"supergfxctl");
    supergfxd.m_running   = processRuns(m_proc,{ "supergfxd" });
    addExisting(supergfxd.m_files,m_etc,{ "supergfxd.conf" });
    addExisting(supergfxd.m_files,m_modprobe,{ "supergfxd.conf" });
    result.push_back(supergfxd);

    /*
     * optimus-manager: its tool and configuration (its daemon is a Python script, not recognized by the name)
     */
    Manager optimus;
    optimus.m_name = "optimus-manager";

    optimus.m_installed = exists(m_usrBin,"optimus-manager");
    addExisting(optimus.m_files,m_etc,{ "optimus-manager" });
    result.push_back(optimus);

    /*
     * system76-power (its graphics switching)
     */
    Manager system76;
    system76.m_name = "system76-power";

    system76.m_installed = exists(m_usrBin,"system76-power");
    system76.m_running   = processRuns(m_proc,{ "system76-power" });
    result.push_back(system76);

    /*
     * Bumblebee (bbswitch)
     */
    Manager bumblebee;
    bumblebee.m_name = "bumblebee";

    bumblebee.m_installed = exists(m_usrBin,"bumblebeed") || exists(m_usrSbin,"bumblebeed");
    bumblebee.m_running   = processRuns(m_proc,{ "bumblebeed" });
    addExisting(bumblebee.m_files,m_etc,{ "bumblebee/bumblebee.conf" });
    result.push_back(bumblebee);

    /*
     * EnvyControl: no daemon, its generated files (the blacklist, the udev rules removing the GPU, the X configuration)
     */
    Manager envy;
    envy.m_name = "envycontrol";

    envy.m_installed = exists(m_usrBin,"envycontrol");
    addExisting(envy.m_files,m_modprobe,{ "blacklist-nvidia.conf" });
    addExisting(envy.m_files,m_udev,{ "50-remove-nvidia.rules" });
    addExisting(envy.m_files,m_etc,{ "X11/xorg.conf.d/90-nvidia.conf" });
    result.push_back(envy);

    return result;
}

std::string SysFsDriverGpuConfig::Config::supergfxdMode() const
{
    const auto content = m_etc.empty() ? std::nullopt : Module::SysFs::readOptional(m_etc / "supergfxd.conf");

    return content.has_value() ? QJsonDocument::fromJson(content->toUtf8()).object().value("mode").toString().toStdString() : std::string();
}

std::vector<SysFsDriverGpuConfig::Line> SysFsDriverGpuConfig::Config::driverBlacklists() const
{
    // "blacklist nvidia", "blacklist nvidia_drm", "install nvidia /bin/false" (not nouveau: the NVIDIA driver blacklists it)
    static const QRegularExpression DISABLED("^(blacklist\\s+nvidia([-_][a-z]+)?|install\\s+nvidia([-_][a-z]+)?\\s+/(usr/)?bin/(false|true))\\s*$");

    std::vector<Line> result;

    for(const auto& directory : m_modprobe)
    {
        for(const auto& file : files(directory,".conf"))
        {
            const auto lines = matchingLines(file,DISABLED);

            result.insert(result.end(),lines.begin(),lines.end());
        }
    }

    return result;
}

std::vector<SysFsDriverGpuConfig::Line> SysFsDriverGpuConfig::Config::removeRules() const
{
    // ATTR{vendor}=="0x10de" ... ATTR{remove}="1"
    static const QRegularExpression REMOVE("0x10de.*ATTR\\{remove\\}\\s*=\\s*\"1\"");

    std::vector<Line> result;

    for(const auto& directory : m_udev)
    {
        for(const auto& file : files(directory,".rules"))
        {
            const auto lines = matchingLines(file,REMOVE);

            result.insert(result.end(),lines.begin(),lines.end());
        }
    }

    return result;
}

bool SysFsDriverGpuConfig::Config::nvidiaInstalled() const
{
    return nvidiaLoaded() || eglVendor() || !vulkanIcds().empty() || !vulkanIcdsInactive().empty() || exists(m_usrBin,"nvidia-smi");
}

bool SysFsDriverGpuConfig::Config::nvidiaLoaded() const
{
    return exists(m_proc,"driver/nvidia");
}

std::vector<std::string> SysFsDriverGpuConfig::Config::vulkanIcds() const
{
    std::vector<std::string> result;

    for(const auto& directory : m_vulkanIcd)
    {
        for(const auto& file : files(directory,".json"))
        {
            if(file.filename().string().starts_with("nvidia"))
            {
                result.push_back(file.string());
            }
        }
    }

    return result;
}

std::vector<std::string> SysFsDriverGpuConfig::Config::vulkanIcdsInactive() const
{
    std::vector<std::string> result;

    for(const auto& directory : m_vulkanIcd)
    {
        for(const auto& file : files(directory,".json_inactive"))
        {
            if(file.filename().string().starts_with("nvidia"))
            {
                result.push_back(file.string());
            }
        }
    }

    return result;
}

bool SysFsDriverGpuConfig::Config::eglVendor() const
{
    return std::any_of(m_eglVendor.begin(),m_eglVendor.end(),[](const auto& directory) { return exists(directory,"10_nvidia.json"); });
}

std::map<std::string,std::string> SysFsDriverGpuConfig::Config::driverParameters() const
{
    std::map<std::string,std::string> result;

    for(const QString& line : Module::SysFs::readOptional(m_proc / "driver/nvidia/params").value_or(QString()).split('\n'))
    {
        if(const qsizetype colon = line.indexOf(':'); colon > 0)
        {
            result[line.left(colon).trimmed().toStdString()] = line.mid(colon + 1).trimmed().toStdString();
        }
    }

    return result;
}

std::string SysFsDriverGpuConfig::Config::drmModeset() const
{
    return m_sysModule.empty() ? std::string() : Module::SysFs::readOptional(m_sysModule / "nvidia_drm/parameters/modeset").value_or(QString()).toStdString();
}

SysFsDriverGpuConfig::Service SysFsDriverGpuConfig::Config::service(const std::string& name,const std::string& process) const
{
    Service result;

    const std::string unit = name + ".service";

    for(const auto& directory : m_systemdUnits)
    {
        result.m_installed = result.m_installed || exists(directory,unit);
    }

    /*
     * Enabled: linked in a .wants directory of a target (/etc/systemd/system/<target>.wants/<unit>)
     */
    std::error_code error;

    for(const auto& entry : (m_systemdEtc.empty() ? std::filesystem::directory_iterator() : std::filesystem::directory_iterator(m_systemdEtc,error)))
    {
        if(entry.path().filename().string().ends_with(".wants") && std::filesystem::exists(entry.path() / unit))
        {
            result.m_enabled = true;
        }
    }

    result.m_running = processRuns(m_proc,{ QString::fromStdString(process) });

    return result;
}

std::vector<SysFsDriverGpuConfig::Line> SysFsDriverGpuConfig::Config::gpuVariables() const
{
    // The variables of the PRIME render offload of NVIDIA and of Mesa, the Vulkan driver chosen by a file
    static const QRegularExpression VARIABLES("^(export\\s+)?(__NV_PRIME_RENDER_OFFLOAD|__NV_PRIME_RENDER_OFFLOAD_PROVIDER|__GLX_VENDOR_LIBRARY_NAME|"
                                              "__VK_LAYER_NV_optimus|__EGL_VENDOR_LIBRARY_FILENAMES|DRI_PRIME|VK_DRIVER_FILES|VK_ICD_FILENAMES)\\s*=");

    std::vector<Line> result = m_etc.empty() ? std::vector<Line>() : matchingLines(m_etc / "environment",VARIABLES);

    for(const auto& directory : m_environmentD)
    {
        for(const auto& file : files(directory,".conf"))
        {
            const auto lines = matchingLines(file,VARIABLES);

            result.insert(result.end(),lines.begin(),lines.end());
        }
    }

    return result;
}

std::vector<SysFsDriverGpuConfig::Line> SysFsDriverGpuConfig::Config::powerManagementOff() const
{
    static const QRegularExpression OFF("^options\\s+nvidia\\s+.*\\bNVreg_DynamicPowerManagement=(0|0x0+)\\b");

    std::vector<Line> result;

    for(const auto& directory : m_modprobe)
    {
        for(const auto& file : files(directory,".conf"))
        {
            const auto lines = matchingLines(file,OFF);

            result.insert(result.end(),lines.begin(),lines.end());
        }
    }

    return result;
}

bool SysFsDriverGpuConfig::Config::systemctl(const QStringList &arguments,QString &error) const
{
    QProcess process;

    process.start("systemctl",arguments);

    if(!process.waitForFinished(30000) || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
    {
        error = QString("systemctl %1 failed: %2").arg(arguments.join(' '),QString::fromUtf8(process.readAllStandardError()).trimmed());
        return false;
    }

    LOG_I(QString("GPU configuration: systemctl ").append(arguments.join(' ')));
    return true;
}

bool SysFsDriverGpuConfig::Config::commentOut(const std::vector<Line> &lines,QString &error) const
{
    std::map<std::string,std::vector<Line>> byFile;

    for(const auto& line : lines)
    {
        if(line.m_editable)
        {
            byFile[line.m_file].push_back(line);
        }
    }

    for(const auto& [file,fileLines] : byFile)
    {
        const QString path = QString::fromStdString(file);
        QFile         input(path);

        if(!input.open(QIODevice::ReadOnly))
        {
            error = QString("%1 can not be read").arg(path);
            return false;
        }

        QStringList content = QString::fromUtf8(input.readAll()).split('\n');
        const auto  permissions = input.permissions();

        input.close();

        for(const auto& line : fileLines)
        {
            const qsizetype index = line.m_number - 1;

            // The file changed since it was read: nothing is changed
            if(index < 0 || index >= content.size() || content[index].trimmed().toStdString() != line.m_text)
            {
                error = QString("%1:%2 changed since it was read, not changed").arg(path).arg(line.m_number);
                return false;
            }

            content[index] = QString("# %1    # disabled by Lenovo Legion Linux Toolkit").arg(content[index]);
        }

        QSaveFile output(path);

        if(!output.open(QIODevice::WriteOnly) || output.write(content.join('\n').toUtf8()) < 0 || !output.commit())
        {
            error = QString("%1 can not be written").arg(path);
            return false;
        }

        QFile::setPermissions(path,permissions);

        LOG_I(QString("GPU configuration: %1 line(s) of %2 commented out").arg(fileLines.size()).arg(path));
    }

    return true;
}

bool SysFsDriverGpuConfig::Config::generatedBy(const std::string &file,const QString &generator) const
{
    const auto content = Module::SysFs::readOptional(file);

    return content.has_value() && content->left(400).contains(QString("generated by %1").arg(generator),Qt::CaseInsensitive);
}

bool SysFsDriverGpuConfig::Config::removeGeneratedFile(const std::string &file,const QString &generator,QString &error) const
{
    if(!generatedBy(file,generator))
    {
        error = QString("%1 is not generated by %2, not removed").arg(QString::fromStdString(file),generator);
        return false;
    }

    std::error_code removeError;

    if(!std::filesystem::remove(file,removeError))
    {
        error = QString("%1 can not be removed: %2").arg(QString::fromStdString(file),QString::fromStdString(removeError.message()));
        return false;
    }

    LOG_I(QString("GPU configuration: %1 (generated by %2) removed").arg(QString::fromStdString(file),generator));
    return true;
}

bool SysFsDriverGpuConfig::Config::activateVulkanIcd(const std::string &inactive,QString &error) const
{
    const std::string suffix = "_inactive";

    if(!inactive.ends_with(suffix))
    {
        error = QString("%1 is not an inactive Vulkan driver").arg(QString::fromStdString(inactive));
        return false;
    }

    const std::filesystem::path active = inactive.substr(0,inactive.size() - suffix.size());

    if(std::filesystem::exists(active))
    {
        error = QString("%1 exists, %2 not renamed").arg(QString::fromStdString(active.string()),QString::fromStdString(inactive));
        return false;
    }

    std::error_code renameError;

    std::filesystem::rename(inactive,active,renameError);

    if(renameError)
    {
        error = QString("%1 can not be renamed: %2").arg(QString::fromStdString(inactive),QString::fromStdString(renameError.message()));
        return false;
    }

    LOG_I(QString("GPU configuration: %1 renamed to %2").arg(QString::fromStdString(inactive),QString::fromStdString(active.string())));
    return true;
}

bool SysFsDriverGpuConfig::Config::reloadUdev(QString &error) const
{
    QProcess process;

    process.start("udevadm",{ "control", "--reload" });

    if(!process.waitForFinished(30000) || process.exitCode() != 0)
    {
        error = QString("udevadm control --reload failed: %1").arg(QString::fromUtf8(process.readAllStandardError()).trimmed());
        return false;
    }

    return true;
}

}
