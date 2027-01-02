#!/bin/bash
# Undo of the changes of the system which stay after Lenovo Legion Linux Toolkit is removed, run by the packages at
# the removal (not at an upgrade) while the daemon and the kernel modules still run:
#  - services: the services the fixes of Power Configuration stopped (its record): the masked ones unmasked (the
#              desktop starts them again when it needs them), the disabled ones stay disabled (told how to enable them:
#              the user chose to stop them),
#  - tuned:    tuned back on its own profiles (the fix of Power Configuration: the profiles of the toolkit which include
#              them without the plugins cpu and acpi): ppd.conf without their prefix (tuned-ppd restarted), the active
#              profile switched back, before the profiles are removed (files),
#  - files:    the files the toolkit wrote (the fixes of Power Configuration: the drop-in of power-profiles-daemon with
#              its CPU drivers blocked, the drop-in of TLP without the power settings of the toolkit, the tuned profiles
#              of the toolkit, the gamemode.ini of the toolkit) removed, what reads them told (the services restarted, the settings of TLP applied again),
#  - firmware: the settings of the firmware which need the daemon set back to their default: the iGPU mode (iGPU only,
#              Auto) to Default, without the daemon the firmware ejects a powered down dGPU, which the NVIDIA driver
#              never finishes. The running daemon brings the dGPU back (the PCI bus scanned again, the runtime power
#              management, the NVIDIA services started again); without it this script does it.
# The fixes of GPU Configuration (the lines of other GPU managers commented out, the Vulkan driver of NVIDIA renamed
# back, nvidia-powerd enabled) repair the system and are kept.
#
# Usage: sudo lenovo-legion-cleanup.sh [--dry-run] [--only=step,...]
#
# Extending: a file the toolkit writes is a line of FILES (with the handler of its kind: removed_<kind> for every file,
# finish_<kind> once after them), a setting of the firmware a line of FIRMWARE (with its after_<name> hook), anything
# else a new step: a function step_<name> and its name in STEPS. An action of the record of the changes is a line of
# CHANGE_ACTIONS (with its handler undo_<handler>).

set -u

# --- Configuration ---------------------------------------------------------------------------------------------------

ROOT="${LEGION_CLEANUP_ROOT:-}"            # prefix of all paths (tests: also without root)
MARKER="Lenovo Legion Linux Toolkit"       # every file of the toolkit has it: a file without it is never removed
DAEMON=lenovo-legion-daemon.service

# The steps in their order
STEPS=(services tuned files firmware)

# The record of the changes of the daemon ("<action> <unit>" per line) and its actions: "action|handler"
CHANGES=/var/lib/lenovo-legion/system-changes
CHANGE_ACTIONS=(
    "masked|unmask"
    "disabled|tell_enable"
    "stopped|tell_start"
)

# The files the toolkit writes: "glob|kind"
FILES=(
    "/etc/systemd/system/*.service.d/90-lenovo-legion.conf|systemd_drop_in"
    "/etc/tlp.d/90-lenovo-legion.conf|tlp"
    "/etc/tuned/profiles/lenovo-legion-*/tuned.conf|tuned_profile"
    "/etc/tuned/lenovo-legion-*/tuned.conf|tuned_profile"
    "/etc/gamemode.ini|gamemode"
)

# tuned: the prefix of the profiles of the toolkit, the files which name them
TUNED_PREFIX=lenovo-legion-
TUNED_PPD_CONF=/etc/tuned/ppd.conf
TUNED_ACTIVE=/etc/tuned/active_profile

# The settings of the firmware set back: "attribute|default|names of the values (from 0)|hook after the change"
FIRMWARE_ATTRIBUTES=/sys/class/legion-firmware-attributes/legion-wmi-gamezone-0/attributes
FIRMWARE=(
    "igpu_mode|0|Default,iGPU only,Auto|dgpu_back"
)

# The dGPU back: the NVIDIA services which hold it (stopped by the daemon while it was released), the waits in seconds
NVIDIA_SERVICES=(nvidia-persistenced.service nvidia-powerd.service)
DGPU_WAIT=15           # the firmware powers the dGPU, the daemon scans the bus 3 s after the notification
RESCAN_DELAY=3         # without the daemon: the PCI bus scanned again after the firmware powered the dGPU

# --- Helpers ---------------------------------------------------------------------------------------------------------

DRY_RUN=0
ONLY=""

say()  { echo "Lenovo Legion cleanup: $*"; }
warn() { echo "Lenovo Legion cleanup: $*" >&2; }

# A command which changes the system (only shown with --dry-run)
run() {
    if [ "$DRY_RUN" -eq 1 ]; then
        echo "  [dry run] $*"
        return 0
    fi

    "$@"
}

# A value written to a file of sysfs (only shown with --dry-run)
write() {
    if [ "$DRY_RUN" -eq 1 ]; then
        echo "  [dry run] echo $2 > $1"
        return 0
    fi

    { echo "$2" > "$1"; } 2>/dev/null
}

# wait_until <seconds> <command...>: true as soon as the command is true
wait_until() {
    local seconds="$1"
    shift

    [ "$DRY_RUN" -eq 1 ] && return 0

    for _ in $(seq "$seconds"); do
        "$@" && return 0
        sleep 1
    done

    "$@"
}

# The name of the value (the index in the comma separated names), the value without it
value_name() {
    local IFS=','
    local names=($2)

    [[ "$1" =~ ^[0-9]+$ ]] || { echo "$1"; return; }

    echo "${names[$1]:-$1}"
}

# --- Step services: the services stopped by the fixes ----------------------------------------------------------------

undo_unmask() {
    run systemctl unmask "$1" && say "unmasked $1"
}

undo_tell_enable() {
    say "kept $1 disabled (enable it again: sudo systemctl enable --now $1)"
}

undo_tell_start() {
    say "kept $1 stopped (start it again: sudo systemctl start $1)"
}

step_services() {
    local action unit entry name handler

    [ -f "$ROOT$CHANGES" ] || return 0

    while read -r action unit; do
        [ -n "$unit" ] && [[ "$action" != \#* ]] || continue

        for entry in "${CHANGE_ACTIONS[@]}"; do
            IFS='|' read -r name handler <<< "$entry"

            if [ "$action" = "$name" ]; then
                "undo_$handler" "$unit"
            fi
        done
    done < "$ROOT$CHANGES"
}

# --- Step tuned: tuned back on its own profiles ----------------------------------------------------------------------

step_tuned() {
    local mapping="^([[:space:]]*[A-Za-z0-9_-]+[[:space:]]*=[[:space:]]*)$TUNED_PREFIX"
    local active

    if [ -f "$ROOT$TUNED_PPD_CONF" ] && grep -Eq "$mapping" "$ROOT$TUNED_PPD_CONF"; then
        run sed -i -E "s/$mapping/\\1/" "$ROOT$TUNED_PPD_CONF" && say "the profiles of tuned used again in $TUNED_PPD_CONF"
        run systemctl try-restart tuned-ppd.service
    fi

    active="$(cat "$ROOT$TUNED_ACTIVE" 2>/dev/null)"

    [[ " $active" == *" $TUNED_PREFIX"* ]] || return 0

    # Without the prefix: running tuned switched, a stopped one starts with them
    if systemctl is-active --quiet tuned.service; then
        run tuned-adm profile ${active//$TUNED_PREFIX/} && say "tuned switched back to ${active//$TUNED_PREFIX/}"
    else
        write "$ROOT$TUNED_ACTIVE" "${active//$TUNED_PREFIX/}" && say "the active profile of tuned set back to ${active//$TUNED_PREFIX/}"
    fi
}

# --- Step files: the files of the toolkit ----------------------------------------------------------------------------

RESTART_UNITS=()

# A drop-in of a service: systemd reads the units again, the service is restarted (when it runs)
removed_systemd_drop_in() {
    local directory

    directory="$(dirname "$1")"
    run rmdir --ignore-fail-on-non-empty "$directory" 2>/dev/null
    RESTART_UNITS+=("$(basename "$directory" .d)")
}

finish_systemd_drop_in() {
    [ "${#RESTART_UNITS[@]}" -gt 0 ] || return 0

    run systemctl daemon-reload || true

    for unit in "${RESTART_UNITS[@]}"; do
        run systemctl try-restart "$unit" && say "restarted $unit (when running)"
    done
}

# A tuned profile of the toolkit: its directory
removed_tuned_profile() {
    run rmdir --ignore-fail-on-non-empty "$(dirname "$1")" 2>/dev/null
}

# The configuration of GameMode: read at the start of the next game
removed_gamemode() {
    :
}

# The drop-in of TLP: its settings applied again (when TLP is installed)
removed_tlp() {
    :
}

finish_tlp() {
    if command -v tlp > /dev/null; then
        run tlp start > /dev/null && say "applied the settings of TLP again (tlp start)"
    fi
}

step_files() {
    local entry glob kind file
    local -A kinds=()

    for entry in "${FILES[@]}"; do
        IFS='|' read -r glob kind <<< "$entry"

        for file in $ROOT$glob; do
            [ -f "$file" ] || continue

            if ! grep -q "$MARKER" "$file"; then
                say "kept $file (not written by the toolkit)"
                continue
            fi

            run rm -f "$file" && say "removed $file"
            "removed_$kind" "$file"
            kinds[$kind]=1
        done
    done

    for kind in "${!kinds[@]}"; do
        if declare -F "finish_$kind" > /dev/null; then
            "finish_$kind"
        fi
    done
}

# --- Step firmware: the settings of the firmware ---------------------------------------------------------------------

# The discrete GPU of NVIDIA on the PCI bus (a display controller of the vendor 0x10de)
dgpu_present() {
    local device

    for device in "$ROOT"/sys/bus/pci/devices/*; do
        if [ "$(cat "$device/vendor" 2>/dev/null)" = "0x10de" ] && [[ "$(cat "$device/class" 2>/dev/null)" == 0x03* ]]; then
            return 0
        fi
    done

    return 1
}

# The iGPU mode Default: the running daemon brings the dGPU back, without it the PCI bus is scanned again here and the
# enabled NVIDIA services started
after_dgpu_back() {
    if ! systemctl is-active --quiet "$DAEMON"; then
        [ "$DRY_RUN" -eq 1 ] || sleep "$RESCAN_DELAY"
        write "$ROOT/sys/bus/pci/rescan" 1

        if wait_until "$DGPU_WAIT" dgpu_present; then
            for service in "${NVIDIA_SERVICES[@]}"; do
                if systemctl is-enabled --quiet "$service" 2>/dev/null; then
                    run systemctl reset-failed "$service" 2>/dev/null
                    run systemctl start "$service" 2>/dev/null && say "started $service"
                fi
            done
        fi
    fi

    if ! wait_until "$DGPU_WAIT" dgpu_present; then
        say "the discrete GPU is not back yet (an external display on its output keeps it off): it is after a restart"
    fi
}

step_firmware() {
    local entry attribute default names hook file value

    for entry in "${FIRMWARE[@]}"; do
        IFS='|' read -r attribute default names hook <<< "$entry"

        file="$ROOT$FIRMWARE_ATTRIBUTES/$attribute/current_value"

        [ -f "$file" ] || continue

        value="$(cat "$file" 2>/dev/null)"

        [ -n "$value" ] && [ "$value" != "$default" ] || continue

        if write "$file" "$default"; then
            say "$attribute set back to $(value_name "$default" "$names") (was $(value_name "$value" "$names"))"

            if [ -n "$hook" ]; then
                "after_$hook"
            fi
        else
            warn "$attribute can not be set back to $(value_name "$default" "$names") (is $(value_name "$value" "$names"))"
        fi
    done
}

# --- Main ------------------------------------------------------------------------------------------------------------

for arg in "$@"; do
    case "$arg" in
        --dry-run) DRY_RUN=1 ;;
        --only=*)  ONLY="${arg#--only=}" ;;
        -h|--help)
            echo "Usage: sudo $0 [--dry-run] [--only=step,...]"
            echo "Undoes the changes of the system which stay after Lenovo Legion Linux Toolkit is removed."
            echo "  --dry-run  show what would be done (also without root)"
            echo "  --only     only the steps: ${STEPS[*]}"
            exit 0
            ;;
        *)
            warn "unknown argument $arg"
            exit 1
            ;;
    esac
done

if [ "$DRY_RUN" -eq 0 ] && [ -z "$ROOT" ] && [ "$(id -u)" -ne 0 ]; then
    echo "This script must be run as root: sudo $0 $*" >&2
    exit 1
fi

for step in "${STEPS[@]}"; do
    if [ -z "$ONLY" ] || [[ ",$ONLY," == *",$step,"* ]]; then
        "step_$step"
    fi
done

exit 0
