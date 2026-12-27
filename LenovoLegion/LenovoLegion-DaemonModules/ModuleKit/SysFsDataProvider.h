// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

/*
 * Sysfs data provider of a daemon module. Same interface as the daemon SysFsDataProvider.
 *
 * setData: the file is opened unbuffered, so the error of the kernel store (-EINVAL, -EBUSY, -EPERM of a value locked
 * by the BIOS, ...) is returned by write(). An open failure and a write failure throw: the client gets the error, a
 * WriteBatch reports the failed value and writes the other ones of the request.
 */

#include "DataProvider.h"
#include "SysFsDriverManager.h"

#include <QList>
#include <QPair>

#include <functional>
#include <optional>
#include <string_view>
#include <vector>

namespace LenovoLegionDaemon::Kit {

class SysFsDataProvider : public DataProvider
{
public:

    enum ERROR_CODES : int {
        OPEN_FOR_READING_ERROR              = 1,
        OPEN_FOR_WRITING_ERROR              = 2,
        WRITE_ERROR                         = 3,
    };

public:

    SysFsDataProvider(SysFsDriverManager* sysFsDriverManager,quint8 dataType);
    ~SysFsDataProvider() override = default;

public:

    static QString getData(const std::filesystem::path &path);

    /*
     * Value of the attribute, empty if the attribute does not exist or can not be read (no exception)
     */
    static std::optional<QString> getOptionalData(const std::filesystem::path &path);

    static void setData(const std::filesystem::path &path, quint8 value);
    static void setData(const std::filesystem::path &path, quint16 value);
    static void setData(const std::filesystem::path &path, quint32 value);
    static void setData(const std::filesystem::path &path, quint64 value);
    static void setData(const std::filesystem::path &path, qint8 value);
    static void setData(const std::filesystem::path &path, qint16 value);
    static void setData(const std::filesystem::path &path, qint32 value);
    static void setData(const std::filesystem::path &path, qint64 value);
    static void setData(const std::filesystem::path &path, bool value);
    static void setData(const std::filesystem::path &path, const std::vector<quint8>& values);
    static void setData(const std::filesystem::path &path, const std::vector<quint32>& values);
    static void setData(const std::filesystem::path &path, const std::string_view &value);

    /*
     * Writes of the independent values of one request: a failed write does not stop the others. finish() after the
     * last write:
     *  - while the saved settings or a profile are applied, every failed value is reported to the framework (summary,
     *    "partly applied" profile) and nothing is thrown (the other values are set),
     *  - otherwise (a request of a client) one exception with all failed values (an error for the client).
     * Failed writes are always logged as warnings.
     */
    class WriteBatch
    {
    public:

        explicit WriteBatch(const SysFsDataProvider& provider) : m_provider(provider) {}

        WriteBatch(const WriteBatch&)            = delete;
        WriteBatch& operator=(const WriteBatch&) = delete;

        template<class T>
        bool set(const std::filesystem::path& path,const T& value,const QString& field)
        {
            return run(field,[&path,&value] { SysFsDataProvider::setData(path,value); });
        }

        /*
         * A write of its own (more files, a driver specific order), field is the name for the user
         */
        bool run(const QString& field,const std::function<void()>& write);

        void finish();

    private:

        const SysFsDataProvider&      m_provider;
        QList<QPair<QString,QString>> m_failed;    // field, error
    };

protected:

    static void writeData(const std::filesystem::path &path,const QByteArray& data);

    SysFsDriverManager * m_sysFsDriverManager;
};

}
