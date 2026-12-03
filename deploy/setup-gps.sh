#!/usr/bin/env bash
set -euo pipefail
if [[ ${EUID} -ne 0 ]]; then
    echo 'Run with sudo bash deploy/setup-gps.sh [UART-device] [config-file]' >&2
    exit 1
fi
script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
device=${1:-/dev/serial0}
installed_config=/etc/telemv2-gpsd
config=${2:-$script_dir/gpsd.defaults.local}
if [[ $# -lt 2 && ! -f "$config" ]]; then
    if [[ -f "$installed_config" ]]; then
        config=$installed_config
    else
        config=$script_dir/gpsd.defaults.example
    fi
fi
if [[ ! -c "$device" ]]; then
    echo "UART missing: $device. Enable serial hardware and disable the serial console using raspi-config; reboot first." >&2
    exit 1
fi
if [[ ! -f "$config" ]]; then
    echo "Missing $config; copy gpsd.defaults.example and set your NTRIP credentials." >&2
    exit 1
fi
# Resolve the alias when checking kernel console ownership.
resolved=$(readlink -f -- "$device")
if grep -Eq "(^| )console=($(basename -- "$resolved")|serial0)(,| |$)" /proc/cmdline; then
    echo 'The selected UART is a kernel console. Disable serial login in raspi-config and reboot.' >&2
    exit 1
fi
apt-get update
apt-get install -y --no-install-recommends gpsd gpsd-clients libgps-dev libmosquitto-dev pkg-config cmake build-essential python3
# Keep credentials private while updating the UART assignment, including on reruns.
updated_config=$(mktemp)
trap 'rm -f -- "$updated_config"' EXIT
sed '/^[[:space:]]*GPS_DEVICE=/d' "$config" > "$updated_config"
printf '\nGPS_DEVICE="%s"\n' "$device" >> "$updated_config"
install -m 600 "$updated_config" "$installed_config"
install -m 644 "$script_dir/telemv2-gpsd.service" /etc/systemd/system/telemv2-gpsd.service
install -m 644 "$script_dir/telemv2-ntrip.service" /etc/systemd/system/telemv2-ntrip.service
install -d /usr/local/libexec
install -m 755 "$script_dir/telemv2-ntrip.py" /usr/local/libexec/telemv2-ntrip.py
# Stop distro socket activation so only one daemon owns the serial port/2947.
systemctl disable --now gpsd.service gpsd.socket
if systemctl cat ntrip-rtk.service >/dev/null 2>&1; then
    systemctl disable --now ntrip-rtk.service
fi
systemctl daemon-reload
systemctl enable telemv2-gpsd.service
systemctl restart telemv2-gpsd.service
systemctl is-active telemv2-gpsd.service
