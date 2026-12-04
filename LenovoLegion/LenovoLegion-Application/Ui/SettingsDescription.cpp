// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SettingsDescription.h"

#include "../LenovoLegion-PrepareBuild/UiOptions.pb.h"

#include <google/protobuf/descriptor.h>

#include <cmath>
#include <vector>

namespace LenovoLegionGui::SettingsDescription {

using namespace google::protobuf;

namespace {

using Parents = std::vector<const FieldDescriptor*>;

const legion::ui::FieldUi& ui(const FieldDescriptor* field)
{
    return field->options().GetExtension(legion::ui::field);
}

/*
 * The option of the leaf, otherwise of the nearest parent (as FieldModel)
 */
template<class Getter>
QString inherited(const Parents& parents,const FieldDescriptor* leaf,Getter getter)
{
    const std::string own(getter(ui(leaf)));

    if(!own.empty())
    {
        return QString::fromStdString(own);
    }

    for(auto it = parents.rbegin(); it != parents.rend(); ++it)
    {
        const std::string value(getter(ui(*it)));

        if(!value.empty())
        {
            return QString::fromStdString(value);
        }
    }

    return {};
}

QString prettyName(const FieldDescriptor* field)
{
    QString name = QString::fromStdString(std::string(field->name())).replace('_',' ');

    return name.isEmpty() ? name : name.left(1).toUpper().append(name.mid(1));
}

/*
 * Name of an enum value without the prefix common to the values of the enum: POWER_PROFILE_CUSTOM -> "Custom"
 */
QString enumName(const EnumValueDescriptor* value)
{
    const EnumDescriptor* type   = value->type();
    QString               prefix = QString::fromStdString(std::string(type->value(0)->name()));

    for(int i = 1; i < type->value_count() && !prefix.isEmpty(); ++i)
    {
        const QString name = QString::fromStdString(std::string(type->value(i)->name()));

        while(!prefix.isEmpty() && !name.startsWith(prefix))
        {
            prefix.chop(1);
        }
    }

    prefix = prefix.left(prefix.lastIndexOf('_') + 1);

    QString name = QString::fromStdString(std::string(value->name())).mid(prefix.size()).toLower().replace('_',' ');

    return name.isEmpty() ? QString::fromStdString(std::string(value->name())) : name.left(1).toUpper().append(name.mid(1));
}

QString label(const Parents& parents,const FieldDescriptor* leaf)
{
    const QString text = inherited(parents,leaf,[](const legion::ui::FieldUi& options) { return options.label(); });

    return text.isEmpty() ? prettyName(leaf) : text;
}

/*
 * Displayed value of a scalar (an element of a repeated scalar: index >= 0)
 */
QString value(const Message& message,const FieldDescriptor* field,const Parents& parents,int index = -1)
{
    const Reflection* reflection = message.GetReflection();
    const bool        repeated   = index >= 0;
    const double      scale      = ui(field).scale() != 0.0 ? ui(field).scale() : 1.0;
    const QString     unit       = inherited(parents,field,[](const legion::ui::FieldUi& options) { return options.unit(); });

    auto number = [&](double stored) {
        const double displayed = stored * scale;
        const QString text     = scale == 1.0 ? QString::number(stored,'g',12) : QString::number(std::round(displayed),'g',12);

        return unit.isEmpty() ? text : QString(text).append(' ').append(unit);
    };

    switch(field->cpp_type())
    {
    case FieldDescriptor::CPPTYPE_BOOL:
        return (repeated ? reflection->GetRepeatedBool(message,field,index) : reflection->GetBool(message,field)) ? "on" : "off";
    case FieldDescriptor::CPPTYPE_INT32:
        return number(repeated ? reflection->GetRepeatedInt32(message,field,index) : reflection->GetInt32(message,field));
    case FieldDescriptor::CPPTYPE_INT64:
        return number(static_cast<double>(repeated ? reflection->GetRepeatedInt64(message,field,index) : reflection->GetInt64(message,field)));
    case FieldDescriptor::CPPTYPE_UINT32:
        return number(repeated ? reflection->GetRepeatedUInt32(message,field,index) : reflection->GetUInt32(message,field));
    case FieldDescriptor::CPPTYPE_UINT64:
        return number(static_cast<double>(repeated ? reflection->GetRepeatedUInt64(message,field,index) : reflection->GetUInt64(message,field)));
    case FieldDescriptor::CPPTYPE_FLOAT:
        return number(repeated ? reflection->GetRepeatedFloat(message,field,index) : reflection->GetFloat(message,field));
    case FieldDescriptor::CPPTYPE_DOUBLE:
        return number(repeated ? reflection->GetRepeatedDouble(message,field,index) : reflection->GetDouble(message,field));
    case FieldDescriptor::CPPTYPE_STRING:
        return QString::fromStdString(repeated ? reflection->GetRepeatedString(message,field,index) : reflection->GetString(message,field));
    case FieldDescriptor::CPPTYPE_ENUM:
    {
        const int                  number    = repeated ? reflection->GetRepeatedEnumValue(message,field,index) : reflection->GetEnumValue(message,field);
        const EnumValueDescriptor* enumValue = field->enum_type()->FindValueByNumber(number);

        if(enumValue == nullptr)
        {
            return QString::number(number);
        }

        const std::string text = enumValue->options().GetExtension(legion::ui::value_label);

        return text.empty() ? enumName(enumValue) : QString::fromStdString(text);
    }
    default:
        return {};
    }
}

struct Line
{
    QString label;
    QString value;
};

void collect(const Message& message,Parents& parents,std::vector<Line>& lines);

/*
 * Elements of a repeated message: the same description of neighbours is one range
 */
void collectRepeated(const Message& message,const FieldDescriptor* field,Parents& parents,std::vector<Line>& lines)
{
    const Reflection* reflection = message.GetReflection();
    const QString     own        = QString::fromStdString(std::string(ui(field).label()));
    const QString     name       = !own.isEmpty() ? own : field->name().starts_with("cpu") ? QString("CPU") : prettyName(field);

    QString previous;
    int     first = -1;
    int     last  = -1;

    auto flush = [&] {
        if(first >= 0 && !previous.isEmpty())
        {
            lines.push_back({ QString("%1 %2").arg(name,first == last ? QString::number(first) : QString("%1–%2").arg(first).arg(last)), previous });
        }
    };

    for(int index = 0; index < reflection->FieldSize(message,field); ++index)
    {
        std::vector<Line> element;

        parents.push_back(field);
        collect(reflection->GetRepeatedMessage(message,field,index),parents,element);
        parents.pop_back();

        QStringList parts;

        for(const Line& line : element)
        {
            parts.append(QString(line.label).append(' ').append(line.value));
        }

        const QString text = parts.join(" · ");

        if(text == previous && index == last + 1)
        {
            last = index;
            continue;
        }

        flush();

        previous = text;
        first    = index;
        last     = index;
    }

    flush();
}

void collect(const Message& message,Parents& parents,std::vector<Line>& lines)
{
    const Reflection* reflection = message.GetReflection();
    const Descriptor* descriptor = message.GetDescriptor();

    for(int i = 0; i < descriptor->field_count(); ++i)
    {
        const FieldDescriptor* field = descriptor->field(i);

        if(ui(field).widget() == legion::ui::HIDDEN || field->is_map())
        {
            continue;
        }

        if(field->is_repeated())
        {
            if(reflection->FieldSize(message,field) == 0)
            {
                continue;
            }

            if(field->cpp_type() == FieldDescriptor::CPPTYPE_MESSAGE)
            {
                collectRepeated(message,field,parents,lines);
                continue;
            }

            QStringList values;

            for(int index = 0; index < reflection->FieldSize(message,field); ++index)
            {
                values.append(value(message,field,parents,index));
            }

            lines.push_back({ label(parents,field), values.join(", ") });
            continue;
        }

        if(field->has_presence() && !reflection->HasField(message,field))
        {
            continue;
        }

        if(field->cpp_type() == FieldDescriptor::CPPTYPE_MESSAGE)
        {
            std::vector<Line> nested;

            parents.push_back(field);
            collect(reflection->GetMessage(message,field),parents,nested);
            parents.pop_back();

            /*
             * Many values of one setting (the points of the fan curve): one line
             */
            if(nested.size() > 4)
            {
                QStringList parts;

                for(const Line& line : nested)
                {
                    parts.append(QString(line.label).append(' ').append(line.value));
                }

                lines.push_back({ label(parents,field), parts.join(" · ") });
            }
            else
            {
                lines.insert(lines.end(),nested.begin(),nested.end());
            }
            continue;
        }

        lines.push_back({ label(parents,field), value(message,field,parents) });
    }
}

}

QStringList describe(const Message &message)
{
    Parents           parents;
    std::vector<Line> lines;

    collect(message,parents,lines);

    QStringList result;

    for(const Line& line : lines)
    {
        result.append(QString(line.label).append(": ").append(line.value));
    }

    return result;
}

}
