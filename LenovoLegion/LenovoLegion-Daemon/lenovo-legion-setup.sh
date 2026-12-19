#!/bin/bash
# Setup of group legion, members of this group are allowed to connect to LenovoLegion-Daemon
#
# Usage: sudo lenovo-legion-setup.sh [user] [-y] [--installing-user]
#
# --installing-user (the packages): the user who installed the package - sudo (SUDO_USER), pkexec (PKEXEC_UID) or the
# only user of the active local graphical session (a software center installs by PackageKit as root: GNOME Software,
# Ubuntu App Center, KDE Discover); nothing asked, without the user only the instruction is printed

GROUP=legion
SYSUSERS_CONF=/usr/lib/sysusers.d/lenovo-legion.conf
ASSUME_YES=0
TARGET_USER=""
INSTALLING_USER=0

for arg in "$@"; do
    case "$arg" in
        -y|--yes) ASSUME_YES=1 ;;
        --installing-user) INSTALLING_USER=1 ;;
        -h|--help)
            echo "Usage: sudo $0 [user] [-y]"
            echo "Adds user (default: user who ran sudo) to group '$GROUP' to allow using LenovoLegion GUI."
            exit 0
            ;;
        *) TARGET_USER="$arg" ;;
    esac
done

if [ "$(id -u)" -ne 0 ]; then
    echo "This script must be run as root: sudo $0 $*" >&2
    exit 1
fi

ask() {
    # ask "question" -> 0 for yes (default), 1 for no
    if [ "$ASSUME_YES" -eq 1 ]; then
        return 0
    fi
    if [ ! -t 0 ]; then
        echo "$1 [Y/n] -> no terminal, use -y to confirm" >&2
        return 1
    fi
    read -r -p "$1 [Y/n] " answer
    case "$answer" in
        ""|[Yy]|[Yy][Ee][Ss]) return 0 ;;
        *) return 1 ;;
    esac
}

# The only user (UID >= 1000) of an active local session on seat0, empty without it or with more users
session_user() {
    command -v loginctl > /dev/null || return 0

    local users="" id name seat class remote active uid

    for id in $(loginctl list-sessions --no-legend 2>/dev/null | awk '{ print $1 }'); do
        name="$(loginctl show-session "$id" --property=Name --value 2>/dev/null)"
        seat="$(loginctl show-session "$id" --property=Seat --value 2>/dev/null)"
        class="$(loginctl show-session "$id" --property=Class --value 2>/dev/null)"
        remote="$(loginctl show-session "$id" --property=Remote --value 2>/dev/null)"
        active="$(loginctl show-session "$id" --property=Active --value 2>/dev/null)"
        uid="$(id -u "$name" 2>/dev/null || echo 0)"

        if [ "$seat" = "seat0" ] && [ "$class" = "user" ] && [ "$remote" = "no" ] && [ "$active" = "yes" ] && [ "$uid" -ge 1000 ]; then
            users="$(printf '%s\n%s' "$users" "$name" | sed '/^$/d' | sort -u)"
        fi
    done

    if [ -n "$users" ] && [ "$(printf '%s\n' "$users" | wc -l)" -eq 1 ]; then
        printf '%s\n' "$users"
    fi
}

# User who installed the package
installing_user() {
    if [ -n "${SUDO_USER:-}" ] && [ "$SUDO_USER" != "root" ]; then
        echo "$SUDO_USER"
    elif [ -n "${PKEXEC_UID:-}" ] && [ "$PKEXEC_UID" != "0" ]; then
        getent passwd "$PKEXEC_UID" | cut -d: -f1
    else
        session_user
    fi
}

# Create group if missing
if ! getent group "$GROUP" > /dev/null; then
    if [ -f "$SYSUSERS_CONF" ] && command -v systemd-sysusers > /dev/null; then
        systemd-sysusers "$SYSUSERS_CONF" || exit 1
    else
        groupadd --system "$GROUP" || exit 1
    fi
    echo "Group '$GROUP' was created."
fi

# Settings and logs of the daemon (written by root, readable by the group legion, nothing for others); the settings
# of the GUI and its log are in the home of every user
mkdir -p /var/lib/lenovo-legion /var/log/lenovo-legion || exit 1
chown root:"$GROUP" /var/lib/lenovo-legion && chmod 2750 /var/lib/lenovo-legion || exit 1
find /var/lib/lenovo-legion /var/log/lenovo-legion -mindepth 1 -type f -exec chgrp "$GROUP" {} + || exit 1
chown root:"$GROUP" /var/log/lenovo-legion && chmod 2750 /var/log/lenovo-legion || exit 1

# Select user
if [ -z "$TARGET_USER" ] && [ "$INSTALLING_USER" -eq 1 ]; then
    TARGET_USER="$(installing_user)"

    if [ -z "$TARGET_USER" ]; then
        echo "Unable to detect the installing user."
        echo "Please run 'sudo $0' to allow your user to use the GUI"
        exit 0
    fi

    ASSUME_YES=1
fi

if [ -z "$TARGET_USER" ]; then
    TARGET_USER="${SUDO_USER:-}"
fi

if [ -z "$TARGET_USER" ] || [ "$TARGET_USER" = "root" ]; then
    if [ ! -t 0 ]; then
        echo "No user given, run: sudo $0 <user>" >&2
        exit 1
    fi
    read -r -p "Which user should be allowed to use LenovoLegion GUI? " TARGET_USER
fi

if ! id "$TARGET_USER" > /dev/null 2>&1; then
    echo "User '$TARGET_USER' does not exist." >&2
    exit 1
fi

# Add user to group
if id -nG "$TARGET_USER" | tr ' ' '\n' | grep -qx "$GROUP"; then
    echo "User '$TARGET_USER' is already member of group '$GROUP'."
    exit 0
fi

if ask "Add user '$TARGET_USER' to group '$GROUP' to allow using LenovoLegion GUI?"; then
    usermod -aG "$GROUP" "$TARGET_USER" || exit 1
    echo "User '$TARGET_USER' was added to group '$GROUP'."
    echo "Please log out and log in again (or reboot) to apply the change."
else
    echo "Skipped. You can run this script again later: sudo $0"
fi
