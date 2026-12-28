# ==============================================================================
# @file        body_assist_control.py
# @brief       BLE assist mode control demo
# @author      Dennis Xie <xiezhaoli@roboct.com>
# @copyright   Copyright (c) 2026 Ascentiz / Roboct. All rights reserved.
#
# Features:
#   1. Ensure gait mode is controlled by the AZ box (gait_mode = 0).
#   2. Receive user input for assist parameters (mode, scene, level, pause status).
#   3. Use the SDK's incremental update mechanism to only send modified parameters, keeping the rest as the device's original values.
#   4. Support the --read/-r option to directly read and print the current assist parameters from the local cache.
# =============================================================================
import sys
import time
import argparse

from bodyos import (
    BodyClient, 
    BodyOsError, 
    ErrorCode,
    WorkMode, 
    work_mode_to_string,
    print_work_mode_denied_reason
)

def print_assist_status(assist):
    """Format and print the current assist status"""
    print("------ Current Assist Status ------")
    print(f"Device Type   : {assist.device_type}")
    print(f"Cmd Type      : 0x{assist.cmd_type:02X}")
    print(f"Cmd Length    : {assist.cmd_len}")
    print(f"Assist Mode   : {assist.cmd_mode} (0=EASE, 1=ACC, 2=TRAIN)")
    print(f"Scene         : {assist.scene}")
    print(f"Assist Level  : {assist.level_value}%")
    
    # asist_pause being 1 indicates Paused
    status_str = "Paused" if assist.asist_pause else "Activated"
    print(f"Assist Status : {status_str} ({assist.asist_pause})")
    
    print(f"Auto Recognize: {'ON' if assist.auto_recognize else 'OFF'} ({assist.auto_recognize})")
    print(f"Ease Scenes   : 0x{assist.ease_scene_bit_switch:04X}")
    print(f"Acc Scenes    : 0x{assist.acc_scene_bit_switch:04X}")
    print(f"Train Scene   : 0x{assist.train_scene_bit_switch:02X}")
    print(f"Reserved      : 0x{assist.reserved[0]:02X} 0x{assist.reserved[1]:02X}")
    print("-----------------------------------\n")

def main():
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("-h", "--help", action="store_true")
    parser.add_argument("-r", "--read", action="store_true", help="Read current assist parameters and exit")
    parser.add_argument("-m", "--mode", type=int, help="Assist mode: 0=EASE, 1=ACC, 2=TRAIN")
    parser.add_argument("-s", "--scene", type=int, help="Target scene: EASE/ACC: 0~10, TRAIN: 0~3")
    parser.add_argument("-l", "--level", type=int, help="Assist level: 0~100%%")
    parser.add_argument("-p", "--pause", type=int, help="Assist pause: 0=Active, 1=Pause")
    parser.add_argument("-a", "--auto", type=int, help="Auto-recognize: 0=Off, 1=On")
    parser.add_argument("-e", "--ease", type=lambda s: int(s, 16), help="EASE scene bit-switch: 0x000F~0x07FF")
    parser.add_argument("-c", "--acc", type=lambda s: int(s, 16), help="ACC scene bit-switch: 0x000F~0x07FF")
    parser.add_argument("-t", "--train", type=lambda s: int(s, 16), help="TRAIN scene bit-switch: 0x03~0x0F")

    # Simple interception of help
    if "-h" in sys.argv or "--help" in sys.argv or len(sys.argv) == 1:
        print("Usage: python body_assist_control.py [options]\n")
        print("Options:")
        print("  -h, --help            Show this help message")
        print("  -r, --read            Read current assist parameters and exit")
        print("  -m, --mode <int>      Assist mode: 0=EASE, 1=ACC, 2=TRAIN")
        print("  -s, --scene <int>     Target scene: EASE/ACC: 0~10, TRAIN: 0~3")
        print("  -l, --level <int>     Assist level: 0~100%")
        print("  -p, --pause <int>     Assist pause: 0=Active, 1=Pause")
        print("  -a, --auto <int>      Auto-recognize: 0=Off, 1=On")
        print("  -e, --ease <hex>      EASE scene bit-switch: 0x000F~0x07FF (low 4 bits fixed 1)")
        print("  -c, --acc <hex>       ACC scene bit-switch: 0x000F~0x07FF (low 4 bits fixed 1)")
        print("  -t, --train <hex>     TRAIN scene bit-switch: 0x03~0x0F (low 2 bits fixed 1)")
        print("\nExamples:")
        print("  python body_assist_control.py -r")
        print("  python body_assist_control.py -m 0 -s 2 -l 50 -p 0")
        print("  python body_assist_control.py -a 0 -e 0 -c 0 -t 0")
        return 0 if "-h" in sys.argv or "--help" in sys.argv else 1

    try:
        args = parser.parse_args()
    except SystemExit:
        return 1

    # If it's neither read-only nor any write parameters are provided
    if not args.read and all(v is None for v in [
        args.mode, args.scene, args.level, args.pause,
        args.auto, args.ease, args.acc, args.train
    ]):
        print("Error: No parameters provided. Use -h for help.")
        return 1

    # Parameter validity check
    if args.mode is not None and args.mode not in [0, 1, 2]:
        print("Error: Invalid mode. Must be 0(EASE), 1(ACC), or 2(TRAIN).")
        return 1
    if args.level is not None and (args.level < 0 or args.level > 100):
        print("Error: Invalid level. Must be 0~100.")
        return 1
    if args.pause is not None and args.pause not in [0, 1]:
        print("Error: Invalid pause state. Must be 0(activated) or 1(paused).")
        return 1
    if args.auto is not None and args.auto not in [0, 1]:
        print("Error: Invalid auto-recognize. Must be 0(off) or 1(on).")
        return 1
    if args.ease is not None and (args.ease > 0x07FF or args.ease & 0x000F != 0x000F):
        print("Error: Invalid EASE scene bit-switch. Use 0x000F~0x07FF; low 4 bits must remain 1.")
        return 1
    if args.acc is not None and (args.acc > 0x07FF or args.acc & 0x000F != 0x000F):
        print("Error: Invalid ACC scene bit-switch. Use 0x000F~0x07FF; low 4 bits must remain 1.")
        return 1
    if args.train is not None and (args.train > 0x0F or args.train & 0x03 != 0x03):
        print("Error: Invalid TRAIN scene bit-switch. Use 0x03~0x0F; low 2 bits must remain 1.")
        return 1

    # Scene validation
    if args.scene is not None:
        if args.mode is not None:
            if args.mode in [0, 1] and (args.scene < 0 or args.scene > 10):
                print("Error: Invalid scene. EASE/ACC mode scene must be 0~10.")
                return 1
            elif args.mode == 2 and (args.scene < 0 or args.scene > 3):
                print("Error: Invalid scene. TRAIN mode scene must be 0~3.")
                return 1
        else:
            print("Warning: Scene provided without mode. It will be validated against the device's current mode.")

    try:
        # 1. Connect to the daemon
        client = BodyClient()
        print("Connected to BodyOS Daemon.")

        # 2. Request control work mode (data collection/read-only needs no mode request)
        if not args.read:
            print("Requesting AZ_CONTROL work mode...")
            mode_result = client.request_work_mode_status(WorkMode.AZ_CONTROL)
            if mode_result != ErrorCode.OK:
                print_work_mode_denied_reason(client, WorkMode.AZ_CONTROL, mode_result)
                return 1
        else:
            print("Read-only mode: data collection is allowed in any WorkMode; no mode request needed.")
        print(f"Current work mode: {work_mode_to_string(client.get_work_mode())}")

        # The daemon has already enabled automatic reporting at startup, wait 500ms for the data (heartbeat) to be ready
        time.sleep(0.5)

        # 3. If read-only, directly read from the cache and exit
        if args.read:
            assist_status = client.fetch_ble_assist_status()
            if assist_status:
                print_assist_status(assist_status)
                return 0
            else:
                print("[ERROR] Link disconnected or no Assist data received yet.")
                return 1

        # 4. Check and set gait mode control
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

        # 5. Set assist mode, scene, level, and pause switch
        print("\n[1] Setting Assist Mode...")
        if args.mode is not None: print(f"    Target Mode: {args.mode}")
        if args.scene is not None: print(f"    Target Scene: {args.scene}")
        if args.level is not None: print(f"    Target Level: {args.level}%")
        if args.pause is not None: print(f"    Target Pause: {args.pause}")
        if args.auto is not None: print(f"    Target Auto Recognize: {args.auto}")
        if args.ease is not None: print(f"    Target Ease Scenes: 0x{args.ease:04X}")
        if args.acc is not None: print(f"    Target Acc Scenes: 0x{args.acc:04X}")
        if args.train is not None: print(f"    Target Train Scene: 0x{args.train:02X}")

        # Directly pass the parameters, the underlying layer will automatically merge them
        client.update_ble_assist(
            mode=args.mode, 
            scene=args.scene, 
            level=args.level, 
            active=args.pause,
            auto_recognize=args.auto,
            ease_scene_bit_switch=args.ease,
            acc_scene_bit_switch=args.acc,
            train_scene_bit_switch=args.train
        )
        
        print("    Assist Mode updated successfully.")
        time.sleep(1.0)
        print("\nDemo finished successfully.")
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
