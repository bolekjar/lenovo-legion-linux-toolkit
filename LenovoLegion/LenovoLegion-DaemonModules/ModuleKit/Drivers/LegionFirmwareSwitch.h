// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once
/*
 * A switch of the Legion firmware attributes (legion-firmware-attributes, type boolean: current_value, default_value,
 * supported), shared by the views of the drivers having it (the fan mode, the other mode: ModulesDesign.md 2.7). The
 * keys of the descriptor are the prefix of the driver and the name of the file.
 *
 * Supported are the capability bits of the capability data 00 (valid = 1, get = 2, set = 4, e.g. 7); the fan full
 * speed of the fan mode (older firmware) shows a static 1 although it can be set.
 */
#include "../SysFsDriver.h"
#include "../FileIO.h"

namespace LenovoLegionDaemon::Kit {

class LegionFirmwareSwitch
{
public:

    LegionFirmwareSwitch(const SysFsDriver::DescriptorType& descriptor,const QString& prefix) :
        m_current_value(descriptor.value(prefix + "current_value")),
        m_default_value(descriptor.value(prefix + "default_value")),
        m_supported(descriptor.value(prefix + "supported"))
    {}

    // Shown by the kernel driver (it hides the attribute the firmware does not have)
    bool exists() const { return !m_current_value.empty() && !m_default_value.empty() && !m_supported.empty(); }

    // Any capability bit (false when not shown), the read throws
    bool supported() const { return !m_supported.empty() && capability() > 0; }

    // Valid and settable (false when not shown), the read throws
    bool writable() const { return !m_supported.empty() && (capability() & VALID) && (capability() & SET); }

    bool enabled() const          { return FileIO::read(m_current_value).toUShort() == 1; }
    bool enabledByDefault() const { return FileIO::read(m_default_value).toUShort() == 1; }

    void setEnabled(bool enabled) const { FileIO::write(m_current_value,enabled); }

private:
    static constexpr uint VALID = 0x1;
    static constexpr uint SET   = 0x4;

    uint capability() const { return FileIO::read(m_supported).toUInt(); }

    std::filesystem::path m_current_value;
    std::filesystem::path m_default_value;
    std::filesystem::path m_supported;
};

}
