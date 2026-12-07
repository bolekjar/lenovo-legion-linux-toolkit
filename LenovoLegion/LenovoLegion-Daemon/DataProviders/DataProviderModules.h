// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <QStringList>

#include "../DataProvider.h"
#include "../Modules/ModuleLoader.h"

#include "../LenovoLegion-PrepareBuild/MessageRegistry.pb.h"

#include <vector>

namespace LenovoLegionDaemon {

class DataProviderManager;

/*
 * List of the data providers of the daemon (DataType MODULES, read only): the daemon modules with their state, the
 * providers of the framework and the module files which were not loaded. The GUI does not request a data type without
 * a running provider and shows why it is not available.
 */
class DataProviderModules : public DataProvider
{
    Q_OBJECT

public:
    explicit DataProviderModules(DataProviderManager* dataProviderManager);
    ~DataProviderModules() override = default;

    QByteArray serializeAndGetData() override;

    /*
     * Modules which were not loaded (ModuleLoader::loadModules)
     */
    void setNotLoaded(const std::vector<ModuleLoader::NotLoaded>& notLoaded);

public:
    static constexpr quint8 dataType = legion::messages::DataType::MODULES;

    /*
     * The kernel modules of the toolkit loaded now whose release differs from the one of the daemon ("lenovo_legion
     * 2.18.0"): the system was not restarted after an update; empty for a development build of the daemon (0.0.0)
     */
    static QStringList kernelModulesOfAnotherRelease();

    /*
     * The release of a version: "2.20.0" of "2.20.0", "2.20.0.r3.gabc1234" (a build of the git repository)
     */
    static QString release(const QString& version);

private:
    DataProviderManager*                 m_dataProviderManager;
    std::vector<ModuleLoader::NotLoaded> m_notLoaded;
};

}
