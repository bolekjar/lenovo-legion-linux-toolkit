// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */

#include "SysFsDataProviderMachineInformation.h"
#include <Drivers/SysFsDriverLegionMachineInformation.h>


#include <ComputerInfo.pb.h>


#include <KitLog.h>


namespace LenovoLegionDaemon::Kit {

SysFsDataProviderMachineInformation::SysFsDataProviderMachineInformation(SysFsDriverManager* sysFsDriverManager) : SysFsDataProvider(sysFsDriverManager,dataType) {}



QByteArray SysFsDataProviderMachineInformation::serializeAndGetData()
{
    legion::messages::MachineInformation   machineInfo;
    QByteArray                             byteArray;

    LOG_T(__PRETTY_FUNCTION__);

    try {
        const auto info = m_sysFsDriverManager->view<SysFsDriverLegionMachineInformation>();

        // A field the BIOS or the kernel does not have: empty value
        const auto text = [](const std::optional<QString>& value) { return value.value_or(QString()).toStdString(); };

        machineInfo.set_bios_date(text(info.biosDate()));
        machineInfo.set_bios_release(text(info.biosRelease()));
        machineInfo.set_bios_vendor(text(info.biosVendor()));
        machineInfo.set_bios_version(text(info.biosVersion()));
        machineInfo.set_board_name(text(info.boardName()));
        machineInfo.set_board_vendor(text(info.boardVendor()));
        machineInfo.set_board_version(text(info.boardVersion()));
        machineInfo.set_chassis_type(text(info.chassisType()));
        machineInfo.set_chassis_vendor(text(info.chassisVendor()));
        machineInfo.set_chassis_version(text(info.chassisVersion()));
        machineInfo.set_product_family(text(info.productFamily()));
        machineInfo.set_product_name(text(info.productName()));
        machineInfo.set_product_sku(text(info.productSku()));
        machineInfo.set_product_version(text(info.productVersion()));
        machineInfo.set_sys_vendor(text(info.sysVendor()));

    } catch(SysFsDriver::exception_T& ex)
    {
        /*
         * DMI not available (no /sys/class/dmi/id): an error, not an empty message. The GUI shows the data type as
         * not available (pages grayed, Help system check).
         */
        if(ex.errcodeInfo().value() == SysFsDriver::ERROR_CODES::DRIVER_NOT_AVAILABLE)
        {
            LOG_D(QString(__PRETTY_FUNCTION__) + "- Driver not available");
        }

        throw;
    }


    byteArray.resize(machineInfo.ByteSizeLong());
    if(!machineInfo.SerializeToArray(byteArray.data(),byteArray.size()))
    {
        THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::SERIALIZE_ERROR,"Serialize of data message error !");
    }

    return byteArray;
}

QByteArray SysFsDataProviderMachineInformation::deserializeAndSetData(const QByteArray &)
{
    return {};
}


}
