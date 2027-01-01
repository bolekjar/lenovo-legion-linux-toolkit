// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2027
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <QSet>
#include <QString>

#include <chrono>
#include <deque>
#include <map>

namespace LenovoLegionDaemon {

/*
 * The restores of a profile which keeps its settings (Profiles.Profile.keep): a module changed by another program is set
 * back to the profile at most MAX_RESTORES times within WINDOW (a program which changes it again and again, or a value
 * which can not be set now, is not fought: the profile is left), the first restore of a module told once per run of the
 * daemon. Forgotten when another profile becomes active.
 */
class ProfileKeeper
{
public:

    using Clock = std::chrono::steady_clock;

    static constexpr int                  MAX_RESTORES = 3;
    static constexpr std::chrono::seconds WINDOW{60};

    // A restore of the module may run now (recorded): false after MAX_RESTORES within WINDOW
    bool mayRestore(const QString& module,Clock::time_point now = Clock::now())
    {
        auto& times = m_restores[module];

        while(!times.empty() && now - times.front() >= WINDOW)
        {
            times.pop_front();
        }

        if(static_cast<int>(times.size()) >= MAX_RESTORES)
        {
            return false;
        }

        times.push_back(now);
        return true;
    }

    // The first restore of the module in this run of the daemon (told to the user once)
    bool firstRestore(const QString& module)
    {
        if(m_told.contains(module))
        {
            return false;
        }

        m_told.insert(module);
        return true;
    }

    // Another profile active (or none): its restores counted again
    void reset()
    {
        m_restores.clear();
    }

private:

    std::map<QString,std::deque<Clock::time_point>> m_restores;
    QSet<QString>                                    m_told;
};

}
