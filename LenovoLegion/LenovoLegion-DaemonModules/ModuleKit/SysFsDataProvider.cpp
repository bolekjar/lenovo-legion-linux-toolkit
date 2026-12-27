// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDataProvider.h"
#include "KitLog.h"

#include <QFile>
#include <SysFs.h>
#include <QStringList>

namespace LenovoLegionDaemon::Kit {

namespace {

template<class T>
QByteArray join(const std::vector<T>& values)
{
    QByteArray data;

    for(size_t index = 0; index < values.size(); ++index)
    {
        if(index > 0)
        {
            data.append(',');
        }

        data.append(QByteArray::number(values[index]));
    }

    return data;
}

}

SysFsDataProvider::SysFsDataProvider(SysFsDriverManager* sysFsDriverManager, quint8 dataType) :
    DataProvider(dataType),
    m_sysFsDriverManager(sysFsDriverManager)
{}

QString SysFsDataProvider::getData(const std::filesystem::path &path)
{
    std::optional<QString> data = Module::SysFs::readOptional(path);

    if(!data.has_value())
    {
        THROW_EXCEPTION(exception_T,ERROR_CODES::OPEN_FOR_READING_ERROR,std::string("I can not open file (").append(path.string()).append(") with permision=ReadOnly !"));
    }

    return *data;
}

std::optional<QString> SysFsDataProvider::getOptionalData(const std::filesystem::path &path)
{
    return Module::SysFs::readOptional(path);
}

void SysFsDataProvider::writeData(const std::filesystem::path &path, const QByteArray &data)
{
    QFile file(QString::fromStdString(path.string()));

    if(!file.open(QIODeviceBase::WriteOnly | QIODeviceBase::Unbuffered))
    {
        THROW_EXCEPTION(exception_T,ERROR_CODES::OPEN_FOR_WRITING_ERROR,std::string("I can not open file (").append(path.string()).append(") with permision=WriteOnly !"));
    }

    /*
     * The kernel refused the value (its store returned an error): thrown, the client and the batch get it
     */
    if(file.write(data) != data.size())
    {
        const QString error = QString("the kernel refused ").append(QString::fromUtf8(data)).append(" for ").append(QString::fromStdString(path.string()))
                                  .append(": ").append(file.errorString());

        LOG_D(error);

        THROW_EXCEPTION(exception_T,ERROR_CODES::WRITE_ERROR,error.toStdString());
    }
}

void SysFsDataProvider::setData(const std::filesystem::path &path, quint8 value)  { writeData(path,QByteArray::number(value)); }
void SysFsDataProvider::setData(const std::filesystem::path &path, quint16 value) { writeData(path,QByteArray::number(value)); }
void SysFsDataProvider::setData(const std::filesystem::path &path, quint32 value) { writeData(path,QByteArray::number(value)); }
void SysFsDataProvider::setData(const std::filesystem::path &path, quint64 value) { writeData(path,QByteArray::number(value)); }
void SysFsDataProvider::setData(const std::filesystem::path &path, qint8 value)   { writeData(path,QByteArray::number(value)); }
void SysFsDataProvider::setData(const std::filesystem::path &path, qint16 value)  { writeData(path,QByteArray::number(value)); }
void SysFsDataProvider::setData(const std::filesystem::path &path, qint32 value)  { writeData(path,QByteArray::number(value)); }
void SysFsDataProvider::setData(const std::filesystem::path &path, qint64 value)  { writeData(path,QByteArray::number(value)); }
void SysFsDataProvider::setData(const std::filesystem::path &path, bool value)    { writeData(path,value ? "1" : "0"); }

void SysFsDataProvider::setData(const std::filesystem::path &path, const std::vector<quint8> &values)  { writeData(path,join(values)); }
void SysFsDataProvider::setData(const std::filesystem::path &path, const std::vector<quint32> &values) { writeData(path,join(values)); }

void SysFsDataProvider::setData(const std::filesystem::path &path, const std::string_view &value)
{
    writeData(path,QByteArray(value.data(),static_cast<qsizetype>(value.size())));
}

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
