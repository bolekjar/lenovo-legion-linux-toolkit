// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "AdvisorModel.h"
#include "AdvisorSettings.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantList>

namespace LenovoLegionGui {
class DataSource;
}

namespace LenovoLegionGui::Advisor {

/*
 * Power assistant (UiDesign.md 9, context property "advisor"): evaluates the rules (RuleRegistry) on the data of all
 * data sources of their data types, on the values of the daemon and with the changes of the user not applied yet.
 * Independent of the pages: it watches the data sources by DataSourceHub and keeps own data sources of the data types
 * of the rules (data also without an open page).
 */
class Advisor : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool    enabled      READ enabled      WRITE setEnabled NOTIFY changed)
    Q_PROPERTY(QObject* model       READ model        CONSTANT)
    Q_PROPERTY(int     conflicts    READ conflicts    NOTIFY changed)
    Q_PROPERTY(int     warnings     READ warnings     NOTIFY changed)
    Q_PROPERTY(int     infos        READ infos        NOTIFY changed)
    Q_PROPERTY(int     pending      READ pending      NOTIFY changed)   // caused by changes not applied yet
    Q_PROPERTY(int     resolved     READ resolved     NOTIFY changed)   // fixed by changes not applied yet
    Q_PROPERTY(int     worst        READ worst        NOTIFY changed)   // Severity of the worst finding, -1 none
    Q_PROPERTY(QString summary      READ summary      NOTIFY changed)
    Q_PROPERTY(int     ignoredCount READ ignoredCount NOTIFY changed)

    // How often the statistics collected by the daemon are read (ms, 1000 - 60000, saved)
    Q_PROPERTY(int     statisticsRefreshMs READ statisticsRefreshMs WRITE setStatisticsRefreshMs NOTIFY changed)

    // Effective values (Metric): [{id, group, label, text, appliedText, changed, limitedBy, detail}] in the order of the
    // metrics, text with the changes not applied yet, appliedText without them
    Q_PROPERTY(QVariantList metrics READ metrics NOTIFY changed)
    // The main effective values in one line ("CPU 45 W sustained · up to 5.4 GHz · GPU 140 W")
    Q_PROPERTY(QString headline     READ headline     NOTIFY changed)
    // What the settings are good for (Assessment): {cpuLevel, gpuLevel, useCase, notes, changed}, empty when unknown;
    // changed: the changes not applied yet change it
    Q_PROPERTY(QVariantMap assessment READ assessment NOTIFY changed)

public:

    explicit Advisor(QObject* parent = nullptr);

    bool     enabled() const;
    void     setEnabled(bool enabled);

    QObject* model();
    int      conflicts() const;
    int      warnings() const;
    int      infos() const;
    int      pending() const;
    int      resolved() const;
    int      worst() const;
    QString  summary() const;
    int      ignoredCount() const;

    int      statisticsRefreshMs() const;
    void     setStatisticsRefreshMs(int milliseconds);

    QVariantList metrics() const;
    QString      headline() const;
    QVariantMap  assessment() const;

    /*
     * The finding is not shown any more (Settings: restore)
     */
    Q_INVOKABLE void ignore(const QString& id);
    Q_INVOKABLE void restoreIgnored();

    /*
     * Show the page of a finding (advisorId of the page, the host selects it)
     */
    Q_INVOKABLE void navigate(const QString& target);

    /*
     * Fix of a finding (UiDesign.md 9, not binding: the user sees the changes first):
     *  fixChanges: [{label, current, proposed}] in the shown units,
     *  canFillFix: the fields are on a page, so the values can be only filled in there (Apply of the page sends them),
     *  applyFix:   now = sent at once (changes of the same fields not applied yet are dropped), otherwise filled in as
     *              changes of the user on the page
     */
    Q_INVOKABLE QVariantList fixChanges(const QString& id);
    Q_INVOKABLE bool         canFillFix(const QString& id) const;
    Q_INVOKABLE void         applyFix(const QString& id,bool now);

    /*
     * The daemon drops the collected power statistics of a part ("all", "cpu_power", "cpu_thermal", "igpu", "dgpu",
     * "dgpu_power" of NvidiaNvml; the resetPart of a metric), its collection starts again (a new test)
     */
    Q_INVOKABLE void         resetStatistics(const QString& part = "all");

    /*
     * The daemon collects the statistics or not: PowerStatistics and the GPU power of NvidiaNvml together (two modules,
     * one switch for the user)
     */
    Q_INVOKABLE void         setStatisticsEnabled(bool enabled);

    /*
     * Defaults of the assistant (on, no ignored findings, refresh 5 s) and of the statistics of the daemon (collected,
     * sample interval 1 s)
     */
    Q_INVOKABLE void         resetToDefaults();

signals:

    void changed();
    void navigateRequested(const QString& target);

private:

    void schedule();
    void evaluate();

    static QVariantList rows(const QList<QStringList>& rows);

    int  count(Severity severity) const;
    int  count(AdvisorModel::State state) const;

    /*
     * Data source of a page of the data type (not an own one): of the page of the target (advisorId of the page the
     * finding shows), another page with it without one; nullptr without an open page
     */
    DataSource* pageSource(const QString& dataType,const QString& target = {}) const;

    /*
     * Data source showing the value of the field: the one with a change of the user not applied yet, otherwise the own one
     */
    DataSource* shownSource(const QString& dataType,const QString& path) const;

private:

    AdvisorSettings   m_settings;
    AdvisorModel      m_model;
    QTimer            m_timer;
    QSet<QString>     m_dataTypes;        // data types of the rules and metrics
    QHash<QString,DataSource*> m_ownSources;

    /*
     * HW monitor of the daemon: its history (of the charts) is switched together with the statistics
     */
    DataSource* hwMonitor();
    DataSource* m_hwMonitor = nullptr;
    QStringList       m_ignored;
    QVariantList      m_metrics;
    QString           m_headline;
    QVariantMap       m_assessment;
    bool              m_enabled;
    int               m_statisticsRefreshMs;
};

}
