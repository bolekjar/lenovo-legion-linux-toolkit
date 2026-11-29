// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <SysFsDataProvider.h>

#include <Drivers/SysFsDriverPcieAspm.h>
#include <MessageRegistry.pb.h>
#include <Other.pb.h>

#include <optional>

namespace LenovoLegionDaemon::Kit {

/*
 * PCIe ASPM policy of the kernel: the current one ([...]) and the offered ones. Not sent when the BIOS keeps the control
 * of ASPM (ACPI FADT): the kernel refuses every policy then (EPERM).
 */
class SysFsDataProviderPCIeASPM : public SysFsDataProvider
{
public:

    explicit SysFsDataProviderPCIeASPM(SysFsDriverManager* sysFsDriverManager);

    QByteArray serializeAndGetData()                         override;
    QByteArray deserializeAndSetData(const QByteArray &data) override;
    QByteArray settableData(const QByteArray& data,Origin origin) override;

    static constexpr quint8  dataType = legion::messages::DataType::PCIE_ASPM;

private:

    struct Policies {
        QString     current;
        QStringList available;
    };

    static Policies policies(const SysFsDriverPcieAspm::Aspm& driver);

    legion::messages::PcieAspm read() const;
    void settable(legion::messages::PcieAspm& aspm,Origin origin) const;

    bool osControl() const;

    mutable std::optional<bool> m_osControl;      // probed once
};

}
