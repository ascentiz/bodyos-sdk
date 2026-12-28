# ==============================================================================
# @file        sensor_read_record.py
# @brief       Sensor read and record demo
# @author      Dennis Xie <xiezhaoli@roboct.com>
# @copyright   Copyright (c) 2026 Ascentiz / Roboct. All rights reserved.
#
# Features:
#   1. Connect to the BodyOS daemon and read sensor data (allowed in any WorkMode).
#   2. Start background streaming and write sensor data to Gzip-compressed CSV at the specified frequency.
#   3. Default run time is 10s, recording every 100ms, customizable via command-line arguments.
#   4. Print tabular data every second and visually display link status in the terminal.
#   5. Records follow a fixed schedule so per-frame quantization does not reduce the record count.
# =============================================================================
import os
import time
import sys
import argparse
import signal

# From the SDK, import the necessary modules
from bodyos import (
    BodyClient, 
    BodyOsError, 
    CsvRecordConfig,
    work_mode_to_string
)

# Global flag for gracefully handling Ctrl+C interrupts
g_running = True

def signal_handler(sig, frame):
    global g_running
    print("\n[INFO] Interrupt signal received. Stopping...")
    g_running = False

def print_usage():
    print("Usage: python sensor_read_record.py [options]\n")
    print("Options:")
    print("  -h, --help                 Show this help message")
    print("  -t, --time <int>           Run duration in seconds (default: 10)")
    print("  -i, --interval <int>       CSV record interval in ms (default: 100, min: 10)\n")
    print("Example:")
    print("  python sensor_read_record.py -t 30 -i 50")

def main():
    global g_running

    # =========================================================================
    # 1. Parse command-line arguments
    # =========================================================================
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("-h", "--help", action="store_true")
    parser.add_argument("-t", "--time", type=int, default=10)
    parser.add_argument("-i", "--interval", type=int, default=100)
    
    # Handle non-standard argument input, manually intercept help
    if "-h" in sys.argv or "--help" in sys.argv:
        print_usage()
        return 0

    try:
        args = parser.parse_args()
    except SystemExit:
        print_usage()
        return 1

    run_seconds = args.time
    record_interval_ms = args.interval
    
    # Safety checks
    if run_seconds <= 0:
        print("Error: Time must be positive.")
        return 1
    if record_interval_ms < 10:
        print("Warning: Interval too small, forcing to 10ms.")
        record_interval_ms = 10

    # =========================================================================
    # 2. Register signal handlers (Ctrl+C)
    # =========================================================================
    signal.signal(signal.SIGINT, signal_handler)
    signal.signal(signal.SIGTERM, signal_handler)

    try:
        # =====================================================================
        # 3. Connect to the daemon; data collection is allowed in any WorkMode
        # =====================================================================
        client = BodyClient()
        print("Connected to BodyOS Daemon.")

        print(f"Data collection is allowed in any WorkMode; current mode: {work_mode_to_string(client.get_work_mode())}")

        # =====================================================================
        # 4. Configure and start asynchronous CSV recorder
        # =====================================================================
        cfg = CsvRecordConfig(
            dir_path="/tmp/bodyos_demo_py",
            file_prefix="sensor_data_record",
            max_file_size=10 * 1024 * 1024, # Split at 10 MB
            max_files=5,
            duration_sec=0 # Controlled by the external loop for end time, unlimited here
        )
        
        client.start_record(cfg)
        print(f"CSV Recording started (saving to {cfg.dir_path})...")
        print(f"Running for {run_seconds} seconds...")
        print(f"Recording interval: {record_interval_ms} ms")
        print("Press Ctrl+C to stop early.\n")

        # =====================================================================
        # 5. Main loop
        # =====================================================================
        start_time = time.monotonic()
        # Fixed-rate scheduling: the next deadline advances by one interval only,
        # so waiting for the next new frame cannot accumulate timing drift.
        next_record_time = start_time
        record_interval = record_interval_ms / 1000.0
        last_print_time = start_time
        
        last_link_state = False
        first_frame = True
        frame_count = 0
        # New-frame detection uses module_seq[1] (az::ModuleId::DRIVER), which the daemon
        # increments on each received driver report. stream_seq increments on every 100Hz
        # stream snapshot, so using it as the frame key records the same driver frame twice
        # whenever the driver report period drifts from the stream period.
        last_frame_key = 0
        last_seq_value = 0
        last_seq_change = start_time

        while g_running:
            now = time.monotonic()
            elapsed = now - start_time
            time_up = elapsed >= run_seconds

            # Get the latest streaming data from local memory (microsecond-level overhead)
            sensors = client.latest_sensors()
            
            if sensors:
                current_link = (sensors.link_state == 1)

                # --- A. Link status change monitoring ---
                if first_frame or current_link != last_link_state:
                    if current_link:
                        print("\033[32m[LINK UP] Sensor link connected.\033[0m")
                    else:
                        print("\033[31m[LINK DOWN] Sensor link disconnected!\033[0m")
                    last_link_state = current_link
                    first_frame = False

                if current_link:
                    # --- B. Strict deduplication and fixed-frequency recording ---
                    # Warn when the cached sensor sequence stops advancing.
                    if sensors.seq != last_seq_value:
                        last_seq_value = sensors.seq
                        last_seq_change = now
                    elif (now - last_seq_change) >= 2.0:
                        print("[WARN] Sensor snapshot seq is not updating; daemon cache may be stale.")
                        last_seq_change = now

                    # Record once per newly pushed frame, but never before the next deadline.
                    # A frame that arrives slightly early stays pending instead of being
                    # dropped, otherwise jitter around the interval costs one record per tick.
                    # module_seq[1] = az::ModuleId::DRIVER
                    driver_seq = sensors.module_seq[1] if sensors.module_seq else 0
                    frame_key = driver_seq if driver_seq else sensors.stream_seq
                    if not time_up and frame_key != last_frame_key and now >= next_record_time:
                        last_frame_key = frame_key
                        client.record_sensors(sensors)
                        frame_count += 1
                        next_record_time += record_interval
                        # Skip missed ticks after a stall instead of recording
                        # duplicates of the same frame.
                        if next_record_time <= now:
                            next_record_time = now + record_interval
                    
                    # --- C. Terminal formatted output panel (once per second) ---
                    if time_up or (now - last_print_time) >= 1.0:
                        d = sensors.data
                        
                        # Print status header
                        print(f"\n[{elapsed:4.0f}s] Seq: {sensors.seq} | Stream: {sensors.stream_seq} | Link: {'UP' if sensors.link_state else 'DOWN'} | Frames: {frame_count}")
                        print("-" * 110)
                        
                        # 1. IMU
                        print(" IMU   | Yaw       | Pitch     | Roll      ")
                        print(f" Data  | {d.imu.yaw:9.2f} | {d.imu.pitch:9.2f} | {d.imu.roll:9.2f}")
                        
                        # 2. Barometer
                        print(" Baro  | Press(Pa) | Temp(C)   ")
                        print(f" Data  | {d.baro.pressure:10.2f} | {d.baro.temperature:9.2f}")
                        print("-" * 110)
                        
                        # 3. 2 motors
                        print(" Motors| Speed(t/s) | Angle(deg) | Current(A) |  Vol(V)   | Temp(C)   | Status")
                        for i in range(2):
                            m = d.motors[i]
                            # Display status in hexadecimal
                            print(f"  M{i}   | {m.speed:10.2f} | {m.angle_deg:10.2f} | {m.current:10.2f} | {m.bus_voltage:9.2f} | {m.temperature:9.2f} | 0x{m.status:02X}")
                        print("-" * 110)

                        # 4. BMS information
                        if d.bms.version > 0:
                            print(" BMS   | Volt(V)   | Curr(A)   | SOC(%)    | SOH(%)    | Cycles    | T1(C) | T2(C) | T3(C) | T4(C) | MOS(C) | ENV(C)")
                            print(f" Data  | {d.bms.pack_voltage_mv / 1000.0:9.2f} | {d.bms.current_ma / 1000.0:9.2f} | {d.bms.soc:9d} | {d.bms.soh:9d} | {d.bms.cycle_count:9d} | "
                                  f"{d.bms.temp[0]:5d} | {d.bms.temp[1]:5d} | {d.bms.temp[2]:5d} | {d.bms.temp[3]:5d} | {d.bms.mos_temp:6d} | {d.bms.env_temp:6d}")

                            print(" BMS   | Rem(Ah)   | Full(Ah)  | Runtime(s)| RunStat   | WorkMode  | ErrorCode | Balance")
                            print(f" Data  | {d.bms.remaining_capacity_mah / 1000.0:9.2f} | {d.bms.full_capacity_mah / 1000.0:9.2f} | {d.bms.runtime:9d} | "
                                  f"0x{d.bms.run_status:06X} | {d.bms.work_mode:9d} | 0x{d.bms.error_code:07X} | 0x{d.bms.balance_status:08X}")
                            print("-" * 110)

                        # 5. BLE control box information
                        if d.ble_heart.battery_power > 0:
                            print(" BLE   | Mode      | Scene     | Level(%)  | AutoRec   | Assist    | Bat(%)    | Life(km)  | Steps     | Turbo")
                            # Note: asist_pause being 1 means Paused
                            assist_str = "Paused" if d.ble_heart.asist_pause else "Activated"
                            print(f" Data  | {d.ble_heart.cmd_mode:9d} | {d.ble_heart.scene:9d} | {d.ble_heart.level_value:9d} | "
                                  f"{'ON' if d.ble_heart.auto_recognize else 'OFF':9s} | {assist_str:9s} | "
                                  f"{d.ble_heart.battery_power:9d} | {d.ble_heart.battery_life:9.1f} | {d.ble_heart.step_count:9d} | "
                                  f"{'ON' if d.ble_heart.turbo_mode else 'OFF'}({d.ble_heart.turbo_time})")

                            print(" BLE   | L_Hip(%)  | L_Knee(%) | R_Hip(%)  | R_Knee(%) | DrvTemp(C)| BMSTemp(C)| Alarm0")
                            print(f" Data  | {d.ble_heart.lh_assist_percent:9d} | {d.ble_heart.lk_assist_percent:9d} | "
                                  f"{d.ble_heart.rh_assist_percent:9d} | {d.ble_heart.rk_assist_percent:9d} | "
                                  f"{d.ble_heart.driver_temp:9d} | {d.ble_heart.bms_temp:9d} | 0x{d.ble_heart.alarm0:08X}")
                        print("=" * 110 + "\n")
                        
                        last_print_time = now
            else:
                # If data cannot be obtained
                if first_frame:
                    print("Waiting for first frame...")
                    first_frame = False
                if last_link_state:
                    print("\033[31m[LINK DOWN] Sensor link disconnected (timeout)!\033[0m")
                    last_link_state = False

            # Time's up: the final second's panel was printed above, exit the loop
            if time_up:
                print("Target duration reached.")
                break

            # Poll every 1ms to ensure precise capture of each 100Hz frame
            time.sleep(0.001)

        # =====================================================================
        # 6. Safe exit
        # =====================================================================
        print("\nStopping recording (flushing data to disk)...")
        client.stop_record()
        # Expected record count: one sample at t=0 and one per interval afterwards.
        target_frames = (run_seconds * 1000 - 1) // record_interval_ms + 1
        print(f"Total frames recorded: {frame_count} (target {target_frames})")
        if frame_count < target_frames:
            print("[INFO] Fewer records than requested: the sensor update rate is lower "
                  "than the requested interval.")
        print(f"\n[INFO] Recorded data saved to: {os.path.abspath(cfg.dir_path)}")
        print(f"[INFO] You can check the files with: ls -lh {os.path.abspath(cfg.dir_path)}")
        print("Demo finished successfully.")
        client.close()

    except BodyOsError as e:
        print(f"BodyOS Error: {e}")
        return 1
    except Exception as e:
        print(f"Unexpected Error: {e}")
        return 1

    return 0

if __name__ == "__main__":
    sys.exit(main())
