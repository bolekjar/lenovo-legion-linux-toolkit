// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include <Application.h>


#include <Core/Application.h>
#include <Core/LoggerHolder.h>

#include <QDebug>
#include <QVersionNumber>

#include <sys/stat.h>

/*
 * The incremental garbage collector of QML (Qt 6.8.0 - 6.8.8, 6.9, 6.10, 6.11.0 - 6.11.1) frees objects still in use and
 * crashes in its sweep (QV4::Heap::JavaScriptFunctionObject::destroy, QTBUG-138621, QTBUG-134687; e.g. Ubuntu 26.04
 * with Qt 6.10.2). QV4_GC_TIMELIMIT=0 finishes every collection in one step; not set by the user, only on these versions.
 */
static void keepQmlCollectorInOneStep()
{
    const QVersionNumber qt = QVersionNumber::fromString(QString::fromLatin1(qVersion()));

    const bool affected = (qt >= QVersionNumber(6,8,0) && qt < QVersionNumber(6,8,9)) ||
                          (qt >= QVersionNumber(6,9,0) && qt < QVersionNumber(6,11,2));

    if(affected && !qEnvironmentVariableIsSet("QV4_GC_TIMELIMIT"))
    {
        qputenv("QV4_GC_TIMELIMIT","0");
    }
}

int main(int argc, char *argv[])
{
    /*
     * Files in shared directories (log, data) are writable by group legion, others have no access
     */
    umask(0007);

    /*
     * Before the QML engine is created
     */
    keepQmlCollectorInOneStep();

    try {
        bj::framework::Application app(std::make_unique<LenovoLegionGui::Application>(argc,argv),bj::framework::Application::apps_names[0]);

#ifdef QT_NO_DEBUG
        app.setLogingSeverityLevel(bj::framework::Logger::SEVERITY_BITSET(
             (1 << bj::framework::Logger::SEVERITY::INFO)     |
             (1 << bj::framework::Logger::SEVERITY::WARNING)  |
             (1 << bj::framework::Logger::SEVERITY::ERROR)
             ));
#endif

        app.init();
        app.start();
    }
    catch(const bj::framework::Logger::exception_T& ex)
    {
        qCritical() << bj::framework::exception::ExceptionBuilder::print(ex).c_str();
    }
    catch(const bj::framework::exception::Exception& ex)
    {
        LOG_E(bj::framework::exception::ExceptionBuilder::print(ex).c_str());
        return EXIT_FAILURE;
    }
    catch(const std::exception& ex)
    {
         LOG_E(bj::framework::exception::ExceptionBuilder::print(__FILE__,__PRETTY_FUNCTION__,__LINE__,1,ex).c_str());
        return EXIT_FAILURE;
    }
    catch (...)
    {
        LOG_E(bj::framework::exception::ExceptionBuilder::print(__FILE__,__PRETTY_FUNCTION__,__LINE__,1,"Internal error !").c_str());
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
