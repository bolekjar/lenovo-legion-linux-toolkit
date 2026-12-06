// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "../DataProvider.h"

#include "../LenovoLegion-PrepareBuild/MessageRegistry.pb.h"

#include <QStringList>

#include <functional>
#include <vector>

namespace LenovoLegionDaemon {

class DataProviderManager;

/*
 * Files for a bug report which only root can read (DataType DIAGNOSTICS, exported by the GUI on About):
 *  - daemon/   the log of the daemon (the current and the previous one) and its settings with the profiles,
 *  - state/    the data of every data provider as text (protobuf text format),
 *  - system/   dmesg, the journal of the daemon and of nvidia-powerd, DMI (without the serial numbers) and the
 *              firmware attributes of the Lenovo drivers and of legion-intel-msr,
 *  - firmware/ on request: the ACPI tables of an allow list (DSDT, SSDT, ...; never MSDM / SLIC with the licenses)
 *              and the WMI devices with their descriptions (bmof).
 * The serial numbers, the UUID and the host name are masked in the text files. A message has at most 1 MB: one file per
 * request, a longer text keeps its end (the newest lines). The list of the files is built at the index 0 (only names),
 * every request reads its file (a client waits at most 5 s for a response).
 */
class DataProviderDiagnostics : public DataProvider
{
    Q_OBJECT

public:
    explicit DataProviderDiagnostics(DataProviderManager* dataProviderManager);
    ~DataProviderDiagnostics() override = default;

    QByteArray serializeAndGetData() override;
    QByteArray serializeAndGetData(const QByteArray& request) override;

public:
    static constexpr quint8 dataType = legion::messages::DataType::DIAGNOSTICS;

    static constexpr qsizetype MAX_FILE_SIZE = 900 * 1024;

private:

    struct File
    {
        QByteArray data;
        bool       truncated = false;
    };

    struct Job
    {
        QString               name;
        bool                  text;      // masked
        std::function<File()> read;
    };

    void collect(bool includeFirmware);

    void addFile(const QString& name,const QString& path,bool text = true);
    void addText(const QString& name,std::function<QByteArray()> read);
    void addCommand(const QString& name,const QString& program,const QStringList& arguments);

    void collectState();
    void collectFirmware();

    static File       readFile(const QString& path,bool text);
    static File       limit(QByteArray data);
    static QByteArray dmi();
    static QByteArray firmwareAttributes();
    static QByteArray wmiDevices();

    /*
     * Serial numbers, UUID and the host name, replaced by "***" in the text files
     */
    static QStringList secrets();

private:
    DataProviderManager* m_dataProviderManager;
    std::vector<Job>     m_jobs;
    QStringList          m_secrets;
};

}
