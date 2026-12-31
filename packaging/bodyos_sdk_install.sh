#!/bin/bash
# =============================================================================
# bodyos_sdk_install.sh —— BodyOS SDK first-time install script
#
# Layout:
#   /opt/bodyos/vX.Y.Z/        ← version directory
#   /opt/bodyos/current -> vX.Y.Z
#   /etc/bodyos/daemon.conf    ← user config (untouched by upgrades)
#   /var/log/bodyos/           ← logs (untouched by upgrades)
#   /run/bodyos/               ← runtime (untouched by upgrades)
#
# Usage:
#   sudo ./bodyos_sdk_install.sh [options]
#
# Options:
#   --root <path>          Deploy root, default /opt/bodyos
#   --demo <name>          Deploy one optional 3rd-party demo (repeatable; on an existing same-version install, adds the demo without reinstalling the SDK)
#   --all-demos            Deploy all optional 3rd-party demos
#   --list-demos           List optional demos available in this package and exit
#   --no-python            Skip the Python SDK
#   --no-systemd           Skip systemd deployment
#   --no-user              Skip user/group creation
#   --dry-run              Print actions without executing
#   -h, --help             Show help
# =============================================================================
set -euo pipefail

DEPLOY_ROOT="/opt/bodyos"
INSTALL_PYTHON=1
INSTALL_SYSTEMD=1
CREATE_USER=1
DRY_RUN=0
ALL_DEMOS=0
LIST_DEMOS=0
REQUESTED_DEMOS=()
DEPLOY_DEMOS=()
DEMO_UNITS=()

RED='\033[0;31m'; GREEN='\033[0;32m'; YELLOW='\033[1;33m'; BLUE='\033[0;34m'; NC='\033[0m'
info()  { echo -e "${BLUE}[INFO]${NC} $*"; }
ok()    { echo -e "${GREEN}[ OK ]${NC} $*"; }
warn()  { echo -e "${YELLOW}[WARN]${NC} $*"; }
error() { echo -e "${RED}[FAIL]${NC} $*" >&2; }
run()   { if [[ "$DRY_RUN" -eq 1 ]]; then echo "  [dry-run] $*"; else "$@"; fi; }

list_demo_names() {
    local dir name
    [[ -d "$DEMO_ROOT" ]] || return 0
    for dir in "$DEMO_ROOT"/*; do
        [[ -d "$dir" && ! -L "$dir" ]] || continue
        name=$(basename "$dir")
        [[ "$name" == .* ]] && continue
        printf '%s\n' "$name"
    done | sort
}

add_selected_demo() {
    local candidate="$1" existing
    if [[ ${#DEPLOY_DEMOS[@]} -gt 0 ]]; then
        for existing in "${DEPLOY_DEMOS[@]}"; do
            [[ "$existing" == "$candidate" ]] && return 0
        done
    fi
    DEPLOY_DEMOS+=("$candidate")
}

resolve_demos() {
    local -a available=()
    mapfile -t available < <(list_demo_names)
    if [[ "$ALL_DEMOS" -eq 1 ]]; then
        if [[ ${#available[@]} -eq 0 ]]; then
            error "No optional demos available under $DEMO_ROOT"
            exit 1
        fi
        local candidate
        for candidate in "${available[@]}"; do
            add_selected_demo "$candidate"
        done
        return 0
    fi
    local name candidate
    for name in "${REQUESTED_DEMOS[@]}"; do
        if [[ "$name" == "all" ]]; then
            if [[ ${#available[@]} -eq 0 ]]; then
                error "No optional demos available under $DEMO_ROOT"
                exit 1
            fi
            for candidate in "${available[@]}"; do
                add_selected_demo "$candidate"
            done
            continue
        fi
        if [[ ! "$name" =~ ^[A-Za-z0-9][A-Za-z0-9._-]*$ ]]; then
            error "Invalid demo name: $name"
            exit 1
        fi
        if [[ ! -d "$DEMO_ROOT/$name" ]]; then
            error "Unknown demo '$name'. Available demos: ${available[*]:-(none)}"
            exit 1
        fi
        add_selected_demo "$name"
    done
}

add_demo_unit() {
    local candidate="$1" existing
    if [[ ${#DEMO_UNITS[@]} -gt 0 ]]; then
        for existing in "${DEMO_UNITS[@]}"; do
            [[ "$existing" == "$candidate" ]] && return 0
        done
    fi
    DEMO_UNITS+=("$candidate")
}

collect_demo_units() {
    DEMO_UNITS=()
    local demo unit
    if [[ ${#DEPLOY_DEMOS[@]} -eq 0 ]]; then
        return 0
    fi
    for demo in "${DEPLOY_DEMOS[@]}"; do
        for unit in "$DEMO_ROOT/$demo"/systemd/*.service; do
            [[ -f "$unit" ]] || continue
            add_demo_unit "$(basename "$unit")"
        done
    done
}

copy_demo_payloads() {
    local target_dir="$1" demo demo_src entry entry_name
    [[ ${#DEPLOY_DEMOS[@]} -gt 0 ]] || return 0
    info "Deploying optional demos into version directory: ${DEPLOY_DEMOS[*]}"
    for demo in "${DEPLOY_DEMOS[@]}"; do
        demo_src="$DEMO_ROOT/$demo"
        shopt -s dotglob nullglob
        for entry in "$demo_src"/*; do
            entry_name=$(basename "$entry")
            if [[ -d "$entry" ]]; then
                run mkdir -p "$target_dir/$entry_name"
                run cp -a "$entry/." "$target_dir/$entry_name/"
            else
                run cp -a "$entry" "$target_dir/$entry_name"
            fi
        done
        shopt -u dotglob nullglob
    done
}

install_demo_units() {
    local demo src unit dst
    [[ ${#DEPLOY_DEMOS[@]} -gt 0 ]] || return 0
    info "Deploying systemd units for optional demos: ${DEPLOY_DEMOS[*]}"
    for demo in "${DEPLOY_DEMOS[@]}"; do
        for src in "$DEMO_ROOT/$demo"/systemd/*.service; do
            [[ -f "$src" ]] || continue
            unit=$(basename "$src")
            dst="/etc/systemd/system/$unit"
            if [[ "$DEPLOY_ROOT" != "/opt/bodyos" ]]; then
                if [[ "$DRY_RUN" -eq 0 ]]; then
                    sed "s|/opt/bodyos|$DEPLOY_ROOT|g" "$src" > "$dst"
                else
                    echo "  [dry-run] sed /opt/bodyos -> $DEPLOY_ROOT, $src -> $dst"
                fi
            else
                run install -o root -g root -m 0644 "$src" "$dst"
            fi
        done
    done
}

start_demo_services() {
    [[ ${#DEMO_UNITS[@]} -gt 0 ]] || return 0
    local unit
    info "Enabling and starting optional demo services: ${DEMO_UNITS[*]}"
    for unit in "${DEMO_UNITS[@]}"; do
        if run systemctl enable "$unit" && run systemctl restart "$unit"; then
            if [[ "$DRY_RUN" -eq 0 ]]; then
                sleep 1
            fi
            if [[ "$DRY_RUN" -eq 1 ]] || systemctl is-active --quiet "$unit"; then
                ok "Demo service enabled and started: $unit"
            else
                warn "Demo service $unit is not active; check: journalctl -u $unit -n 50 --no-pager"
            fi
        else
            warn "Demo service $unit failed to start; check: journalctl -u $unit -n 50 --no-pager"
        fi
    done
}

usage() {
    sed -n '/^# Usage/,/^# ===/p' "$0" | sed 's/^# \?//'
    exit 0
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --root)
            [[ $# -ge 2 && "$2" == /* ]] || { error "--root requires an absolute path"; exit 1; }
            DEPLOY_ROOT=$(readlink -m -- "$2")
            [[ "$DEPLOY_ROOT" != "/" ]] || { error "Cannot use / as the deploy root"; exit 1; }
            shift 2 ;;
        --demo)
            [[ $# -ge 2 && -n "$2" ]] || { error "--demo requires a demo name"; exit 1; }
            REQUESTED_DEMOS+=("$2"); shift 2 ;;
        --demo=*)
            demo_name="${1#*=}"
            [[ -n "$demo_name" ]] || { error "--demo requires a demo name"; exit 1; }
            REQUESTED_DEMOS+=("$demo_name"); shift ;;
        --all-demos)   ALL_DEMOS=1; shift ;;
        --list-demos)  LIST_DEMOS=1; shift ;;
        --no-python)   INSTALL_PYTHON=0; shift ;;
        --no-systemd)  INSTALL_SYSTEMD=0; shift ;;
        --no-user)     CREATE_USER=0; shift ;;
        --dry-run)     DRY_RUN=1; shift ;;
        -h|--help)     usage ;;
        *) error "Unknown argument: $1"; usage ;;
    esac
done

# ---- Locate SDK ----
SDK_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DEMO_ROOT="$SDK_DIR/3rd-party-demo"

if [[ "$LIST_DEMOS" -eq 1 ]]; then
    list_demo_names
    exit 0
fi

if [[ "$DRY_RUN" -eq 0 && "$EUID" -ne 0 ]]; then
    error "Please run with sudo"
    exit 1
fi

[[ ! -f "$SDK_DIR/VERSION" ]] && { error "Cannot find $SDK_DIR/VERSION"; exit 1; }
SDK_VERSION=$(tr -d '\r\n ' < "$SDK_DIR/VERSION")
[[ -z "$SDK_VERSION" ]] && { error "VERSION file is empty"; exit 1; }
[[ "$SDK_VERSION" =~ ^v[0-9][a-zA-Z0-9._+-]*$ ]] || { error "Invalid SDK version: $SDK_VERSION"; exit 1; }

resolve_demos
collect_demo_units

info "SDK version:   $SDK_VERSION"
info "Deploy root:   $DEPLOY_ROOT"
info "SDK directory: $SDK_DIR"
info "Optional demos: ${DEPLOY_DEMOS[*]:-none}"

VERSION_DIR="$DEPLOY_ROOT/$SDK_VERSION"
CURRENT_LINK="$DEPLOY_ROOT/current"

# ---- Prevent overwriting an existing install or services left by a failed attempt ----
if [[ -e "$CURRENT_LINK" || -L "$CURRENT_LINK" || -e "$VERSION_DIR" || -L "$VERSION_DIR" ]]; then
    current_target=""
    current_target_ver=""
    if [[ -L "$CURRENT_LINK" || -d "$CURRENT_LINK" ]]; then
        current_target=$(readlink -f "$CURRENT_LINK" 2>/dev/null || true)
    fi
    if [[ -n "$current_target" && "$current_target" == "$DEPLOY_ROOT"/* && -d "$current_target" && -f "$current_target/VERSION" ]]; then
        current_target_ver=$(tr -d '\r\n ' < "$current_target/VERSION")
    fi
    if [[ "$current_target_ver" == "$SDK_VERSION" ]]; then
        if [[ ${#DEPLOY_DEMOS[@]} -eq 0 ]]; then
            error "SDK $SDK_VERSION is already installed at $current_target"
            error "To add optional demos, rerun with --demo <name> or --all-demos."
            exit 1
        fi
        info "SDK $SDK_VERSION is already installed; adding optional demos: ${DEPLOY_DEMOS[*]}"
        copy_demo_payloads "$current_target"
        if [[ "$INSTALL_SYSTEMD" -eq 1 ]]; then
            install_demo_units
            if [[ "$DRY_RUN" -eq 0 ]]; then
                systemctl daemon-reload
            fi
            start_demo_services
        else
            warn "systemd skipped; demo files were copied but demo services were not installed or started"
        fi
        ok "Optional demos added to SDK $SDK_VERSION"
        exit 0
    fi
    error "Existing installation or leftover version detected; the installer will not overwrite: $DEPLOY_ROOT"
    if [[ -n "$current_target_ver" && "$current_target_ver" != "$SDK_VERSION" ]]; then
        error "Installed version is $current_target_ver but this package is $SDK_VERSION; use bodyos_sdk_upgrade.sh to upgrade or extract the matching SDK package."
    else
        error "To upgrade use bodyos_sdk_upgrade.sh; to reinstall, uninstall first"
    fi
    exit 1
fi
for svc in bodyos-daemon.service bodyos-realtime-setup.service sensor-monitor-server.service bodyos-smart-network.service; do
    if [[ -e "/etc/systemd/system/$svc" || -L "/etc/systemd/system/$svc" ]]; then
        error "Existing service /etc/systemd/system/$svc detected; uninstall or check it first"
        exit 1
    fi
    if [[ "$INSTALL_SYSTEMD" -eq 1 && "$DRY_RUN" -eq 0 ]] && systemctl is-active --quiet "$svc"; then
        error "$svc is running; uninstall or check the existing deployment first"
        exit 1
    fi
done
# Older versions may have installed services not in this list (e.g. bodyos-power-manager.service); scan for leftovers by name and ExecStart as well.
for residual_unit in /etc/systemd/system/*.service; do
    [[ -e "$residual_unit" || -L "$residual_unit" ]] || continue
    residual_name=$(basename "$residual_unit")
    case "$residual_name" in
        bodyos-daemon.service|bodyos-realtime-setup.service|sensor-monitor-server.service|bodyos-smart-network.service) continue ;;
    esac
    if [[ "$residual_name" == bodyos-*.service ]] || \
        { [[ -f "$residual_unit" && ! -L "$residual_unit" ]] && grep -Fq "ExecStart=$DEPLOY_ROOT/current/" "$residual_unit"; }; then
        error "Existing BodyOS service $residual_unit detected; uninstall or remove it first"
        exit 1
    fi
done
# Residual systemd enablement symlinks (*.wants / *.requires) also block installation.
for unit_dir in /etc/systemd/system/*.wants /etc/systemd/system/*.requires; do
    [[ -d "$unit_dir" ]] || continue
    for residual_link in "$unit_dir"/*; do
        [[ -L "$residual_link" ]] || continue
        residual_name=$(basename "$residual_link")
        if [[ "$residual_name" == bodyos-*.service || "$residual_name" == bodyos.service || \
            "$residual_name" == sensor-monitor-server.service ]]; then
            error "Existing BodyOS service link $residual_link detected; uninstall or remove it first"
            exit 1
        fi
    done
done
if [[ "$INSTALL_SYSTEMD" -eq 1 ]]; then
    if [[ ! -x "$SDK_DIR/bin/bodyos-daemon-ready-check" ]]; then
        error "SDK is missing the daemon readiness check program: $SDK_DIR/bin/bodyos-daemon-ready-check"
        exit 1
    fi
    network_unit="$SDK_DIR/systemd/bodyos-smart-network.service"
    network_script="$SDK_DIR/systemd/scripts/bodyos-smart-network.sh"
    if [[ -f "$network_unit" || -f "$network_script" ]]; then
        if [[ ! -f "$network_unit" || ! -f "$network_script" ]]; then
            error "Wired network service or script is missing from the SDK"
            exit 1
        fi
        if [[ -e /etc/systemd/system/bodyos-smart-network.sh || -L /etc/systemd/system/bodyos-smart-network.sh ]]; then
            error "Wired network script already exists; please check: /etc/systemd/system/bodyos-smart-network.sh"
            exit 1
        fi
    fi
fi

# ---- 1. Deploy files into the version directory ----
info "Deploying files to $VERSION_DIR ..."
run mkdir -p "$VERSION_DIR"
run cp "$SDK_DIR/VERSION" "$VERSION_DIR/"

for d in bin lib include python cmake systemd udev logrotate examples; do
    if [[ -d "$SDK_DIR/$d" ]]; then
        run cp -r "$SDK_DIR/$d" "$VERSION_DIR/"
    fi
done
[[ -f "$SDK_DIR/NEWS" ]] && run cp "$SDK_DIR/NEWS" "$VERSION_DIR/"
copy_demo_payloads "$VERSION_DIR"
ok "Files deployed"

# ---- 2. User/groups ----
if [[ "$CREATE_USER" -eq 1 ]]; then
    if ! id bodyos >/dev/null 2>&1; then
        info "Creating user bodyos ..."
        run useradd -r -s /usr/sbin/nologin bodyos
    fi
    for grp in dialout spi gpio; do
        if ! getent group "$grp" >/dev/null 2>&1; then
            info "Creating group $grp ..."
            run groupadd "$grp"
        fi
        if ! id -nG bodyos | tr ' ' '\n' | grep -qx "$grp"; then
            info "Adding bodyos to group $grp ..."
            run usermod -aG "$grp" bodyos
        fi
    done
    ok "User/group configured"
fi

# ---- 3. User configuration directory (preserved on upgrade) ----
if [[ ! -d /etc/bodyos ]]; then
    info "Creating /etc/bodyos/ ..."
    run mkdir -p /etc/bodyos
fi
if [[ ! -e /etc/bodyos/daemon.conf && ! -L /etc/bodyos/daemon.conf ]]; then
    daemon_config="$SDK_DIR/systemd/daemon.conf"
    if [[ ! -f "$daemon_config" ]]; then
        error "Default daemon config not found: $daemon_config"
        exit 1
    fi
    info "Installing default /etc/bodyos/daemon.conf ..."
    run cp "$daemon_config" /etc/bodyos/daemon.conf
fi

# ---- 4. Runtime/log directories ----
run mkdir -p /run/bodyos /var/log/bodyos
run chown bodyos:bodyos /run/bodyos /var/log/bodyos
run chmod 0770 /run/bodyos
run chmod 0750 /var/log/bodyos

# ---- 5. Python SDK: decrypt -> compile .pyc -> deploy ----
if [[ "$INSTALL_PYTHON" -eq 1 ]]; then
    if ! command -v python3 >/dev/null 2>&1; then
        warn "python3 not found; skipping Python SDK"
    elif [[ ! -f "$VERSION_DIR/python/bodyos.enc" ]]; then
        warn "$VERSION_DIR/python/bodyos.enc not found; skipping"
    else
        info "Decrypting and compiling Python SDK (target Python $(python3 -c 'import sys; print(f"{sys.version_info.major}.{sys.version_info.minor}")')) ..."
        PY_SITE=$(python3 -c "import sysconfig; print(sysconfig.get_path('purelib'))")

        TMP_PY=$(mktemp -d)
        trap 'rm -rf "$TMP_PY"' EXIT

        if [[ "$DRY_RUN" -eq 0 ]]; then
            if ! "$VERSION_DIR/bin/bodyos_crypto" decrypt \
                "$VERSION_DIR/python/bodyos.enc" "$TMP_PY"; then
                error "Python SDK decryption failed"
                rm -rf "$TMP_PY"
                exit 1
            fi

            # Validate the decrypted output: it must contain a bodyos/ subdirectory
            if [[ ! -d "$TMP_PY/bodyos" ]]; then
                error "bodyos/ not found after decryption: $TMP_PY/bodyos/"
                error "Possible causes:"
                error "  1. bodyos.enc was encrypted with an older bodyos_crypto (no top-level bodyos/ directory)"
                error "  2. Key mismatch (bodyos_crypto was modified)"
                error "  3. File is corrupted"
                error "Please re-run package_sdk.sh to build a new SDK"
                rm -rf "$TMP_PY"
                exit 1
            fi

            python3 -m compileall -b -q "$TMP_PY/bodyos"
            find "$TMP_PY/bodyos" -name "*.py" -delete

            rm -rf "$PY_SITE/bodyos"
            cp -r "$TMP_PY/bodyos" "$PY_SITE/"
        else
            echo "  [dry-run] decrypt + compile + install to $PY_SITE/bodyos"
        fi

        rm -rf "$TMP_PY"
        trap - EXIT
        ok "Python SDK deployed (.pyc only): $PY_SITE/bodyos"
    fi
fi

# ---- 6. systemd / udev / logrotate / networkmanager ----
systemd_src_dir="$VERSION_DIR/systemd"
if [[ "$DRY_RUN" -eq 1 ]]; then
    systemd_src_dir="$SDK_DIR/systemd"
fi
if [[ "$INSTALL_SYSTEMD" -eq 1 ]]; then
    info "Deploying systemd / udev / logrotate ..."
    for svc in bodyos-daemon.service bodyos-realtime-setup.service sensor-monitor-server.service; do
        src="$systemd_src_dir/$svc"
        dst="/etc/systemd/system/$svc"
        if [[ -f "$src" ]]; then
            if [[ "$DEPLOY_ROOT" != "/opt/bodyos" ]]; then
                # Custom root: replace paths
                if [[ "$DRY_RUN" -eq 0 ]]; then
                    sed "s|/opt/bodyos|$DEPLOY_ROOT|g" "$src" > "$dst"
                else
                    echo "  [dry-run] sed /opt/bodyos -> $DEPLOY_ROOT, $src -> $dst"
                fi
            else
                run cp "$src" "$dst"
            fi
        fi
    done

    install_demo_units

    if [[ -f "$systemd_src_dir/sensor-monitor.conf" && ! -e /etc/bodyos/sensor-monitor.conf ]]; then
        run cp "$systemd_src_dir/sensor-monitor.conf" /etc/bodyos/sensor-monitor.conf
    fi

    [[ -f "$VERSION_DIR/udev/99-bodyos.rules" ]] && \
        run cp "$VERSION_DIR/udev/99-bodyos.rules" /etc/udev/rules.d/
    [[ -f "$VERSION_DIR/logrotate/bodyos" ]] && \
        run cp "$VERSION_DIR/logrotate/bodyos" /etc/logrotate.d/bodyos

    if [[ "$DRY_RUN" -eq 0 ]]; then
        systemctl daemon-reload
        udevadm control --reload-rules
        udevadm trigger
    fi
    ok "systemd / udev / logrotate deployed"
fi

# ---- 6.1 Deploy wired network service ----
if [[ "$INSTALL_SYSTEMD" -eq 1 && -f "$systemd_src_dir/bodyos-smart-network.service" && -f "$systemd_src_dir/scripts/bodyos-smart-network.sh" ]]; then
    run install -o root -g root -m 755 "$systemd_src_dir/scripts/bodyos-smart-network.sh" /etc/systemd/system/bodyos-smart-network.sh
    run install -o root -g root -m 644 "$systemd_src_dir/bodyos-smart-network.service" /etc/systemd/system/bodyos-smart-network.service
    run systemctl daemon-reload
    run systemctl enable --now bodyos-smart-network.service
    info "Wired network monitor service enabled"
elif [[ "$INSTALL_SYSTEMD" -eq 0 && -f "$SDK_DIR/systemd/bodyos-smart-network.service" ]]; then
    warn "systemd skipped; the wired network auto-switch service will not start"
fi

# ---- 7. current symlink ----
info "Creating $CURRENT_LINK -> $SDK_VERSION ..."
run ln -sfn "$VERSION_DIR" "$CURRENT_LINK"
ok "Symlink created"

# ---- 7.1 Global command PATH (login shells can run tools in current/bin directly) ----
PROFILE_FILE="/etc/profile.d/bodyos.sh"
info "Writing command PATH profile: $PROFILE_FILE ..."
if [[ "$DRY_RUN" -eq 1 ]]; then
    echo "  [dry-run] write $PROFILE_FILE with $CURRENT_LINK/bin in PATH"
else
    mkdir -p /etc/profile.d
    cat > "$PROFILE_FILE" <<EOF
# BodyOS SDK tools
case ":\$PATH:" in
    *":$CURRENT_LINK/bin:"*) ;;
    *) export PATH="$CURRENT_LINK/bin:\$PATH" ;;
esac
EOF
    chmod 0644 "$PROFILE_FILE"
fi
ok "Command PATH profile deployed"

# ---- 8. Start services ----
if [[ "$INSTALL_SYSTEMD" -eq 1 ]]; then
    info "Enabling bodyos-daemon at boot ..."
    run systemctl enable bodyos-daemon.service || {
        error "Enable failed; installed files were kept, please check the systemd configuration"
        if ! run systemctl disable --now bodyos-daemon.service; then
            error "Cannot stop or disable bodyos-daemon; please check manually"
        fi
        exit 1
    }
    info "Starting bodyos-daemon ..."
    run systemctl restart bodyos-daemon.service || {
        error "Start command failed; installed files were kept: journalctl -u bodyos-daemon -n 50 --no-pager"
        if ! run systemctl disable --now bodyos-daemon.service; then
            error "Cannot stop or disable bodyos-daemon; please check manually"
        fi
        exit 1
    }
    if [[ "$DRY_RUN" -eq 0 ]]; then
        ready=0
        ready_deadline=$((SECONDS + 30))
        while (( SECONDS < ready_deadline )); do
            if daemon_pid=$(systemctl show --property=MainPID --value bodyos-daemon.service) && \
                [[ "$daemon_pid" =~ ^[1-9][0-9]*$ ]] && \
                systemctl is-active --quiet bodyos-daemon.service && \
                "$CURRENT_LINK/bin/bodyos-daemon-ready-check" "$daemon_pid" >/dev/null 2>&1 && \
                [[ "$(systemctl show --property=MainPID --value bodyos-daemon.service)" == "$daemon_pid" ]] && \
                systemctl is-active --quiet bodyos-daemon.service; then
                ready=1
                break
            fi
            sleep 1
        done
        if [[ "$ready" -eq 0 ]]; then
            error "daemon IPC was not ready within the wait period; installed files and current were kept"
            if daemon_pid=$(systemctl show --property=MainPID --value bodyos-daemon.service) && \
                [[ "$daemon_pid" =~ ^[1-9][0-9]*$ ]]; then
                "$CURRENT_LINK/bin/bodyos-daemon-ready-check" "$daemon_pid" || \
                    error "daemon readiness check failed"
            else
                error "daemon has no running main process"
            fi
            error "Please check: journalctl -u bodyos-daemon -n 50 --no-pager"
            if ! systemctl disable --now bodyos-daemon.service; then
                error "Cannot stop or disable bodyos-daemon; please check manually"
            fi
            exit 1
        fi
        ok "bodyos-daemon control and streaming IPC are ready"
    fi

    if [[ -f "$systemd_src_dir/sensor-monitor-server.service" ]]; then
        info "Enabling and starting sensor-monitor-server ..."
        run systemctl enable sensor-monitor-server.service || {
            error "Failed to enable monitor service at boot; daemon and installed files were kept"
            exit 1
        }
        run systemctl restart sensor-monitor-server.service || {
            error "Monitor service failed to start; daemon and installed files were kept: journalctl -u sensor-monitor-server.service -n 50 --no-pager"
            exit 1
        }
        if [[ "$DRY_RUN" -eq 0 ]]; then
            sleep 1
            if ! systemctl is-active --quiet sensor-monitor-server.service; then
                error "Monitor service is not running; daemon and installed files were kept: journalctl -u sensor-monitor-server.service -n 50 --no-pager"
                exit 1
            fi
        fi
    fi

    start_demo_services
fi

echo
ok "=============================================="
ok "BodyOS SDK $SDK_VERSION installed"
ok "=============================================="
info "Deploy root:     $DEPLOY_ROOT"
info "Current version: $CURRENT_LINK -> $SDK_VERSION"
info "User config:     /etc/bodyos/daemon.conf"
info "Monitor config:  /etc/bodyos/sensor-monitor.conf"
info "Optional demos:  ${DEPLOY_DEMOS[*]:-none}"
info "Log directory:   /var/log/bodyos/"
echo
info "Common commands:"
echo "  bodyos-daemon --version"
echo "  systemctl status bodyos-daemon"
echo "  journalctl -u bodyos-daemon -f"
echo "  Upgrade: sudo ./bodyos_sdk_upgrade.sh <new-sdk-vX.Y.Z-0xadler32.tar.gz>"
