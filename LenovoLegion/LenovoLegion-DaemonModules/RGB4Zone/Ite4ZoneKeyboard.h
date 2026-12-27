// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once
/*
 * The 4-zone RGB keyboard (ITE 048d:c9xx, HID collection 0xFF89:0xCC, the feature report 0xCC of 33 bytes): all HID
 * I/O and the format of the report of the module (the same rule as the views of the drivers, ModulesDesign.md 2.7;
 * hidapi is linked by this module only). The keyboard can not be read, it is only written.
 */
#include <HidReportDescriptor.h>
#include <KitLog.h>

#include <hidapi.h>

#include <QString>

#include <algorithm>
#include <array>
#include <optional>
#include <string>

namespace LenovoLegionDaemon::Kit {

class Ite4ZoneKeyboard
{
public:

    static constexpr size_t  ZONES     = 4;
    static constexpr quint32 SPEED_MIN = 1;
    static constexpr quint32 SPEED_MAX = 4;

    enum class Effect : uint8_t { Static = 1, Breath = 3, Wave = 4, Smooth = 6 };

    enum class Brightness : uint8_t { Off = 0, Low = 1, High = 2 };

    /*
     * The lights written to the keyboard: speed 1 - 4 (clamped), the colors 0xRRGGBB of the zones 1 - 4, the direction
     * of the wave
     */
    struct Lights {
        Effect                      effect      = Effect::Static;
        quint32                     speed       = SPEED_MIN;
        Brightness                  brightness  = Brightness::Off;
        std::array<quint32,ZONES>   colors      {};
        bool                        rightToLeft = false;
    };

    // Off: brightness 0, the colors black
    static Lights off() { return {}; }

    /*
     * The keyboard of the notebook, empty without one: only a collection whose descriptor has the feature report 0xCC
     * of 33 bytes (the same check as the community projects, not the product ID alone); without the descriptor
     * (hidapi < 0.14) the collection is enough
     */
    static std::optional<Ite4ZoneKeyboard> find()
    {
        std::optional<Ite4ZoneKeyboard> keyboard;

        hid_device_info* devices = hid_enumerate(ITE_VID,0);

        for(const hid_device_info* device = devices; device != nullptr; device = device->next)
        {
            if(device->usage_page != USAGE_PAGE || device->usage != USAGE_4ZONE || device->path == nullptr)
            {
                continue;
            }

            hid_device* handle = hid_open_path(device->path);

            if(handle == nullptr)
            {
                LOG_W(QString::asprintf("4-zone RGB keyboard %04x:%04x: %s can not be opened",device->vendor_id,device->product_id,device->path));
                continue;
            }

            const auto length = hidFeatureReportLength(handle,REPORT_ID);

            hid_close(handle);

            /*
             * Expected on notebooks with a per-key keyboard (ITE 048d:c1xx, c9xx) or other ITE controllers (048d:8295):
             * the same collection with another report, handled by the module RGBController, not a problem (debug only)
             */
            if(length.has_value() && *length != REPORT_SIZE)
            {
                LOG_D(QString::asprintf("HID %04x:%04x collection 0x%04x:0x%04x is not a 4-zone keyboard (feature report 0x%02x: %zu bytes, 4-zone %zu bytes), skipped",
                                        device->vendor_id,device->product_id,device->usage_page,device->usage,REPORT_ID,*length,REPORT_SIZE));
                continue;
            }

            keyboard = Ite4ZoneKeyboard(device->path);

            LOG_D(QString::asprintf("4-zone RGB keyboard %04x:%04x found: %s%s",device->vendor_id,device->product_id,device->path,
                                    length.has_value() ? "" : " (report descriptor not available, hidapi < 0.14)"));
            break;
        }

        hid_free_enumeration(devices);

        return keyboard;
    }

    const std::string& path() const { return m_path; }

    // false with the error (the device can not be opened, the keyboard refused the report)
    bool write(const Lights& lights,QString& error) const
    {
        hid_device* device = hid_open_path(m_path.c_str());

        if(device == nullptr)
        {
            error = QString(m_path.c_str()).append(" can not be opened");
            return false;
        }

        const auto data   = report(lights);
        const int  result = hid_send_feature_report(device,data.data(),data.size());

        if(result < 0)
        {
            error = QString("the keyboard refused the write: ").append(QString::fromWCharArray(hid_error(device)));
        }

        hid_close(device);

        return result >= 0;
    }

    /*
     * Feature report 0xCC (LENOVO_RGB_KEYBOARD_STATE of Lenovo Legion Toolkit):
     *  0-1 header 0xCC 0x16, 2 effect, 3 speed 1-4, 4 brightness (0 off, 1 low, 2 high), 5-16 RGB of the zones 1-4,
     *  17 unused, 18 wave left to right, 19 wave right to left, 20-32 unused
     */
    static constexpr size_t REPORT_SIZE = 33;

    static std::array<uint8_t,REPORT_SIZE> report(const Lights& lights)
    {
        std::array<uint8_t,REPORT_SIZE> data {};

        data[0] = REPORT_ID;
        data[1] = REPORT_HEADER;
        data[2] = static_cast<uint8_t>(lights.effect);
        data[3] = static_cast<uint8_t>(std::clamp(lights.speed,SPEED_MIN,SPEED_MAX));
        data[4] = static_cast<uint8_t>(lights.brightness);

        if(lights.brightness == Brightness::Off)
        {
            return data;
        }

        for(size_t zone = 0; zone < ZONES; ++zone)
        {
            data[5 + zone * 3]     = static_cast<uint8_t>((lights.colors[zone] >> 16) & 0xFF);
            data[5 + zone * 3 + 1] = static_cast<uint8_t>((lights.colors[zone] >> 8) & 0xFF);
            data[5 + zone * 3 + 2] = static_cast<uint8_t>(lights.colors[zone] & 0xFF);
        }

        if(lights.effect == Effect::Wave)
        {
            /*
             * Byte 18 set: the wave goes from the right to the left, byte 19 set: from the left to the right (verified
             * on Legion 5 15IAH7H)
             */
            data[18] = lights.rightToLeft ? 1 : 0;
            data[19] = lights.rightToLeft ? 0 : 1;
        }

        return data;
    }

private:

    explicit Ite4ZoneKeyboard(std::string path) : m_path(std::move(path)) {}

    static constexpr unsigned short ITE_VID       = 0x048D;
    static constexpr unsigned short USAGE_PAGE    = 0xFF89;
    static constexpr unsigned short USAGE_4ZONE   = 0x00CC;
    static constexpr uint8_t        REPORT_ID     = 0xCC;
    static constexpr uint8_t        REPORT_HEADER = 0x16;

    std::string m_path;
};

}
