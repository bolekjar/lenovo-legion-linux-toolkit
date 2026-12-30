// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "DiagnosticsExport.h"

#include "../DataProvider.h"
#include "../Settings.h"

#include "../LenovoLegion-PrepareBuild/Diagnostics.pb.h"
#include "../LenovoLegion-PrepareBuild/MessageRegistry.pb.h"

#include <Core/Application.h>
#include <Core/LoggerHolder.h>

#include <QApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QProcess>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QUrl>
#include <QtConcurrent>

#include <algorithm>
#include <iterator>

namespace LenovoLegionGui {

namespace {

QByteArray readAll(const QString& path)
{
    QFile file(path);

    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool writeFile(const QString& path,const QByteArray& data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());

    QFile file(path);

    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

QByteArray command(const QString& program,const QStringList& arguments)
{
    QProcess process;

    process.setProcessChannelMode(QProcess::MergedChannels);
    process.start(program,arguments);

    if(!process.waitForFinished(5000))
    {
        process.kill();
        process.waitForFinished(500);

        return QString("%1 did not finish: %2\n").arg(program,process.errorString()).toUtf8();
    }

    return process.readAll();
}

/*
 * The output of the commands with their names as titles
 */
QByteArray commands(const QList<QPair<QString,QStringList>>& list)
{
    QByteArray text;

    for(const auto& [program,arguments] : list)
    {
        text.append("### ").append(QString(program).append(' ').append(arguments.join(' ')).trimmed().toUtf8()).append("\n\n")
            .append(command(program,arguments)).append("\n\n");
    }

    return text;
}

/*
 * cpufreq of every CPU (a user can read it)
 */
QByteArray cpufreq()
{
    const QDir cpus("/sys/devices/system/cpu");
    QByteArray text;

    text.append("online: ").append(readAll(cpus.filePath("online")).trimmed()).append('\n');

    for(const char* file : { "intel_pstate/status", "intel_pstate/no_turbo", "intel_pstate/max_perf_pct", "intel_pstate/min_perf_pct",
                                "amd_pstate/status", "cpufreq/boost", "smt/control", "smt/active" })
    {
        if(QFileInfo::exists(cpus.filePath(file)))
        {
            text.append(file).append(": ").append(readAll(cpus.filePath(file)).trimmed()).append('\n');
        }
    }

    text.append('\n');

    QStringList entries = cpus.entryList({ "cpu[0-9]*" },QDir::Dirs,QDir::NoSort);

    std::sort(entries.begin(),entries.end(),[](const QString& a,const QString& b) { return a.mid(3).toInt() < b.mid(3).toInt(); });

    for(const QString& cpu : std::as_const(entries))
    {
        const QDir freq(cpus.filePath(cpu).append("/cpufreq"));

        text.append(cpu.toUtf8()).append(':');

        for(const char* file : { "scaling_driver", "scaling_governor", "energy_performance_preference", "cpuinfo_min_freq", "cpuinfo_max_freq",
                                    "base_frequency", "scaling_min_freq", "scaling_max_freq", "scaling_cur_freq" })
        {
            const QByteArray value = readAll(freq.filePath(file)).trimmed();

            if(!value.isEmpty())
            {
                text.append(' ').append(file).append('=').append(value);
            }
        }

        text.append('\n');
    }

    return text;
}

/*
 * The CPU as the kernel identifies it: the first CPU of /proc/cpuinfo (family, model, stepping, microcode: the CPU
 * tables of legion_intel_msr match them, the brand string does not tell them) and the number of the CPUs
 */
QByteArray cpuInfo()
{
    QByteArray first;
    int        cpus = 0;

    for(const QByteArray& line : readAll("/proc/cpuinfo").split('\n'))
    {
        if(line.startsWith("processor"))
        {
            ++cpus;
        }

        if(cpus == 1)
        {
            first.append(line).append('\n');
        }
    }

    return QByteArray("CPUs: ").append(QByteArray::number(cpus)).append("\n\n").append(first);
}

/*
 * The parameters of the kernel modules of the toolkit (e.g. allow_unverified) and their lines in /etc/modprobe.d
 */
QByteArray moduleParameters()
{
    static constexpr const char* MODULES[] = { "lenovo_legion", "legion_intel_msr" };

    QByteArray text;

    for(const char* module : MODULES)
    {
        const QDir parameters(QString("/sys/module/").append(module).append("/parameters"));

        text.append("### ").append(module).append('\n');

        if(!parameters.exists())
        {
            text.append("not loaded\n\n");
            continue;
        }

        for(const QString& parameter : parameters.entryList(QDir::Files,QDir::Name))
        {
            text.append(parameter.toUtf8()).append('=').append(readAll(parameters.filePath(parameter)).trimmed()).append('\n');
        }

        text.append('\n');
    }

    text.append("### /etc/modprobe.d\n");

    const QDir modprobe("/etc/modprobe.d");

    for(const QString& file : modprobe.entryList({ "*.conf" },QDir::Files,QDir::Name))
    {
        for(const QByteArray& line : readAll(modprobe.filePath(file)).split('\n'))
        {
            if(!line.trimmed().startsWith('#') && std::any_of(std::begin(MODULES),std::end(MODULES),[&line](const char* module) { return line.contains(module); }))
            {
                text.append(file.toUtf8()).append(": ").append(line.trimmed()).append('\n');
            }
        }
    }

    return text;
}

/*
 * The power supplies (uevent) without the serial numbers
 */
QByteArray powerSupplies()
{
    const QDir supplies("/sys/class/power_supply");
    QByteArray text;

    for(const QString& supply : supplies.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System,QDir::Name))
    {
        text.append("### ").append(supply.toUtf8()).append('\n');

        for(const QByteArray& line : readAll(supplies.filePath(supply).append("/uevent")).split('\n'))
        {
            if(!line.isEmpty() && !line.contains("SERIAL"))
            {
                text.append(line).append('\n');
            }
        }

        text.append('\n');
    }

    return text;
}

}

DiagnosticsExport::DiagnosticsExport(DataProvider *dataProvider, QObject *parent) :
    QObject(parent),
    m_dataProvider(dataProvider)
{}

void DiagnosticsExport::exportArchive(bool includeFirmware)
{
    if(m_running)
    {
        return;
    }

    const QString name    = QString("legion-diagnostics-").append(QDateTime::currentDateTime().toString("yyyyMMdd-HHmm")).append(".tar.gz");
    const QString archive = QFileDialog::getSaveFileName(nullptr,"Export Diagnostics",QDir::home().filePath(name),"Archive (*.tar.gz)");

    if(archive.isEmpty())
    {
        return;
    }

    m_running = true;
    emit runningChanged();
    setStatus("Collecting…");

    auto* watcher = new QFutureWatcher<Result>(this);

    connect(watcher,&QFutureWatcher<Result>::finished,this,[this,watcher,archive] {
        const Result result = watcher->result();

        watcher->deleteLater();

        m_running = false;

        if(result.ok)
        {
            m_lastArchive = archive;
        }

        emit runningChanged();
        setStatus(result.message);
        emit finished(result.ok,result.message);
    });

    watcher->setFuture(QtConcurrent::run([this,archive,includeFirmware] { return run(archive,includeFirmware); }));
}

void DiagnosticsExport::openFolder() const
{
    if(!m_lastArchive.isEmpty())
    {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(m_lastArchive).absolutePath()));
    }
}

DiagnosticsExport::Result DiagnosticsExport::run(const QString &archive, bool includeFirmware)
{
    QTemporaryDir temporary;

    if(!temporary.isValid())
    {
        return { false, "Temporary directory can not be created" };
    }

    const QString name = QFileInfo(archive).fileName().remove(".tar.gz");
    const QDir    root(temporary.filePath(name));

    QStringList texts;      // masked
    QStringList notes;

    auto add = [&root,&texts](const QString& path,const QByteArray& data,bool text = true) {
        writeFile(root.filePath(path),data);

        if(text)
        {
            texts.append(path);
        }
    };

    auto status = [this](const QString& text) {
        QMetaObject::invokeMethod(this,[this,text] { setStatus(text); },Qt::QueuedConnection);
    };

    /*
     * The application and what a user can read
     */
    status("Collecting the system information…");

    add("gui/LenovoLegion.log",readAll(Settings::logPath()).right(900 * 1024));
    add("gui/version.txt",QString("Lenovo Legion Linux Toolkit %1\n").arg(QString::fromUtf8(bj::framework::Application::app_version)).toUtf8());

    add("system/system.txt",commands({ { "uname", { "-a" } }, { "cat", { "/etc/os-release" } }, { "lsmod", {} }, { "lspci", { "-nnk" } },
                                       { "dkms", { "status" } }, { "modinfo", { "-F", "version", "lenovo_legion" } },
                                       { "systemctl", { "is-active", "lenovo-legion-daemon.service", "nvidia-powerd.service" } } }));
    add("system/cpu.txt",cpuInfo());
    add("system/module-parameters.txt",moduleParameters());
    add("system/cpufreq.txt",cpufreq());
    add("system/power-supplies.txt",powerSupplies());

    /*
     * The files of the daemon, one per request
     */
    if(m_dataProvider == nullptr)
    {
        notes.append("The daemon is not available: its files are missing.");
    }
    else
    {
        try
        {
            uint32_t count = 1;

            for(uint32_t index = 0; index < count; ++index)
            {
                legion::messages::DiagnosticsRequest request;

                request.set_include_firmware(includeFirmware);
                request.set_index(index);

                const std::string  requestData = request.SerializeAsString();
                const QByteArray   response    = m_dataProvider->getData(static_cast<quint8>(legion::messages::DataType::DIAGNOSTICS),
                                                                         QByteArray(requestData.data(),static_cast<qsizetype>(requestData.size())));

                legion::messages::Diagnostics file;

                if(!file.ParseFromArray(response.data(),static_cast<int>(response.size())))
                {
                    notes.append(QString("A file of the daemon (%1) could not be read.").arg(index));
                    continue;
                }

                count = file.count();

                if(file.name().empty())
                {
                    continue;
                }

                const QString path = QString::fromStdString(std::string(file.name()));

                status(QString("Collecting %1 / %2: %3").arg(index + 1).arg(count).arg(path));

                add(path,QByteArray::fromStdString(std::string(file.data())),!path.startsWith("firmware/") || path.endsWith(".txt"));

                if(file.truncated())
                {
                    notes.append(QString("%1: only its end (a text) or its beginning (a binary file), it is longer than 900 kB").arg(path));
                }
            }
        }
        catch(const std::exception& ex)
        {
            notes.append(QString("The files of the daemon are not complete: %1").arg(ex.what()));
        }
    }

    /*
     * Personal data in the files of the application (the daemon masks its files)
     */
    QStringList secrets;

    if(QSysInfo::machineHostName().size() >= 3)
    {
        secrets.append(QSysInfo::machineHostName());
    }

    if(const QString user = qEnvironmentVariable("USER"); user.size() >= 3)
    {
        secrets.append(QString("/home/").append(user));
    }

    for(const QString& path : std::as_const(texts))
    {
        QByteArray data = readAll(root.filePath(path));

        for(const QString& secret : std::as_const(secrets))
        {
            data.replace(secret.toUtf8(),secret.startsWith("/home/") ? QByteArray("/home/***") : QByteArray("***"));
        }

        writeFile(root.filePath(path),data);
    }

    QByteArray readme("Diagnostics of Lenovo Legion Linux Toolkit for a bug report.\n"
                      "The serial numbers, the UUID, the host name and the user name are replaced by ***.\n");

    readme.append(includeFirmware ? "The ACPI tables (without MSDM / SLIC) and the WMI descriptions are in firmware/.\n"
                                  : "Without the firmware tables.\n");

    if(!notes.isEmpty())
    {
        readme.append("\nNotes:\n- ").append(notes.join("\n- ").toUtf8()).append('\n');
    }

    add("README.txt",readme,false);

    /*
     * The archive
     */
    status("Writing the archive…");

    const QByteArray output = command("tar",{ "-czf", archive, "-C", temporary.path(), name });

    if(!QFileInfo::exists(archive))
    {
        return { false, QString("The archive could not be written: %1").arg(QString::fromUtf8(output).trimmed()) };
    }

    LOG_I(QString("Diagnostics exported to ").append(archive));

    return { true, QString("Saved to %1 (%2 kB)").arg(archive).arg(QFileInfo(archive).size() / 1024) };
}

void DiagnosticsExport::setStatus(const QString &status)
{
    if(m_status != status)
    {
        m_status = status;
        emit statusChanged();
    }
}

}
