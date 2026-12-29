// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */

#pragma once

#include <DataProvider.h>
#include <MessageRegistry.pb.h>

#include <vector>
#include <memory>


struct hid_device_info;

namespace LenovoLegionDaemon::Kit {

#define HID_INTERFACE_ANY -1

class RGBController;
class DataProviderRGBController : public DataProvider
{

public:

    typedef std::function<RGBController* (const hid_device_info &, const std::string &)> HIDDeviceDetectorFunction;


private:

    struct HIDDeviceDetectorBlock
    {
        const std::string m_name;
        const uint16_t    m_vid;
        const uint16_t    m_pid;
        const uint16_t    m_pidMask;

        const HIDDeviceDetectorFunction m_function;

        bool compare(const hid_device_info& info);
    };


public:

    enum ERROR_CODES : int {
        INVALID_DATA                        = -1,
        SERIALIZE_ERROR                     = -2
    };

public:

    DataProviderRGBController();

    virtual ~DataProviderRGBController() override;

    virtual QByteArray serializeAndGetData(const QByteArray&)                                      override;

    /*
     * Without a request (D-Bus Data.Get, the diagnostics): everything except the state of every LED (large, changing
     * all the time, REQUEST_STATE_FOR_ALL_LEDS)
     */
    virtual QByteArray serializeAndGetData()                                                       override;
    virtual QByteArray deserializeAndSetData(const QByteArray&)                                    override;

    /*
     * The parts of a set request the keyboard takes (RGBControllerSetRequest): the flags from the parts given, a
     * profile or a brightness out of the range of the keyboard and the logo of a keyboard without it removed
     */
    virtual QByteArray settableData(const QByteArray& data,Origin origin)                          override;

    virtual void init() override;
    virtual void clean() override;


    virtual void kernelEventHandler(const LenovoLegionDaemon::Kit::SysFsDriver::SubsystemEvent &)       override;
public:

    static void registerControler(std::string               name,
                                  HIDDeviceDetectorFunction det,
                                  uint16_t                  vid,
                                  uint16_t                  pid,
                                  uint16_t                  pidMask);

private:

    static std::vector<HIDDeviceDetectorBlock>  hidDeviceDetectorsBlocks;;

private:

    std::unique_ptr<RGBController> m_rgbController;

public:

    static constexpr quint8  dataType = legion::messages::DataType::RGB_CONTROLLER;
};

}
