// SPDX-License-Identifier: GPL-2.0
/*
 * The data of the daemon as JSON (Data.Get / Data.Set: the protobuf message of a data type, the field names of the
 * .proto files): a value by its path, a change built from assignments path=value
 */
use serde_json::{Map, Value};

use crate::dbus::Error;

/*
 * A value by its path: fields separated by dots, an element of a list by its index ("presets.1.effect" or
 * "presets[1].effect"), a key of a map the same as a field ("cpu_ltp_limit.mode_descriptor_map.255.max_value")
 */
pub fn get<'a>(value: &'a Value, path: &str) -> Option<&'a Value> {
    segments(path).iter().try_fold(value, |current, segment| match current {
        Value::Object(map) => map.get(segment.as_str()),
        Value::Array(list) => segment.parse::<usize>().ok().and_then(|index| list.get(index)),
        _ => None,
    })
}

/*
 * Order of the bytes of the colors of a data type
 */
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum ColorOrder {
    /// 0xRRGGBB (e.g. zone1_color of KEYBOARD_FOUR_ZONE)
    Rgb,
    /// 0x00BBGGRR, the colors of OpenRGB (the per-key keyboard of RGB_CONTROLLER)
    Bgr,
}

impl ColorOrder {
    pub fn of(data_type: &str) -> Self {
        if data_type == "RGB_CONTROLLER" { ColorOrder::Bgr } else { ColorOrder::Rgb }
    }
}

/*
 * A color #RRGGBB as the number of the colors of the messages in their order
 */
fn color(text: &str, order: ColorOrder) -> Option<Value> {
    let hex = text.strip_prefix('#')?;

    if hex.len() != 6 || !hex.chars().all(|c| c.is_ascii_hexdigit()) {
        return None;
    }

    let rgb = u32::from_str_radix(hex, 16).ok()?;

    Some(Value::from(match order {
        ColorOrder::Rgb => rgb,
        ColorOrder::Bgr => ((rgb & 0xFF) << 16) | (rgb & 0xFF00) | (rgb >> 16),
    }))
}

/*
 * The change of assignments path=value: only the given fields (the daemon keeps the others). A value is JSON when it
 * parses as JSON (80, true, "text", POWER_PROFILE_CUSTOM is not JSON: a text), a color #RRGGBB its number in the order
 * of the data type, otherwise a text ("#ff0000" in quotes stays a text). An index makes a list
 * ("presets.1.effect=EFFECT_WAVE": [{}, {"effect": ...}]), its elements before it are empty (no change for the data
 * which merge a list by the position, e.g. the presets of KEYBOARD_FOUR_ZONE)
 */
pub fn change(assignments: &[String], colors: ColorOrder) -> Result<Value, Error> {
    let mut root = Value::Object(Map::new());

    for assignment in assignments {
        let (path, text) = assignment.split_once('=')
            .ok_or_else(|| Error(format!("'{assignment}' is not path=value")))?;

        let value = serde_json::from_str::<Value>(text)
            .unwrap_or_else(|_| color(text, colors).unwrap_or_else(|| Value::String(text.to_string())));
        let parts = segments(path);

        if parts.is_empty() || parts.iter().any(String::is_empty) {
            return Err(Error(format!("'{path}' is not a path of a field")));
        }

        insert(&mut root, &parts, value).map_err(|conflict| Error(format!("'{path}': {conflict} is set twice")))?;
    }

    Ok(root)
}

/*
 * The value at the path in the target (a new field or list element), Err(segment) when it is there already or the
 * target is another kind of value
 */
fn insert(target: &mut Value, parts: &[String], value: Value) -> Result<(), String> {
    let (first, rest) = parts.split_first().expect("a path has a field");

    if let Ok(index) = first.parse::<usize>() {
        if target.is_null() {
            *target = Value::Array(Vec::new());
        }

        let Value::Array(list) = target else {
            return Err(first.clone());
        };

        while list.len() <= index {
            list.push(Value::Object(Map::new()));
        }

        let element = &mut list[index];

        if rest.is_empty() {
            if element.as_object().is_none_or(|map| !map.is_empty()) {
                return Err(first.clone());
            }

            *element = value;
            return Ok(());
        }

        return insert(element, rest, value);
    }

    if target.is_null() {
        *target = Value::Object(Map::new());
    }

    let Value::Object(map) = target else {
        return Err(first.clone());
    };

    if rest.is_empty() {
        return match map.insert(first.clone(), value) {
            Some(_) => Err(first.clone()),
            None => Ok(()),
        };
    }

    insert(map.entry(first.clone()).or_insert(Value::Null), rest, value)
}

fn segments(path: &str) -> Vec<String> {
    if path.is_empty() {
        return Vec::new();
    }

    path.replace('[', ".").replace(']', "").split('.').map(str::to_string).collect()
}

/*
 * For the output: a text without quotes (scripts), other values as JSON (objects and lists indented)
 */
pub fn display(value: &Value) -> String {
    match value {
        Value::String(text) => text.clone(),
        Value::Object(_) | Value::Array(_) => serde_json::to_string_pretty(value).unwrap_or_default(),
        other => other.to_string(),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn change_rgb(assignments: &[String]) -> Result<Value, Error> {
        change(assignments, ColorOrder::Rgb)
    }

    #[test]
    fn get_by_path() {
        let value: Value = serde_json::from_str(r#"{"a":{"b":[{"c":1},{"c":2}],"m":{"255":{"x":"y"}}}}"#).unwrap();

        assert_eq!(get(&value, "a.b.1.c"), Some(&Value::from(2)));
        assert_eq!(get(&value, "a.b[0].c"), Some(&Value::from(1)));
        assert_eq!(get(&value, "a.m.255.x"), Some(&Value::from("y")));
        assert_eq!(get(&value, "a.missing"), None);
    }

    #[test]
    fn change_of_assignments() {
        let value = change_rgb(&["cpu_ltp_limit.current_value=80".to_string(), "cpu_stp_limit.current_value=100".to_string(),
                             "current_value=POWER_PROFILE_QUIET".to_string(), "flag=true".to_string()]).unwrap();

        assert_eq!(value.to_string(),
                   r#"{"cpu_ltp_limit":{"current_value":80},"cpu_stp_limit":{"current_value":100},"current_value":"POWER_PROFILE_QUIET","flag":true}"#);
        assert!(change_rgb(&["a=1".to_string(), "a=2".to_string()]).is_err());
        assert!(change_rgb(&["a.b=1".to_string(), "a=2".to_string()]).is_err());
        assert!(change_rgb(&["novalue".to_string()]).is_err());
    }

    #[test]
    fn change_of_colors() {
        let value = change_rgb(&["presets.0.zone1_color=#FF8000".to_string(), "presets.0.zone2_color=#00ff00".to_string(),
                             "quoted=\"#ff0000\"".to_string(), "short=#fff".to_string(), "other=#gg0000".to_string()]).unwrap();

        assert_eq!(value.to_string(),
                   r##"{"presets":[{"zone1_color":16744448,"zone2_color":65280}],"quoted":"#ff0000","short":"#fff","other":"#gg0000"}"##);
    }

    #[test]
    fn colors_of_the_per_key_keyboard() {
        let value = change(&["colors.0=#ff8000".to_string()], ColorOrder::of("RGB_CONTROLLER")).unwrap();

        assert_eq!(value.to_string(), r#"{"colors":[33023]}"#);
        assert_eq!(ColorOrder::of("KEYBOARD_FOUR_ZONE"), ColorOrder::Rgb);
    }

    #[test]
    fn change_of_list_elements() {
        let value = change_rgb(&["presets.1.effect=EFFECT_WAVE".to_string(), "presets[1].speed=3".to_string(),
                             "active_preset=2".to_string()]).unwrap();

        assert_eq!(value.to_string(), r#"{"presets":[{},{"effect":"EFFECT_WAVE","speed":3}],"active_preset":2}"#);
        assert!(change_rgb(&["presets.0=1".to_string(), "presets.0=2".to_string()]).is_err());
        assert!(change_rgb(&["a=1".to_string(), "a.0.b=2".to_string()]).is_err());
    }
}
