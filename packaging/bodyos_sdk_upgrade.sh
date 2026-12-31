#!/bin/bash
# =============================================================================
# bodyos_sdk_upgrade.sh —— BodyOS SDK upgrade / rollback / uninstall script
#
# Usage:
#   sudo ./bodyos_sdk_upgrade.sh <new-sdk-vX.Y.Z-0xadler32.tar.gz>               Upgrade
#   sudo ./bodyos_sdk_upgrade.sh <new-sdk-vX.Y.Z-0xadler32.tar.gz> --demo <name> Deploy one optional 3rd-party demo (repeatable)
#   sudo ./bodyos_sdk_upgrade.sh <new-sdk-vX.Y.Z-0xadler32.tar.gz> --all-demos   Deploy all optional 3rd-party demos
#   sudo ./bodyos_sdk_upgrade.sh <new-sdk-vX.Y.Z-0xadler32.tar.gz> --list-demos  List optional demos in the package and exit
#   sudo ./bodyos_sdk_upgrade.sh <new-sdk-vX.Y.Z-0xadler32.tar.gz> --update-network-service
#                                                               Upgrade and update the wired network service
#   sudo ./bodyos_sdk_upgrade.sh --rollback                      Roll back to the previous version
#   sudo ./bodyos_sdk_upgrade.sh --rollback-to v2.0.0            Roll back to a specific version
#   sudo ./bodyos_sdk_upgrade.sh --list                          List installed versions
#   sudo ./bodyos_sdk_upgrade.sh --uninstall                     Uninstall (interactive confirmation)
#   sudo ./bodyos_sdk_upgrade.sh --uninstall --yes               Uninstall (skip confirmation; config is removed by default)
#   sudo ./bodyos_sdk_upgrade.sh --uninstall --keep-config       Uninstall but keep /etc/bodyos
#   sudo ./bodyos_sdk_upgrade.sh --uninstall --purge-user
#   sudo ./bodyos_sdk_upgrade.sh --uninstall --version v2.0.0    Remove only one version
#   sudo ./bodyos_sdk_upgrade.sh --uninstall --dry-run           Preview the uninstall
#   sudo ./bodyos_sdk_upgrade.sh --root /usr/local/bodyos --uninstall
# =============================================================================
set -euo pipefail

DEPLOY_ROOT="/opt/bodyos"
CURRENT_LINK="$DEPLOY_ROOT/current"
KEEP_VERSIONS=2
UPGRADE_TMP_DIR=""

RED='\033[0;31m'; GREEN='\033[0;32m'; YELLOW='\033[1;33m'; BLUE='\033[0;34m'; NC='\033[0m'
info()  { echo -e "${BLUE}[INFO]${NC} $*"; }
ok()    { echo -e "${GREEN}[ OK ]${NC} $*"; }
warn()  { echo -e "${YELLOW}[WARN]${NC} $*"; }
error() { echo -e "${RED}[FAIL]${NC} $*" >&2; }
run()   { if [[ "$DRY_RUN" -eq 1 ]]; then echo "  [dry-run] $*"; else "$@"; fi; }

list_demo_names() {
    local root="$1" dir name
    [[ -d "$root" ]] || return 0
    for dir in "$root"/*; do
        [[ -d "$dir" && ! -L "$dir" ]] || continue
        name=$(basename "$dir")
        [[ "$name" == .* ]] && continue
        printf '%s\n' "$name"
    done | sort
}

adler32_file() {
    python3 - "$1" <<'PY'
import sys
import zlib

value = 1
with open(sys.argv[1], "rb") as fh:
    while True:
        chunk = fh.read(1024 * 1024)
        if not chunk:
            break
        value = zlib.adler32(chunk, value)
print(f"{value & 0xffffffff:08x}")
PY
}

verify_sdk_package_checksum() {
    local pkg="$1"
    local base expected actual
    base="$(basename "$pkg")"
    if [[ ! "$base" =~ -0x([0-9a-fA-F]{8})\.tar\.gz$ ]]; then
        error "SDK package filename is missing an Adler-32 checksum: $base"
        error "Expected format: <name>-0x<8-digit-hex-adler32>.tar.gz"
        return 1
    fi
    expected="$(printf '%s' "${BASH_REMATCH[1]}" | tr '[:upper:]' '[:lower:]')"
    if ! command -v python3 >/dev/null 2>&1; then
        error "python3 is required to verify the SDK package Adler-32 checksum"
        return 1
    fi
    if ! actual="$(adler32_file "$pkg")"; then
        error "Failed to compute Adler-32 checksum: $pkg"
        return 1
    fi
    if [[ "$actual" != "$expected" ]]; then
        error "SDK package Adler-32 checksum mismatch: $base"
        error "  Filename checksum: 0x$expected"
        error "  Actual checksum:   0x$actual"
        return 1
    fi
    ok "SDK package Adler-32 verified: 0x$actual"
    return 0
}

cleanup_upgrade_tmp() {
    if [[ -n "${UPGRADE_TMP_DIR:-}" && -d "$UPGRADE_TMP_DIR" ]]; then
        rm -rf "$UPGRADE_TMP_DIR"
    fi
}
trap cleanup_upgrade_tmp EXIT

write_bodyos_profile() {
    local profile_file="/etc/profile.d/bodyos.sh"
    mkdir -p /etc/profile.d
    cat > "$profile_file" <<EOF
# BodyOS SDK tools
case ":\$PATH:" in
    *":$CURRENT_LINK/bin:"*) ;;
    *) export PATH="$CURRENT_LINK/bin:\$PATH" ;;
esac
EOF
    chmod 0644 "$profile_file"
}

is_smart_network_script() {
    [[ -f "$1" && ! -L "$1" ]] && grep -Fq '# BodyOS wired network carrier monitor.' "$1"
}

is_smart_network_unit() {
    [[ -f "$1" && ! -L "$1" ]] && {
        grep -Fxq \
            -e 'ExecStart=/etc/systemd/system/bodyos-smart-network.sh --monitor' \
            -e "$(printf 'ExecStart=/etc/systemd/system/bodyos-smart-network.sh --monitor\r')" "$1"
    }
}

# Units deployed by the SDK: ExecStart points to the deployment directory's current symlink, or to a wired-network service script.
is_bodyos_unit() {
    [[ -f "$1" && ! -L "$1" ]] || return 1
    grep -Fq "ExecStart=$DEPLOY_ROOT/current/" "$1" && return 0
    grep -Fq "ExecStart=/etc/systemd/system/bodyos-smart-network.sh" "$1" && return 0
    return 1
}

# Service names that early versions or system images may have left behind and the current SDK no longer provides (cleaned up by name as a fallback during uninstall).
# eth0-autoip.service is the old wired-network auto-IP service, replaced by bodyos-smart-network.service.
is_legacy_bodyos_unit_name() {
    [[ "$1" == bodyos-*.service || "$1" == bodyos.service || \
       "$1" == sensor-monitor-server.service || "$1" == eth0-autoip.service ]]
}

# List BodyOS unit names under /etc/systemd/system to clean up services installed by old versions but removed in the new version.
# By default, match only by unit contents (for upgrades); with "all" also match by name bodyos*.service,
# sensor-monitor-server.service and eth0-autoip.service to cover leftovers of unknown origin or from early versions (for uninstall).
list_bodyos_units() {
    local match_names="${1:-content}"
    local unit name
    for unit in /etc/systemd/system/*.service; do
        [[ -e "$unit" || -L "$unit" ]] || continue
        name=$(basename "$unit")
        if is_bodyos_unit "$unit"; then
            printf '%s\n' "$name"
        elif [[ "$match_names" == "all" ]] && is_legacy_bodyos_unit_name "$name"; then
            printf '%s\n' "$name"
        fi
    done
}

# Clean up enablement symlinks under /etc/systemd/system/*.wants and *.requires.
# Normally systemctl disable removes these links; if the unit file is missing (dangling symlink) or disable fails,
# they remain; clean them up by unit name as a fallback here. With DRY_RUN=1 only print. Returns 0 when something was deleted.
remove_unit_links() {
    local match_all=0
    if [[ "${1:-}" == "--all-bodyos" ]]; then
        match_all=1
        shift
    fi
    local any=0 dir link name target
    for dir in /etc/systemd/system/*.wants /etc/systemd/system/*.requires; do
        [[ -d "$dir" ]] || continue
        for link in "$dir"/*; do
            [[ -L "$link" ]] || continue
            name=$(basename "$link")
            local hit=0
            if [[ "$match_all" -eq 1 ]] && is_legacy_bodyos_unit_name "$name"; then
                hit=1
            else
                for target in "$@"; do
                    if [[ "$name" == "$target" ]]; then
                        hit=1
                        break
                    fi
                done
            fi
            [[ "$hit" -eq 1 ]] || continue
            if [[ "$DRY_RUN" -eq 1 ]]; then
                echo "  rm $link"
            else
                rm -f "$link"
            fi
            any=1
        done
    done
    [[ "$any" -eq 1 ]]
}

# Stop a single unit with a bounded wait time, so uninstall does not hang if the daemon is stuck in a serial/CAN transaction.
stop_bodyos_unit() {
    local svc="$1"
    if command -v timeout >/dev/null 2>&1; then
        timeout 10s systemctl stop "$svc"
    else
        systemctl stop "$svc"
    fi
}

# List leftover processes that still belong to BodyOS:
#   - MainPID recorded by systemd units (compatible with old services outside the deployment directory)
#   - processes whose executable resides in the deployment directory
#   - bodyos-daemon / sensor_monitor_server / bodyos-smart-network scripts
list_bodyos_process_pids() {
    local include_network=1
    if [[ "${1:-}" == "--exclude-network" ]]; then
        include_network=0
        shift
    fi
    local -a extra=("$@")
    local proc pid exe base cmd
    {
        for pid in "${extra[@]}"; do
            [[ "$pid" =~ ^[1-9][0-9]*$ ]] || continue
            [[ "$pid" == "$$" ]] && continue
            [[ -d "/proc/$pid" ]] || continue
            exe="$(readlink -f "/proc/$pid/exe" 2>/dev/null || true)"
            cmd="$(tr '\0' ' ' < "/proc/$pid/cmdline" 2>/dev/null || true)"
            if [[ "$include_network" -eq 0 ]]; then
                case "${exe##*/} $cmd" in
                    *bodyos-smart-network*|*eth0-autoip*) continue ;;
                esac
            fi
            if [[ "$exe" == "$DEPLOY_ROOT"/* ]]; then
                printf '%s\n' "$pid"
                continue
            fi
            case "${exe##*/} $cmd" in
                *bodyos*|*BodyOS*|*sensor_monitor_server*|*eth0-autoip*)
                    printf '%s\n' "$pid"
                    ;;
            esac
        done
        for proc in /proc/[0-9]*; do
            pid="${proc##*/}"
            [[ "$pid" == "$$" ]] && continue
            exe="$(readlink -f "$proc/exe" 2>/dev/null || true)"
            base="${exe##*/}"
            if [[ "$exe" == "$DEPLOY_ROOT"/* ]]; then
                if [[ "$include_network" -eq 0 ]]; then
                    cmd="$(tr '\0' ' ' < "$proc/cmdline" 2>/dev/null || true)"
                    case "$cmd" in *bodyos-smart-network*|*eth0-autoip*) continue ;; esac
                fi
                printf '%s\n' "$pid"
                continue
            fi
            case "$base" in
                bodyos-*|sensor_monitor_server|sensor-monitor*|eth0-autoip*)
                    if [[ "$include_network" -eq 0 ]]; then
                        case "$base" in bodyos-smart-network*|eth0-autoip*) continue ;; esac
                    fi
                    printf '%s\n' "$pid"
                    continue
                    ;;
            esac
            if [[ -r "$proc/cmdline" ]]; then
                cmd="$(tr '\0' ' ' < "$proc/cmdline" 2>/dev/null || true)"
                if [[ "$include_network" -eq 0 ]]; then
                    case "$cmd" in *bodyos-smart-network*|*eth0-autoip*) continue ;; esac
                fi
                case "$cmd" in
                    *"/etc/systemd/system/bodyos-smart-network.sh"*|*"$DEPLOY_ROOT/current/"*|*eth0-autoip*)
                        printf '%s\n' "$pid"
                        ;;
                esac
            fi
        done
    } | awk 'NF && !seen[$0]++'
}

# Send SIGTERM and wait for exit first; send SIGKILL after timeout; fail if any process remains, so no process holds files after uninstall.
terminate_bodyos_processes() {
    local wait_seconds="$1"
    shift
    local pid
    local -a pids=()
    while IFS= read -r pid; do
        if [[ -n "$pid" ]]; then pids+=("$pid"); fi
    done < <(list_bodyos_process_pids "$@")
    if [[ ${#pids[@]} -eq 0 ]]; then
        ok "No remaining BodyOS processes"
        return 0
    fi

    info "Stopping remaining BodyOS processes: ${pids[*]}"
    kill -TERM "${pids[@]}" 2>/dev/null || true

    local deadline=$((SECONDS + wait_seconds))
    while true; do
        pids=()
        while IFS= read -r pid; do
            if [[ -n "$pid" ]]; then pids+=("$pid"); fi
        done < <(list_bodyos_process_pids "$@")
        if [[ ${#pids[@]} -eq 0 ]]; then
            ok "All BodyOS processes stopped"
            return 0
        fi
        if (( SECONDS >= deadline )); then
            break
        fi
        sleep 0.2
    done

    warn "BodyOS processes did not exit after ${wait_seconds}s; sending SIGKILL: ${pids[*]}"
    kill -KILL "${pids[@]}" 2>/dev/null || true
    for _ in {1..25}; do
        pids=()
        while IFS= read -r pid; do
            if [[ -n "$pid" ]]; then pids+=("$pid"); fi
        done < <(list_bodyos_process_pids "$@")
        if [[ ${#pids[@]} -eq 0 ]]; then
            ok "All BodyOS processes stopped"
            return 0
        fi
        sleep 0.2
    done

    error "BodyOS processes are still running: ${pids[*]}"
    ps -o pid,ppid,stat,exe,args -p "$(IFS=,; echo "${pids[*]}")" 2>/dev/null || true
    return 1
}

# Terminate a specific PID: fallback after an old service's stop times out.
terminate_pid() {
    local pid="$1"
    local wait_seconds="${2:-3}"
    [[ "$pid" =~ ^[1-9][0-9]*$ ]] || return 0
    [[ "$pid" == "$$" ]] && return 0
    [[ -d "/proc/$pid" ]] || return 0
    kill -TERM "$pid" 2>/dev/null || true
    local deadline=$((SECONDS + wait_seconds))
    while [[ -d "/proc/$pid" ]] && (( SECONDS < deadline )); do
        sleep 0.2
    done
    if [[ -d "/proc/$pid" ]]; then
        kill -KILL "$pid" 2>/dev/null || true
        sleep 0.2
    fi
    [[ ! -d "/proc/$pid" ]]
}

[[ $EUID -ne 0 ]] && { error "Please run with sudo"; exit 1; }

# Deploy the monitoring service with the current version; user configuration is always preserved.
sync_sensor_monitor() {
    local version_dir="$1"
    local svc="sensor-monitor-server.service"
    local unit="$version_dir/systemd/$svc"
    local installed_unit="/etc/systemd/system/$svc"
    if [[ ! -f "$unit" ]]; then
        if [[ -f "$installed_unit" ]]; then
            info "Target version does not include the monitor service; stopping, disabling and removing $svc"
            local monitor_pid
            monitor_pid="$(systemctl show --property=MainPID --value "$svc" 2>/dev/null || true)"
            systemctl disable "$svc" 2>/dev/null || warn "systemctl disable $svc failed; enable links will be removed manually"
            if ! stop_bodyos_unit "$svc"; then
                warn "systemctl stop $svc failed or timed out; stopping monitor process directly"
                terminate_pid "$monitor_pid" 5 || warn "Monitor process $monitor_pid is still running"
            fi
            rm -f "$installed_unit" || return 1
            remove_unit_links --all-bodyos "$svc" || true
            systemctl daemon-reload || return 1
            systemctl reset-failed "$svc" 2>/dev/null || true
        fi
        return 0
    fi

    mkdir -p /etc/bodyos || return 1
    if [[ -f "$version_dir/systemd/sensor-monitor.conf" && ! -e /etc/bodyos/sensor-monitor.conf ]]; then
        cp "$version_dir/systemd/sensor-monitor.conf" /etc/bodyos/sensor-monitor.conf || return 1
    fi
    if [[ ! -f "$installed_unit" ]] || ! cmp -s "$unit" "$installed_unit"; then
        cp "$unit" "$installed_unit" || return 1
        systemctl daemon-reload || return 1
    fi
    systemctl enable "$svc" || return 1
    systemctl restart "$svc" || return 1
    sleep 1
    if ! systemctl is-active --quiet "$svc"; then
        error "Monitor service is not running: journalctl -u $svc -n 50 --no-pager"
        return 1
    fi
}

# =============================================================================
# Subcommand: list
# =============================================================================
list_versions() {
    echo "Installed versions:"
    ls -1 "$DEPLOY_ROOT" 2>/dev/null | grep -E '^v[0-9]' | sort -V | while read -r v; do
        local target
        target=$(readlink -f "$CURRENT_LINK" 2>/dev/null || echo "")
        if [[ "$target" == "$DEPLOY_ROOT/$v" ]]; then
            echo "  * $v  (current)"
        else
            echo "    $v"
        fi
    done
}

# =============================================================================
# Subcommand: switch version
# =============================================================================
switch_to() {
    local target_ver="$1"
    local target_dir="$DEPLOY_ROOT/$target_ver"
    [[ ! -d "$target_dir" ]] && { error "Version does not exist: $target_dir"; return 1; }

    local old_target old_ver="none"
    old_target=$(readlink -f "$CURRENT_LINK" 2>/dev/null || true)
    if [[ -n "$old_target" && -d "$old_target" && -f "$old_target/VERSION" ]]; then
        old_ver=$(basename "$old_target")
    fi

    info "Preparing to switch: $old_ver -> $target_ver"

    # =========================================================================
    # Phase 1: decrypt + compile the Python SDK in advance (do not switch symlinks on failure)
    # =========================================================================
    local py_site="" tmp_py=""
    if command -v python3 >/dev/null 2>&1 && [[ -f "$target_dir/python/bodyos.enc" ]]; then
        py_site=$(python3 -c "import sysconfig; print(sysconfig.get_path('purelib'))")
        tmp_py=$(mktemp -d)

        # --- Decrypt ---
        info "Decrypting Python SDK ..."
        if ! "$target_dir/bin/bodyos_crypto" decrypt \
                "$target_dir/python/bodyos.enc" "$tmp_py"; then
            error "Python SDK decryption failed"
            rm -rf "$tmp_py"
            return 1
        fi

        # --- * Key check: after decryption there must be a bodyos/ subdirectory * ---
        if [[ ! -d "$tmp_py/bodyos" ]]; then
            error "bodyos/ not found after decryption: $tmp_py/bodyos/"
            error "Possible causes:"
            error "  1. bodyos.enc was encrypted with an older bodyos_crypto (no top-level bodyos/ directory)"
            error "  2. Key mismatch (bodyos_crypto was modified)"
            error "  3. bodyos.enc is corrupted"
            error "Please re-run scripts/package_sdk.sh to build a new SDK package"
            rm -rf "$tmp_py"
            return 1
        fi

        # --- Compile to .pyc ---
        info "Compiling Python SDK to .pyc ..."
        if ! python3 -m compileall -b -q "$tmp_py/bodyos"; then
            error "Python SDK compilation failed"
            rm -rf "$tmp_py"
            return 1
        fi
        find "$tmp_py/bodyos" -name "*.py" -delete
        info "Python SDK compiled"
    fi

    # =========================================================================
    # Phase 2: stop old BodyOS services and leftover processes (keep smart-network to avoid network loss during upgrade)
    # =========================================================================
    local -a upgrade_units=(sensor-monitor-server.service)
    local unit discovered
    while IFS= read -r discovered; do
        [[ -n "$discovered" ]] || continue
        [[ "$discovered" == "bodyos-smart-network.service" ]] && continue
        [[ "$discovered" == "bodyos-daemon.service" ]] && continue
        [[ " ${upgrade_units[*]} " == *" $discovered "* ]] || upgrade_units+=("$discovered")
    done < <(list_bodyos_units all)
    # Stop dependents first; optional demo units with Wants=bodyos-daemon.service
    # must not still be restarting when the daemon is stopped.
    upgrade_units+=(bodyos-daemon.service)

    local -a old_main_pids=()
    local pid
    for unit in "${upgrade_units[@]}"; do
        pid="$(systemctl show --property=MainPID --value "$unit" 2>/dev/null || true)"
        if [[ "$pid" =~ ^[1-9][0-9]*$ ]]; then
            old_main_pids+=("$pid")
        fi
    done

    info "Stopping old BodyOS services and residual processes ..."
    for unit in "${upgrade_units[@]}"; do
        if [[ -e "/etc/systemd/system/$unit" || -L "/etc/systemd/system/$unit" ]] || \
            systemctl is-active --quiet "$unit"; then
            if ! stop_bodyos_unit "$unit"; then
                warn "systemctl stop $unit failed or timed out; will stop remaining processes directly"
            fi
        fi
    done
    local term_ok=0
    if [[ ${#old_main_pids[@]} -gt 0 ]]; then
        if terminate_bodyos_processes 5 --exclude-network "${old_main_pids[@]}"; then term_ok=1; fi
    else
        if terminate_bodyos_processes 5 --exclude-network; then term_ok=1; fi
    fi
    if [[ "$term_ok" -ne 1 ]]; then
        error "Cannot stop old BodyOS processes; upgrade aborted"
        systemctl restart bodyos-daemon 2>/dev/null || true
        return 1
    fi

    # =========================================================================
    # Phase 3: switch symlink + deploy Python SDK
    # =========================================================================
    info "Switching version: $old_ver -> $target_ver"
    ln -sfn "$target_dir" "$CURRENT_LINK"
    write_bodyos_profile

    if [[ -n "$py_site" ]] && [[ -d "$tmp_py/bodyos" ]]; then
        rm -rf "$py_site/bodyos"
        cp -r "$tmp_py/bodyos" "$py_site/"
        info "Python SDK deployed: $py_site/bodyos"
    fi
    [[ -n "$tmp_py" ]] && rm -rf "$tmp_py"

    # =========================================================================
    # Phase 4: restart daemon + health check
    # =========================================================================
    info "Restarting bodyos-daemon ..."
    systemctl restart bodyos-daemon
    sleep 1

    if systemctl is-active --quiet bodyos-daemon; then
        if ! sync_sensor_monitor "$target_dir"; then
            error "Version switched, but monitor service deployment failed; check the monitor service logs"
            return 1
        fi
        ok "Switch succeeded: $old_ver -> $target_ver"
        "$CURRENT_LINK/bin/bodyos-daemon" --version 2>/dev/null || true
        return 0
    fi

    # =========================================================================
    # Phase 5: rollback on failure (restore both symlink and Python SDK)
    # =========================================================================
    error "Service failed to start; rolling back to $old_ver"
    if [[ "$old_ver" == "none" ]]; then
        if [[ "$(readlink -f "$CURRENT_LINK" 2>/dev/null || true)" == "$target_dir" ]]; then
            rm -f "$CURRENT_LINK"
        fi
        return 1
    fi

    ln -sfn "$DEPLOY_ROOT/$old_ver" "$CURRENT_LINK"

    # Restore the old version's Python SDK
    if command -v python3 >/dev/null 2>&1 && [[ -f "$DEPLOY_ROOT/$old_ver/python/bodyos.enc" ]]; then
        local rollback_py
        rollback_py=$(mktemp -d)
        if "$DEPLOY_ROOT/$old_ver/bin/bodyos_crypto" decrypt \
                "$DEPLOY_ROOT/$old_ver/python/bodyos.enc" "$rollback_py" 2>/dev/null \
                && [[ -d "$rollback_py/bodyos" ]]; then
            python3 -m compileall -b -q "$rollback_py/bodyos" 2>/dev/null || true
            find "$rollback_py/bodyos" -name "*.py" -delete
            rm -rf "$py_site/bodyos"
            cp -r "$rollback_py/bodyos" "$py_site/" 2>/dev/null || true
        fi
        rm -rf "$rollback_py"
    fi

    systemctl restart bodyos-daemon 2>/dev/null || true
    systemctl restart sensor-monitor-server.service 2>/dev/null || true
    return 1
}

# =============================================================================
# Subcommand: rollback
# =============================================================================
do_rollback() {
    local target_ver="$1"
    local current_ver
    current_ver=$(basename "$(readlink -f "$CURRENT_LINK")")

    if [[ -z "$target_ver" ]]; then
        target_ver=$(ls -1 "$DEPLOY_ROOT" | grep -E '^v[0-9]' | sort -V | \
            awk -v cur="$current_ver" '$0 == cur {print prev} {prev=$0}')
        [[ -z "$target_ver" ]] && { error "No older version available"; return 1; }
    fi
    switch_to "$target_ver"
}

# =============================================================================
# Subcommand: uninstall
#
# Arguments:
#   --version vX.Y.Z     uninstall only the specified version (leave other versions untouched)
#   --keep-config        keep /etc/bodyos/ (deleted by default)
#   --purge-config       delete /etc/bodyos/ (default behavior; kept for compatibility)
#   --purge-user         delete the bodyos user (if no processes are running)
#   --keep-logs          keep /var/log/bodyos/
#   --yes                skip interactive confirmation
#   --dry-run            preview only
# =============================================================================
do_uninstall() {
    local target_version=""
    local keep_config=0
    local keep_user=1
    local keep_logs=0
    local yes=0

    while [[ $# -gt 0 ]]; do
        case "$1" in
            --version)      [[ $# -ge 2 && -n "$2" ]] || { error "--version requires a version number"; return 1; }; target_version="$2"; shift 2 ;;
            --keep-config)  keep_config=1; shift ;;
            --purge-config) keep_config=0; shift ;;
            --purge-user)   keep_user=0; shift ;;
            --keep-logs)    keep_logs=1; shift ;;
            --yes|-y)       yes=1; shift ;;
            --dry-run)      DRY_RUN=1; shift ;;
            *) error "Unknown argument: $1"; return 1 ;;
        esac
    done

    # ---- 1. Check whether installed ----
    if [[ ! -d "$DEPLOY_ROOT" ]]; then
        warn "$DEPLOY_ROOT does not exist; a full uninstall will still clean up system integration"
    fi

    # ---- 2. Determine versions to delete ----
    local current_ver
    current_ver=$(basename "$(readlink -f "$CURRENT_LINK" 2>/dev/null || echo "none")")

    if [[ -n "$target_version" ]]; then
        # Delete a single version
        if [[ ! "$target_version" =~ ^v[0-9][a-zA-Z0-9._+-]*$ ]]; then
            error "Invalid version name: $target_version"
            return 1
        fi
        if [[ ! -d "$DEPLOY_ROOT/$target_version" || -L "$DEPLOY_ROOT/$target_version" ||
              ! -f "$DEPLOY_ROOT/$target_version/VERSION" ]]; then
            error "Version directory does not exist or is not a valid SDK directory: $target_version"
            return 1
        fi
        if [[ "$(tr -d '\r\n ' < "$DEPLOY_ROOT/$target_version/VERSION")" != "$target_version" ]]; then
            error "Version directory does not match its VERSION file: $target_version"
            return 1
        fi
        if [[ "$(readlink -f "$DEPLOY_ROOT/$target_version")" == "$(readlink -f "$CURRENT_LINK" 2>/dev/null || true)" ]]; then
            error "Cannot remove the currently running version ($current_ver)"
            error "Switch to another version first: $0 --rollback-to vX.Y.Z"
            return 1
        fi
        info "Uninstalling only version: $target_version (running version $current_ver is kept)"
        if [[ "$DRY_RUN" -eq 1 ]]; then
            echo "  [dry-run] rm -rf $DEPLOY_ROOT/$target_version"
            return 0
        fi
        _uninstall_single_version "$target_version"
        ok "Version $target_version removed"
        return 0
    fi

    # Full uninstall (delete all versions + system integration)
    info "=== BodyOS SDK full uninstall ==="
    info "Deploy root:     $DEPLOY_ROOT"
    info "Current version: $current_ver"
    info "Keep config:     $([[ $keep_config -eq 1 ]] && echo yes || echo no)"
    info "Keep user:       $([[ $keep_user -eq 1 ]] && echo yes || echo no)"
    info "Keep logs:       $([[ $keep_logs -eq 1 ]] && echo yes || echo no)"

    local svc unit
    for svc in bodyos-daemon.service bodyos-realtime-setup.service sensor-monitor-server.service; do
        unit="/etc/systemd/system/$svc"
        if [[ -f "$unit" ]] && ! grep -Fq "ExecStart=$CURRENT_LINK/bin/" "$unit"; then
            error "$unit does not point to $DEPLOY_ROOT; check --root and the installed services"
            return 1
        fi
    done
    unit="/etc/systemd/system/bodyos-smart-network.service"
    if [[ -e "$unit" || -L "$unit" ]] && ! is_smart_network_unit "$unit"; then
        error "$unit is not the BodyOS wired network monitor service; please check it first"
        return 1
    fi
    if [[ -e /etc/systemd/system/bodyos-smart-network.sh || -L /etc/systemd/system/bodyos-smart-network.sh ]] && \
        ! is_smart_network_script /etc/systemd/system/bodyos-smart-network.sh; then
        error "Unrecognized wired network script; please check: /etc/systemd/system/bodyos-smart-network.sh"
        return 1
    fi

    # Units to stop and delete: known list + BodyOS leftover units found under /etc/systemd/system,
    # so services installed by old versions and removed in the current version are also cleaned up.
    local -a unit_list=(bodyos-smart-network.service bodyos-daemon.service bodyos-realtime-setup.service sensor-monitor-server.service)
    local discovered
    while IFS= read -r discovered; do
        [[ -n "$discovered" ]] || continue
        [[ " ${unit_list[*]} " == *" $discovered "* ]] || unit_list+=("$discovered")
    done < <(list_bodyos_units all)

    local -a unit_main_pids=()
    local main_pid
    for svc in "${unit_list[@]}"; do
        main_pid="$(systemctl show --property=MainPID --value "$svc" 2>/dev/null || true)"
        if [[ "$main_pid" =~ ^[1-9][0-9]*$ ]]; then
            unit_main_pids+=("$main_pid")
        fi
    done

    # Stop dependents before bodyos-daemon. Optional demo units and the monitor
    # have Wants=bodyos-daemon.service; if they are still active/restarting when
    # the daemon stops, systemd can pull bodyos-daemon back up.
    local -a unit_stop_order=()
    for svc in "${unit_list[@]}"; do
        [[ "$svc" == "bodyos-daemon.service" ]] && continue
        unit_stop_order+=("$svc")
    done
    unit_stop_order+=(bodyos-daemon.service)

    if [[ "$DRY_RUN" -eq 1 ]]; then
        echo
        info "[DRY-RUN] The following actions would be performed (nothing is executed):"
        echo
        info "--- 1. Stop and disable systemd services ---"
        for svc in "${unit_stop_order[@]}"; do
            if [[ -e "/etc/systemd/system/$svc" || -L "/etc/systemd/system/$svc" ]]; then
                echo "  systemctl disable $svc && systemctl stop $svc"
            elif systemctl is-active --quiet "$svc"; then
                echo "  systemctl stop $svc"
            fi
        done
        info "--- 1b. Stop any remaining BodyOS processes ---"
        local -a dry_pids=()
        if [[ ${#unit_main_pids[@]} -gt 0 ]]; then
            while IFS= read -r main_pid; do
                if [[ -n "$main_pid" ]]; then dry_pids+=("$main_pid"); fi
            done < <(list_bodyos_process_pids "${unit_main_pids[@]}")
        else
            while IFS= read -r main_pid; do
                if [[ -n "$main_pid" ]]; then dry_pids+=("$main_pid"); fi
            done < <(list_bodyos_process_pids)
        fi
        if [[ ${#dry_pids[@]} -gt 0 ]]; then
            echo "  kill -TERM ${dry_pids[*]}; wait; kill -KILL if still running"
        else
            echo "  (no remaining BodyOS processes)"
        fi

        info "--- 2. Remove systemd / udev / logrotate files ---"
        for svc in "${unit_list[@]}"; do
            [[ -e "/etc/systemd/system/$svc" || -L "/etc/systemd/system/$svc" ]] && \
                echo "  rm /etc/systemd/system/$svc"
        done
        [[ -e /etc/systemd/system/bodyos-smart-network.sh || -L /etc/systemd/system/bodyos-smart-network.sh ]] && \
            echo "  rm /etc/systemd/system/bodyos-smart-network.sh"
        info "--- 2b. Remove systemd enable symlinks (*.wants / *.requires) ---"
        remove_unit_links --all-bodyos "${unit_list[@]}" || true
        [[ -f /etc/udev/rules.d/99-bodyos.rules ]] && \
            echo "  rm /etc/udev/rules.d/99-bodyos.rules"
        [[ -f /etc/logrotate.d/bodyos ]] && \
            echo "  rm /etc/logrotate.d/bodyos"
        [[ -f /etc/profile.d/bodyos.sh ]] && \
            echo "  rm /etc/profile.d/bodyos.sh"
        info "--- 3. Remove all version directories ---"
        while IFS= read -r version_dir; do
            echo "  rm -rf $version_dir"
        done < <(installed_version_dirs)
        echo "  rm -f $CURRENT_LINK"
        echo "  rmdir $DEPLOY_ROOT (if empty)"

        info "--- 4. Remove Python SDK ---"
        if command -v python3 >/dev/null 2>&1; then
            local py_site
            py_site=$(python3 -c "import sysconfig; print(sysconfig.get_path('purelib'))")
            [[ -d "$py_site/bodyos" ]] && echo "  rm -rf $py_site/bodyos"
        fi

        info "--- 5. Runtime directory ---"
        [[ -d /run/bodyos ]] && echo "  rm -rf /run/bodyos"

        info "--- 6. Logs and config ---"
        [[ "$keep_logs" -eq 0 ]] && [[ -d /var/log/bodyos ]] && \
            echo "  rm -rf /var/log/bodyos"
        [[ "$keep_logs" -eq 1 ]] && [[ -d /var/log/bodyos ]] && \
            echo "  (keep) /var/log/bodyos"
        [[ "$keep_config" -eq 0 ]] && [[ -d /etc/bodyos ]] && \
            echo "  rm -rf /etc/bodyos"
        [[ "$keep_config" -eq 1 ]] && [[ -d /etc/bodyos ]] && \
            echo "  (keep) /etc/bodyos"

        info "--- 7. User ---"
        if [[ "$keep_user" -eq 0 ]]; then
            id bodyos >/dev/null 2>&1 && echo "  userdel bodyos"
        else
            echo "  (keep) bodyos user"
        fi

        warn "The above is a preview only. Re-run without --dry-run to apply."
        return 0
    fi

    # ---- Interactive confirmation ----
    if [[ "$yes" -eq 0 ]]; then
        echo
        warn "About to uninstall BodyOS SDK! This cannot be undone."
        warn "Keep config: $([[ $keep_config -eq 1 ]] && echo yes || echo NO)"
        warn "Keep user:   $([[ $keep_user -eq 1 ]] && echo yes || echo NO)"
        warn "Keep logs:   $([[ $keep_logs -eq 1 ]] && echo yes || echo NO)"
        read -rp "Confirm uninstall? (yes/NO) " ans
        [[ "$ans" == "yes" ]] || { info "Cancelled"; return 0; }
    fi

    # ---- 1. Stop services ----
    info "Stopping and disabling systemd services ..."
    local units_changed=0
    for svc in "${unit_stop_order[@]}"; do
        if [[ -e "/etc/systemd/system/$svc" || -L "/etc/systemd/system/$svc" ]]; then
            if ! systemctl disable "$svc" 2>/dev/null; then
                warn "systemctl disable $svc failed; enable links will be removed manually"
            fi
            if ! stop_bodyos_unit "$svc"; then
                warn "systemctl stop $svc failed or timed out; will stop remaining processes directly"
            fi
            units_changed=1
        elif systemctl is-active --quiet "$svc"; then
            if ! stop_bodyos_unit "$svc"; then
                warn "systemctl stop $svc failed or timed out; will stop remaining processes directly"
            fi
        fi
    done

    # ---- 2. Remove systemd / udev / logrotate configuration ----
    info "Removing systemd / udev / logrotate files ..."
    for svc in "${unit_list[@]}"; do
        rm -f "/etc/systemd/system/$svc"
    done
    rm -f /etc/systemd/system/bodyos-smart-network.sh
    # Fallback cleanup of self-enabled symlinks (disable cannot remove them when the unit file is missing)
    if remove_unit_links --all-bodyos "${unit_list[@]}"; then
        units_changed=1
    fi
    if [[ "$units_changed" -eq 1 ]]; then
        systemctl daemon-reload || {
            error "Failed to reload systemd configuration"
            return 1
        }
    fi

    # ---- 2b. Clean up leftover processes (including manually started ones or those whose systemctl stop failed/timed out) ----
    info "Ensuring no BodyOS processes remain ..."
    local term_ok=0
    if [[ ${#unit_main_pids[@]} -gt 0 ]]; then
        if terminate_bodyos_processes 5 "${unit_main_pids[@]}"; then term_ok=1; fi
    else
        if terminate_bodyos_processes 5; then term_ok=1; fi
    fi
    if [[ "$term_ok" -ne 1 ]]; then
        error "Cannot stop remaining BodyOS processes; aborting uninstall"
        return 1
    fi
    for svc in "${unit_list[@]}"; do
        systemctl reset-failed "$svc" 2>/dev/null || true
    done
    if [[ -f /etc/udev/rules.d/99-bodyos.rules ]]; then
        rm -f /etc/udev/rules.d/99-bodyos.rules
        udevadm control --reload-rules || {
            error "Failed to reload udev rules"
            return 1
        }
    fi
    rm -f /etc/logrotate.d/bodyos
    if [[ -f /etc/profile.d/bodyos.sh ]]; then
        info "Removing command PATH profile: /etc/profile.d/bodyos.sh"
        rm -f /etc/profile.d/bodyos.sh
    fi
    # ---- 3. Delete all version directories ----
    info "Removing $DEPLOY_ROOT ..."
    local version_dir
    while IFS= read -r version_dir; do
        info "  Removing version: $version_dir"
        rm -rf "$version_dir"
    done < <(installed_version_dirs)
    if [[ -L "$CURRENT_LINK" ]]; then
        rm -f "$CURRENT_LINK"
    elif [[ -e "$CURRENT_LINK" ]]; then
        warn "$CURRENT_LINK is not a symlink; leaving it in place"
    fi
    # Delete the directory if empty; warn if anything remains
    if [[ -d "$DEPLOY_ROOT" ]]; then
        if [[ -z "$(ls -A "$DEPLOY_ROOT")" ]]; then
            rmdir "$DEPLOY_ROOT"
        else
            warn "$DEPLOY_ROOT still contains files and was not removed:"
            ls -la "$DEPLOY_ROOT"
        fi
    fi

    # ---- 4. Remove Python SDK ----
    if command -v python3 >/dev/null 2>&1; then
        local py_site
        py_site=$(python3 -c "import sysconfig; print(sysconfig.get_path('purelib'))")
        if [[ -d "$py_site/bodyos" ]]; then
            info "Removing Python SDK: $py_site/bodyos"
            rm -rf "$py_site/bodyos"
        fi
    fi

    # ---- 5. Runtime directories ----
    [[ -d /run/bodyos ]] && rm -rf /run/bodyos

    # ---- 6. Logs and configuration ----
    if [[ "$keep_logs" -eq 0 ]] && [[ -d /var/log/bodyos ]]; then
        info "Removing log directory: /var/log/bodyos"
        rm -rf /var/log/bodyos
    elif [[ "$keep_logs" -eq 1 ]]; then
        info "Keeping log directory: /var/log/bodyos"
    fi

    if [[ "$keep_config" -eq 0 ]] && [[ -d /etc/bodyos ]]; then
        info "Removing config directory: /etc/bodyos"
        rm -rf /etc/bodyos
    elif [[ "$keep_config" -eq 1 ]]; then
        info "Keeping config directory: /etc/bodyos"
    fi

    # ---- 7. User ----
    if [[ "$keep_user" -eq 0 ]]; then
        if id bodyos >/dev/null 2>&1; then
            # Check for running processes
            if pgrep -u bodyos >/dev/null 2>&1; then
                warn "User bodyos still has running processes; skipping removal:"
                pgrep -u bodyos -a | head -n 5 | sed 's/^/  /'
            else
                info "Removing user bodyos ..."
                userdel bodyos 2>/dev/null || warn "userdel failed (home directory may remain)"
            fi
        fi
    else
        info "Keeping user bodyos"
    fi

    # ---- Group retention policy ----
    # dialout/spi/gpio are mostly system-provided groups; do not delete them automatically to be conservative
    info "System groups (dialout/spi/gpio) are left untouched"

    # ---- 8. Data directory cleanup notice ----
    echo
    for d in /tmp/bodyos_demo /tmp/bodyos_data /tmp/bodyos_demo_py; do
        if [[ -d "$d" ]]; then
            warn "User data directory not removed (clean up manually if needed): $d"
        fi
    done

    echo
    ok "=============================================="
    ok "BodyOS SDK uninstall complete"
    ok "=============================================="
}

# Only process real SDK version directories containing a matching VERSION file.
installed_version_dirs() {
    local dir version
    for dir in "$DEPLOY_ROOT"/v[0-9]*; do
        [[ -d "$dir" && ! -L "$dir" && -f "$dir/VERSION" ]] || continue
        version=$(tr -d '\r\n ' < "$dir/VERSION")
        [[ "$version" == "${dir##*/}" ]] || continue
        printf '%s\n' "$dir"
    done
}

# Delete a single version (when --version is specified)
_uninstall_single_version() {
    local ver="$1"
    info "Removing $DEPLOY_ROOT/$ver ..."
    rm -rf "$DEPLOY_ROOT/$ver"
}

# =============================================================================
# Subcommand: upgrade
# =============================================================================
do_upgrade() {
    local pkg="$1"
    local update_network_service=0
    local all_demos=0
    local list_demos=0
    local -a requested_demos=()
    local -a selected_demos=()
    local -a selected_demo_units=()
    shift
    while [[ $# -gt 0 ]]; do
        case "$1" in
            --update-network-service) update_network_service=1; shift ;;
            --demo)
                [[ $# -ge 2 && -n "$2" ]] || { error "--demo requires a demo name"; return 1; }
                requested_demos+=("$2"); shift 2 ;;
            --demo=*)
                demo_name="${1#*=}"
                [[ -n "$demo_name" ]] || { error "--demo requires a demo name"; return 1; }
                requested_demos+=("$demo_name"); shift ;;
            --all-demos) all_demos=1; shift ;;
            --list-demos) list_demos=1; shift ;;
            *) error "Unknown argument: $1"; return 1 ;;
        esac
    done

    if [[ "$update_network_service" -eq 1 ]] && \
        [[ -e /etc/systemd/system/bodyos-smart-network.service || -L /etc/systemd/system/bodyos-smart-network.service ]] && \
        ! is_smart_network_unit /etc/systemd/system/bodyos-smart-network.service; then
        error "An existing systemd service with the same name does not belong to BodyOS; please check it first"
        return 1
    fi

    [[ -f "$pkg" ]] || { error "File not found: $pkg"; return 1; }
    verify_sdk_package_checksum "$pkg" || return 1

    # ---- 1. Extract to a temporary directory ----
    UPGRADE_TMP_DIR=$(mktemp -d)
    local tmp="$UPGRADE_TMP_DIR"
    tar xzf "$pkg" -C "$tmp" || { error "Extraction failed"; return 1; }

    # ---- 2. Locate the SDK source ----
    local sdk_src
    sdk_src=$(find "$tmp" -maxdepth 2 -name VERSION -type f -exec dirname {} \; | head -1)
    [[ -z "$sdk_src" ]] && { error "Archive is missing the VERSION file"; return 1; }

    local demo_root="$sdk_src/3rd-party-demo"
    if [[ "$list_demos" -eq 1 ]]; then
        list_demo_names "$demo_root"
        return 0
    fi

    local -a available_demos=()
    mapfile -t available_demos < <(list_demo_names "$demo_root")
    if [[ "$all_demos" -eq 1 ]]; then
        if [[ ${#available_demos[@]} -eq 0 ]]; then
            error "No optional demos available under $demo_root"
            return 1
        fi
        local candidate
        for candidate in "${available_demos[@]}"; do
            selected_demos+=("$candidate")
        done
    fi
    local demo_name existing found
    for demo_name in "${requested_demos[@]}"; do
        if [[ "$demo_name" == "all" ]]; then
            if [[ ${#available_demos[@]} -eq 0 ]]; then
                error "No optional demos available under $demo_root"
                return 1
            fi
            local candidate
            for candidate in "${available_demos[@]}"; do
                found=0
                if [[ ${#selected_demos[@]} -gt 0 ]]; then
                    for existing in "${selected_demos[@]}"; do
                        [[ "$existing" == "$candidate" ]] && found=1
                    done
                fi
                [[ "$found" -eq 0 ]] && selected_demos+=("$candidate")
            done
            continue
        fi
        if [[ ! "$demo_name" =~ ^[A-Za-z0-9][A-Za-z0-9._-]*$ ]]; then
            error "Invalid demo name: $demo_name"
            return 1
        fi
        if [[ ! -d "$demo_root/$demo_name" ]]; then
            error "Unknown demo '$demo_name'. Available demos: ${available_demos[*]:-(none)}"
            return 1
        fi
        found=0
        if [[ ${#selected_demos[@]} -gt 0 ]]; then
            for existing in "${selected_demos[@]}"; do
                [[ "$existing" == "$demo_name" ]] && found=1
            done
        fi
        [[ "$found" -eq 0 ]] && selected_demos+=("$demo_name")
    done

    local demo unit
    for demo in "${selected_demos[@]}"; do
        for unit in "$demo_root/$demo"/systemd/*.service; do
            [[ -f "$unit" ]] || continue
            unit=$(basename "$unit")
            found=0
            if [[ ${#selected_demo_units[@]} -gt 0 ]]; then
                for existing in "${selected_demo_units[@]}"; do
                    [[ "$existing" == "$unit" ]] && found=1
                done
            fi
            [[ "$found" -eq 0 ]] && selected_demo_units+=("$unit")
        done
    done

    # The upgrade script requires an existing valid version directory; for first-time installation use bodyos_sdk_install.sh to set up the user/configuration/services.
    local current_target current_ver
    current_target=$(readlink -f "$CURRENT_LINK" 2>/dev/null || true)
    current_ver=""
    if [[ -n "$current_target" && -d "$current_target" && -f "$current_target/VERSION" ]]; then
        current_ver=$(basename "$current_target")
        if [[ "$current_target" != "$DEPLOY_ROOT"/* || "$current_ver" != v[0-9]* ]] || \
            [[ "$(tr -d '\r\n ' < "$current_target/VERSION")" != "$current_ver" ]]; then
            current_ver=""
        fi
    fi
    if [[ -z "$current_ver" ]]; then
        error "No valid BodyOS SDK installation found at $CURRENT_LINK"
        error "First-time installation must use bodyos_sdk_install.sh from the extracted SDK directory:"
        error "  tar xzf $pkg && cd <extracted-sdk-dir> && sudo ./bodyos_sdk_install.sh"
        return 1
    fi

    if [[ "$update_network_service" -eq 1 ]]; then
        local new_unit="$sdk_src/systemd/bodyos-smart-network.service"
        local new_script="$sdk_src/systemd/scripts/bodyos-smart-network.sh"
        if [[ ! -f "$new_unit" || ! -f "$new_script" ]]; then
            error "Wired network service or script is missing from the SDK"
            return 1
        fi
        if [[ -e /etc/systemd/system/bodyos-smart-network.sh || -L /etc/systemd/system/bodyos-smart-network.sh ]] && \
            ! is_smart_network_script /etc/systemd/system/bodyos-smart-network.sh; then
            error "Unrecognized wired network script; please check: /etc/systemd/system/bodyos-smart-network.sh"
            return 1
        fi
    fi

    local new_ver
    new_ver=$(tr -d '\r\n ' < "$sdk_src/VERSION")
    [[ -z "$new_ver" ]] && { error "VERSION is empty"; return 1; }

    info "Upgrade target version: $new_ver"

    local dest="$DEPLOY_ROOT/$new_ver"
    [[ -d "$dest" ]] && { error "Version $new_ver already exists: $dest"; return 1; }

    # ---- 3. Copy to the version directory ----
    mkdir -p "$DEPLOY_ROOT"
    cp -r "$sdk_src" "$dest"
    rm -rf "$dest/3rd-party-demo"
    if [[ ${#selected_demos[@]} -gt 0 ]]; then
        info "Deploying optional demos into new version: ${selected_demos[*]}"
        for demo in "${selected_demos[@]}"; do
            demo_src="$demo_root/$demo"
            shopt -s dotglob nullglob
            for entry in "$demo_src"/*; do
                entry_name=$(basename "$entry")
                if [[ -d "$entry" ]]; then
                    mkdir -p "$dest/$entry_name"
                    cp -a "$entry/." "$dest/$entry_name/"
                else
                    cp -a "$entry" "$dest/$entry_name"
                fi
            done
            shopt -u dotglob nullglob
        done
    else
        info "No optional 3rd-party demos selected; skipping demo deployment"
    fi
    info "New version extracted to: $dest"

    # ---- 4. Sync systemd / udev / logrotate (if changed) ----
    local svc_changed=0
    for svc in bodyos-daemon.service bodyos-realtime-setup.service; do
        local new_svc="$dest/systemd/$svc"
        local old_svc="/etc/systemd/system/$svc"
        if [[ -f "$new_svc" ]] && [[ -f "$old_svc" ]]; then
            if ! diff -q "$new_svc" "$old_svc" >/dev/null 2>&1; then
                warn "$svc changed; updating automatically"
                cp "$new_svc" "$old_svc"
                svc_changed=1
            fi
        elif [[ -f "$new_svc" ]]; then
            cp "$new_svc" "$old_svc"
            svc_changed=1
        fi
    done

    if [[ -f "$dest/udev/99-bodyos.rules" ]] && \
       ! diff -q "$dest/udev/99-bodyos.rules" /etc/udev/rules.d/99-bodyos.rules >/dev/null 2>&1; then
        cp "$dest/udev/99-bodyos.rules" /etc/udev/rules.d/
        udevadm control --reload-rules
        udevadm trigger
    fi
    if [[ -f "$dest/logrotate/bodyos" ]] && \
       ! diff -q "$dest/logrotate/bodyos" /etc/logrotate.d/bodyos >/dev/null 2>&1; then
        cp "$dest/logrotate/bodyos" /etc/logrotate.d/bodyos
    fi

    [[ "$svc_changed" -eq 1 ]] && systemctl daemon-reload

    # ---- 5. Perform the switch (on failure, clean up the new version directory to avoid a dirty state) ----
    if ! switch_to "$new_ver"; then
        if [[ "$(readlink -f "$CURRENT_LINK" 2>/dev/null || true)" == "$dest" ]]; then
            error "Version switched; please check the monitor service. Keeping the current version directory $dest"
            return 1
        fi
        error "Switch failed; cleaning up the new version directory ..."

        # Restore the old systemd / udev / logrotate files (if they were touched)
        # Note: only restore systemd files here, because udev/logrotate rarely change
        if [[ "$svc_changed" -eq 1 ]]; then
            warn "systemd unit files were updated; please check manually:"
            warn "  /etc/systemd/system/bodyos-daemon.service"
            warn "  /etc/systemd/system/bodyos-realtime-setup.service"
        fi

        # Delete the new version directory that was just copied
        rm -rf "$dest"
        info "Cleaned up: $dest"

        error "Upgrade failed. The previous version ($(basename "$(readlink -f "$CURRENT_LINK" 2>/dev/null)") ) is still running"
        error "Please investigate and retry:"
        error "  journalctl -u bodyos-daemon -n 50 --no-pager"
        return 1
    fi

    # The network component is updated only when explicitly requested, and started after the version switch succeeds.
    if [[ "$update_network_service" -eq 1 ]]; then
        info "Syncing wired network service (--update-network-service) ..."
        if [[ -f /etc/systemd/system/bodyos-smart-network.service ]]; then
            local net_pid
            net_pid="$(systemctl show --property=MainPID --value bodyos-smart-network.service 2>/dev/null || true)"
            if ! stop_bodyos_unit bodyos-smart-network.service; then
                warn "systemctl stop bodyos-smart-network.service failed or timed out; stopping process directly"
                terminate_pid "$net_pid" 5 || warn "Network monitor process $net_pid is still running"
            fi
        fi
        install -o root -g root -m 755 "$dest/systemd/scripts/bodyos-smart-network.sh" /etc/systemd/system/bodyos-smart-network.sh
        install -o root -g root -m 644 "$dest/systemd/bodyos-smart-network.service" /etc/systemd/system/bodyos-smart-network.service
        systemctl daemon-reload
        systemctl enable bodyos-smart-network.service
        systemctl restart bodyos-smart-network.service
        info "Wired network monitor service enabled"
    else
        info "Skipping wired network service update (add --update-network-service to update it)"
    fi

    # ---- Clean up BodyOS services no longer provided by the new version ----
    # Units installed by the old version but absent from the new version's systemd/: disable and delete them to avoid leftover stale services pointing to current.
    local dropped=()
    local unit_name
    while IFS= read -r unit_name; do
        [[ -n "$unit_name" ]] || continue
        [[ -f "$dest/systemd/$unit_name" ]] || dropped+=("$unit_name")
    done < <(list_bodyos_units content)
    if [[ ${#dropped[@]} -gt 0 ]]; then
        info "Removing BodyOS services not provided by $new_ver: ${dropped[*]}"
        for unit_name in "${dropped[@]}"; do
            local dropped_pid
            dropped_pid="$(systemctl show --property=MainPID --value "$unit_name" 2>/dev/null || true)"
            systemctl disable "$unit_name" 2>/dev/null || true
            if ! stop_bodyos_unit "$unit_name"; then
                warn "systemctl stop $unit_name failed or timed out; stopping process directly"
                terminate_pid "$dropped_pid" 5 || warn "Dropped service process $dropped_pid is still running"
            fi
            rm -f "/etc/systemd/system/$unit_name"
            if [[ "$unit_name" == "bodyos-smart-network.service" ]]; then
                rm -f /etc/systemd/system/bodyos-smart-network.sh
            fi
            systemctl reset-failed "$unit_name" 2>/dev/null || true
        done
        remove_unit_links "${dropped[@]}" || true
        systemctl daemon-reload || true
    fi

    # ---- Deploy selected optional 3rd-party demo units ----
    if [[ ${#selected_demos[@]} -gt 0 ]]; then
        if [[ ${#selected_demo_units[@]} -gt 0 ]]; then
            info "Installing systemd units for optional demos: ${selected_demo_units[*]}"
            for unit_name in "${selected_demo_units[@]}"; do
                install -o root -g root -m 0644 "$dest/systemd/$unit_name" "/etc/systemd/system/$unit_name"
            done
            systemctl daemon-reload
        fi
        if [[ ${#selected_demo_units[@]} -gt 0 ]]; then
            for unit_name in "${selected_demo_units[@]}"; do
                if systemctl enable "$unit_name" && systemctl restart "$unit_name"; then
                    sleep 1
                    if systemctl is-active --quiet "$unit_name"; then
                        ok "Demo service enabled and started: $unit_name"
                    else
                        warn "Demo service $unit_name is not active; check: journalctl -u $unit_name -n 50 --no-pager"
                    fi
                else
                    warn "Demo service $unit_name failed to start; check: journalctl -u $unit_name -n 50 --no-pager"
                fi
            done
        fi
    else
        info "No optional 3rd-party demos selected; no demo services deployed"
    fi

    # ---- 6. Clean up old versions (keep current + previous) ----
    local versions count
    versions=$(ls -1 "$DEPLOY_ROOT" | grep -E '^v[0-9]' | sort -V)
    count=$(echo "$versions" | wc -l)
    if [[ "$count" -gt "$KEEP_VERSIONS" ]]; then
        echo "$versions" | head -n $((count - KEEP_VERSIONS)) | while read -r old; do
            info "Removing old version: $old"
            rm -rf "$DEPLOY_ROOT/$old"
        done
    fi

    ok "Upgrade complete: $new_ver is now active"
}

# =============================================================================
# Main entry point
# =============================================================================
DRY_RUN=0

if [[ "${1:-}" == "--root" ]]; then
    if [[ $# -lt 3 || "$2" != /* ]]; then
        error "--root requires an absolute path and a subcommand"
        exit 1
    fi
    DEPLOY_ROOT=$(readlink -m -- "$2")
    if [[ "$DEPLOY_ROOT" == "/" ]]; then
        error "Cannot use / as the deploy root"
        exit 1
    fi
    CURRENT_LINK="$DEPLOY_ROOT/current"
    shift 2
    if [[ "${1:-}" != "--uninstall" && "${1:-}" != "--dry-run" ]]; then
        error "Custom --root currently supports uninstall only"
        exit 1
    fi
fi

case "${1:-}" in
    --list)          list_versions ;;
    --rollback)      do_rollback "" ;;
    --rollback-to)   do_rollback "${2:-}" ;;
    --uninstall)     shift; do_uninstall "$@" ;;
    --dry-run)
        DRY_RUN=1
        shift
        [[ "${1:-}" == "--uninstall" ]] || { error "--dry-run must be used with --uninstall"; exit 1; }
        shift
        do_uninstall "$@" ;;
    -h|--help)       sed -n '/^# Usage/,/^# ===/p' "$0" | sed 's/^# \?//' ;;
    "")              error "Usage: $0 <sdk-vX.Y.Z-0xadler32.tar.gz> [--demo <name>...|--all-demos|--list-demos] [--update-network-service] | --rollback | --rollback-to vX.Y.Z | --list | --uninstall"; exit 1 ;;
    *)               do_upgrade "$@" ;;
esac
