// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once


#include "../SysFsDriver.h"

#include <optional>

namespace LenovoLegionDaemon::Kit {

/*
 * Machine information of the DMI (SMBIOS) tables of the kernel (/sys/class/dmi/id), any notebook
 */
class SysFsDriverLegionMachineInformation : public SysFsDriver
{
public:

    /*
     * The fields of the DMI tables, empty when the BIOS does not fill one or the kernel is older (/sys/class/dmi/id:
     * 2.6.23, product_family 4.12, product_sku 4.18, bios_release 5.8)
     */
    class MachineInformation {
    public:
        explicit MachineInformation(const SysFsDriver::DescriptorType& descriptor) :
            m_bios_date(descriptor.value("bios_date")),
            m_bios_release(descriptor.value("bios_release")),
            m_bios_vendor(descriptor.value("bios_vendor")),
            m_bios_version(descriptor.value("bios_version")),
            m_board_name(descriptor.value("board_name")),
            m_board_vendor(descriptor.value("board_vendor")),
            m_board_version(descriptor.value("board_version")),
            m_chassis_type(descriptor.value("chassis_type")),
            m_chassis_vendor(descriptor.value("chassis_vendor")),
            m_chassis_version(descriptor.value("chassis_version")),
            m_product_family(descriptor.value("product_family")),
            m_product_name(descriptor.value("product_name")),
            m_product_sku(descriptor.value("product_sku")),
            m_product_version(descriptor.value("product_version")),
            m_sys_vendor(descriptor.value("sys_vendor"))
        {}

        std::optional<QString> biosDate() const        { return text(m_bios_date); }
        std::optional<QString> biosRelease() const     { return text(m_bios_release); }
        std::optional<QString> biosVendor() const      { return text(m_bios_vendor); }
        std::optional<QString> biosVersion() const     { return text(m_bios_version); }
        std::optional<QString> boardName() const       { return text(m_board_name); }
        std::optional<QString> boardVendor() const     { return text(m_board_vendor); }
        std::optional<QString> boardVersion() const    { return text(m_board_version); }
        std::optional<QString> chassisType() const     { return text(m_chassis_type); }
        std::optional<QString> chassisVendor() const   { return text(m_chassis_vendor); }
        std::optional<QString> chassisVersion() const  { return text(m_chassis_version); }
        std::optional<QString> productFamily() const   { return text(m_product_family); }
        std::optional<QString> productName() const     { return text(m_product_name); }
        std::optional<QString> productSku() const      { return text(m_product_sku); }
        std::optional<QString> productVersion() const  { return text(m_product_version); }
        std::optional<QString> sysVendor() const       { return text(m_sys_vendor); }

    private:
        static std::optional<QString> text(const std::filesystem::path& path);

        const std::filesystem::path m_bios_date;
        const std::filesystem::path m_bios_release;
        const std::filesystem::path m_bios_vendor;
        const std::filesystem::path m_bios_version;
        const std::filesystem::path m_board_name;
        const std::filesystem::path m_board_vendor;
        const std::filesystem::path m_board_version;
        const std::filesystem::path m_chassis_type;
        const std::filesystem::path m_chassis_vendor;
        const std::filesystem::path m_chassis_version;
        const std::filesystem::path m_product_family;
        const std::filesystem::path m_product_name;
        const std::filesystem::path m_product_sku;
        const std::filesystem::path m_product_version;
        const std::filesystem::path m_sys_vendor;
    };

    using View = MachineInformation;

public:

    SysFsDriverLegionMachineInformation();

    ~SysFsDriverLegionMachineInformation() override = default;

    /*
     * Init Driver
     */
    virtual void init() override;

public:

    /*
     * Driver name, system driver __ prefix is used to mark  system driver no modprobe loadable
     */
    static constexpr const char* DRIVER_NAME =  "legion_dmi";


};

}
