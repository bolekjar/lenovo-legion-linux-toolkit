// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

/*
 * Data provider of a daemon module over its drivers (SysFsDriverManager). It does no I/O itself: it reads and writes
 * through the views of the drivers (ModulesDesign.md 2.7); a write the kernel refused throws (FileIO), a WriteBatch
 * reports the failed value and writes the other ones of the request.
 */

#include "DataProvider.h"
#include "SysFsDriverManager.h"

#include <QList>
#include <QPair>

#include <functional>

namespace LenovoLegionDaemon::Kit {

class SysFsDataProvider : public DataProvider
{
public:

    SysFsDataProvider(SysFsDriverManager* sysFsDriverManager,quint8 dataType);
    ~SysFsDataProvider() override = default;

public:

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

        /*
         * A write by the view of a driver, field is the name of the value for the user
         */
        bool run(const QString& field,const std::function<void()>& write);

        void finish();

    private:

        const SysFsDataProvider&      m_provider;
        QList<QPair<QString,QString>> m_failed;    // field, error
    };

protected:

    SysFsDriverManager * m_sysFsDriverManager;
};

}
