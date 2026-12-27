// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once
/*
 * The limits (fields of the type Message::Limit: CPUPower.Limit, GPUPower.Limit) of a message by the name of the
 * field, the names of the tables of the firmware limits (OtherLimits, CpuGpuLimits)
 */
#include <google/protobuf/descriptor.h>
#include <google/protobuf/message.h>

#include <stdexcept>
#include <string>

namespace LenovoLegionDaemon::Kit::LimitFields {

/*
 * The field of a limit, nullptr when the message has no such limit
 */
template<class Message>
const google::protobuf::FieldDescriptor* field(const std::string& name)
{
    const google::protobuf::FieldDescriptor* field = Message::descriptor()->FindFieldByName(name);

    return field && !field->is_repeated() && field->message_type() == Message::Limit::descriptor() ? field : nullptr;
}

template<class Message>
const google::protobuf::FieldDescriptor* requiredField(const std::string& name)
{
    const auto* limit = field<Message>(name);

    if(!limit)
    {
        throw std::logic_error(std::string("No limit ").append(name).append(" in ").append(std::string(Message::descriptor()->full_name())));
    }

    return limit;
}

// The limit made in the message
template<class Message>
typename Message::Limit* mutableLimit(Message& message,const std::string& name)
{
    return static_cast<typename Message::Limit*>(message.GetReflection()->MutableMessage(&message,requiredField<Message>(name)));
}

// The limit of the message, nullptr when it is not set
template<class Message>
const typename Message::Limit* limit(const Message& message,const std::string& name)
{
    const auto* limitField = requiredField<Message>(name);

    if(!message.GetReflection()->HasField(message,limitField))
    {
        return nullptr;
    }

    return static_cast<const typename Message::Limit*>(&message.GetReflection()->GetMessage(message,limitField));
}

/*
 * All limits of the message (the fields of the type Message::Limit), in the order of the field numbers
 */
template<class Message,class Function>
void forEach(Function&& function)
{
    const google::protobuf::Descriptor* type = Message::descriptor();

    for(int i = 0; i < type->field_count(); ++i)
    {
        const std::string name(type->field(i)->name());

        if(field<Message>(name))
        {
            function(name);
        }
    }
}

}
