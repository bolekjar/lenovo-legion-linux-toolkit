// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once
/*
 * Steps of the power limits (CPUPower::Limit, GPUPower::Limit) by their increment: a descriptor of a power mode with
 * an increment above 1 and without the steps of the firmware (e.g. the GPU limits of the older firmware of Legion 5
 * 15ACH6H by 5 W) gets the values of its range as the steps, the maximum too. The GUI offers only the steps and the
 * daemon accepts only them (DataProvider::settableLimit), the same as the steps of the firmware.
 */
#include <google/protobuf/descriptor.h>
#include <google/protobuf/message.h>

namespace LenovoLegionDaemon::Kit::LimitSteps {

template<class Descriptor>
void fillDescriptor(Descriptor& descriptor)
{
    const auto increment = descriptor.scalar_increment();

    if(descriptor.steps_size() > 0 || increment <= 1 || descriptor.max_value() <= descriptor.min_value())
    {
        return;
    }

    for(auto value = descriptor.min_value(); value < descriptor.max_value(); value += increment)
    {
        descriptor.add_steps(value);
    }

    descriptor.add_steps(descriptor.max_value());
}

/*
 * All limits (fields of the type Limit) of the message
 */
template<class Limit,class Message>
void fill(Message& message)
{
    const google::protobuf::Descriptor* type       = message.GetDescriptor();
    const google::protobuf::Reflection* reflection = message.GetReflection();

    for(int i = 0; i < type->field_count(); ++i)
    {
        const google::protobuf::FieldDescriptor* field = type->field(i);

        if(field->is_repeated() || field->message_type() != Limit::descriptor() || !reflection->HasField(message,field))
        {
            continue;
        }

        auto* limit = static_cast<Limit*>(reflection->MutableMessage(&message,field));

        for(auto& [mode,descriptor] : *limit->mutable_mode_descriptor_map())
        {
            fillDescriptor(descriptor);
        }
    }
}

}
