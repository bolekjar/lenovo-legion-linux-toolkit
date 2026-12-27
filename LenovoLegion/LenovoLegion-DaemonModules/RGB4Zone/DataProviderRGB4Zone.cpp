// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "DataProviderRGB4Zone.h"

#include <Drivers/SysFsDriverLegionGameZone.h>

#include <KitLog.h>

#include <stdexcept>

namespace LenovoLegionDaemon::Kit {

namespace {

using Keyboard = legion::messages::Keyboard4Zone;

Keyboard::Preset preset(Keyboard::Effect effect,uint32_t zone1,uint32_t zone2,uint32_t zone3,uint32_t zone4)
{
    Keyboard::Preset result;

    result.set_effect(effect);
    result.set_speed(2);
    result.set_brightness(Keyboard::BRIGHTNESS_HIGH);
    result.set_direction(Keyboard::DIRECTION_LEFT_TO_RIGHT);
    result.set_zone1_color(zone1);
    result.set_zone2_color(zone2);
    result.set_zone3_color(zone3);
    result.set_zone4_color(zone4);

    return result;
}

/*
 * Presets before the first set (the keyboard can not be read, the same as Lenovo Legion Toolkit): static white, static
 * colors of the zones, wave, smooth; off (the daemon writes it when it starts without a saved preset)
 */
Keyboard defaultState()
{
    Keyboard state;

    state.set_present(true);
    state.set_active_preset(0);
    *state.add_presets() = preset(Keyboard::EFFECT_STATIC,0xFFFFFF,0xFFFFFF,0xFFFFFF,0xFFFFFF);
    *state.add_presets() = preset(Keyboard::EFFECT_STATIC,0xFF0000,0x00FF00,0x0000FF,0x8000FF);
    *state.add_presets() = preset(Keyboard::EFFECT_WAVE,0xFFFFFF,0xFFFFFF,0xFFFFFF,0xFFFFFF);
    *state.add_presets() = preset(Keyboard::EFFECT_SMOOTH,0xFFFFFF,0xFFFFFF,0xFFFFFF,0xFFFFFF);

    return state;
}

/*
 * The lights of the keyboard of the active preset (off for 0)
 */
Ite4ZoneKeyboard::Lights lights(uint32_t active,const Keyboard::Preset& preset)
{
    using Effect = Ite4ZoneKeyboard::Effect;

    if(active == 0)
    {
        return Ite4ZoneKeyboard::off();
    }

    Ite4ZoneKeyboard::Lights result;

    switch(preset.effect())
    {
    case Keyboard::EFFECT_BREATH: result.effect = Effect::Breath; break;
    case Keyboard::EFFECT_WAVE:   result.effect = Effect::Wave;   break;
    case Keyboard::EFFECT_SMOOTH: result.effect = Effect::Smooth; break;
    default:                      result.effect = Effect::Static; break;
    }

    result.speed       = preset.speed();
    result.brightness  = preset.brightness() == Keyboard::BRIGHTNESS_HIGH ? Ite4ZoneKeyboard::Brightness::High : Ite4ZoneKeyboard::Brightness::Low;
    result.colors      = { preset.zone1_color(), preset.zone2_color(), preset.zone3_color(), preset.zone4_color() };
    result.rightToLeft = preset.direction() == Keyboard::DIRECTION_RIGHT_TO_LEFT;

    return result;
}

/*
 * Fields present in the request replace the ones of the preset
 */
void merge(Keyboard::Preset& preset,const Keyboard::Preset& request)
{
    if(request.has_effect())      preset.set_effect(request.effect());
    if(request.has_speed())       preset.set_speed(request.speed());
    if(request.has_brightness())  preset.set_brightness(request.brightness());
    if(request.has_direction())   preset.set_direction(request.direction());
    if(request.has_zone1_color()) preset.set_zone1_color(request.zone1_color());
    if(request.has_zone2_color()) preset.set_zone2_color(request.zone2_color());
    if(request.has_zone3_color()) preset.set_zone3_color(request.zone3_color());
    if(request.has_zone4_color()) preset.set_zone4_color(request.zone4_color());
}

}

DataProviderRGB4Zone::DataProviderRGB4Zone(SysFsDriverManager* sysFsDriverManager) :
    SysFsDataProvider(sysFsDriverManager,dataType),
    m_state(defaultState())
{}

void DataProviderRGB4Zone::init()
{
    clean();

    m_keyboard = Ite4ZoneKeyboard::find();
}

void DataProviderRGB4Zone::clean()
{
    m_keyboard.reset();
}

QByteArray DataProviderRGB4Zone::serializeAndGetData()
{
    LOG_T(__PRETTY_FUNCTION__);

    /*
     * Without a 4-zone keyboard an empty message: the data type is not available (available_from "present")
     */
    return serializeMessage(!m_keyboard ? Keyboard() : m_state);
}

QByteArray DataProviderRGB4Zone::deserializeAndSetData(const QByteArray &data)
{
    Keyboard request = parseMessage<Keyboard>(data);

    LOG_T(__PRETTY_FUNCTION__);

    settable(request,Origin::REQUEST);

    if(!m_keyboard)
    {
        return {};
    }

    Keyboard state = m_state;

    if(request.has_active_preset())
    {
        state.set_active_preset(request.active_preset());
    }

    for(int i = 0; i < request.presets_size() && i < PRESETS; ++i)
    {
        merge(*state.mutable_presets(i),request.presets(i));
    }

    const uint32_t active = state.active_preset();

    /*
     * A write the keyboard did not take: reported (an error of the request of a client, the summary of the saved
     * settings or a profile), the state stays
     */
    WriteBatch batch(*this);

    batch.run(QString("4-zone keyboard preset ").append(QString::number(active)),[&] {
        QString error;

        if(!write(active,active == 0 ? Keyboard::Preset() : state.presets(static_cast<int>(active) - 1),&error))
        {
            throw std::runtime_error(error.toStdString());
        }

        m_state = state;
    });

    batch.finish();
    return {};
}

void DataProviderRGB4Zone::restore(const QByteArray &data)
{
    Keyboard request = parseMessage<Keyboard>(data);

    settable(request,Origin::REQUEST);

    if(request.has_active_preset())
    {
        m_state.set_active_preset(request.active_preset());
    }

    for(int i = 0; i < request.presets_size() && i < PRESETS; ++i)
    {
        merge(*m_state.mutable_presets(i),request.presets(i));
    }
}

bool DataProviderRGB4Zone::nextPreset()
{
    if(!m_keyboard)
    {
        return false;
    }

    const uint32_t active = (m_state.active_preset() + 1) % (PRESETS + 1);

    LOG_D(QString("4-zone RGB keyboard: preset ").append(QString::number(active)).append(" (Fn+Space)"));

    if(!write(active,active == 0 ? Keyboard::Preset() : m_state.presets(static_cast<int>(active) - 1)))
    {
        return false;
    }

    m_state.set_active_preset(active);
    return true;
}

QByteArray DataProviderRGB4Zone::settableData(const QByteArray &data, Origin origin)
{
    return settableMessage<Keyboard>(data,[this,origin](Keyboard& keyboard) { settable(keyboard,origin); });
}

void DataProviderRGB4Zone::settable(Keyboard &keyboard, Origin origin) const
{
    keyboard.clear_present();

    if(!m_keyboard)
    {
        if(keyboard.ByteSizeLong() > 0)
        {
            skipField(origin,"4-zone keyboard","no 4-zone RGB keyboard");
        }

        keyboard.Clear();
        return;
    }

    if(keyboard.has_active_preset() && keyboard.active_preset() > static_cast<uint32_t>(PRESETS))
    {
        skipField(origin,QString("4-zone keyboard active_preset=").append(QString::number(keyboard.active_preset())),"range <0,4>");
        keyboard.clear_active_preset();
    }

    if(keyboard.presets_size() > PRESETS)
    {
        skipField(origin,QString("4-zone keyboard presets (").append(QString::number(keyboard.presets_size())).append(")"),"4 presets");
        keyboard.mutable_presets()->DeleteSubrange(PRESETS,keyboard.presets_size() - PRESETS);
    }

    for(int i = 0; i < keyboard.presets_size(); ++i)
    {
        Keyboard::Preset* preset = keyboard.mutable_presets(i);
        const QString     name   = QString("4-zone keyboard preset ").append(QString::number(i + 1)).append(' ');

        if(preset->has_speed() && (preset->speed() < Ite4ZoneKeyboard::SPEED_MIN || preset->speed() > Ite4ZoneKeyboard::SPEED_MAX))
        {
            skipField(origin,QString(name).append("speed=").append(QString::number(preset->speed())),"range <1,4>");
            preset->clear_speed();
        }

        auto checkColor = [&](bool has,uint32_t color,const char* field,auto clear) {
            if(has && color > 0xFFFFFF)
            {
                skipField(origin,QString(name).append(field).append("=0x").append(QString::number(color,16)),"0xRRGGBB");
                clear();
            }
        };

        checkColor(preset->has_zone1_color(),preset->zone1_color(),"zone1_color",[&] { preset->clear_zone1_color(); });
        checkColor(preset->has_zone2_color(),preset->zone2_color(),"zone2_color",[&] { preset->clear_zone2_color(); });
        checkColor(preset->has_zone3_color(),preset->zone3_color(),"zone3_color",[&] { preset->clear_zone3_color(); });
        checkColor(preset->has_zone4_color(),preset->zone4_color(),"zone4_color",[&] { preset->clear_zone4_color(); });
    }
}

bool DataProviderRGB4Zone::write(uint32_t active,const Keyboard::Preset& preset,QString* error)
{
    const auto fail = [error](const QString& reason) {
        LOG_W(QString("4-zone RGB keyboard: ").append(reason));

        if(error != nullptr)
        {
            *error = reason;
        }

        return false;
    };

    /*
     * The lights set by the application, not by the keyboard (Lenovo Legion Toolkit does the same before a write)
     */
    if(const auto gameZone = m_sysFsDriverManager->find<SysFsDriverLegionGameZone>())
    {
        if(gameZone->other().hasLightControlOwner())
        {
            try {
                gameZone->other().setLightControlOwner(true);
            } catch(const std::exception& ex)
            {
                LOG_W(QString("4-zone RGB keyboard: light control owner not set: ").append(ex.what()));
            }
        }
    }

    QString reason;

    return m_keyboard->write(lights(active,preset),reason) ? true : fail(reason);
}

}
