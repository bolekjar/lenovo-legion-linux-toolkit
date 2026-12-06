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
 * The change of assignments path=value: only the given fields (the daemon keeps the others). A value is JSON when it
 * parses as JSON (80, true, "text", POWER_PROFILE_CUSTOM is not JSON: a text), otherwise a text; a list is replaced
 * as a whole (--json for its elements)
 */
pub fn change(assignments: &[String]) -> Result<Value, Error> {
    let mut root = Map::new();

    for assignment in assignments {
        let (path, text) = assignment.split_once('=')
            .ok_or_else(|| Error(format!("'{assignment}' is not path=value")))?;

        let value = serde_json::from_str::<Value>(text).unwrap_or_else(|_| Value::String(text.to_string()));
        let parts = segments(path);

        if parts.is_empty() || parts.iter().any(String::is_empty) {
            return Err(Error(format!("'{path}' is not a path of a field")));
        }

        insert(&mut root, &parts, value).map_err(|conflict| Error(format!("'{path}': {conflict} is set twice")))?;
    }

    Ok(Value::Object(root))
}

fn insert(map: &mut Map<String, Value>, parts: &[String], value: Value) -> Result<(), String> {
    let (first, rest) = parts.split_first().expect("a path has a field");

    if rest.is_empty() {
        return match map.insert(first.clone(), value) {
            Some(_) => Err(first.clone()),
            None => Ok(()),
        };
    }

    match map.entry(first.clone()).or_insert_with(|| Value::Object(Map::new())) {
        Value::Object(child) => insert(child, rest, value),
        _ => Err(first.clone()),
    }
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
        let value = change(&["cpu_ltp_limit.current_value=80".to_string(), "cpu_stp_limit.current_value=100".to_string(),
                             "current_value=POWER_PROFILE_QUIET".to_string(), "flag=true".to_string()]).unwrap();

        assert_eq!(value.to_string(),
                   r#"{"cpu_ltp_limit":{"current_value":80},"cpu_stp_limit":{"current_value":100},"current_value":"POWER_PROFILE_QUIET","flag":true}"#);
        assert!(change(&["a=1".to_string(), "a=2".to_string()]).is_err());
        assert!(change(&["a.b=1".to_string(), "a=2".to_string()]).is_err());
        assert!(change(&["novalue".to_string()]).is_err());
    }
}
