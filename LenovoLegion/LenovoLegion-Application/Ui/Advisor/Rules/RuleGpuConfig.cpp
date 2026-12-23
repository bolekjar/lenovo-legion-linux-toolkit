// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "../Rule.h"
#include "Common.h"

namespace LenovoLegionGui::Advisor::Rules {

/*
 * Check of the configuration of the system for the discrete GPU (GPU_CONFIG): a finding for every check which is not
 * OK (another GPU manager, the NVIDIA driver blacklisted, Vulkan off, the GPU never powered down, ...), the texts of the
 * daemon
 */
class RuleGpuConfig : public Rule
{
public:

    QString id() const override { return "gpu-config"; }

    QStringList dataTypes() const override { return { "GPU_CONFIG" }; }

    QList<Finding> evaluate(const Snapshot& snapshot) const override
    {
        QList<Finding> result;

        for(int i = 0, count = snapshot.count("GPU_CONFIG","checks"); i < count; ++i)
        {
            const QString check = QString("checks[%1].").arg(i);
            const int     state = snapshot.value("GPU_CONFIG",check + "state").toInt();

            // GpuConfig.State: 0 OK, 1 warning, 2 conflict
            if(state <= 0)
            {
                continue;
            }

            result << makeFinding(id() + "-" + snapshot.value("GPU_CONFIG",check + "id").toString(),
                                  state >= 2 ? Severity::Conflict : Severity::Warning,
                                  snapshot.value("GPU_CONFIG",check + "title").toString(),
                                  snapshot.value("GPU_CONFIG",check + "detail").toString(),
                                  snapshot.value("GPU_CONFIG",check + "advice").toString(),
                                  "device");
        }

        return result;
    }
};

ADVISOR_RULE(RuleGpuConfig)

}
