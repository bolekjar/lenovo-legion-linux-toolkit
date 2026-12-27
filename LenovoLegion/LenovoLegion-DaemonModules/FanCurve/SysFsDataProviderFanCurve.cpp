// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */

#include "SysFsDataProviderFanCurve.h"
#include <Drivers/SysFsDriverLegionFanMode.h>
#include <CustomMode.h>

#include <FanControl.pb.h>


#include <KitLog.h>

#include <QStringList>

#include <utility>


namespace LenovoLegionDaemon::Kit {

SysFsDataProviderFanCurve::SysFsDataProviderFanCurve(SysFsDriverManager* sysFsDriverManager) : SysFsDataProvider(sysFsDriverManager,dataType) {}


QByteArray SysFsDataProviderFanCurve::serializeAndGetData()
{
    legion::messages::FanCurve         fanCurveMsg;
    QByteArray                         byteArray;

    LOG_T(__PRETTY_FUNCTION__);


    try {
        const auto fanMode = m_sysFsDriverManager->view<SysFsDriverLegionFanMode>();
        const auto& fanCurve = fanMode.fanCurve();

        /*
         * The kernel driver without the fan curve: the firmware has none (Legion 5 15ACH6H, fan full speed only), not
         * available with the reason, not an error
         */
        if(!fanCurve.exists())
        {
            throw Module::NotAvailable(std::string("FanCurve: ").append(NO_FAN_CURVE));
        }

        /*
         * Older firmware: the fan table can not be read (Fan_Get_Table has another format there), the last curve
         * written by the daemon, otherwise the default of Lenovo Legion Toolkit (levels 1..10)
         */
        QList<int> points = fanCurve.points();

        if(points.isEmpty())
        {
            LOG_T("Fan curve can not be read from the firmware, the last written one is used");

            points = m_lastWritten.empty() ? QList<int>{1,2,3,4,5,6,7,8,9,10} : QList<int>(m_lastWritten.cbegin(),m_lastWritten.cend());
        }

        if(points.size() != 10)
        {
            THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::INVALID_DATA,std::string("Invalid fan curve data !").c_str());
        }

        fanCurveMsg.mutable_current_value()->set_point1(points.at(0));
        fanCurveMsg.mutable_current_value()->set_point2(points.at(1));
        fanCurveMsg.mutable_current_value()->set_point3(points.at(2));
        fanCurveMsg.mutable_current_value()->set_point4(points.at(3));
        fanCurveMsg.mutable_current_value()->set_point5(points.at(4));
        fanCurveMsg.mutable_current_value()->set_point6(points.at(5));
        fanCurveMsg.mutable_current_value()->set_point7(points.at(6));
        fanCurveMsg.mutable_current_value()->set_point8(points.at(7));
        fanCurveMsg.mutable_current_value()->set_point9(points.at(8));
        fanCurveMsg.mutable_current_value()->set_point10(points.at(9));


        /*
         * Limits of the points of the firmware (the GUI keeps the points in them)
         */
        if(fanCurve.hasLimits())
        {
            const Limits curveLimits = limits();

            for(const auto value : curveLimits.min)
            {
                fanCurveMsg.add_min_value(value);
            }

            for(const auto value : curveLimits.max)
            {
                fanCurveMsg.add_max_value(value);
            }
        }


        /*
         * Default values of the modes (cpu, gpu not on the older firmware: its fan table has no mode; cpusen, sys
         * optional)
         */
        using Table = SysFsDriverLegionFanMode::FanMode::FanCurve::Table;

        auto setDefault = [&fanCurve](Table table,auto* map)
        {
            if(!fanCurve.hasDefault(table))
            {
                return;
            }

            for(const auto& [step,fans] : fanCurve.defaultFans(table))
            {
                for(const auto fan : fans)
                {
                    (*map)[step].add_fan(fan);
                }
            }

            for(const auto& [step,sensors] : fanCurve.defaultSensors(table))
            {
                for(const auto sensor : sensors)
                {
                    (*map)[step].add_sensors(sensor);
                }
            }
        };

        setDefault(Table::CPU,fanCurveMsg.mutable_cpu_default());
        setDefault(Table::GPU,fanCurveMsg.mutable_gpu_default());
        setDefault(Table::CPUSEN,fanCurveMsg.mutable_cpusen_default());
        setDefault(Table::SYS,fanCurveMsg.mutable_sys_default());

    } catch(SysFsDriver::exception_T& ex)
    {
        /*
         * Lenovo Legion kernel driver not loaded: an error, not an empty message. The GUI shows the data type as
         * not available (pages grayed, Help system check) and no empty settings are saved over the saved ones.
         */
        if(ex.errcodeInfo().value() == SysFsDriver::ERROR_CODES::DRIVER_NOT_AVAILABLE)
        {
            LOG_D(QString(__PRETTY_FUNCTION__) + "- Driver not available");
        }

        throw;
    }

    byteArray.resize(fanCurveMsg.ByteSizeLong());
    if(!fanCurveMsg.SerializeToArray(byteArray.data(),byteArray.size()))
    {
        THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::SERIALIZE_ERROR,"Serialize of data message error !");
    }

    return byteArray;
}

void SysFsDataProviderFanCurve::writeLastAgain()
{
    if(m_lastWritten.empty())
    {
        return;
    }

    const auto fanMode = m_sysFsDriverManager->view<SysFsDriverLegionFanMode>();

    if(!fanMode.fanCurve().exists() || !fanMode.fanCurve().points().isEmpty())
    {
        return;
    }

    QStringList points;

    for(const auto point : m_lastWritten)
    {
        points.append(QString::number(point));
    }

    LOG_D(QString("Fan curve of the custom mode written again: ").append(points.join(',')));

    m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionFanMode::DRIVER_NAME,true);
    auto cleanup =  qScopeGuard([this] { m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionFanMode::DRIVER_NAME,false); });

    fanMode.fanCurve().setPoints(m_lastWritten);

    m_sysFsDriverManager->processAllUdevEvents(100);
}

QByteArray SysFsDataProviderFanCurve::deserializeAndSetData(const QByteArray &data)
{
    const auto                         fanMode = m_sysFsDriverManager->view<SysFsDriverLegionFanMode>();
    legion::messages::FanCurve         fanCurveMsg;

    LOG_T(__PRETTY_FUNCTION__);

    if(!fanCurveMsg.ParseFromArray(data.data(),data.size()))
    {
        THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::INVALID_DATA,"Parse of data message error !");
    }

    settable(fanCurveMsg,Origin::REQUEST);

    /*
     * Not in the Custom mode now (e.g. changed while a profile is applied): not written, the reason reported
     */
    if(fanCurveMsg.has_current_value() && CustomMode::skipOutOfCustom(*this,*m_sysFsDriverManager,"fan curve"))
    {
        return {};
    }

    m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionFanMode::DRIVER_NAME,true);
    auto cleanup =  qScopeGuard([this] { m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionFanMode::DRIVER_NAME,false); });

    if(fanCurveMsg.has_current_value()) {
        const std::vector<quint8> points {
                static_cast<quint8>(fanCurveMsg.current_value().point1()),
                static_cast<quint8>(fanCurveMsg.current_value().point2()),
                static_cast<quint8>(fanCurveMsg.current_value().point3()),
                static_cast<quint8>(fanCurveMsg.current_value().point4()),
                static_cast<quint8>(fanCurveMsg.current_value().point5()),
                static_cast<quint8>(fanCurveMsg.current_value().point6()),
                static_cast<quint8>(fanCurveMsg.current_value().point7()),
                static_cast<quint8>(fanCurveMsg.current_value().point8()),
                static_cast<quint8>(fanCurveMsg.current_value().point9()),
                static_cast<quint8>(fanCurveMsg.current_value().point10())
                };

        fanMode.fanCurve().setPoints(points);

        /*
         * For the older firmware (the fan table can not be read back)
         */
        m_lastWritten = points;
    }

    m_sysFsDriverManager->processAllUdevEvents(100);

    return {};
}

QByteArray SysFsDataProviderFanCurve::settableData(const QByteArray &data, Origin origin)
{
    return settableMessage<legion::messages::FanCurve>(data,[this,origin](legion::messages::FanCurve& fanCurve) { settable(fanCurve,origin); });
}

SysFsDataProviderFanCurve::Limits SysFsDataProviderFanCurve::limits() const
{
    static constexpr quint32 MAX_LEVEL = 10;
    static constexpr int     POINTS    = 10;

    Limits result { QList<quint32>(POINTS,0), QList<quint32>(POINTS,MAX_LEVEL) };

    try {
        const auto fanMode = m_sysFsDriverManager->view<SysFsDriverLegionFanMode>();

        if(!fanMode.fanCurve().hasLimits())
        {
            return result;
        }

        const QList<quint32> min = fanMode.fanCurve().minValues();
        const QList<quint32> max = fanMode.fanCurve().maxValues();

        if(min.size() != POINTS || max.size() != POINTS)
        {
            auto text = [](const QList<quint32>& values) {
                QStringList list;

                for(const auto value : values)
                {
                    list.append(QString::number(value));
                }

                return list.join(',');
            };

            LOG_W(QString("Invalid limits of the fan curve: ").append(text(min)).append(" / ").append(text(max)));
            return result;
        }

        result.min = min;
        result.max = max;
    } catch(SysFsDriver::exception_T&)
    {
        /*
         * Kernel driver not loaded: the curve can not be written anyway
         */
    }

    return result;
}

bool SysFsDataProviderFanCurve::hasFanCurve() const
{
    /*
     * Kernel driver not loaded: the request fails as without the driver (not available)
     */
    if(!m_sysFsDriverManager->isLoaded(SysFsDriverLegionFanMode::DRIVER_NAME))
    {
        return true;
    }

    return m_sysFsDriverManager->view<SysFsDriverLegionFanMode>().fanCurve().exists();
}

void SysFsDataProviderFanCurve::settable(legion::messages::FanCurve &fanCurve, Origin origin) const
{
    /*
     * Kernel accepts only the whole curve, 10 points in the limits of the firmware (fan_curve min_value / max_value,
     * the EC does not check them), fan curve is set only in the custom thermal mode (kernel returns -EBUSY otherwise)
     */
    fanCurve.clear_cpu_default();
    fanCurve.clear_gpu_default();
    fanCurve.clear_cpusen_default();
    fanCurve.clear_sys_default();
    fanCurve.clear_min_value();
    fanCurve.clear_max_value();

    if(!fanCurve.has_current_value())
    {
        return;
    }

    if(!hasFanCurve())
    {
        skipField(origin,"fan curve",NO_FAN_CURVE);
        fanCurve.clear_current_value();
        return;
    }

    const auto& points = fanCurve.current_value();

    const std::pair<bool,quint32> values[] = {
        {points.has_point1(), points.point1()}, {points.has_point2(), points.point2()}, {points.has_point3(), points.point3()},
        {points.has_point4(), points.point4()}, {points.has_point5(), points.point5()}, {points.has_point6(), points.point6()},
        {points.has_point7(), points.point7()}, {points.has_point8(), points.point8()}, {points.has_point9(), points.point9()},
        {points.has_point10(),points.point10()}
    };

    const Limits curveLimits = limits();

    QStringList curve;

    bool complete = true;
    bool inRange  = true;

    for(int i = 0; i < static_cast<int>(std::size(values)); ++i)
    {
        const auto& [has,value] = values[i];

        complete = complete && has;
        inRange  = inRange && value >= curveLimits.min.at(i) && value <= curveLimits.max.at(i);
        curve.append(has ? QString::number(value) : QString("-"));
    }

    if(!complete)
    {
        skipField(origin,QString("fan curve=").append(curve.join(',')),"all 10 points are required");
        fanCurve.clear_current_value();
    }
    else if(!inRange)
    {
        QStringList min;
        QStringList max;

        for(int i = 0; i < curveLimits.min.size(); ++i)
        {
            min.append(QString::number(curveLimits.min.at(i)));
            max.append(QString::number(curveLimits.max.at(i)));
        }

        skipField(origin,QString("fan curve=").append(curve.join(',')),
                  QString("levels of the points out of the limits of the firmware <").append(min.join(',')).append("> .. <").append(max.join(',')).append('>'));
        fanCurve.clear_current_value();
    }
}


}
