// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "../Paths.h"
#include "DataProviderDiagnostics.h"
#include "DataProviderManager.h"

#include "../LenovoLegion-PrepareBuild/Diagnostics.pb.h"
#include "../LenovoLegion-PrepareBuild/UiOptions.pb.h"

#include <Core/Application.h>
#include <Core/LoggerHolder.h>

#include <google/protobuf/descriptor.h>
#include <google/protobuf/dynamic_message.h>
#include <google/protobuf/text_format.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSysInfo>

#include <algorithm>
#include <memory>

namespace LenovoLegionDaemon {

namespace {

/*
 * ACPI tables without personal data (MSDM / SLIC carry the license of Windows, they are never included)
 */
const QStringList ACPI_TABLES = { "DSDT", "SSDT", "FACP", "APIC", "MCFG", "HPET", "ECDT", "DMAR", "LPIT", "FPDT", "WSMT",
                                  "NHLT", "PHAT", "SRAT", "SLIT", "DBG2", "DBGP", "BOOT", "UEFI", "TPM2", "SDEV" };

const QStringList DMI_PRIVATE = { "product_serial", "board_serial", "chassis_serial", "product_uuid" };

/*
 * Firmware data of the kernel module lenovo_legion (legion-debugfs.c): a directory per device with firmware_data
 */
constexpr const char* FIRMWARE_DATA_DIR = "/sys/kernel/debug/lenovo_legion";

QByteArray readAll(const QString& path)
{
    QFile file(path);

    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

}

DataProviderDiagnostics::DataProviderDiagnostics(DataProviderManager* dataProviderManager) :
    DataProvider(dataProviderManager, dataType),
    m_dataProviderManager(dataProviderManager)
{}

QByteArray DataProviderDiagnostics::serializeAndGetData()
{
    return serializeAndGetData({});
}

QByteArray DataProviderDiagnostics::serializeAndGetData(const QByteArray &requestData)
{
    legion::messages::DiagnosticsRequest request;

    if(!requestData.isEmpty() && !request.ParseFromArray(requestData.data(),requestData.size()))
    {
        THROW_EXCEPTION(exception_T, ERROR_CODES::INVALID_DATA, "Parse of data message error !");
    }

    if(request.index() == 0 || m_jobs.empty())
    {
        collect(request.include_firmware());
    }

    legion::messages::Diagnostics diagnostics;

    diagnostics.set_count(static_cast<uint32_t>(m_jobs.size()));

    if(request.index() < m_jobs.size())
    {
        const Job& job  = m_jobs[request.index()];
        File       file;

        try
        {
            file = job.read();
        }
        catch(const std::exception& ex)
        {
            file.data = QString("error: %1\n").arg(ex.what()).toUtf8();
        }
        catch(...)
        {
            file.data = "error\n";
        }

        if(job.text)
        {
            for(const QString& secret : std::as_const(m_secrets))
            {
                file.data.replace(secret.toUtf8(),"***");
            }
        }

        diagnostics.set_name(job.name.toStdString());
        diagnostics.set_data(file.data.toStdString());
        diagnostics.set_truncated(file.truncated);
    }

    /*
     * The last file was sent: the list is released
     */
    if(request.index() + 1 >= m_jobs.size())
    {
        m_jobs.clear();
    }

    QByteArray byteArray;

    byteArray.resize(diagnostics.ByteSizeLong());

    if(!diagnostics.SerializeToArray(byteArray.data(), byteArray.size()))
    {
        THROW_EXCEPTION(exception_T, ERROR_CODES::SERIALIZE_ERROR, "Serialize of data message error !");
    }

    return byteArray;
}

void DataProviderDiagnostics::collect(bool includeFirmware)
{
    LOG_I(QString("Diagnostics requested").append(includeFirmware ? " (with the firmware tables)" : ""));

    m_jobs.clear();
    m_secrets = secrets();

    /*
     * The log of the daemon: the current one and the newest of the previous ones
     */
    const QDir logs(Paths::logDir());

    addFile("daemon/LenovoLegion-Daemon.log",logs.filePath("LenovoLegion-Daemon.log"));

    const QStringList previous = logs.entryList({ "LenovoLegion-Daemon-*.log" },QDir::Files,QDir::Time);

    if(!previous.isEmpty())
    {
        addFile(QString("daemon/").append(previous.first()),logs.filePath(previous.first()));
    }

    addFile("daemon/LenovoLegion-Daemon.ini",Paths::settingsFile());

    collectState();

    addCommand("system/dmesg.txt","dmesg",{});
    addCommand("system/journal-daemon.txt","journalctl",{ "-b", "-u", "lenovo-legion-daemon.service", "--no-pager", "-o", "short-precise", "-n", "5000" });
    addCommand("system/journal-nvidia-powerd.txt","journalctl",{ "-b", "-u", "nvidia-powerd.service", "--no-pager", "-o", "short-precise", "-n", "1000" });

    addText("system/dmi.txt",&DataProviderDiagnostics::dmi);
    addText("system/firmware-attributes.txt",&DataProviderDiagnostics::firmwareAttributes);

    /*
     * The data the kernel module read from the firmware (WMI data blocks as the firmware returned them and as the
     * driver took them, e.g. the lights and the fan table), debugfs of lenovo_legion
     */
    const QDir firmwareData(FIRMWARE_DATA_DIR);

    for(const QString& device : firmwareData.entryList(QDir::Dirs | QDir::NoDotAndDotDot,QDir::Name))
    {
        addFile(QString("system/firmware-data/").append(device).append(".txt"),QDir(firmwareData.filePath(device)).filePath("firmware_data"),true);
    }

    if(includeFirmware)
    {
        collectFirmware();
    }
}

void DataProviderDiagnostics::addFile(const QString &name, const QString &path, bool text)
{
    if(QFileInfo::exists(path))
    {
        m_jobs.push_back({ name, text, [path,text] { return readFile(path,text); } });
    }
}

void DataProviderDiagnostics::addText(const QString &name, std::function<QByteArray ()> read)
{
    m_jobs.push_back({ name, true, [read] { return limit(read()); } });
}

void DataProviderDiagnostics::addCommand(const QString &name, const QString &program, const QStringList &arguments)
{
    addText(name,[program,arguments] {
        QProcess process;

        process.setProcessChannelMode(QProcess::MergedChannels);
        process.start(program,arguments);

        if(!process.waitForFinished(3000))
        {
            process.kill();
            process.waitForFinished(500);

            return QString("%1 did not finish: %2\n").arg(program,process.errorString()).toUtf8();
        }

        return process.readAll();
    });
}

void DataProviderDiagnostics::collectState()
{
    using namespace google::protobuf;

    m_dataProviderManager->forEachDataProviderDo([this](DataProvider& provider) {

        const EnumValueDescriptor* type = legion::messages::DataType_descriptor()->FindValueByNumber(provider.m_dataType);

        if(type == nullptr || provider.m_dataType == dataType)
        {
            return;
        }

        const Descriptor* descriptor = DescriptorPool::generated_pool()->FindMessageTypeByName(type->options().GetExtension(legion::ui::message));

        if(descriptor == nullptr)
        {
            return;
        }

        DataProvider* source = &provider;

        addText(QString("state/").append(QString::fromStdString(std::string(type->name()))).append(".txt"),[source,descriptor] {
            const QByteArray         data = source->serializeAndGetData();
            std::unique_ptr<Message> message(MessageFactory::generated_factory()->GetPrototype(descriptor)->New());
            std::string              text;

            if(!message->ParseFromArray(data.data(),static_cast<int>(data.size())) || !TextFormat::PrintToString(*message,&text))
            {
                return QByteArray("not readable\n");
            }

            return QByteArray::fromStdString(text);
        });
    });
}

void DataProviderDiagnostics::collectFirmware()
{
    /*
     * ACPI tables of the allow list (also the SSDTs loaded later, "dynamic")
     */
    for(const QString& directory : { QString("/sys/firmware/acpi/tables"), QString("/sys/firmware/acpi/tables/dynamic") })
    {
        const QDir tables(directory);

        for(const QString& table : tables.entryList(QDir::Files,QDir::Name))
        {
            if(std::any_of(ACPI_TABLES.begin(),ACPI_TABLES.end(),[&table](const QString& allowed) { return table.startsWith(allowed); }))
            {
                addFile(QString("firmware/acpi/").append(directory.endsWith("dynamic") ? "dynamic/" : "").append(table),tables.filePath(table),false);
            }
        }
    }

    /*
     * WMI devices (GUID, instances, the driver) and their descriptions (binary MOF)
     */
    addText("firmware/wmi-devices.txt",&DataProviderDiagnostics::wmiDevices);

    const QDir wmi("/sys/bus/wmi/devices");

    for(const QString& device : wmi.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System,QDir::Name))
    {
        addFile(QString("firmware/wmi/").append(device).append(".bmof"),QDir(wmi.filePath(device)).filePath("bmof"),false);
    }
}

DataProviderDiagnostics::File DataProviderDiagnostics::readFile(const QString &path, bool text)
{
    QFile file(path);
    File  result;

    if(!file.open(QIODevice::ReadOnly))
    {
        result.data = QString("not readable: %1\n").arg(file.errorString()).toUtf8();
        return result;
    }

    /*
     * A text keeps its end (the newest lines of a log), a binary file its beginning
     */
    if(file.size() > MAX_FILE_SIZE)
    {
        if(text)
        {
            file.seek(file.size() - MAX_FILE_SIZE);
        }

        result.data      = file.read(MAX_FILE_SIZE);
        result.truncated = true;
        return result;
    }

    result.data = file.readAll();
    return result;
}

DataProviderDiagnostics::File DataProviderDiagnostics::limit(QByteArray data)
{
    File result;

    result.truncated = data.size() > MAX_FILE_SIZE;
    result.data      = result.truncated ? data.right(MAX_FILE_SIZE) : std::move(data);

    return result;
}

QByteArray DataProviderDiagnostics::dmi()
{
    const QDir dmi("/sys/class/dmi/id");
    QByteArray text;

    for(const QString& entry : dmi.entryList(QDir::Files,QDir::Name))
    {
        if(!DMI_PRIVATE.contains(entry) && entry != "uevent" && entry != "modalias")
        {
            text.append(entry.toUtf8()).append(": ").append(readAll(dmi.filePath(entry)).trimmed()).append('\n');
        }
    }

    return text;
}

QByteArray DataProviderDiagnostics::firmwareAttributes()
{
    QByteArray text;

    for(const QString& classPath : { QString("/sys/class/legion-firmware-attributes"), QString("/sys/class/firmware-attributes"),
                                     QString("/sys/class/legion-intel-msr") })
    {
        const QDir devices(classPath);

        for(const QString& device : devices.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System,QDir::Name))
        {
            const QDir attributes(QString(classPath).append('/').append(device).append("/attributes"));

            for(const QString& attribute : attributes.entryList(QDir::Dirs | QDir::NoDotAndDotDot,QDir::Name))
            {
                const QDir values(attributes.filePath(attribute));

                for(const QString& value : values.entryList(QDir::Files | QDir::Readable,QDir::Name))
                {
                    text.append(QString("%1/%2/%3: ").arg(device,attribute,value).toUtf8()).append(readAll(values.filePath(value)).trimmed()).append('\n');
                }
            }
        }
    }

    return text;
}

QByteArray DataProviderDiagnostics::wmiDevices()
{
    const QDir wmi("/sys/bus/wmi/devices");
    QByteArray list;

    for(const QString& device : wmi.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System,QDir::Name))
    {
        const QDir path(wmi.filePath(device));

        auto value = [&path](const QString& file) {
            const QByteArray data = readAll(path.filePath(file)).trimmed();
            return data.isEmpty() ? QByteArray("-") : data;
        };

        const QString driver = QFileInfo(path.filePath("driver")).symLinkTarget().section('/',-1);

        list.append(QString("%1 guid=%2 instance_count=%3 expensive=%4 object_id=%5 notify_id=%6 driver=%7\n")
                    .arg(device,value("guid"),value("instance_count"),value("expensive"),value("object_id"),value("notify_id"),
                         driver.isEmpty() ? QString("-") : driver).toUtf8());
    }

    return list;
}

QStringList DataProviderDiagnostics::secrets()
{
    QStringList secrets;

    for(const QString& entry : DMI_PRIVATE)
    {
        const QString value = QString::fromUtf8(readAll(QString("/sys/class/dmi/id/").append(entry))).trimmed();

        // Placeholders of the firmware are not personal
        if(value.size() >= 4 && !value.contains("to be filled",Qt::CaseInsensitive) && !value.contains("default string",Qt::CaseInsensitive))
        {
            secrets.append(value);
        }
    }

    const QString host = QSysInfo::machineHostName();

    if(host.size() >= 3)
    {
        secrets.append(host);
    }

    return secrets;
}

}
