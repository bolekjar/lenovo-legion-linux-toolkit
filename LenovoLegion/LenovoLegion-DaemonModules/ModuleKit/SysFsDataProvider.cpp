// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDataProvider.h"
#include "KitLog.h"

#include <QStringList>

namespace LenovoLegionDaemon::Kit {

SysFsDataProvider::SysFsDataProvider(SysFsDriverManager* sysFsDriverManager, quint8 dataType) :
    DataProvider(dataType),
    m_sysFsDriverManager(sysFsDriverManager)
{}

bool SysFsDataProvider::WriteBatch::run(const QString &field, const std::function<void ()> &write)
{
    try
    {
        write();
        return true;
    }
    catch(const std::exception& ex)
    {
        m_failed.append({ field, QString(ex.what()) });
    }

    return false;
}

void SysFsDataProvider::WriteBatch::finish()
{
    if(m_failed.isEmpty())
    {
        return;
    }

    /*
     * An error is its first line, the next lines explain it (e.g. a bug of the firmware): the items of the message for
     * the client, the explanations once at its end (the format of the notifications of the GUI: the headline, the items
     * "- ", the explanation); one line in the log and in the summary
     */
    QStringList unreported;
    QStringList explanations;

    for(const auto& [field,error] : std::as_const(m_failed))
    {
        const QString oneLine = QString(error).replace('\n',' ');

        LOG_W(QString(field).append(" not set: ").append(oneLine));

        if(!m_provider.reportSkipped(field,QString("write failed: ").append(oneLine)))
        {
            const QStringList lines = error.split('\n',Qt::SkipEmptyParts);

            unreported.append(QString(field).append(": ").append(lines.value(0)));

            for(const QString& line : lines.mid(1))
            {
                if(!explanations.contains(line))
                {
                    explanations.append(line);
                }
            }
        }
    }

    m_failed.clear();

    if(!unreported.isEmpty())
    {
        QString message = QString("Not applied\n- ").append(unreported.join("\n- "));

        if(!explanations.isEmpty())
        {
            message.append('\n').append(explanations.join('\n'));
        }

        THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::INVALID_DATA,message.toStdString().c_str());
    }
}

}
