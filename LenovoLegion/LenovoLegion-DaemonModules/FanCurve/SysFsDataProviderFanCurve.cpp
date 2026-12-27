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
        SysFsDriverLegionFanMode::FanMode::FanCurve fanCurve(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionFanMode::DRIVER_NAME));

        /*
         * The kernel driver without the fan curve: the firmware has none (Legion 5 15ACH6H, fan full speed only), not
         * available with the reason, not an error
         */
        if(fanCurve.m_current_value.empty())
        {
            throw Module::NotAvailable(std::string("FanCurve: ").append(NO_FAN_CURVE));
        }

        auto setValuesSteps = [](const std::filesystem::path& path,std::function<void (legion::messages::FanCurve::Default &defaultValues,const QList<QString>& values)> setter,auto map)
        {

            if(!getData(path).trimmed().isEmpty())
            {
                auto modeValue = getData(path).split(',');

                for (unsigned int i = 0; i < modeValue.size(); ++i) {
                    auto range = modeValue.at(i).split('=');

                    if(range.size() == 2)
                    {
                        setter((*map)[range.at(0).toUInt()],range.at(1).split("|"));
                    }
                    else
                    {
                        THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::INVALID_DATA,std::string("Invalid FanCurve data !").c_str());
                    }
                }
            }
        };



        /*
         * Older firmware: the fan table can not be read (Fan_Get_Table has another format there), the last curve
         * written by the daemon, otherwise the default of Lenovo Legion Toolkit (levels 1..10)
         */
        const QString currentValue = getData(fanCurve.m_current_value);
        auto          fanCurveData = currentValue.split(',');

        if(currentValue.isEmpty())
        {
            LOG_T("Fan curve can not be read from the firmware, the last written one is used");

            fanCurveData = m_lastWritten.isEmpty() ? QStringList{"1","2","3","4","5","6","7","8","9","10"} : m_lastWritten;
        }

        if(static_cast<size_t>(fanCurveData.size()) != 10)
        {
            THROW_EXCEPTION(exception_T,DataProvider::ERROR_CODES::INVALID_DATA,std::string("Invalid fan curve data !").c_str());
        }



        fanCurveMsg.mutable_current_value()->set_point1(fanCurveData.at(0).toInt());
        fanCurveMsg.mutable_current_value()->set_point2(fanCurveData.at(1).toInt());
        fanCurveMsg.mutable_current_value()->set_point3(fanCurveData.at(2).toInt());
        fanCurveMsg.mutable_current_value()->set_point4(fanCurveData.at(3).toInt());
        fanCurveMsg.mutable_current_value()->set_point5(fanCurveData.at(4).toInt());
        fanCurveMsg.mutable_current_value()->set_point6(fanCurveData.at(5).toInt());
        fanCurveMsg.mutable_current_value()->set_point7(fanCurveData.at(6).toInt());
        fanCurveMsg.mutable_current_value()->set_point8(fanCurveData.at(7).toInt());
        fanCurveMsg.mutable_current_value()->set_point9(fanCurveData.at(8).toInt());
        fanCurveMsg.mutable_current_value()->set_point10(fanCurveData.at(9).toInt());


        /*
         * Limits of the points of the firmware (the GUI keeps the points in them)
         */
        if(!fanCurve.m_min_value.empty() && !fanCurve.m_max_value.empty())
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
         * Default values of the modes (not on the older firmware: its fan table has no mode)
         */
        if(!fanCurve.m_cpu_fan_default.empty() && !fanCurve.m_cpu_sensor_default.empty())
        {
            setValuesSteps(fanCurve.m_cpu_fan_default,[&](legion::messages::FanCurve::Default &defaultValues,const QList<QString>& values){
                for (const auto& val : values) {
                    defaultValues.add_fan(val.toUInt());
                }
            },fanCurveMsg.mutable_cpu_default());
            setValuesSteps(fanCurve.m_cpu_sensor_default,[&](legion::messages::FanCurve::Default &defaultValues,const QList<QString>& values){
                for (const auto& val : values) {
                    defaultValues.add_sensors(val.toUInt());
                }
            },fanCurveMsg.mutable_cpu_default());
        }

        if(!fanCurve.m_gpu_fan_default.empty() && !fanCurve.m_gpu_sensor_default.empty())
        {
            setValuesSteps(fanCurve.m_gpu_fan_default,[&](legion::messages::FanCurve::Default &defaultValues,const QList<QString>& values){
                for (const auto& val : values) {
                    defaultValues.add_fan(val.toUInt());
                }
            },fanCurveMsg.mutable_gpu_default());
            setValuesSteps(fanCurve.m_gpu_sensor_default,[&](legion::messages::FanCurve::Default &defaultValues,const QList<QString>& values){
                for (const auto& val : values) {
                    defaultValues.add_sensors(val.toUInt());
                }
            },fanCurveMsg.mutable_gpu_default());
        }



        /*
         * Optionaly
         */
        if(!fanCurve.m_cpusen_fan_default.empty() && !fanCurve.m_cpusen_sensor_default.empty())
        {
            setValuesSteps(fanCurve.m_cpusen_fan_default,[&](legion::messages::FanCurve::Default &defaultValues,const QList<QString>& values){
                for (const auto& val : values) {
                    defaultValues.add_fan(val.toUInt());
                }
            },fanCurveMsg.mutable_cpusen_default());
            setValuesSteps(fanCurve.m_cpusen_sensor_default,[&](legion::messages::FanCurve::Default &defaultValues,const QList<QString>& values){
                for (const auto& val : values) {
                    defaultValues.add_sensors(val.toUInt());
                }
            },fanCurveMsg.mutable_cpusen_default());
        }

        if(!fanCurve.m_sys_fan_default.empty() && !fanCurve.m_sys_sensor_default.empty())
        {
            setValuesSteps(fanCurve.m_sys_fan_default,[&](legion::messages::FanCurve::Default &defaultValues,const QList<QString>& values){
                for (const auto& val : values) {
                    defaultValues.add_fan(val.toUInt());
                }
            },fanCurveMsg.mutable_sys_default());
            setValuesSteps(fanCurve.m_sys_sensor_default,[&](legion::messages::FanCurve::Default &defaultValues,const QList<QString>& values){
                for (const auto& val : values) {
                    defaultValues.add_sensors(val.toUInt());
                }
            },fanCurveMsg.mutable_sys_default());

        }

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
    if(m_lastWritten.isEmpty())
    {
        return;
    }

    const SysFsDriverLegionFanMode::FanMode::FanCurve fanCurve(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionFanMode::DRIVER_NAME));

    if(fanCurve.m_current_value.empty() || !getData(fanCurve.m_current_value).isEmpty())
    {
        return;
    }

    LOG_D(QString("Fan curve of the custom mode written again: ").append(m_lastWritten.join(',')));

    m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionFanMode::DRIVER_NAME,true);
    auto cleanup =  qScopeGuard([this] { m_sysFsDriverManager->blockKernelEvent(SysFsDriverLegionFanMode::DRIVER_NAME,false); });

    writeData(fanCurve.m_current_value,m_lastWritten.join(',').toUtf8());

    m_sysFsDriverManager->processAllUdevEvents(100);
}

QByteArray SysFsDataProviderFanCurve::deserializeAndSetData(const QByteArray &data)
{
    SysFsDriverLegionFanMode::FanMode::FanCurve fanCurve(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionFanMode::DRIVER_NAME));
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

        setData(fanCurve.m_current_value,points);

        /*
         * For the older firmware (the fan table can not be read back)
         */
        m_lastWritten.clear();
        for(const auto point : points)
        {
            m_lastWritten.append(QString::number(point));
        }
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
        const SysFsDriverLegionFanMode::FanMode::FanCurve fanCurve(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionFanMode::DRIVER_NAME));

        if(fanCurve.m_min_value.empty() || fanCurve.m_max_value.empty())
        {
            return result;
        }

        const QStringList min = getData(fanCurve.m_min_value).trimmed().split(',');
        const QStringList max = getData(fanCurve.m_max_value).trimmed().split(',');

        if(min.size() != POINTS || max.size() != POINTS)
        {
            LOG_W(QString("Invalid limits of the fan curve: ").append(min.join(',')).append(" / ").append(max.join(',')));
            return result;
        }

        for(int i = 0; i < POINTS; ++i)
        {
            result.min[i] = min.at(i).toUInt();
            result.max[i] = max.at(i).toUInt();
        }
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

    return !SysFsDriverLegionFanMode::FanMode::FanCurve(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverLegionFanMode::DRIVER_NAME)).m_current_value.empty();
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
