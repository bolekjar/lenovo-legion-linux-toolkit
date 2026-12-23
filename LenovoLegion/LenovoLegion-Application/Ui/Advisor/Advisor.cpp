// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "Advisor.h"
#include "Assessment.h"
#include "Metric.h"
#include "Rule.h"
#include "SourcesSnapshot.h"

#include "../DataSource.h"
#include "../FieldModel.h"

#include <QHash>
#include <QSet>

#include <algorithm>

namespace LenovoLegionGui::Advisor {

namespace {

/*
 * Changes come in bursts (a slider, a batch of fields, the reload of many data sources)
 */
constexpr int EVALUATE_DELAY_MS = 200;

/*
 * Data types which change without a notification of the daemon: read periodically by the own data source (the
 * statistics collected by the daemon, UiDesign.md 9.3; NVIDIA_NWML: the statistics of the GPU power, the GET does not
 * wake a suspended GPU), every statisticsRefreshMs
 */
const QSet<QString> PERIODIC = { "POWER_STATISTICS", "NVIDIA_NWML" };

// The configuration of the system changes rarely (another program installed or switched): read again every 30 s
const QSet<QString> CONFIGURATION = { "GPU_CONFIG" };
constexpr int CONFIGURATION_REFRESH_MS = 30000;

}

Advisor::Advisor(QObject *parent) :
    QObject(parent),
    m_model(this),
    m_ignored(m_settings.ignored()),
    m_enabled(m_settings.enabled()),
    m_statisticsRefreshMs(std::clamp(m_settings.statisticsRefreshMs(),1000,60000))
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(EVALUATE_DELAY_MS);
    connect(&m_timer,&QTimer::timeout,this,&Advisor::evaluate);

    /*
     * Own data sources of the data types of the rules: their data are loaded also without an open page and follow the
     * notifications of the daemon like the data sources of the pages
     */
    QStringList dataTypes;

    for(const auto& rule : RuleRegistry::items())
    {
        dataTypes.append(rule->dataTypes());
    }

    for(const auto& metric : MetricRegistry::items())
    {
        dataTypes.append(metric->dataTypes());
    }

    dataTypes.append(assessmentDataTypes());

    for(const QString& dataType : std::as_const(dataTypes))
    {
        if(!m_dataTypes.contains(dataType))
        {
            auto* source = new DataSource(this);

            m_dataTypes.insert(dataType);
            m_ownSources.insert(dataType,source);
            source->setDataType(dataType);
            source->setInterval(PERIODIC.contains(dataType) ? m_statisticsRefreshMs : CONFIGURATION.contains(dataType) ? CONFIGURATION_REFRESH_MS : 0);
        }
    }

    connect(DataSourceHub::instance(),&DataSourceHub::sourceChanged,this,[this](DataSource* source) {
        if(m_dataTypes.contains(source->dataType()))
        {
            schedule();
        }
    });

    /*
     * A deleted page may take its changes not applied yet with it
     */
    connect(DataSourceHub::instance(),&DataSourceHub::sourceRemoved,this,&Advisor::schedule);

    schedule();
}

bool Advisor::enabled() const
{
    return m_enabled;
}

void Advisor::setEnabled(bool enabled)
{
    if(enabled == m_enabled)
    {
        return;
    }

    m_enabled = enabled;
    m_settings.setEnabled(enabled);

    evaluate();
}

int Advisor::statisticsRefreshMs() const
{
    return m_statisticsRefreshMs;
}

void Advisor::setStatisticsRefreshMs(int milliseconds)
{
    milliseconds = std::clamp(milliseconds,1000,60000);

    if(milliseconds == m_statisticsRefreshMs)
    {
        return;
    }

    m_statisticsRefreshMs = milliseconds;
    m_settings.setStatisticsRefreshMs(milliseconds);

    for(auto it = m_ownSources.cbegin(); it != m_ownSources.cend(); ++it)
    {
        if(PERIODIC.contains(it.key()))
        {
            it.value()->setInterval(milliseconds);
        }
    }

    emit changed();
}

QObject *Advisor::model()
{
    return &m_model;
}

int Advisor::count(Severity severity) const
{
    return static_cast<int>(std::count_if(m_model.items().cbegin(),m_model.items().cend(),[severity](const AdvisorModel::Item& item) {
        return item.state != AdvisorModel::State::Resolved && item.finding.severity == severity;
    }));
}

int Advisor::count(AdvisorModel::State state) const
{
    return static_cast<int>(std::count_if(m_model.items().cbegin(),m_model.items().cend(),[state](const AdvisorModel::Item& item) {
        return item.state == state;
    }));
}

int Advisor::conflicts() const
{
    return count(Severity::Conflict);
}

int Advisor::warnings() const
{
    return count(Severity::Warning);
}

int Advisor::infos() const
{
    return count(Severity::Info);
}

int Advisor::pending() const
{
    return count(AdvisorModel::State::Pending);
}

int Advisor::resolved() const
{
    return count(AdvisorModel::State::Resolved);
}

int Advisor::worst() const
{
    int worst = -1;

    for(const auto& item : m_model.items())
    {
        if(item.state != AdvisorModel::State::Resolved)
        {
            worst = std::max(worst,static_cast<int>(item.finding.severity));
        }
    }

    return worst;
}

QString Advisor::summary() const
{
    auto counted = [](int count,const char* one,const char* more) {
        return QString::number(count).append(' ').append(count == 1 ? one : more);
    };

    QStringList parts;

    if(conflicts() > 0) parts.append(counted(conflicts(),"conflict","conflicts"));
    if(warnings() > 0)  parts.append(counted(warnings(),"warning","warnings"));
    if(infos() > 0)     parts.append(counted(infos(),"note","notes"));

    QString text = parts.isEmpty() ? QString("No problems found in the settings") : parts.join(" · ");

    if(pending() > 0)
    {
        text.append(" · ").append(QString::number(pending())).append(" caused by changes not applied yet");
    }

    if(resolved() > 0)
    {
        text.append(" · ").append(QString::number(resolved())).append(" fixed by changes not applied yet");
    }

    return text;
}

QVariantList Advisor::rows(const QList<QStringList> &rows)
{
    QVariantList result;

    for(const QStringList& row : rows)
    {
        result.append(row);
    }

    return result;
}

QVariantList Advisor::metrics() const
{
    return m_metrics;
}

QString Advisor::headline() const
{
    return m_headline;
}

QVariantMap Advisor::assessment() const
{
    return m_assessment;
}

int Advisor::ignoredCount() const
{
    return static_cast<int>(m_ignored.size());
}

void Advisor::ignore(const QString &id)
{
    if(!m_ignored.contains(id))
    {
        m_ignored.append(id);
        m_settings.setIgnored(m_ignored);
        evaluate();
    }
}

void Advisor::restoreIgnored()
{
    if(!m_ignored.isEmpty())
    {
        m_ignored.clear();
        m_settings.setIgnored(m_ignored);
        evaluate();
    }
}

void Advisor::navigate(const QString &target)
{
    if(!target.isEmpty())
    {
        emit navigateRequested(target);
    }
}

DataSource *Advisor::pageSource(const QString &dataType, const QString &target) const
{
    /*
     * The page of a data source: its parent (QML) with the property advisorId
     */
    const auto onPage = [&target](const QObject* source) {
        for(const QObject* object = source->parent(); object != nullptr; object = object->parent())
        {
            if(const QVariant id = object->property("advisorId"); id.isValid())
            {
                return id.toString() == target;
            }
        }

        return false;
    };

    DataSource* other = nullptr;

    for(auto* source : DataSource::sources())
    {
        if(source->dataType() != dataType || source->parent() == this || !source->available())
        {
            continue;
        }

        if(target.isEmpty() || onPage(source))
        {
            return source;
        }

        if(other == nullptr)
        {
            other = source;
        }
    }

    return other;
}

DataSource *Advisor::shownSource(const QString &dataType, const QString &path) const
{
    for(auto* source : DataSource::sources())
    {
        if(source->dataType() == dataType && source->available() && source->modified(path))
        {
            return source;
        }
    }

    return m_ownSources.value(dataType);
}

namespace {

/*
 * Shown value of a field: the text of a choice (power profile), On / Off, the number with the unit
 */
QString shown(FieldModel* model,const QVariant& value)
{
    for(const QVariant& choice : model->choices())
    {
        const QVariantMap map = choice.toMap();

        if(map.value("value") == value)
        {
            return map.value("text").toString();
        }
    }

    if(value.typeId() == QMetaType::Bool)
    {
        return value.toBool() ? "On" : "Off";
    }

    return model->unit().isEmpty() ? value.toString() : value.toString().append(' ').append(model->unit());
}

}

QVariantList Advisor::fixChanges(const QString &id)
{
    QVariantList changes;
    const Finding* finding = m_model.finding(id);

    if(finding == nullptr)
    {
        return changes;
    }

    for(const FixChange& change : finding->fix.changes)
    {
        DataSource* source = shownSource(change.dataType,change.path);
        FieldModel* model  = source != nullptr ? source->field(change.path) : nullptr;

        if(model == nullptr)
        {
            continue;
        }

        changes.append(QVariantMap {
            { "label",    model->label()                },
            { "current",  shown(model,model->value())   },
            { "proposed", shown(model,change.value)     }
        });
    }

    return changes;
}

bool Advisor::canFillFix(const QString &id) const
{
    const Finding* finding = m_model.finding(id);

    if(finding == nullptr || finding->fix.empty())
    {
        return false;
    }

    for(const FixChange& change : finding->fix.changes)
    {
        if(pageSource(change.dataType,finding->target) == nullptr)
        {
            return false;
        }
    }

    return true;
}

void Advisor::applyFix(const QString &id, bool now)
{
    const Finding* found = m_model.finding(id);

    if(found == nullptr || found->fix.empty())
    {
        return;
    }

    /*
     * A copy: the model changes when the data are read again after the write
     */
    const Fix     fix    = found->fix;
    const QString target = found->target;

    QHash<QString,QVariantMap> values;

    for(const FixChange& change : fix.changes)
    {
        values[change.dataType].insert(change.path,change.value);
    }

    for(auto it = values.cbegin(); it != values.cend(); ++it)
    {
        if(now)
        {
            /*
             * A change of the same field not applied yet on a page would write the old value by its Apply
             */
            for(auto* source : DataSource::sources())
            {
                if(source->dataType() == it.key() && source->parent() != this)
                {
                    for(const QString& path : it.value().keys())
                    {
                        source->clearChange(path);
                    }
                }
            }

            if(DataSource* own = m_ownSources.value(it.key()))
            {
                own->applyValues(it.value());
            }
        }
        else if(DataSource* page = pageSource(it.key(),target))
        {
            page->setValues(it.value());
        }
    }

    /*
     * Fill In: the page of the finding with the values filled in (its Apply sends them)
     */
    if(!now)
    {
        navigate(target);
    }

    schedule();
}

void Advisor::resetStatistics(const QString &part)
{
    /*
     * The power of the discrete GPU is collected by the module NvidiaNvml, the rest by PowerStatistics
     */
    if(part == "dgpu_power" || part == "all")
    {
        if(DataSource* gpu = m_ownSources.value("NVIDIA_NWML"))
        {
            gpu->applyValues({ { "reset_statistics", true } });
        }
    }

    if(part != "dgpu_power")
    {
        if(DataSource* statistics = m_ownSources.value("POWER_STATISTICS"))
        {
            statistics->applyValues({ { "reset", part } });
        }
    }
}

void Advisor::setStatisticsEnabled(bool enabled)
{
    if(DataSource* statistics = m_ownSources.value("POWER_STATISTICS"))
    {
        statistics->applyValues({ { "enabled", enabled } });
    }

    if(DataSource* gpu = m_ownSources.value("NVIDIA_NWML"); gpu != nullptr && gpu->available())
    {
        gpu->applyValues({ { "statistics_enabled", enabled } });
    }

    if(DataSource* monitor = hwMonitor(); monitor->available())
    {
        monitor->applyValues({ { "history_enabled", enabled } });
    }
}

DataSource *Advisor::hwMonitor()
{
    if(m_hwMonitor == nullptr)
    {
        m_hwMonitor = new DataSource(this);
        m_hwMonitor->setDataType("HW_MONITORING");
    }

    return m_hwMonitor;
}

void Advisor::resetToDefaults()
{
    m_ignored.clear();
    m_settings.setIgnored(m_ignored);

    setStatisticsRefreshMs(AdvisorSettings::DEFAULT_STATISTICS_REFRESH_MS);

    if(DataSource* statistics = m_ownSources.value("POWER_STATISTICS"); statistics != nullptr && statistics->available())
    {
        statistics->applyValues({ { "enabled", true }, { "sample_interval_ms", 1000 } });
    }

    if(DataSource* gpu = m_ownSources.value("NVIDIA_NWML"); gpu != nullptr && gpu->available())
    {
        gpu->applyValues({ { "statistics_enabled", true } });
    }

    if(DataSource* monitor = hwMonitor(); monitor->available())
    {
        monitor->applyValues({ { "history_enabled", true }, { "history_minutes", 10 } });
    }

    if(!m_enabled)
    {
        setEnabled(true);
    }
    else
    {
        evaluate();
    }
}

void Advisor::schedule()
{
    if(m_enabled)
    {
        m_timer.start();
    }
}

void Advisor::evaluate()
{
    m_timer.stop();

    QList<AdvisorModel::Item> items;

    m_metrics.clear();
    m_headline.clear();
    m_assessment.clear();

    if(m_enabled)
    {
        const SourcesSnapshot applied(SourcesSnapshot::Kind::Applied);
        const SourcesSnapshot pending(SourcesSnapshot::Kind::Pending);

        /*
         * Effective values in the order of the metrics, the value with the changes not applied yet and without them
         */
        std::vector<const Metric*> metrics;

        for(const auto& metric : MetricRegistry::items())
        {
            metrics.push_back(metric.get());
        }

        std::stable_sort(metrics.begin(),metrics.end(),[](const Metric* a,const Metric* b) { return a->order() < b->order(); });

        QStringList headline;

        for(const Metric* metric : metrics)
        {
            const auto value = metric->evaluate(pending);

            if(!value)
            {
                continue;
            }

            const auto    appliedValue = metric->evaluate(applied);
            const QString appliedText  = appliedValue ? appliedValue->text : QString();

            m_metrics.append(QVariantMap {
                { "id",          metric->id()                       },
                { "group",       metric->group()                    },
                { "label",       metric->label()                    },
                { "text",        value->text                        },
                { "appliedText", appliedText                        },
                { "changed",     appliedText != value->text         },
                { "limitedBy",   value->limitedBy                   },
                { "detail",      value->detail                      },
                { "resetPart",   metric->resetPart()                },
                { "columns",     value->columns                     },
                { "rows",        rows(value->rows)                  }
            });

            if(metric->headline())
            {
                headline.append(metric->headlineText(*value));
            }
        }

        m_headline = headline.join(" · ");

        /*
         * What the settings are good for, with the changes not applied yet
         */
        if(const auto result = assess(pending))
        {
            const auto before = assess(applied);

            m_assessment = {
                { "cpuLevel", result->cpuLevel },
                { "gpuLevel", result->gpuLevel },
                { "useCase",  result->useCase  },
                { "notes",    result->notes    },
                { "changed",  !before || before->useCase != result->useCase || before->cpuLevel != result->cpuLevel ||
                              before->gpuLevel != result->gpuLevel }
            };
        }

        QHash<QString,Finding> appliedFindings;
        QHash<QString,Finding> pendingFindings;
        QStringList            order;

        for(const auto& rule : RuleRegistry::items())
        {
            for(const Finding& finding : rule->evaluate(applied))
            {
                appliedFindings.insert(finding.id,finding);
            }

            for(const Finding& finding : rule->evaluate(pending))
            {
                pendingFindings.insert(finding.id,finding);
                order.append(finding.id);
            }
        }

        /*
         * With the changes of the user: active or pending; only without them: resolved by the changes
         */
        for(const QString& id : std::as_const(order))
        {
            if(!m_ignored.contains(id))
            {
                items.append({ pendingFindings.value(id), appliedFindings.contains(id) ? AdvisorModel::State::Active : AdvisorModel::State::Pending });
            }
        }

        for(auto it = appliedFindings.cbegin(); it != appliedFindings.cend(); ++it)
        {
            if(!pendingFindings.contains(it.key()) && !m_ignored.contains(it.key()))
            {
                items.append({ it.value(), AdvisorModel::State::Resolved });
            }
        }
    }

    m_model.setItems(std::move(items));

    emit changed();
}

}
