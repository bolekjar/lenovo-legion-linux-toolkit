// SPDX-License-Identifier: GPL-2.0
/*
 * Command line of lenovo-legion-cli: a client of the D-Bus interface of the daemon
 */
use clap::{Parser, Subcommand};

#[derive(Parser)]
#[command(version = env!("LEGION_VERSION"), about = "Lenovo Legion Linux Toolkit on the command line: a client of the daemon (D-Bus)",
          long_about = "Lenovo Legion Linux Toolkit on the command line. Every value goes through the daemon (its checks, the active \
profile, the application shows the change): reading is allowed to everybody, a change to root and the members of the group legion.\n\n\
The data types are the ones of the application (lenovo-legion-cli types), their fields the fields of the .proto files of the \
project, e.g. lenovo-legion-cli get CPU_POWER cpu_ltp_limit.current_value")]
pub struct Cli {
    #[command(subcommand)]
    pub command: Command,
}

#[derive(Subcommand)]
pub enum Command {
    /// The power profile, the active profile and the power source
    Status,

    /// The power profile (quiet, balanced, performance, extreme, custom)
    PowerProfile {
        #[command(subcommand)]
        action: Option<PowerProfileAction>,
    },

    /// The saved profiles of the settings
    Profile {
        #[command(subcommand)]
        action: ProfileAction,
    },

    /// The data types of the daemon (for get / set)
    Types,

    /// The data of a type as JSON, or one value by its path
    #[command(after_help = "Examples:\n  lenovo-legion-cli get CPU_POWER\n  lenovo-legion-cli get CPU_POWER cpu_ltp_limit.current_value\n  \
lenovo-legion-cli get CPU_POWER cpu_ltp_limit.mode_descriptor_map.255.max_value\n  lenovo-legion-cli get KEYBOARD_FOUR_ZONE presets.1.effect\n\n\
With a request (the data types HW_MONITORING, NVIDIA_NWML, RGB_CONTROLLER):\n  \
lenovo-legion-cli get HW_MONITORING history --request '{\"history\":true}'                 the history of the charts\n  \
lenovo-legion-cli get NVIDIA_NWML power_history --request '{\"power_history\":true}'     the history of the GPU power\n  \
lenovo-legion-cli get RGB_CONTROLLER --request '{\"request_flags\":4095}'               also the state of every LED")]
    Get {
        /// Data type, e.g. CPU_POWER (lenovo-legion-cli types)
        data_type: String,

        /// Path of a value: fields separated by dots, a list element by its index (presets.1.effect)
        path: Option<String>,

        /// The request of the data type as JSON (its request message), e.g. '{"history":true}'
        #[arg(long)]
        request: Option<String>,
    },

    /// Change only the given fields of a data type (the daemon checks them as a change in the application)
    #[command(after_help = "Examples:\n  lenovo-legion-cli set CPU_POWER cpu_ltp_limit.current_value=80 cpu_stp_limit.current_value=100\n  \
lenovo-legion-cli set FAN_OPTION full_speed.current_value=true\n  lenovo-legion-cli set POWER_PROFILE current_value=POWER_PROFILE_QUIET\n  \
lenovo-legion-cli set KEYBOARD_FOUR_ZONE active_preset=2\n  \
lenovo-legion-cli set KEYBOARD_FOUR_ZONE presets.1.effect=EFFECT_WAVE presets.1.speed=3    preset 2 (index 1)\n  \
lenovo-legion-cli set KEYBOARD_FOUR_ZONE presets.1.zone1_color=#ff8000    a color #RRGGBB\n  \
lenovo-legion-cli set KEYBOARD_FOUR_ZONE --json '{\"active_preset\":2}'\n\n\
A value is JSON when it parses as JSON (80, true, \"text\"), a color #RRGGBB its number, otherwise a text (an enum value \
by its name). Values out of the \
range or not supported now are skipped by the daemon and reported.")]
    Set {
        /// Data type, e.g. CPU_POWER (lenovo-legion-cli types)
        data_type: String,

        /// Changes path=value (the same paths as get)
        #[arg(required_unless_present = "json", conflicts_with = "json")]
        changes: Vec<String>,

        /// The change as JSON (only the fields to change), e.g. for the elements of a list
        #[arg(long)]
        json: Option<String>,
    },

    /// Print the events of the daemon until Ctrl+C
    #[command(long_about = "Print the events of the daemon until Ctrl+C.\n\n\
In a terminal for a person: the time, the kind and a text; the data types changed together are one line. Otherwise \
(a pipe, a file, --tsv) for scripts: one line per signal, the fields separated by tabulators.",
              after_help = "For a person:\n  data      the data of the types changed (any client, the keys, the firmware, a profile)\n  \
event     what the desktop notifications show (keys, firmware)\n  action    the same with the buttons of the notification\n  \
power     the power profile\n  profile   the active profile, a profile loaded (why, the settings not applied)\n  \
property  another property of the daemon (OnBattery, LowWattageAdapter, Profiles, …)\n\n\
For scripts (--tsv), the lines:\n  Event <category> <kind> <title> <text>   what the desktop notifications show (keys, firmware)\n  \
EventAction <category> <kind> <title> <text> <action; label; …>   the same with the buttons\n  \
PowerProfileChanged <profile>\n  ActiveProfileChanged <profile>\n  ProfileLoaded <profile> <reason> <skipped settings>\n  \
Changed <data type>                       the data of the type changed (any client, the keys, a profile)\n  \
PropertiesChanged <property> <value>\nWith --timestamps the local time HH:MM:SS.mmm is the first field.")]
    Monitor {
        /// One line per signal, the fields separated by tabulators (the default when the output is not a terminal)
        #[arg(long)]
        tsv: bool,

        /// The local time as the first field of the lines for scripts
        #[arg(long)]
        timestamps: bool,
    },
}

#[derive(Subcommand)]
pub enum PowerProfileAction {
    /// The current power profile (the default)
    Get,

    /// The power profiles of this notebook
    List,

    /// Set the power profile (performance, extreme and custom need the charger)
    Set {
        /// quiet, balanced, performance, extreme or custom
        name: String,
    },
}

#[derive(Subcommand)]
pub enum ProfileAction {
    /// The saved profiles
    List,

    /// The active profile (loaded or saved last, while its settings are still set), empty without one
    Active,

    /// Load a saved profile
    Load {
        name: String,
    },

    /// Save the current settings as a profile
    Save {
        name: String,

        /// Description of the profile
        #[arg(short, long, default_value = "")]
        description: String,
    },

    /// Delete a saved profile (also from the rules of the automatic switching)
    Delete {
        name: String,
    },
}
