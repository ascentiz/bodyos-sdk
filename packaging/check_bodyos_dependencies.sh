#!/bin/bash
# Check runtime dependencies and permissions for a deployed BodyOS system.

set -u

missing_packages=()
missing_items=()
ok_items=()

check_package() {
    local package="$1"
    local label="${2:-$1}"
    if command -v dpkg-query >/dev/null 2>&1 &&
       dpkg-query -W -f='${Status}' "$package" 2>/dev/null | grep -q 'install ok installed'; then
        ok_items+=("$label")
    else
        missing_packages+=("$package")
    fi
}

check_command() {
    local command_name="$1"
    local label="$2"
    if command -v "$command_name" >/dev/null 2>&1; then
        ok_items+=("$label")
    else
        missing_items+=("$label (missing command: $command_name)")
    fi
}

check_command python3 "python3"
check_command systemctl "systemd"
check_command udevadm "udev"
check_command stty "serial tools"
check_command ldconfig "dynamic linker cache"
check_command tar "tar"

check_package python3 "Python 3"
check_package zlib1g "zlib runtime"
check_package libgpiod3 "libgpiod runtime"
check_package libsystemd0 "libsystemd runtime"
check_package libssl-dev "OpenSSL development library"
check_package libyaml-0-2 "libyaml runtime"
check_package bluez "BlueZ"
check_package systemd "systemd"
check_package udev "udev"
check_package tar "tar"
check_package coreutils "coreutils"

if command -v ldconfig >/dev/null 2>&1; then
    cache="$(ldconfig -p 2>/dev/null || true)"
    for spec in "libgpiod.so libgpiod" "libsystemd.so libsystemd" "libssl.so libssl" "libyaml-0.so libyaml" "libz.so zlib"; do
        read -r soname label <<<"$spec"
        if grep -q "$soname" <<<"$cache"; then
            ok_items+=("$label library")
        else
            missing_items+=("$label library ($soname)")
        fi
    done
fi

if getent passwd bodyos >/dev/null 2>&1; then
    ok_items+=("bodyos user")
else
    missing_items+=("bodyos user")
fi

for group in dialout spi gpio; do
    if getent group "$group" >/dev/null 2>&1; then
        ok_items+=("group $group")
    else
        missing_items+=("group $group")
    fi
done

for device_pattern in /dev/ttyAMA* /dev/gpiochip* /dev/spidev*; do
    compgen -G "$device_pattern" >/dev/null || true
done

if compgen -G "/dev/ttyAMA*" >/dev/null; then
    ok_items+=("CAN/serial device")
else
    missing_items+=("serial device (/dev/ttyAMA*)")
fi

if [[ -d /sys/class/bluetooth ]]; then
    ok_items+=("Bluetooth subsystem")
else
    missing_items+=("Bluetooth subsystem")
fi

echo "BodyOS dependency check:"
if ((${#missing_packages[@]} == 0)); then
    echo "  [OK] required Debian packages"
else
    echo "  [MISSING] Debian packages:"
    printf '    - %s\n' "${missing_packages[@]}" | sort -u
fi

if ((${#missing_items[@]} == 0)); then
    echo "  [OK] commands, libraries, user/groups, and devices"
else
    echo "  [MISSING] commands/libraries/user/groups/devices:"
    printf '    - %s\n' "${missing_items[@]}" | sort -u
fi

if ((${#missing_packages[@]} == 0)) && ((${#missing_items[@]} == 0)); then
    echo "  [OK] All BodyOS runtime dependencies are installed."
    exit 0
fi

missing_unique="$(printf '%s\n' "${missing_packages[@]}" | sort -u | tr '\n' ' ')"
if [[ -n "$missing_unique" ]]; then
    echo "  Install missing packages with:"
    echo "    sudo apt update && sudo apt install $missing_unique"
fi
exit 1
