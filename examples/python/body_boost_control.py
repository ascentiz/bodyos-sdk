# ==============================================================================
# @file        body_boost_control.py
# @brief       BLE boost mode control demo
# @author      Dennis Xie <xiezhaoli@roboct.com>
# @copyright   Copyright (c) 2026 Ascentiz / Roboct. All rights reserved.
#
# Features:
#   1. Ensure gait mode is taken over by the AZ control (gait_mode = 0).
#   2. Send a boost mode request (boost_mode: 0 = start boost, 1 = stop boost).
#   3. Support --read/-r option to read the current boost status from local cache.
#   4. Support --check/-c option to inspect unmet boost-start conditions.
# =============================================================================
import sys
import time
import argparse

from bodyos import (
    BodyClient,
    BodyOsError,
    ErrorCode,
    WorkMode,
    BoostStartCheck,
    boost_assist_mode_name,
    work_mode_to_string,
    print_work_mode_denied_reason
)

USAGE = """Usage: python body_boost_control.py [options]

Options:
  -h, --help            Show this help message
  -r, --read            Read current boost status from cache and exit
  -c, --check           Check boost start conditions and exit
  --start               Start boost (send boost_mode=0)
  --stop                Stop boost (send boost_mode=1)

Examples:
  python body_boost_control.py -r
  python body_boost_control.py --check
  python body_boost_control.py --start
  python body_boost_control.py --stop"""

def print_boost_status(boost):
    """Format and print the current boost status"""
    state = "start" if boost.boost_mode == 0 else "stop" if boost.boost_mode == 1 else "unknown"
    print("------ Current BLE Boost Status (From Cache) ------")
    print(f"Device Type   : {boost.device_type}")
    print(f"Boost State   : {state} (boost_mode={boost.boost_mode})")
    print("---------------------------------------------------\n")


def print_boost_start_check(check: BoostStartCheck):
    mark = lambda ok: "OK  " if ok else "FAIL"

    print("------ Boost Start Conditions ------")
    print(f"[{mark(check.not_boost)}] Not in boost mode (require turbo_mode=0): "
          f"turbo_mode={check.turbo_mode}")
    print(f"[{mark(check.assist_mode_ok)}] Assist mode EASE or ACC: "
          f"cmd_mode={check.cmd_mode} ({boost_assist_mode_name(check.cmd_mode)})")
    print(f"[{mark(check.level_ok)}] Assist level > 80%: level_value={check.level_value}%")
    print(f"[{mark(check.battery_ok)}] Battery > 50%: battery_power={check.battery_power}% "
          f"(BMS soc={check.bms_soc}%)")
    print(f"[{mark(check.ble_alarm_ok)}] No heartbeat error code (require alarm0=0): "
          f"alarm0=0x{check.alarm0:08X}")
    print(f"[{mark(check.cooldown_ok)}] Cooldown > 60s: turbo_time={check.turbo_time}s")
    summary = "READY to start boost" if check.all_ok() else "NOT READY to start boost"
    print(f"Summary: {summary}")
    print("------------------------------------\n")


def wait_for_boost_start_check(client, timeout_s):
    deadline = time.monotonic() + timeout_s
    while True:
        check = client.check_boost_start_conditions()
        if check is not None:
            return check
        if time.monotonic() >= deadline:
            return None
        time.sleep(0.05)


def wait_for_boost_mode(client, expected_mode, timeout_s):
    deadline = time.monotonic() + timeout_s
    last = None
    while True:
        sensors = client.latest_sensors()
        if sensors:
            last = sensors
            if sensors.data.ble_heart.turbo_mode == expected_mode:
                return sensors
        if time.monotonic() >= deadline:
            return last
        time.sleep(0.05)


def main():
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("-h", "--help", action="store_true")
    parser.add_argument("-r", "--read", action="store_true")
    parser.add_argument("-c", "--check", action="store_true")
    parser.add_argument("--start", action="store_true")
    parser.add_argument("--stop", action="store_true")

    if "-h" in sys.argv or "--help" in sys.argv or len(sys.argv) == 1:
        print(USAGE)
        return 0 if "-h" in sys.argv or "--help" in sys.argv else 1

    try:
        args = parser.parse_args()
    except SystemExit:
        return 1

    boost_action = None
    if args.start and args.stop:
        print("Error: --start and --stop cannot be used together.")
        return 1
    if args.start:
        boost_action = 0
    elif args.stop:
        boost_action = 1

    if args.read and args.check:
        print("Error: --read and --check cannot be used together.")
        return 1
    if boost_action is not None and (args.read or args.check):
        print("Error: --start/--stop cannot be used together with --read/--check.")
        return 1
    if not args.read and not args.check and boost_action is None:
        print("Error: No parameters provided. Use -h for help.")
        return 1

    try:
        client = BodyClient()
        print("Connected to BodyOS Daemon.")

        if not args.read and not args.check:
            print("Requesting AZ_CONTROL work mode...")
            mode_result = client.request_work_mode_status(WorkMode.AZ_CONTROL)
            if mode_result != ErrorCode.OK:
                print_work_mode_denied_reason(client, WorkMode.AZ_CONTROL, mode_result)
                return 1
        elif args.check:
            print("Check mode: data collection is allowed in any WorkMode; no mode request needed.")
        else:
            print("Read-only mode: data collection is allowed in any WorkMode; no mode request needed.")
        print(f"Current work mode: {work_mode_to_string(client.get_work_mode())}")

        # Wait for the backend heartbeat to sync cached data
        time.sleep(0.5)

        if args.read:
            status = client.fetch_ble_boost_status()
            if not status:
                print("[ERROR] No boost data cached yet. Make sure device is connected.")
                return 1
            print_boost_status(status)
            return 0

        if args.check:
            check = wait_for_boost_start_check(client, 1.5)
            if check is None:
                print("[ERROR] No sensor data cached yet. Make sure device is connected.")
                return 1
            print_boost_start_check(check)
            return 0 if check.all_ok() else 1

        print("\n[0] Checking Gait Mode Control...")
        gait_mode = client.get_gait_mode()
        if gait_mode != 0:
            print(f"    Current mode is {gait_mode} (Not AZ). Setting to AZ control (0)...")
            client.set_gait_mode(0)

            time.sleep(0.2)
            gait_mode = client.get_gait_mode()
            if gait_mode != 0:
                print(f"    [ERROR] Failed to take over gait mode! Expected 0, got {gait_mode}. Exiting.")
                return 1
            print("    Successfully took over gait mode (AZ control).")
        else:
            print("    Gait mode is already AZ control (0).")

        print("\n[1] Sending Boost Control...")
        action_name = "start" if boost_action == 0 else "stop"
        print(f"    Boost action: {action_name} (boost_mode={boost_action})")
        client.update_ble_boost(boost_action)
        print("    Boost request sent.")

        expected_mode = 1 if boost_action == 0 else 0
        sensors = wait_for_boost_mode(client, expected_mode, 2.0)
        if sensors and sensors.data.ble_heart.turbo_mode == expected_mode:
            print(f"    Boost state confirmed: turbo_mode={expected_mode}")
        elif boost_action == 0:
            print("    Boost start was not observed.")
            check = client.check_boost_start_conditions()
            if check is not None:
                print_boost_start_check(check)
            else:
                print("[ERROR] No sensor data cached yet; cannot check boost start conditions.")
        else:
            turbo_mode = sensors.data.ble_heart.turbo_mode if sensors else -1
            print(f"    Boost stop was not observed (turbo_mode={turbo_mode}).")
        print("\nDemo finished.")
        client.close()

    except BodyOsError as e:
        print(f"BodyOS Error: {e}")
        return 1
    except Exception as e:
        print(f"Error: {e}")
        return 1

    return 0


if __name__ == "__main__":
    sys.exit(main())
