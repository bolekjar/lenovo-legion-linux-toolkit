// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2027
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDriverPowerConfig.h"
#include "../FileIO.h"

#include "../KitLog.h"

#include <QFile>
#include <QProcess>
#include <QSaveFile>
#include <QRegularExpression>

#include <algorithm>
#include <set>
#include <system_error>

namespace LenovoLegionDaemon::Kit {

namespace {

// The unit directories of systemd in the order of their precedence, the administrator's (/etc) first
const std::vector<std::filesystem::path> SYSTEMD_UNITS = { "/etc/systemd/system", "/usr/lib/systemd/system", "/lib/systemd/system" };

QByteArray readFile(const std::filesystem::path& path)
{
    QFile file(QString::fromStdString(path.string()));

    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// The arguments of the command line of a process (separated by NUL)
QStringList commandLine(const std::filesystem::path& process)
{
    QStringList result;

    for(const QByteArray& argument : readFile(process / "cmdline").split('\0'))
    {
        if(!argument.isEmpty())
        {
            result << QString::fromUtf8(argument);
        }
    }

    return result;
}

}

SysFsDriverPowerConfig::SysFsDriverPowerConfig() : SysFsDriver(DRIVER_NAME,"/proc",{}) {}

void SysFsDriverPowerConfig::init()
{
    LOG_D(__PRETTY_FUNCTION__);

    clean();

    m_descriptor["proc"]    = m_path;
    m_descriptor["changes"] = CHANGES;
    m_descriptor["cpu"]     = "/sys/devices/system/cpu";

    m_descriptor["tlp_conf"]  = "/etc/tlp.conf";
    m_descriptor["tuned_etc"] = "/etc/tuned";
    m_descriptor["tuned_lib"] = "/usr/lib/tuned";
    m_descriptor["gamemoded"] = "/usr/bin/gamemoded";
    m_descriptor["gamemode"]  = "/etc/gamemode.ini";
    m_descriptor["home"]      = "/home";

    if(std::filesystem::is_directory("/etc/tlp.d"))
    {
        m_descriptor["tlp_d"] = "/etc/tlp.d";
    }

    if(std::filesystem::is_directory("/etc/systemd/system"))
    {
        m_descriptor["systemd_etc"] = "/etc/systemd/system";
    }

    int                             index = 0;
    std::set<std::filesystem::path> seen;      // /lib is a link to /usr/lib on merged systems: once

    for(const auto& path : SYSTEMD_UNITS)
    {
        std::error_code error;

        if(std::filesystem::is_directory(path) && seen.insert(std::filesystem::canonical(path,error)).second)
        {
            m_descriptor[QString("systemd_units").append(QString::number(index++))] = path;
        }
    }
}

SysFsDriverPowerConfig::Config::Config(const SysFsDriver::DescriptorType& descriptor) :
    m_proc(descriptor.value("proc")),
    m_cpu(descriptor.value("cpu")),
    m_systemdEtc(descriptor.value("systemd_etc")),
    m_systemdUnits([&descriptor] {
        std::vector<std::filesystem::path> result;

        for(int index = 0; descriptor.contains(QString("systemd_units").append(QString::number(index))); ++index)
        {
            result.push_back(descriptor.value(QString("systemd_units").append(QString::number(index))));
        }

        return result;
    }()),
    m_changes(descriptor.value("changes")),
    m_tlpConf(descriptor.value("tlp_conf")),
    m_tlpDropIns(descriptor.value("tlp_d")),
    m_tunedEtc(descriptor.value("tuned_etc")),
    m_tunedLib(descriptor.value("tuned_lib")),
    m_gameModed(descriptor.value("gamemoded")),
    m_gameModeConf(descriptor.value("gamemode")),
    m_home(descriptor.value("home"))
{}

std::string SysFsDriverPowerConfig::unitName(const std::string& name)
{
    return name.find('.') == std::string::npos ? name + ".service" : name;
}

SysFsDriverPowerConfig::Service SysFsDriverPowerConfig::Config::service(const std::string& name,const std::string& program) const
{
    Service     result;
    const auto  unit = unitName(name);

    for(const auto& directory : m_systemdUnits)
    {
        result.m_installed = result.m_installed || std::filesystem::exists(directory / unit);
    }

    // Enabled: linked in a .wants directory of a target (/etc/systemd/system/<target>.wants/<unit>)
    std::error_code error;

    if(!m_systemdEtc.empty())
    {
        for(const auto& entry : std::filesystem::directory_iterator(m_systemdEtc,error))
        {
            if(entry.path().filename().string().ends_with(".wants") && std::filesystem::exists(entry.path() / unit))
            {
                result.m_enabled = true;
            }
        }
    }

    // The process: the program (or the script of an interpreter) in its command line
    if(m_proc.empty() || program.empty())
    {
        return result;
    }

    for(const auto& process : std::filesystem::directory_iterator(m_proc,error))
    {
        const std::string pid = process.path().filename().string();

        if(pid.empty() || pid.find_first_not_of("0123456789") != std::string::npos)
        {
            continue;
        }

        const QStringList arguments = commandLine(process.path());

        /*
         * The program itself, or the first argument of an interpreter which is not its option ("python3 -Es
         * /usr/sbin/tuned -l -P")
         */
        for(qsizetype index = 0; index < arguments.size(); ++index)
        {
            if(index > 0 && arguments.at(index).startsWith('-'))
            {
                continue;
            }

            if(arguments.at(index).section('/',-1) == QString::fromStdString(program))
            {
                result.m_running   = true;
                result.m_arguments = arguments.mid(index + 1);

                return result;
            }

            if(index > 0)
            {
                break;
            }
        }
    }

    return result;
}

std::string SysFsDriverPowerConfig::Config::eppDriver() const
{
    if(m_cpu.empty())
    {
        return {};
    }

    for(const char* driver : { "intel_pstate", "amd_pstate" })
    {
        if(FileIO::readOptional(m_cpu / driver / "status").value_or(QString()).trimmed() == "active")
        {
            return driver;
        }
    }

    return {};
}

std::string SysFsDriverPowerConfig::Config::execStart(const std::string& name) const
{
    static const QRegularExpression EXEC_START("^\\s*ExecStart\\s*=\\s*[-@:+!]*(\\S+)");

    for(const auto& directory : m_systemdUnits)
    {
        for(const QByteArray& line : readFile(directory / (name + ".service")).split('\n'))
        {
            if(const auto match = EXEC_START.match(QString::fromUtf8(line)); match.hasMatch())
            {
                return match.captured(1).toStdString();
            }
        }
    }

    return {};
}

std::filesystem::path SysFsDriverPowerConfig::Config::dropIn(const std::string& name) const
{
    if(m_systemdEtc.empty())
    {
        return {};
    }

    const auto path = m_systemdEtc / (name + ".service.d") / DROP_IN;

    return std::filesystem::exists(path) ? path : std::filesystem::path();
}

QStringList SysFsDriverPowerConfig::Config::dropInLines(const std::string& name) const
{
    const auto path = dropIn(name);

    return path.empty() ? QStringList() : QString::fromUtf8(readFile(path)).split('\n',Qt::SkipEmptyParts);
}

std::filesystem::path SysFsDriverPowerConfig::Config::tlpDropIn() const
{
    return m_tlpDropIns.empty() ? std::filesystem::path() : m_tlpDropIns / DROP_IN;
}

std::vector<std::filesystem::path> SysFsDriverPowerConfig::Config::tlpAfterDropIn() const
{
    std::vector<std::filesystem::path> result;
    std::error_code                    error;

    if(!m_tlpDropIns.empty())
    {
        for(const auto& entry : std::filesystem::directory_iterator(m_tlpDropIns,error))
        {
            const std::string name = entry.path().filename().string();

            if(name.ends_with(".conf") && name > DROP_IN)
            {
                result.push_back(entry.path());
            }
        }

        std::sort(result.begin(),result.end());
    }

    if(!m_tlpConf.empty() && std::filesystem::exists(m_tlpConf))
    {
        result.push_back(m_tlpConf);
    }

    return result;
}

std::optional<SysFsDriverPowerConfig::TunedProfile> SysFsDriverPowerConfig::Config::tunedProfile(const QString& name) const
{
    static const QRegularExpression SECTION("^\\s*\\[([^\\]]+)\\]\\s*$");
    static const QRegularExpression OPTION("^\\s*([A-Za-z0-9_.-]+)\\s*=\\s*(.*?)\\s*$");

    if(name.isEmpty() || name.contains('/'))
    {
        return std::nullopt;
    }

    for(const auto& directory : { m_tunedEtc / "profiles", m_tunedEtc, m_tunedLib / "profiles", m_tunedLib })
    {
        const auto file = directory / name.toStdString() / "tuned.conf";

        if(directory.empty() || !std::filesystem::is_regular_file(file))
        {
            continue;
        }

        TunedProfile profile   { file, {}, {} };
        QString      section;
        QString      type;

        // An instance is complete at the next section (its type= may come after other options)
        auto close = [&profile,&section,&type] {
            if(!section.isEmpty() && section != "main")
            {
                profile.instances.emplace_back(section,type.isEmpty() ? section : type);
            }
        };

        for(const QString& line : lines(file))
        {
            if(line.trimmed().startsWith('#'))
            {
                continue;
            }

            if(const auto match = SECTION.match(line); match.hasMatch())
            {
                close();
                section = match.captured(1).trimmed();
                type.clear();
            }
            else if(const auto option = OPTION.match(line); option.hasMatch())
            {
                if(section == "main" && option.captured(1) == "include")
                {
                    for(const QString& include : option.captured(2).split(',',Qt::SkipEmptyParts))
                    {
                        profile.includes << include.trimmed();
                    }
                }
                else if(option.captured(1) == "type")
                {
                    type = option.captured(2);
                }
            }
        }

        close();
        return profile;
    }

    return std::nullopt;
}

std::filesystem::path SysFsDriverPowerConfig::Config::tunedCustomProfiles() const
{
    if(m_tunedEtc.empty() || !std::filesystem::is_directory(m_tunedEtc))
    {
        return {};
    }

    return !m_tunedLib.empty() && std::filesystem::is_directory(m_tunedLib / "profiles") ? m_tunedEtc / "profiles" : m_tunedEtc;
}

QStringList SysFsDriverPowerConfig::Config::tunedActive() const
{
    return m_tunedEtc.empty() ? QStringList() : QString::fromUtf8(readFile(m_tunedEtc / "active_profile")).simplified().split(' ',Qt::SkipEmptyParts);
}

std::filesystem::path SysFsDriverPowerConfig::Config::tunedPpdConf() const
{
    return m_tunedEtc.empty() || !std::filesystem::exists(m_tunedEtc / "ppd.conf") ? std::filesystem::path() : m_tunedEtc / "ppd.conf";
}

std::vector<std::filesystem::path> SysFsDriverPowerConfig::Config::tunedOwnProfiles() const
{
    std::vector<std::filesystem::path> result;
    std::error_code                    error;
    const auto                         custom = tunedCustomProfiles();

    if(custom.empty())
    {
        return result;
    }

    for(const auto& entry : std::filesystem::directory_iterator(custom,error))
    {
        if(entry.path().filename().string().starts_with(TUNED_PREFIX) && ownFile(entry.path() / "tuned.conf"))
        {
            result.push_back(entry.path());
        }
    }

    std::sort(result.begin(),result.end());
    return result;
}

namespace {

// A line of ppd.conf: its section, a value of [profiles] or [battery] ("balanced = balanced-battery": the key part, the value, the rest)
struct PpdLine {
    bool    mapping = false;
    QString key;
    QString value;
    QString rest;
};

std::vector<PpdLine> ppdLines(const QStringList& lines)
{
    static const QRegularExpression SECTION("^\\s*\\[([^\\]]+)\\]\\s*$");
    static const QRegularExpression MAPPING("^(\\s*[A-Za-z0-9_-]+\\s*=\\s*)(\\S+)(.*)$");

    std::vector<PpdLine> result;
    QString              section;

    for(const QString& line : lines)
    {
        PpdLine parsed;

        if(const auto match = SECTION.match(line); match.hasMatch())
        {
            section = match.captured(1).trimmed();
        }
        else if(const auto mapping = MAPPING.match(line); mapping.hasMatch() && (section == "profiles" || section == "battery"))
        {
            parsed = { true, mapping.captured(1), mapping.captured(2), mapping.captured(3) };
        }

        if(!parsed.mapping)
        {
            parsed.rest = line;
        }

        result.push_back(parsed);
    }

    return result;
}

}

QStringList SysFsDriverPowerConfig::Config::ppdProfiles(const QStringList& lines)
{
    QStringList result;

    for(const auto& line : ppdLines(lines))
    {
        if(line.mapping)
        {
            result << line.value;
        }
    }

    return result;
}

QStringList SysFsDriverPowerConfig::Config::ppdWithPrefix(const QStringList& lines,bool prefixed)
{
    QStringList result;

    for(const auto& line : ppdLines(lines))
    {
        if(!line.mapping)
        {
            result << line.rest;
            continue;
        }

        QString value = line.value;

        if(prefixed && !value.startsWith(TUNED_PREFIX))
        {
            value.prepend(TUNED_PREFIX);
        }
        else if(!prefixed && value.startsWith(TUNED_PREFIX))
        {
            value.remove(0,QString(TUNED_PREFIX).size());
        }

        result << line.key + value + line.rest;
    }

    return result;
}

bool SysFsDriverPowerConfig::Config::gameModeInstalled() const
{
    return !m_gameModed.empty() && std::filesystem::exists(m_gameModed);
}

std::filesystem::path SysFsDriverPowerConfig::Config::gameModeConf() const
{
    return m_gameModeConf;
}

std::vector<std::filesystem::path> SysFsDriverPowerConfig::Config::gameModeUserConfs() const
{
    std::vector<std::filesystem::path> result;
    std::error_code                    error;

    if(m_home.empty())
    {
        return result;
    }

    for(const auto& entry : std::filesystem::directory_iterator(m_home,error))
    {
        if(const auto file = entry.path() / ".config" / "gamemode.ini"; std::filesystem::is_regular_file(file,error))
        {
            result.push_back(file);
        }
    }

    std::sort(result.begin(),result.end());
    return result;
}

QStringList SysFsDriverPowerConfig::Config::lines(const std::filesystem::path& path)
{
    return QString::fromUtf8(readFile(path)).split('\n');
}

bool SysFsDriverPowerConfig::Config::ownFile(const std::filesystem::path& path)
{
    return readFile(path).contains(MARKER);
}

bool SysFsDriverPowerConfig::Config::writeFile(const std::filesystem::path& path,const QStringList& lines,QString& error) const
{
    const auto      directory = path.parent_path();
    std::error_code created;

    std::filesystem::create_directories(directory,created);

    QFile file(QString::fromStdString(path.string()));

    if(!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(lines.join('\n').append('\n').toUtf8()) < 0)
    {
        error = QString("%1 can not be written: %2").arg(file.fileName(),file.errorString());
        return false;
    }

    file.close();

    /*
     * Readable by all as every configuration (the umask of the daemon is for its own files of the group legion):
     * systemd does not take a drop-in which is not world readable at the reload (NeedDaemonReload stays)
     */
    std::error_code mode;

    std::filesystem::permissions(directory,std::filesystem::perms::owner_all | std::filesystem::perms::group_read | std::filesystem::perms::group_exec |
                                 std::filesystem::perms::others_read | std::filesystem::perms::others_exec,mode);
    std::filesystem::permissions(path,std::filesystem::perms::owner_read | std::filesystem::perms::owner_write |
                                 std::filesystem::perms::group_read | std::filesystem::perms::others_read,mode);

    if(mode)
    {
        error = QString("%1 can not be made readable: %2").arg(file.fileName(),QString::fromStdString(mode.message()));
        return false;
    }

    LOG_I(QString("Power configuration: written ").append(file.fileName()));
    return true;
}

bool SysFsDriverPowerConfig::Config::removeFile(const std::filesystem::path& path,QString& error) const
{
    std::error_code removed;

    if(!std::filesystem::exists(path))
    {
        return true;
    }

    if(!std::filesystem::remove(path,removed))
    {
        error = QString("%1 can not be removed: %2").arg(QString::fromStdString(path.string()),QString::fromStdString(removed.message()));
        return false;
    }

    LOG_I(QString("Power configuration: removed ").append(QString::fromStdString(path.string())));
    return true;
}

bool SysFsDriverPowerConfig::Config::writeDropIn(const std::string& name,const QStringList& lines,QString& error) const
{
    if(m_systemdEtc.empty())
    {
        error = "/etc/systemd/system does not exist";
        return false;
    }

    return writeFile(m_systemdEtc / (name + ".service.d") / DROP_IN,lines,error) && systemctl({ "daemon-reload" },error);
}

bool SysFsDriverPowerConfig::Config::removeDropIn(const std::string& name,QString& error) const
{
    const auto path = dropIn(name);

    if(path.empty())
    {
        return true;
    }

    if(!removeFile(path,error))
    {
        return false;
    }

    // Its directory when it is empty now (another drop-in of the administrator stays)
    std::error_code removed;

    std::filesystem::remove(path.parent_path(),removed);

    return systemctl({ "daemon-reload" },error);
}

bool SysFsDriverPowerConfig::Config::masked(const std::string& unit) const
{
    std::error_code error;

    return !m_systemdEtc.empty() && std::filesystem::read_symlink(m_systemdEtc / unit,error) == "/dev/null";
}

std::vector<SysFsDriverPowerConfig::Change> SysFsDriverPowerConfig::Config::changes() const
{
    std::vector<Change> result;

    if(m_changes.empty())
    {
        return result;
    }

    for(const QByteArray& line : readFile(m_changes).split('\n'))
    {
        const QList<QByteArray> fields = line.simplified().split(' ');

        if(fields.size() == 2 && (fields[0] == DISABLED || fields[0] == STOPPED || fields[0] == MASKED))
        {
            result.push_back({ fields[0].toStdString(), fields[1].toStdString() });
        }
    }

    return result;
}

bool SysFsDriverPowerConfig::Config::record(const Change& change,QString& error) const
{
    auto changes = this->changes();

    if(std::find(changes.begin(),changes.end(),change) != changes.end())
    {
        return true;
    }

    changes.push_back(change);
    return writeChanges(changes,error);
}

bool SysFsDriverPowerConfig::Config::forget(const Change& change,QString& error) const
{
    auto changes = this->changes();

    std::erase(changes,change);
    return writeChanges(changes,error);
}

bool SysFsDriverPowerConfig::Config::writeChanges(const std::vector<Change>& changes,QString& error) const
{
    if(m_changes.empty())
    {
        error = "The record of the changes of the system is not known";
        return false;
    }

    QStringList lines = { "# The changes of the system made by the fixes of Lenovo Legion Linux Toolkit (Power Configuration),",
                          "# undone there (Undo) or at the removal of the toolkit (lenovo-legion-cleanup.sh: the masked units)" };

    for(const auto& change : changes)
    {
        lines << QString::fromStdString(change.action + " " + change.unit);
    }

    QSaveFile file(QString::fromStdString(m_changes.string()));

    if(!file.open(QIODevice::WriteOnly) || file.write(lines.join('\n').append('\n').toUtf8()) < 0 || !file.commit())
    {
        error = QString("%1 can not be written: %2").arg(file.fileName(),file.errorString());
        return false;
    }

    return true;
}

bool SysFsDriverPowerConfig::Config::run(const QString& program,const QStringList& arguments,QString& error) const
{
    QProcess process;

    process.start(program,arguments);

    if(!process.waitForFinished(30000) || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
    {
        const QString output = QString::fromUtf8(process.readAllStandardError()).trimmed();

        error = QString("%1 %2 failed: %3").arg(program,arguments.join(' '),output.isEmpty() ? process.errorString() : output);
        return false;
    }

    LOG_I(QString("Power configuration: %1 %2").arg(program,arguments.join(' ')));
    return true;
}

}
