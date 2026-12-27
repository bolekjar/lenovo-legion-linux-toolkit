// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "FileIO.h"
#include "KitLog.h"

#include <SysFs.h>

#include <QFile>

namespace LenovoLegionDaemon::Kit::FileIO {

namespace {

/*
 * An empty path: the driver has no such file (an optional attribute the hardware does not have), not opened (QFile
 * would warn "No file name specified")
 */
constexpr const char* NO_FILE = "the file is not there (the driver has no such attribute)";

void writeData(const std::filesystem::path& path,const QByteArray& data)
{
    if(path.empty())
    {
        THROW_EXCEPTION(DataProvider::exception_T,OPEN_FOR_WRITING_ERROR,NO_FILE);
    }

    QFile file(QString::fromStdString(path.string()));

    if(!file.open(QIODeviceBase::WriteOnly | QIODeviceBase::Unbuffered))
    {
        THROW_EXCEPTION(DataProvider::exception_T,OPEN_FOR_WRITING_ERROR,std::string("I can not open file (").append(path.string()).append(") with permision=WriteOnly !"));
    }

    /*
     * The kernel refused the value (its store returned an error): thrown, the client and the batch get it
     */
    if(file.write(data) != data.size())
    {
        const QString error = QString("the kernel refused ").append(QString::fromUtf8(data)).append(" for ").append(QString::fromStdString(path.string()))
                                  .append(": ").append(file.errorString());

        LOG_D(error);

        THROW_EXCEPTION(DataProvider::exception_T,WRITE_ERROR,error.toStdString());
    }
}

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

QString read(const std::filesystem::path& path)
{
    if(path.empty())
    {
        THROW_EXCEPTION(DataProvider::exception_T,OPEN_FOR_READING_ERROR,NO_FILE);
    }

    std::optional<QString> data = Module::SysFs::readOptional(path);

    if(!data.has_value())
    {
        THROW_EXCEPTION(DataProvider::exception_T,OPEN_FOR_READING_ERROR,std::string("I can not open file (").append(path.string()).append(") with permision=ReadOnly !"));
    }

    return *data;
}

std::optional<QString> readOptional(const std::filesystem::path& path)
{
    return path.empty() ? std::nullopt : Module::SysFs::readOptional(path);
}

void write(const std::filesystem::path& path,std::string_view value) { writeData(path,QByteArray(value.data(),static_cast<qsizetype>(value.size()))); }
void write(const std::filesystem::path& path,bool value)             { writeData(path,value ? "1" : "0"); }
void write(const std::filesystem::path& path,quint8 value)           { writeData(path,QByteArray::number(value)); }
void write(const std::filesystem::path& path,quint16 value)          { writeData(path,QByteArray::number(value)); }
void write(const std::filesystem::path& path,quint32 value)          { writeData(path,QByteArray::number(value)); }
void write(const std::filesystem::path& path,quint64 value)          { writeData(path,QByteArray::number(value)); }
void write(const std::filesystem::path& path,qint8 value)            { writeData(path,QByteArray::number(value)); }
void write(const std::filesystem::path& path,qint16 value)           { writeData(path,QByteArray::number(value)); }
void write(const std::filesystem::path& path,qint32 value)           { writeData(path,QByteArray::number(value)); }
void write(const std::filesystem::path& path,qint64 value)           { writeData(path,QByteArray::number(value)); }

void write(const std::filesystem::path& path,const std::vector<quint8>& values)  { writeData(path,join(values)); }
void write(const std::filesystem::path& path,const std::vector<quint32>& values) { writeData(path,join(values)); }

}
