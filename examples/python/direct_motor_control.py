# ==============================================================================
# @file        direct_motor_control.py
# @brief       Motor low-level direct control demo
# @author      Dennis Xie <xiezhaoli@roboct.com>
# @copyright   Copyright (c) 2026 Ascentiz / Roboct. All rights reserved.
#
# Features:
#   1. Take over gait control of the low-level driver (gait_mode = 1).
#   2. Enable specified motors.
#   3. Demonstrate TORQUE control (VELOCITY/POSITION are temporarily disabled in the SDK).
#   4. Support -r for read-only mode, -n to specify motors, -v to specify control values,
#      -t to specify control duration in seconds (default: 5.0), -f/--freq to specify
#      control frequency in Hz (default: 100, range: 100-500), and optional
#      -c/--cpu CPU affinity (for example: --cpu 2,3).
#   5. Include software and hardware level safety limits and exit protection.
# =============================================================================
import os
import sys
import time
import math
import signal
import argparse
import struct

from bodyos import (
    BodyClient, 
    BodyOsError, 
    ErrorCode,
    WorkMode, 
    DriverControlMode,
    DriverConfigIndex,
    work_mode_to_string,
    direct_control_exit_reason_to_string,
    print_work_mode_denied_reason
)
from bodyos.client import MsgType

# Global flag for gracefully capturing Ctrl+C interrupts
g_running = True

def signal_handler(sig, frame):
    global g_running
    print(f"\nInterrupt signal ({sig}) received. Stopping motors...")
    g_running = False

def print_usage():
    print("Usage: python direct_motor_control.py [options]\n")
    print("Options:")
    print("  -h, --help            Show this help message")
    print("  -m, --mode <int>      Control mode: 0=TORQUE (1=VELOCITY and 2=POSITION are temporarily disabled)")
    print("  -n, --node <int>      Node mask (1=HipL, 2=HipR, 3=KneeL, 4=KneeR, 15=All. default: 15)")
    print("  -v, --value <float>   Target control value (default: 0.1)")
    print("                        - Speed limit: [-40.0, 40.0] turn/s")
    print("                        - Pos limit:   [-32.0, 32.0] turns")
    print("                        - Torque limit:[-2.0, 2.0] Nm")
    print("  -t, --time <float>    Control duration in seconds (default: 5.0)")
    print("  -f, --freq <int>      Control frequency in Hz (default: 100, range: 100-500)")
    print("  -c, --cpu <list>      Optional CPU affinity, e.g. 2 or 2,3")
    print("  -r, --read            Read current motor control mode and exit\n")
    print("Example:")
    print("  python direct_motor_control.py -m 0 -n 1 -v 2.0")
    print("  python direct_motor_control.py -m 0 -n 15 -v 1.0 -t 10 --cpu 2,3")
    print("  python direct_motor_control.py -m 0 -n 15 -v 1.0 -f 250")
    print("  python direct_motor_control.py -r")


def apply_cpu_affinity(cpu_list):
    try:
        cpus = {int(token) for token in cpu_list.split(",")}
    except ValueError:
        print(f"[WARN] Invalid CPU list: {cpu_list} (expected e.g. 2 or 2,3)")
        return
    if not cpus or any(cpu < 0 for cpu in cpus):
        print(f"[WARN] Invalid CPU list: {cpu_list} (expected e.g. 2 or 2,3)")
        return
    if not hasattr(os, "sched_setaffinity"):
        print("[WARN] CPU affinity is only supported on Linux")
        return
    try:
        os.sched_setaffinity(0, cpus)
    except OSError as exc:
        print(f"[WARN] Failed to bind CPU affinity ({cpu_list}): {exc}")
    else:
        print(f"Bound CPU affinity to CPU(s): {cpu_list}")

def confirm_direct_control():
    print("\n[WARNING] Please ensure the device can be operated safely. Wear or secure the device properly before continuing!")
    try:
        answer = input("Continue? [y/N]: ").strip().lower()
    except (EOFError, KeyboardInterrupt):
        print("\n[ABORT] No confirmation from stdin; direct motor control cancelled.")
        return False
    return answer in ("y", "yes")


def print_direct_control_status(status):
    mode_names = {
        int(WorkMode.NONE): "NONE",
        int(WorkMode.AZ_CONTROL): "AZ_CONTROL",
        int(WorkMode.USER_CONTROL): "USER_CONTROL",
    }
    print(f"    work_mode={mode_names.get(status.work_mode, status.work_mode)} "
          f"active={status.direct_control_active} "
          f"link_connected={status.link_connected} "
          f"exit_seq={status.exit_seq} "
          f"exit_reason={direct_control_exit_reason_to_string(status.exit_reason)} "
          f"({status.exit_reason})")
    if (status.torque_clamped_mask or status.angle_limited_mask or
            status.speed_limited_mask):
        print(f"    protection masks: torque_clamped=0x{status.torque_clamped_mask:02X} "
              f"angle_limited=0x{status.angle_limited_mask:02X} "
              f"speed_limited=0x{status.speed_limited_mask:02X}")

def main():
    global g_running

    # =========================================================================
    # 1. Parse command-line arguments
    # =========================================================================
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("-h", "--help", action="store_true")
    parser.add_argument("-m", "--mode", type=int, default=0)
    parser.add_argument("-n", "--node", type=int, default=15)
    parser.add_argument("-v", "--value", type=float, default=0.1)
    parser.add_argument("-t", "--time", type=float, default=5.0)
    parser.add_argument("-f", "--freq", type=int, default=100)
    parser.add_argument("-c", "--cpu", type=str, default=None)
    parser.add_argument("-r", "--read", action="store_true")

    if "-h" in sys.argv or "--help" in sys.argv:
        print_usage()
        return 0

    try:
        args = parser.parse_args()
    except SystemExit:
        print_usage()
        return 1

    control_mode = args.mode
    node_mask = args.node
    target_value = args.value
    duration_s = args.time
    control_freq_hz = args.freq
    cpu_list = args.cpu
    read_only = args.read

    # Parameter validity check
    if control_mode < 0 or control_mode > 2:
        print("Invalid control mode. Please specify 0, 1, or 2.")
        return 1

    # Velocity/position control interfaces are disabled in the SDK (return NOT_SUPPORTED);
    # this example only supports torque mode.
    if control_mode != 0:
        print("[ERROR] VELOCITY (1) and POSITION (2) control are temporarily disabled; use -m 0.")
        return 1

    if math.isnan(duration_s) or duration_s <= 0.0:
        print("[SAFETY ERROR] Control duration must be greater than 0 seconds!")
        return 1

    if control_freq_hz < 100:
        print("[SAFETY ERROR] Control frequency must be at least 100 Hz!")
        return 1
    if control_freq_hz > 500:
        print("[SAFETY ERROR] Control frequency must be at most 500 Hz!")
        return 1

    # Node mask conversion
    if 1 <= node_mask <= 4:
        node_mask = 1 << (node_mask - 1)
    elif node_mask != 15 and node_mask != 0x0F:
        print("Invalid node mask. Please specify 1~4 or 15.")
        return 1
    else:
        node_mask = 0x0F

    # Safety protection: input value range limit
    if control_mode == 0: # Torque mode
        if math.isnan(target_value) or target_value < -2.0 or target_value > 2.0:
            print("[SAFETY ERROR] Torque value must be between -2.0 and 2.0 Nm!")
            return 1
    elif control_mode == 1: # Velocity mode
        if math.isnan(target_value) or target_value < -40.0 or target_value > 40.0:
            print("[SAFETY ERROR] Speed value must be between -40.0 and 40.0 turn/s!")
            return 1
    elif control_mode == 2: # Position mode
        if math.isnan(target_value) or target_value < -32.0 or target_value > 32.0:
            print("[SAFETY ERROR] Position value must be between -32.0 and 32.0 turns!")
            return 1

    if not read_only and not confirm_direct_control():
        return 1

    # Set CPU affinity before creating BodyClient and its background threads so the
    # control loop and later threads inherit the mask.
    if cpu_list:
        apply_cpu_affinity(cpu_list)

    # Register signal handlers
    signal.signal(signal.SIGINT, signal_handler)
    signal.signal(signal.SIGTERM, signal_handler)

    client = None
    handback_required = False
    daemon_safety_exit = False

    def run():
        nonlocal client, handback_required, daemon_safety_exit
        # =====================================================================
        # 2. Connect to the daemon
        # =====================================================================
        client = BodyClient()
        print("Connected to BodyOS Daemon.")

        # =====================================================================
        # 3. Take over work mode
        # =====================================================================
        print("[1] Requesting USER_CONTROL WorkMode...")
        handback_required = True
        mode_ok = False
        mode_result = ErrorCode.UNKNOWN
        for _ in range(10):
            mode_result = client.request_work_mode_status(WorkMode.USER_CONTROL)
            if mode_result == ErrorCode.OK:
                mode_ok = True
                break
            time.sleep(0.5)

        if not mode_ok:
            print_work_mode_denied_reason(client, WorkMode.USER_CONTROL, mode_result)
            return 1
        if client.get_work_mode() != WorkMode.USER_CONTROL:
            print("[ERROR] USER_CONTROL mode was not confirmed.")
            return 1

        # =====================================================================
        # 4. Verify gait_mode = 1 (request_work_mode already set it in daemon)
        # =====================================================================
        print("[2] Verifying motor control takeover (gait_mode = 1)...")
        time.sleep(0.2)
        gait_mode = client.get_gait_mode()
        if gait_mode != 1:
            print("[ERROR] Failed to take over gait_mode!")
            return 1
        print("    Successfully took over control.")

        if read_only:
            print("[3] Reading current Motor Control Mode...")
            mode_raw = client.read_config(DriverConfigIndex.CONTROL_MODE)
            mode_str = "UNKNOWN"
            if mode_raw == 0: mode_str = "CURRENT (0)"
            elif mode_raw == 1: mode_str = "VELOCITY (1)"
            elif mode_raw == 2: mode_str = "POSITION_FILTER (2)"
            elif mode_raw == 3: mode_str = "POSITION_PROFILE (3)"
            print(f"    Current Mode: {mode_str}")
            return 0

        # =====================================================================
        # 5. Set motor control mode
        # =====================================================================
        print("[4] Setting Motor Control Mode...")
        if control_mode == 0:
            client.set_motor_control_mode(DriverControlMode.CURRENT)
        elif control_mode == 1:
            client.set_motor_control_mode(DriverControlMode.VELOCITY)
        elif control_mode == 2:
            client.set_motor_control_mode(DriverControlMode.POSITION_FILTER)

        # =====================================================================
        # 6. Enable motors
        # =====================================================================
        print(f"[5] Enabling motors (mask: 0x{node_mask:02X})...")
        client.set_motor_enable(True, node_mask)
        time.sleep(0.5)

        # =====================================================================
        # 7. Execute control (single-threaded main loop, aligned with C++ version)
        # =====================================================================
        control_end = time.monotonic() + duration_s
        direct_control_lost = False
        next_status_poll = time.monotonic()

        def poll_direct_control_status():
            nonlocal direct_control_lost, next_status_poll
            now = time.monotonic()
            if now < next_status_poll:
                return True
            next_status_poll = now + 0.2
            status = client.get_direct_control_status()
            if status is None:
                print("[SAFETY] Failed to query direct control status; stopping control loop.")
                direct_control_lost = True
                return False
            if (not status.direct_control_active or
                    status.work_mode != int(WorkMode.USER_CONTROL) or
                    not status.link_connected):
                print("[SAFETY] Direct control ended on daemon; stopping control loop.")
                print_direct_control_status(status)
                direct_control_lost = True
                return False
            return True

        if control_mode == 0:
            print(f"[6] Running TORQUE control at {target_value} Nm for {duration_s:g}s ({control_freq_hz}Hz)...")
            torque = [target_value] * 4
            control_period = 1.0 / control_freq_hz
            next_tick = time.monotonic()
            while g_running and next_tick < control_end:
                if not poll_direct_control_status():
                    break
                client.set_torque(node_mask, torque)
                next_tick += control_period
                now = time.monotonic()
                if next_tick > now:
                    time.sleep(next_tick - now)
                else:
                    next_tick = now
        elif control_mode == 1:
            print(f"[6] Running VELOCITY control at {target_value} turn/s for {duration_s:g}s...")
            velocity = [target_value] * 4
            client.set_velocity(node_mask, velocity)
            while g_running and time.monotonic() < control_end:
                if not poll_direct_control_status():
                    break
                time.sleep(0.01)
        elif control_mode == 2:
            print(f"[6] Running POSITION control to {target_value} turns for {duration_s:g}s...")
            position = [target_value] * 4
            client.set_position(node_mask, position)
            while g_running and time.monotonic() < control_end:
                if not poll_direct_control_status():
                    break
                time.sleep(0.01)

        if direct_control_lost:
            print("[SAFETY] Daemon has already zeroed/disabled outputs; skipping client disable.")
            daemon_safety_exit = True
            handback_required = False
            return 1

        # =====================================================================
        # 8. Safe exit protection (stop motors on normal exit)
        # =====================================================================
        print("\n[7] Stopping motors and disengaging...")
        client.set_torque(node_mask, [0.0] * 4)
        time.sleep(0.1)
        client.set_motor_enable(False, node_mask)
        print("Motors disabled. Demo finished successfully.")
        return 0

    result = 0
    try:
        result = run()
    except BodyOsError as e:
        print(f"BodyOS Error: {e}")
        result = 1
    except Exception as e:
        print(f"Error: {e}")
        result = 1
    finally:
        # =====================================================================
        # 9. Emergency exit protection (e.g., emergency stop on Ctrl+C interrupt)
        # =====================================================================
        if client and not read_only and not daemon_safety_exit:
            try:
                client.set_torque(node_mask, [0.0] * 4)
                time.sleep(0.05)
                client.set_motor_enable(False, node_mask)
                print("Motors disabled via emergency stop.")
            except Exception as e:
                print(f"[WARN] Failed to send stop command: {e}")
                result = 1

        if client and handback_required:
            stage = "requesting AZ_CONTROL"
            try:
                mode_result = client.request_work_mode_status(WorkMode.AZ_CONTROL)
                if mode_result != ErrorCode.OK:
                    print_work_mode_denied_reason(client, WorkMode.AZ_CONTROL, mode_result)
                    result = 1
                else:
                    stage = "reading work mode"
                    mode = client.get_work_mode()
                    if mode != WorkMode.AZ_CONTROL:
                        print(f"[ERROR] AZ_CONTROL not confirmed; work mode is {mode.name}.")
                        result = 1
                    else:
                        stage = "checking link status"
                        if not client.link_is_connected():
                            print("[WARN] Physical link disconnected; skipped gait mode readback.")
                            result = 1
                        else:
                            stage = "reading gait mode"
                            gait = client.get_gait_mode()
                            for _ in range(9):
                                if gait != 1:
                                    break
                                time.sleep(0.1)
                                gait = client.get_gait_mode()
                            if gait != 0:
                                print(f"[ERROR] AZ_CONTROL confirmed, but gait mode response is {gait} (expected 0).")
                                result = 1
                            else:
                                print("Control returned to the AZ device (gait mode 0).")
            except Exception as e:
                print(f"[ERROR] Failed while {stage}: {e}")
                result = 1
        
        # Unified client closure, stop all background threads and streaming
        if client:
            client.close()

    return result

if __name__ == "__main__":
    sys.exit(main())
