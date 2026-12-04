// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <QObject>
#include <QString>

namespace LenovoLegionGui {

class DataProvider;

/*
 * Export of the diagnostics for a bug report (About): one archive legion-diagnostics-<time>.tar.gz with
 *  - gui/     the log of the application and its version,
 *  - system/  what a user can read: kernel, distribution, modules, PCI devices, cpufreq, power supplies,
 *  - the files of the daemon (DataType DIAGNOSTICS, one per request: its log and settings, the state of all data
 *    providers, dmesg, the journal, DMI, the firmware attributes, optionally the ACPI tables and the WMI descriptions).
 * The serial numbers, the UUID (masked by the daemon), the host name and the user name are replaced by "***" in the
 * text files. Runs in a worker thread, the result in finished().
 */
class DiagnosticsExport : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool    running READ running NOTIFY runningChanged)
    Q_PROPERTY(QString status  READ status  NOTIFY statusChanged)

public:
    explicit DiagnosticsExport(DataProvider* dataProvider,QObject* parent = nullptr);

    bool    running() const { return m_running; }
    QString status()  const { return m_status; }

    /*
     * Asks for the file (save dialog) and exports, nothing when the dialog is cancelled
     */
    Q_INVOKABLE void exportArchive(bool includeFirmware);

    /*
     * Opens the folder of the last archive in the file manager
     */
    Q_INVOKABLE void openFolder() const;

signals:
    void runningChanged();
    void statusChanged();
    void finished(bool ok,const QString& message);

private:

    struct Result
    {
        bool    ok;
        QString message;
    };

    Result run(const QString& archive,bool includeFirmware);

    void setStatus(const QString& status);

private:
    DataProvider* m_dataProvider;
    bool          m_running = false;
    QString       m_status;
    QString       m_lastArchive;
};

}
