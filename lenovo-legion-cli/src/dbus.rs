// SPDX-License-Identifier: GPL-2.0
/*
 * Client of the D-Bus interface of the daemon (io.github.bolekjar.LenovoLegion on the system bus, LenovoLegion-Daemon
 * DBus/DBusService.h): the CLI never touches the hardware, every value goes through the daemon (its checks, the active
 * profile, the GUI sees the change). Reading is allowed to everybody, a change to root and the members of the group
 * legion.
 */
use std::fmt;

use zbus::blocking::Connection;
use zbus::proxy;

pub const PATH: &str = "/io/github/bolekjar/LenovoLegion";

#[proxy(interface = "io.github.bolekjar.LenovoLegion.Profiles", default_service = "io.github.bolekjar.LenovoLegion",
        default_path = "/io/github/bolekjar/LenovoLegion")]
pub trait Profiles {
    fn load(&self, name: &str) -> zbus::Result<()>;
    fn save(&self, name: &str, description: &str) -> zbus::Result<()>;
    fn delete(&self, name: &str) -> zbus::Result<()>;

    #[zbus(property)]
    fn active_profile(&self) -> zbus::Result<String>;

    #[zbus(property)]
    fn profiles(&self) -> zbus::Result<Vec<String>>;
}

#[proxy(interface = "io.github.bolekjar.LenovoLegion.Power", default_service = "io.github.bolekjar.LenovoLegion",
        default_path = "/io/github/bolekjar/LenovoLegion")]
pub trait Power {
    fn set_power_profile(&self, name: &str) -> zbus::Result<()>;

    #[zbus(property)]
    fn power_profile(&self) -> zbus::Result<String>;

    #[zbus(property)]
    fn supported_power_profiles(&self) -> zbus::Result<Vec<String>>;

    #[zbus(property)]
    fn on_battery(&self) -> zbus::Result<bool>;

    #[zbus(property)]
    fn low_wattage_adapter(&self) -> zbus::Result<bool>;
}

#[proxy(interface = "io.github.bolekjar.LenovoLegion.Data", default_service = "io.github.bolekjar.LenovoLegion",
        default_path = "/io/github/bolekjar/LenovoLegion")]
pub trait Data {
    fn get(&self, data_type: &str) -> zbus::Result<String>;
    fn get_with(&self, data_type: &str, request: &str) -> zbus::Result<String>;
    fn set(&self, data_type: &str, json: &str) -> zbus::Result<()>;

    #[zbus(property)]
    fn data_types(&self) -> zbus::Result<Vec<String>>;
}

/*
 * An error for the user: the text of the daemon (its error reply), or why the daemon can not be reached
 */
#[derive(Debug)]
pub struct Error(pub String);

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(&self.0)
    }
}

impl std::error::Error for Error {}

impl From<zbus::Error> for Error {
    fn from(error: zbus::Error) -> Self {
        match &error {
            zbus::Error::MethodError(name, message, _) => {
                let name = name.as_str();

                if name == "org.freedesktop.DBus.Error.ServiceUnknown" || name == "org.freedesktop.DBus.Error.NameHasNoOwner" {
                    return Error("the daemon is not running (systemctl status lenovo-legion-daemon)".to_string());
                }

                Error(message.clone().unwrap_or_else(|| name.to_string()))
            }
            zbus::Error::FDO(fdo) => match fdo.as_ref() {
                zbus::fdo::Error::ServiceUnknown(_) | zbus::fdo::Error::NameHasNoOwner(_) =>
                    Error("the daemon is not running (systemctl status lenovo-legion-daemon)".to_string()),
                zbus::fdo::Error::AccessDenied(message) => Error(message.clone()),
                other => Error(other.to_string()),
            },
            _ => Error(error.to_string()),
        }
    }
}

impl From<serde_json::Error> for Error {
    fn from(error: serde_json::Error) -> Self {
        Error(error.to_string())
    }
}

/*
 * The proxies of the daemon, the properties are read when they are asked for (no cache: one command)
 */
pub struct Daemon {
    pub connection: Connection,
}

impl Daemon {
    pub fn connect() -> Result<Self, Error> {
        let connection = Connection::system().map_err(|error| Error(format!("the system bus is not available: {error}")))?;

        Ok(Daemon { connection })
    }

    pub fn profiles(&self) -> Result<ProfilesProxyBlocking<'_>, Error> {
        Ok(ProfilesProxyBlocking::builder(&self.connection).cache_properties(zbus::proxy::CacheProperties::No).build()?)
    }

    pub fn power(&self) -> Result<PowerProxyBlocking<'_>, Error> {
        Ok(PowerProxyBlocking::builder(&self.connection).cache_properties(zbus::proxy::CacheProperties::No).build()?)
    }

    pub fn data(&self) -> Result<DataProxyBlocking<'_>, Error> {
        Ok(DataProxyBlocking::builder(&self.connection).cache_properties(zbus::proxy::CacheProperties::No).build()?)
    }
}
