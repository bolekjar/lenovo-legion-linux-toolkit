// SPDX-License-Identifier: GPL-2.0
/*
 * lenovo-legion-cli: Lenovo Legion Linux Toolkit on the command line, a client of the D-Bus interface of the daemon
 * (dbus.rs). Errors (the text of the daemon) go to stderr with the exit code 1.
 */
mod args;
mod dbus;
mod json;

use std::collections::HashMap;

use args::{Cli, Command, PowerProfileAction, ProfileAction};
use clap::Parser;
use dbus::{Daemon, Error, PATH};
use serde_json::Value;
use zbus::zvariant::OwnedValue;

fn main() -> std::process::ExitCode {
    match run(Cli::parse()) {
        Ok(()) => std::process::ExitCode::SUCCESS,
        Err(error) => {
            eprintln!("Error: {error}");
            std::process::ExitCode::FAILURE
        }
    }
}

fn run(cli: Cli) -> Result<(), Error> {
    let daemon = Daemon::connect()?;

    match cli.command {
        Command::Status => status(&daemon),
        Command::PowerProfile { action } => power_profile(&daemon, action.unwrap_or(PowerProfileAction::Get)),
        Command::Profile { action } => profile(&daemon, action),
        Command::Types => {
            daemon.data()?.data_types()?.iter().for_each(|data_type| println!("{data_type}"));
            Ok(())
        }
        Command::Get { data_type, path, request } => get(&daemon, &data_type, path.as_deref(), request.as_deref()),
        Command::Set { data_type, changes, json } => set(&daemon, &data_type, &changes, json.as_deref()),
        Command::Monitor => monitor(&daemon),
    }
}

fn status(daemon: &Daemon) -> Result<(), Error> {
    let power = daemon.power()?;
    let active = daemon.profiles()?.active_profile()?;

    let source = match (power.on_battery()?, power.low_wattage_adapter()?) {
        (true, _) => "battery",
        (false, true) => "AC (low wattage power adapter)",
        (false, false) => "AC",
    };

    println!("Power profile:  {}", power.power_profile()?);
    println!("Active profile: {}", if active.is_empty() { "-" } else { &active });
    println!("Power source:   {source}");

    Ok(())
}

fn power_profile(daemon: &Daemon, action: PowerProfileAction) -> Result<(), Error> {
    let power = daemon.power()?;

    match action {
        PowerProfileAction::Get => println!("{}", power.power_profile()?),
        PowerProfileAction::List => power.supported_power_profiles()?.iter().for_each(|name| println!("{name}")),
        PowerProfileAction::Set { name } => power.set_power_profile(&name.to_lowercase())?,
    }

    Ok(())
}

fn profile(daemon: &Daemon, action: ProfileAction) -> Result<(), Error> {
    let profiles = daemon.profiles()?;

    match action {
        ProfileAction::List => profiles.profiles()?.iter().for_each(|name| println!("{name}")),
        ProfileAction::Active => {
            let active = profiles.active_profile()?;

            if !active.is_empty() {
                println!("{active}");
            }
        }
        ProfileAction::Load { name } => profiles.load(&name)?,
        ProfileAction::Save { name, description } => profiles.save(&name, &description)?,
        ProfileAction::Delete { name } => profiles.delete(&name)?,
    }

    Ok(())
}

/*
 * A data type as the daemon names it (CPU_POWER), also written in lower case
 */
fn data_type_name(data_type: &str) -> String {
    data_type.to_uppercase().replace('-', "_")
}

fn get(daemon: &Daemon, data_type: &str, path: Option<&str>, request: Option<&str>) -> Result<(), Error> {
    let data_type = data_type_name(data_type);
    let data = daemon.data()?;
    let text = match request {
        Some(request) => data.get_with(&data_type, request)?,
        None => data.get(&data_type)?,
    };
    let value: Value = serde_json::from_str(&text)?;

    match path {
        None => println!("{}", json::display(&value)),
        Some(path) => {
            let found = json::get(&value, path).ok_or_else(|| {
                let fields = value.as_object().map(|map| map.keys().cloned().collect::<Vec<_>>().join(", ")).unwrap_or_default();

                Error(format!("{data_type} has no value {path} (now; fields: {fields})"))
            })?;

            println!("{}", json::display(found));
        }
    }

    Ok(())
}

fn set(daemon: &Daemon, data_type: &str, changes: &[String], json_text: Option<&str>) -> Result<(), Error> {
    let change = match json_text {
        Some(text) => serde_json::from_str::<Value>(text)?,
        None => json::change(changes, json::ColorOrder::of(&data_type_name(data_type)))?,
    };

    if !change.is_object() {
        return Err(Error("the change must be a JSON object (the fields to change)".to_string()));
    }

    daemon.data()?.set(&data_type_name(data_type), &change.to_string())?;

    Ok(())
}

/*
 * The signals of the daemon (all its interfaces and the changes of its properties) until the process is stopped
 */
fn monitor(daemon: &Daemon) -> Result<(), Error> {
    let rule = zbus::MatchRule::builder()
        .msg_type(zbus::message::Type::Signal)
        .path(PATH)?
        .build();

    for message in zbus::blocking::MessageIterator::for_match_rule(rule, &daemon.connection, None)? {
        let message = message?;
        let header = message.header();
        let member = header.member().map(|member| member.to_string()).unwrap_or_default();
        let body = message.body();

        let line = match member.as_str() {
            "Event" => body.deserialize::<(String, String, String, String)>()
                .map(|(category, kind, title, text)| format!("Event\t{category}\t{kind}\t{title}\t{text}")),
            // The buttons: the pairs action, label
            "EventAction" => body.deserialize::<(String, String, String, String, Vec<String>)>()
                .map(|(category, kind, title, text, actions)| format!("EventAction\t{category}\t{kind}\t{title}\t{text}\t{}", actions.join("; "))),
            "Notify" => continue,   // the same as Event (older clients)
            "ProfileLoaded" => body.deserialize::<(String, String, Vec<String>)>()
                .map(|(name, reason, skipped)| format!("ProfileLoaded\t{name}\t{reason}\t{}", skipped.join("; "))),
            "PropertiesChanged" => body.deserialize::<(String, HashMap<String, OwnedValue>, Vec<String>)>()
                .map(|(_, changed, _)| {
                    let mut properties: Vec<_> = changed.iter().map(|(name, value)| format!("PropertiesChanged\t{name}\t{}", property(value))).collect();

                    properties.sort();
                    properties.join("\n")
                }),
            _ => body.deserialize::<String>().map(|value| format!("{member}\t{value}")),
        };

        match line {
            Ok(line) if !line.is_empty() => println!("{line}"),
            Ok(_) => {}
            Err(error) => eprintln!("Signal {member}: {error}"),
        }
    }

    Ok(())
}

/*
 * A value of a property for a line: a text, a truth value, a list of texts
 */
fn property(value: &OwnedValue) -> String {
    if let Ok(text) = <&str>::try_from(value) {
        return text.to_string();
    }

    if let Ok(flag) = bool::try_from(value) {
        return flag.to_string();
    }

    if let Ok(list) = value.try_clone().map_err(|_| ()).and_then(|value| <Vec<String>>::try_from(value).map_err(|_| ())) {
        return list.join(", ");
    }

    format!("{value:?}")
}
