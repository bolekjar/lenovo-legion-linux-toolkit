// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDataProviderPCIeASPM.h"

#include <Drivers/SysFsDriverPcieAspm.h>

#include <KitLog.h>
#include <SysFs.h>

namespace LenovoLegionDaemon::Kit {

SysFsDataProviderPCIeASPM::SysFsDataProviderPCIeASPM(SysFsDriverManager* sysFsDriverManager) : SysFsDataProvider(sysFsDriverManager,dataType) {}

bool SysFsDataProviderPCIeASPM::osControl() const
{
    if(!m_osControl.has_value())
    {
        const SysFsDriverPcieAspm::Aspm driver(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverPcieAspm::DRIVER_NAME));

        /*
         * The current policy written again: the kernel changes nothing (the same policy), but refuses it (EPERM) when
         * the BIOS keeps the control of ASPM (ACPI FADT) or with pcie_aspm=off
         */
        m_osControl = Module::SysFs::write(driver.m_policy,policies(driver).current.toUtf8());

        if(!*m_osControl)
        {
            LOG_I("PCIe ASPM is controlled by the BIOS (ACPI FADT), the kernel does not allow to change the policy");
        }
    }

    return *m_osControl;
}

SysFsDataProviderPCIeASPM::Policies SysFsDataProviderPCIeASPM::policies(const SysFsDriverPcieAspm::Aspm& driver)
{
    Policies result;

    /*
     * "[default] performance powersave powersupersave": the current one in brackets
     */
    for(QString policy : getData(driver.m_policy).split(' ',Qt::SkipEmptyParts))
    {
        if(policy.startsWith('[') && policy.endsWith(']'))
        {
            policy = policy.mid(1,policy.size() - 2);
            result.current = policy;
        }

        result.available.append(policy);
    }

    return result;
}

legion::messages::PcieAspm SysFsDataProviderPCIeASPM::read() const
{
    legion::messages::PcieAspm aspm;

    if(!m_sysFsDriverManager->isLoaded(SysFsDriverPcieAspm::DRIVER_NAME) || !osControl())
    {
        return aspm;
    }

    const Policies policies = SysFsDataProviderPCIeASPM::policies(SysFsDriverPcieAspm::Aspm(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverPcieAspm::DRIVER_NAME)));

    if(!policies.current.isEmpty())
    {
        aspm.set_policy(policies.current.toStdString());
    }

    for(const auto& policy : policies.available)
    {
        aspm.add_available_policies(policy.toStdString());
    }

    return aspm;
}

QByteArray SysFsDataProviderPCIeASPM::serializeAndGetData()
{
    LOG_T(__PRETTY_FUNCTION__);

    return serializeMessage(read());
}

QByteArray SysFsDataProviderPCIeASPM::deserializeAndSetData(const QByteArray &data)
{
    legion::messages::PcieAspm aspm = parseMessage<legion::messages::PcieAspm>(data);

    LOG_T(__PRETTY_FUNCTION__);

    settable(aspm,Origin::REQUEST);

    if(!aspm.has_policy())
    {
        return {};
    }

    const SysFsDriverPcieAspm::Aspm driver(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverPcieAspm::DRIVER_NAME));

    setData(driver.m_policy,std::string_view(aspm.policy()));

    return {};
}

QByteArray SysFsDataProviderPCIeASPM::settableData(const QByteArray &data, Origin origin)
{
    return settableMessage<legion::messages::PcieAspm>(data,[this,origin](legion::messages::PcieAspm& aspm) { settable(aspm,origin); });
}

void SysFsDataProviderPCIeASPM::settable(legion::messages::PcieAspm &aspm, Origin origin) const
{
    aspm.clear_available_policies();

    if(!aspm.has_policy())
    {
        return;
    }

    const legion::messages::PcieAspm current = read();
    const QString                    policy  = QString::fromStdString(std::string(aspm.policy()));
    QStringList                      available;

    for(const auto& item : current.available_policies())
    {
        available.append(QString::fromStdString(std::string(item)));
    }

    if(!m_sysFsDriverManager->isLoaded(SysFsDriverPcieAspm::DRIVER_NAME) || !osControl())
    {
        skipField(origin,QString("PCIe ASPM policy=").append(policy),"controlled by the BIOS");
        aspm.clear_policy();
    }
    else if(!available.contains(policy))
    {
        skipField(origin,QString("PCIe ASPM policy=").append(policy),QString("available: ").append(available.join(',')));
        aspm.clear_policy();
    }
}

}
