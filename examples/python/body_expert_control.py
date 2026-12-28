# ==============================================================================
# @file        body_expert_control.py
# @brief       BLE expert mode parameter control demo
# @author      Dennis Xie <xiezhaoli@roboct.com>
# @copyright   Copyright (c) 2026 Ascentiz / Roboct. All rights reserved.
#
# Features:
#   1. Ensure gait mode is taken over by the AZ control (gait_mode = 0).
#   2. Receive user input for expert mode parameters (smooth coeff, base assist, step speed, etc.).
#   3. Use the SDK's silent synchronization mechanism to only send modified parameters, keeping the rest as device defaults.
#   4. Support --read/-r option to directly read and print current expert parameters from local cache.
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

def print_expert_status(expert):
    """Format and print the current expert mode parameters"""
    print("------ Current BLE Expert Status (From Cache) ------")
    print(f"Device Type   : {expert.device_type}")
    print(f"Cooling Mode  : {expert.expert_mode}")
    print(f"Phase         : {expert.begin_phase} ~ {expert.end_phase}")
    print(f"Assist L/R    : {expert.assist_percent_left}% / {expert.assist_percent_right}%")
    print(f"Assist Mode   : {expert.assist_mode}")
    
    print("[Core Params]")
    print(f"  Smooth Coeff: {expert.assist_smooth_coeff}")
    print(f"  Base Assist : {expert.assist_base}")
    print(f"  Step Speed  : {expert.step_speed}")
    print(f"  Step Freq   : {expert.step_freq}")
    print(f"  Resp Level  : {expert.assist_resp_level}")
    print(f"  Assist Coeff: {expert.assist_coeff}")
    print("----------------------------------------------------\n")

def main():
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("-h", "--help", action="store_true")
    parser.add_argument("-r", "--read", action="store_true", help="Read current expert parameters from cache and exit")
    parser.add_argument("-m", "--mode", type=int, help="Assist mode (0 or 1)")
    parser.add_argument("-s", "--smooth", type=int, help="Assist smooth coeff (-200 ~ 200)")
    parser.add_argument("-b", "--base", type=int, help="Assist base (-200 ~ 200)")
    parser.add_argument("-v", "--speed", type=int, help="Step speed (-200 ~ 200)")
    parser.add_argument("-f", "--freq", type=int, help="Step freq (-200 ~ 200)")
    parser.add_argument("-p", "--resp", type=int, help="Assist response level (-200 ~ 200)")
    parser.add_argument("-c", "--coeff", type=int, help="Assist coeff (-20 ~ 20)")

    # Simple interception of help
    if "-h" in sys.argv or "--help" in sys.argv or len(sys.argv) == 1:
        print("Usage: python body_expert_control.py [options]\n")
        print("Options:")
        print("  -h, --help            Show this help message")
        print("  -r, --read            Read current expert parameters from cache and exit")
        print("  -m, --mode <int>      Expert mode (0 or 1)")
        print("  -s, --smooth <int>    Assist smooth coeff (-200 ~ 200)")
        print("  -b, --base <int>      Assist base (-200 ~ 200)")
        print("  -v, --speed <int>     Step speed (-200 ~ 200)")
        print("  -f, --freq <int>      Step freq (-200 ~ 200)")
        print("  -p, --resp <int>      Assist response level (-200 ~ 200)")
        print("  -c, --coeff <int>     Assist coeff (-20 ~ 20)")
        print("\nExamples:")
        print("  python body_expert_control.py -r")
        print("  python body_expert_control.py -s 50 -b 10")
        return 0 if "-h" in sys.argv or "--help" in sys.argv else 1

    try:
        args = parser.parse_args()
    except SystemExit:
        return 1

    # Check if all write parameters are empty
    write_params = [args.mode, args.smooth, args.base, args.speed, args.freq, args.resp, args.coeff]
    if not args.read and all(v is None for v in write_params):
        print("Error: No parameters provided. Use -h for help.")
        return 1

    # Parameter validity check
    if args.mode is not None and args.mode not in [0, 1]:
        print("Error: mode must be 0 or 1.")
        return 1
    if args.smooth is not None and (args.smooth < -200 or args.smooth > 200):
        print("Error: smooth must be in [-200, 200].")
        return 1
    if args.base is not None and (args.base < -200 or args.base > 200):
        print("Error: base must be in [-200, 200].")
        return 1
    if args.speed is not None and (args.speed < -200 or args.speed > 200):
        print("Error: speed must be in [-200, 200].")
        return 1
    if args.freq is not None and (args.freq < -200 or args.freq > 200):
        print("Error: freq must be in [-200, 200].")
        return 1
    if args.resp is not None and (args.resp < -200 or args.resp > 200):
        print("Error: resp must be in [-200, 200].")
        return 1
    if args.coeff is not None and (args.coeff < -20 or args.coeff > 20):
        print("Error: coeff must be in [-20, 20].")
        return 1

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

        # Wait 500ms for the backend heartbeat to sync cached data
        time.sleep(0.5)

        # 3. If read-only, directly read and exit
        if args.read:
            expert_status = client.fetch_ble_expert_status()
            if expert_status:
                print_expert_status(expert_status)
                return 0
            else:
                print("[ERROR] No expert data cached yet. Make sure device is connected.")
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

        # 5. Set parameters
        print("\n[1] Setting Expert Mode...")
        if args.mode is not None:   print(f"    Target Mode:         {args.mode}")
        if args.smooth is not None: print(f"    Target Smooth Coeff: {args.smooth}")
        if args.base is not None:   print(f"    Target Base:         {args.base}")
        if args.speed is not None:  print(f"    Target Step Speed:   {args.speed}")
        if args.freq is not None:   print(f"    Target Step Freq:    {args.freq}")
        if args.resp is not None:   print(f"    Target Resp Level:   {args.resp}")
        if args.coeff is not None:  print(f"    Target Coeff:        {args.coeff}")

        # Call SDK interface, underlying layer automatically merges cache and initiates CAN communication
        client.update_ble_expert(
            mode=args.mode,
            smooth=args.smooth,
            base=args.base,
            speed=args.speed,
            freq=args.freq,
            resp=args.resp,
            coeff=args.coeff
        )
        
        print("    Expert Mode updated successfully.")
        time.sleep(0.5)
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
