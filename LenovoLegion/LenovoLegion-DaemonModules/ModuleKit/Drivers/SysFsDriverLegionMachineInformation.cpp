// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */

#include "SysFsDriverLegionMachineInformation.h"

#include "../FileIO.h"
#include "../KitLog.h"

#include <QTextStream>



namespace LenovoLegionDaemon::Kit {




SysFsDriverLegionMachineInformation::SysFsDriverLegionMachineInformation() : SysFsDriver(DRIVER_NAME,"/sys/class/dmi/id/")
{

}

void SysFsDriverLegionMachineInformation::init()
{
    LOG_T(__PRETTY_FUNCTION__);

    clean();

    if(std::filesystem::exists(m_path))
    {
        LOG_D(QString("Found DMI machine information in path: ") + m_path.c_str());

        /*
         * Only the fields the kernel shows: it has no file for a field the BIOS does not fill, an older kernel has not
         * all of them (product_family 4.12, product_sku 4.18, bios_release 5.8). A missing one is an empty value, not
         * a driver which is not available (validate() checks all files of the descriptor).
         */
        for(const char* field : {"bios_date","bios_release","bios_vendor","bios_version","board_name","board_vendor",
                                 "board_version","chassis_type","chassis_vendor","chassis_version","product_family",
                                 "product_name","product_sku","product_version","sys_vendor"})
        {
            const std::filesystem::path path = std::filesystem::path(m_path).append(field);

            if(std::filesystem::exists(path))
            {
                m_descriptor[field] = path;
            }
            else
            {
                LOG_D(QString("DMI field without a file: ").append(field));
            }
        }
    }
}


std::optional<QString> SysFsDriverLegionMachineInformation::MachineInformation::text(const std::filesystem::path& path)
{
    return path.empty() ? std::nullopt : FileIO::readOptional(path);
}

}
