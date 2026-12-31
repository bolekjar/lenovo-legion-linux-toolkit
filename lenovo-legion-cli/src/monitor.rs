// SPDX-License-Identifier: GPL-2.0
/*
 * lenovo-legion-cli monitor: the signals of the daemon until the process is stopped.
 *
 * Two formats:
 *  - for a person (a terminal): the time, a kind and a text: changed (the data types, the Changed signals coming
 *    together are one line), notify (a desktop notification, its buttons in brackets), mode (the power profile),
 *    profile, property (the properties with their own signal, PowerProfile and ActiveProfile, are not repeated),
 *  - for scripts (--tsv, or the output is not a terminal): one line per signal by its D-Bus name, the fields separated
 *    by tabulators (the format of the older releases), the time as the first field only with --timestamps.
 */
use std::collections::HashMap;
use std::io::IsTerminal;
use std::sync::mpsc;
use std::time::{Duration, SystemTime, UNIX_EPOCH};

use zbus::zvariant::OwnedValue;

use crate::dbus::{Daemon, Error, PATH};

/*
 * The Changed signals of one change come in a row (e.g. a power mode: POWER_PROFILE, CPU_POWER, …), the ones within
 * BATCH after the first are one line
 */
const BATCH: Duration = Duration::from_millis(50);

/*
 * The properties told by their own signal (PowerProfileChanged, ActiveProfileChanged): not repeated for a person
 */
const OWN_SIGNAL: [&str; 2] = ["PowerProfile", "ActiveProfile"];

/*
 * The data types for a person, the others by their name in lower case
 */
const DATA_TYPES: &[(&str, &str)] = &[
    ("POWER_PROFILE", "power profile"), ("CPU_POWER", "CPU power"), ("GPU_POWER", "GPU power"), ("FAN_CURVE", "fan curve"),
    ("FAN_OPTION", "fan options"), ("CPU_OPTIONS", "CPU options"), ("CPU_PSTATE", "CPU P-State"), ("CPU_AMD_PSTATE", "AMD P-State"),
    ("CPU_FREQUENCY", "CPU frequency"), ("CPU_TOPOLOGY", "CPU topology"), ("CPU_SMT", "SMT"), ("CPU_UNCORE", "uncore"),
    ("CPU_TCC", "TCC offset"), ("CPU_INTEL_MSR", "CPU voltage"), ("CPU_INFO", "CPU information"), ("GPU_CONFIG", "GPU mode"),
    ("NVIDIA_NWML", "NVIDIA GPU"), ("IGPU_FREQUENCY", "iGPU frequency"), ("GPU_RUNTIME_PM", "GPU runtime PM"),
    ("OTHER_GPU_SWITCH", "GPU switch"), ("PCIE_ASPM", "PCIe ASPM"), ("OTHER", "device"), ("BATTERY", "battery"),
    ("KEYBOARD_FOUR_ZONE", "4-zone keyboard"), ("RGB_CONTROLLER", "RGB keyboard"), ("HW_MONITORING", "HW monitor"),
    ("POWER_STATISTICS", "power statistics"), ("MACHINE_INFORMATION", "machine information"), ("DAEMON_SETTINGS", "daemon settings"),
    ("MODULES", "modules"), ("PROFILES", "profiles"), ("AUTOMATION", "automatic switching"),
];

/*
 * A signal of the daemon
 */
enum Signal {
    Changed(String),
    Event { category: String, kind: String, title: String, text: String },
    EventAction { category: String, kind: String, title: String, text: String, actions: Vec<String> },
    PowerProfile(String),
    ActiveProfile(String),
    ProfileLoaded { name: String, reason: String, skipped: Vec<String> },
    Property { name: String, value: String },
    Other { member: String, value: String },
}

pub fn monitor(daemon: &Daemon, tsv: bool, timestamps: bool) -> Result<(), Error> {
    let rule = zbus::MatchRule::builder()
        .msg_type(zbus::message::Type::Signal)
        .path(PATH)?
        .build();
    let messages = zbus::blocking::MessageIterator::for_match_rule(rule, &daemon.connection, None)?;
    let person = !tsv && std::io::stdout().is_terminal();

    /*
     * Read by a thread: the batch of the Changed signals ends also when nothing more comes
     */
    let (sender, receiver) = mpsc::channel::<Result<(String, Vec<Signal>), String>>();

    std::thread::spawn(move || {
        for message in messages {
            let result = message.map_err(|error| error.to_string()).map(|message| {
                let member = message.header().member().map(|member| member.to_string()).unwrap_or_default();

                (member.clone(), parse(&member, &message))
            });

            if sender.send(result).is_err() {
                break;
            }
        }
    });

    let mut batch: Vec<String> = Vec::new();
    let mut batch_time = String::new();

    loop {
        let received = if batch.is_empty() { receiver.recv().map_err(|_| ()) } else { receiver.recv_timeout(BATCH).map_err(|_| ()) };

        match received {
            Err(()) if !batch.is_empty() => print_data(&batch_time, &std::mem::take(&mut batch)),
            Err(()) => return Ok(()),     // the connection ended
            Ok(Err(error)) => return Err(Error(error)),
            Ok(Ok((member, signals))) => {
                if signals.is_empty() {
                    eprintln!("Signal {member}: unexpected arguments");
                }

                for signal in signals {
                    if !person {
                        print_tsv(&signal, timestamps);
                        continue;
                    }

                    if let Signal::Changed(data_type) = &signal {
                        if batch.is_empty() {
                            batch_time = now();
                        }

                        batch.push(data_type.clone());
                        continue;
                    }

                    if !batch.is_empty() {
                        print_data(&batch_time, &std::mem::take(&mut batch));
                    }

                    print_person(&signal);
                }
            }
        }
    }
}

/*
 * The signals of a message (PropertiesChanged: one per property), empty for unexpected arguments
 */
fn parse(member: &str, message: &zbus::Message) -> Vec<Signal> {
    let body = message.body();

    let signals = match member {
        "Changed" => body.deserialize::<String>().map(|data_type| vec![Signal::Changed(data_type)]),
        "Event" => body.deserialize::<(String, String, String, String)>()
            .map(|(category, kind, title, text)| vec![Signal::Event { category, kind, title, text }]),
        // The buttons: the pairs action, label
        "EventAction" => body.deserialize::<(String, String, String, String, Vec<String>)>()
            .map(|(category, kind, title, text, actions)| vec![Signal::EventAction { category, kind, title, text, actions }]),
        "Notify" => Ok(vec![]),   // the same as Event (older clients)
        "PowerProfileChanged" => body.deserialize::<String>().map(|name| vec![Signal::PowerProfile(name)]),
        "ActiveProfileChanged" => body.deserialize::<String>().map(|name| vec![Signal::ActiveProfile(name)]),
        "ProfileLoaded" => body.deserialize::<(String, String, Vec<String>)>()
            .map(|(name, reason, skipped)| vec![Signal::ProfileLoaded { name, reason, skipped }]),
        "PropertiesChanged" => body.deserialize::<(String, HashMap<String, OwnedValue>, Vec<String>)>()
            .map(|(_, changed, _)| {
                let mut properties: Vec<_> = changed.iter().map(|(name, value)| Signal::Property { name: name.clone(), value: property(value) }).collect();

                properties.sort_by(|a, b| name_of(a).cmp(name_of(b)));
                properties
            }),
        _ => body.deserialize::<String>().map(|value| vec![Signal::Other { member: member.to_string(), value }]),
    };

    signals.unwrap_or_default()
}

fn name_of(signal: &Signal) -> &str {
    match signal {
        Signal::Property { name, .. } => name,
        _ => "",
    }
}

/*
 * The format of the older releases (one line per signal, tabulators), the time first with --timestamps
 */
fn print_tsv(signal: &Signal, timestamps: bool) {
    let line = match signal {
        Signal::Changed(data_type) => format!("Changed\t{data_type}"),
        Signal::Event { category, kind, title, text } => format!("Event\t{category}\t{kind}\t{title}\t{text}"),
        Signal::EventAction { category, kind, title, text, actions } => format!("EventAction\t{category}\t{kind}\t{title}\t{text}\t{}", actions.join("; ")),
        Signal::PowerProfile(name) => format!("PowerProfileChanged\t{name}"),
        Signal::ActiveProfile(name) => format!("ActiveProfileChanged\t{name}"),
        Signal::ProfileLoaded { name, reason, skipped } => format!("ProfileLoaded\t{name}\t{reason}\t{}", skipped.join("; ")),
        Signal::Property { name, value } => format!("PropertiesChanged\t{name}\t{value}"),
        Signal::Other { member, value } => format!("{member}\t{value}"),
    };

    if timestamps {
        println!("{}\t{line}", now());
    } else {
        println!("{line}");
    }
}

fn print_person(signal: &Signal) {
    let (kind, text) = match signal {
        Signal::Changed(data_type) => ("changed", data_type_label(data_type)),
        Signal::Event { category, kind, title, text } => ("notify", format!("{title}: {text}  ({category}, {kind})")),
        Signal::EventAction { category, kind, title, text, actions } => {
            let labels: Vec<_> = actions.chunks(2).filter_map(|pair| pair.get(1)).map(String::as_str).collect();

            ("notify", format!("{title}: {text}  [{}]  ({category}, {kind})", labels.join(" | ")))
        }
        Signal::PowerProfile(name) => ("mode", name.clone()),
        Signal::ActiveProfile(name) => ("profile", format!("active profile -> {}", if name.is_empty() { "none" } else { name })),
        Signal::ProfileLoaded { name, reason, skipped } => ("profile", if skipped.is_empty() {
            format!("loaded {name} ({reason})")
        } else {
            format!("loaded {name} ({reason}), not applied: {}", skipped.join("; "))
        }),
        Signal::Property { name, .. } if OWN_SIGNAL.contains(&name.as_str()) => return,
        Signal::Property { name, value } => ("property", format!("{name} = {value}")),
        Signal::Other { member, value } => ("other", format!("{member} {value}")),
    };

    println!("{}  {kind:<8} {text}", now());
}

fn print_data(time: &str, data_types: &[String]) {
    let mut labels: Vec<String> = Vec::new();

    for data_type in data_types {
        let label = data_type_label(data_type);

        if !labels.contains(&label) {
            labels.push(label);
        }
    }

    println!("{time}  {:<8} {}", "changed", labels.join(", "));
}

fn data_type_label(data_type: &str) -> String {
    DATA_TYPES.iter().find(|(name, _)| *name == data_type).map(|(_, label)| label.to_string())
        .unwrap_or_else(|| data_type.to_lowercase().replace('_', " "))
}

/*
 * A value of a property for a line: a text, a truth value, a list of texts
 */
pub fn property(value: &OwnedValue) -> String {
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

/*
 * The local time HH:MM:SS.mmm (localtime_r of the C library, which the standard library links anyway: no dependency
 * for the time zone)
 */
fn now() -> String {
    #[repr(C)]
    struct Tm {
        sec: i32,
        min: i32,
        hour: i32,
        mday: i32,
        mon: i32,
        year: i32,
        wday: i32,
        yday: i32,
        isdst: i32,
        gmtoff: i64,
        zone: *const std::ffi::c_char,
    }

    unsafe extern "C" {
        fn localtime_r(time: *const i64, result: *mut Tm) -> *mut Tm;
    }

    let since = SystemTime::now().duration_since(UNIX_EPOCH).unwrap_or_default();
    let seconds = since.as_secs() as i64;
    let mut tm = Tm { sec: 0, min: 0, hour: 0, mday: 0, mon: 0, year: 0, wday: 0, yday: 0, isdst: 0, gmtoff: 0, zone: std::ptr::null() };

    // SAFETY: valid pointers to a time and to a struct tm of the C library (the layout of glibc and musl on 64 bits)
    if unsafe { localtime_r(&seconds, &mut tm) }.is_null() {
        let day = seconds % 86400;

        return format!("{:02}:{:02}:{:02}.{:03}", day / 3600, day / 60 % 60, day % 60, since.subsec_millis());
    }

    format!("{:02}:{:02}:{:02}.{:03}", tm.hour, tm.min, tm.sec, since.subsec_millis())
}
