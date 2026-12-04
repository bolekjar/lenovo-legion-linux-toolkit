// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "AgentApplication.h"

#include <Core/Application.h>
#include <Core/LoggerHolder.h>

#include <QDebug>

#include <string>

#include <unistd.h>

int main(int argc, char *argv[])
{
    /*
     * Switched off by the user (XDG autostart override): nothing to do
     */
    if(LenovoLegionAgent::AgentApplication::disabledByUser())
    {
        return EXIT_SUCCESS;
    }

    /*
     * One instance per user (every user has his own session and notifications)
     */
    const std::string instance = std::string(bj::framework::Application::apps_names[2]).append("-").append(std::to_string(getuid()));

    try {
        bj::framework::Application app(std::make_unique<LenovoLegionAgent::AgentApplication>(argc,argv),instance.c_str());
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
