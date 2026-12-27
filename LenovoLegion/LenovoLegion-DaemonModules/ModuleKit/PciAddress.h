// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once
/*
 * Address of a PCI function as the kernel names it in /sys/bus/pci/devices: "DDDD:BB:dd.f" (domain, bus, device,
 * function; hexadecimal). The functions of one device (a GPU and its HDMI audio) are one slot.
 */
#include <charconv>
#include <compare>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>

namespace LenovoLegionDaemon::Kit {

struct PciAddress
{
    std::uint16_t domain   = 0;
    std::uint8_t  bus      = 0;
    std::uint8_t  device   = 0;    // 0 .. 0x1f
    std::uint8_t  function = 0;    // 0 .. 7

    /*
     * "0000:02:00.0", empty for another text
     */
    static std::optional<PciAddress> parse(std::string_view text)
    {
        if(text.size() != 12 || text[4] != ':' || text[7] != ':' || text[10] != '.')
        {
            return std::nullopt;
        }

        auto hex = [&text](std::size_t position,std::size_t length,unsigned max) -> std::optional<unsigned> {
            unsigned value = 0;

            const char* first = text.data() + position;
            const char* last  = first + length;

            const auto [end,error] = std::from_chars(first,last,value,16);

            return error == std::errc() && end == last && value <= max ? std::optional<unsigned>(value) : std::nullopt;
        };

        const auto domain   = hex(0,4,0xffff);
        const auto bus      = hex(5,2,0xff);
        const auto device   = hex(8,2,0x1f);
        const auto function = hex(11,1,7);

        if(!domain || !bus || !device || !function)
        {
            return std::nullopt;
        }

        return PciAddress { static_cast<std::uint16_t>(*domain),static_cast<std::uint8_t>(*bus),static_cast<std::uint8_t>(*device),
                            static_cast<std::uint8_t>(*function) };
    }

    std::string toString() const
    {
        char text[16];

        std::snprintf(text,sizeof(text),"%04x:%02x:%02x.%x",domain,bus,device,function);

        return text;
    }

    // The same device (domain, bus, device): the functions of one slot
    bool sameSlot(const PciAddress& other) const
    {
        return domain == other.domain && bus == other.bus && device == other.device;
    }

    auto operator<=>(const PciAddress&) const = default;
};

}
