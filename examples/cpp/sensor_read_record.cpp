// =============================================================================
// @file        sensor_read_record.cpp
// @brief       Sensor read and record demo
// @author      Dennis Xie <xiezhaoli@roboct.com>
// @copyright   Copyright (c) 2026 Ascentiz / Roboct. All rights reserved.
//
// Functionality:
//   1. Connect to the BodyOS daemon and read sensor data (allowed in any WorkMode).
//   2. Start background streaming, writing sensor data to Gzip-compressed CSV at the specified frequency.
//   3. Default run time is 10s, recording every 100ms, customizable via command-line arguments.
//   4. Records follow a fixed schedule so per-frame quantization does not reduce the record count.
// =============================================================================
#include "bodyos/app/client.hpp"
#include "bodyos/common/logger.hpp"
#include "bodyos/ipc/ipc_protocol.hpp"
#include <iostream>
#include <thread>
#include <chrono>
#include <csignal>
#include <atomic>
#include <iomanip>
#include <string>
#include <cstdlib>
#include <cstring>

std::atomic<bool> g_running{true};

void signal_handler(int sig) {
    std::cout << "\nInterrupt signal (" << sig << ") received.\n";
    g_running = false;
}

void print_usage(const char* prog_name) {
    std::cout << "Usage: " << prog_name << " [options]\n\n"
              << "Options:\n"
              << "  -h, --help                 Show this help message\n"
              << "  -t, --time <int>           Run duration in seconds (default: 10)\n"
              << "  -i, --interval <int>       CSV record interval in ms (default: 100, min: 10)\n"
              << "\nExample:\n"
              << "  " << prog_name << " -t 30 -i 50\n";
}

int main(int argc, char** argv) {
    int run_seconds = 10;
    int record_interval_ms = 100;

    // Parse command-line arguments
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "-h") == 0 || std::strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        } else if ((std::strcmp(argv[i], "-t") == 0 || std::strcmp(argv[i], "--time") == 0) && i + 1 < argc) {
            try {
                run_seconds = std::stoi(argv[++i]);
                if (run_seconds <= 0) throw std::invalid_argument("must be positive");
            } catch (...) {
                std::cerr << "Invalid time argument.\n"; 
                return 1;
            }
        } else if ((std::strcmp(argv[i], "-i") == 0 || std::strcmp(argv[i], "--interval") == 0) && i + 1 < argc) {
            try {
                record_interval_ms = std::stoi(argv[++i]);
                if (record_interval_ms < 10) {
                    std::cerr << "Warning: Interval too small, forcing to 10ms.\n";
                    record_interval_ms = 10;
                }
            } catch (...) {
                std::cerr << "Invalid interval argument.\n"; 
                return 1;
            }
        } else {
            std::cerr << "Unknown argument: " << argv[i] << "\n";
            print_usage(argv[0]); 
            return 1;
        }
    }

    // Initialize logger
    bodyos::LogConfig lcfg;
    lcfg.console = true;
    lcfg.level = bodyos::LogLevel::INFO;
    bodyos::Logger::instance().init(lcfg);

    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);

    try {
        // 1. Connect to daemon
        bodyos::BodyClient client(bodyos::ipc::DEFAULT_SOCK_PATH);
        std::cout << "Connected to BodyOS Daemon.\n";

        // =====================================================================
        // 2. Data collection is allowed in every WorkMode; no mode request needed
        // =====================================================================
        std::cout << "Data collection is allowed in any WorkMode; current mode: "
                  << bodyos::work_mode_to_string(client.get_work_mode()) << "\n";

        // 3. Configure CSV recorder
        bodyos::CsvRecordConfig cfg;
        cfg.dir_path = "/tmp/bodyos_demo";
        cfg.file_prefix = "sensor_data_record";
        cfg.max_file_size = 10 * 1024 * 1024; // 10MB
        cfg.max_files = 5;
        cfg.duration_sec = 0; 
        
        client.start_record(cfg);
        std::cout << "CSV Recording started (saving to " << cfg.dir_path << ")...\n";
        std::cout << "Running for " << run_seconds << " seconds...\n";
        std::cout << "Recording interval: " << record_interval_ms << " ms\n";
        std::cout << "Press Ctrl+C to stop early.\n";

        auto start_time = std::chrono::steady_clock::now();
        // Fixed-rate scheduling: the next deadline advances by one interval only,
        // so waiting for the next new frame cannot accumulate timing drift.
        auto next_record_time = start_time;
        const auto record_interval = std::chrono::milliseconds(record_interval_ms);
        auto last_print_time = start_time;
        
        bool last_link_state = false;
        bool first_frame = true;
        int frame_count = 0;
        
        // New-frame detection uses module_seq[1] (az::ModuleId::DRIVER), which the daemon
        // increments on each received driver report. stream_seq increments on every 100Hz
        // stream snapshot, so using it as the frame key records the same driver frame twice
        // whenever the driver report period drifts from the stream period.
        uint32_t last_frame_key = 0;
        auto last_seq_change = start_time;
        uint32_t last_seq_value = 0;

        // 4. Main loop
        while (g_running) {
            auto now = std::chrono::steady_clock::now();
            auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - start_time).count();
            const bool time_up = elapsed >= run_seconds;

            // Read the latest cache
            auto sensors = client.latest_sensors();
            
            if (sensors) {
                bool current_link = (sensors->link_state == 1);

                // Monitor link state changes
                if (first_frame || current_link != last_link_state) {
                    if (current_link) {
                        std::cout << "\033[32m[LINK UP] Sensor link connected.\033[0m\n";
                    } else {
                        std::cout << "\033[31m[LINK DOWN] Sensor link disconnected!\033[0m\n";
                    }
                    last_link_state = current_link;
                    first_frame = false;
                }

                if (current_link) {
                    // Warn when the cached sensor sequence stops advancing.
                    if (sensors->seq != last_seq_value) {
                        last_seq_value = sensors->seq;
                        last_seq_change = now;
                    } else if (std::chrono::duration_cast<std::chrono::seconds>(
                                   now - last_seq_change).count() >= 2) {
                        std::cerr << "[WARN] Sensor snapshot seq is not updating; daemon cache may be stale.\n";
                        last_seq_change = now;
                    }

                    // Record once per newly pushed frame, but never before the next deadline.
                    // A frame that arrives slightly early stays pending instead of being
                    // dropped, otherwise jitter around the interval costs one record per tick.
                    const uint32_t driver_seq = sensors->module_seq[1]; // 1 = az::ModuleId::DRIVER
                    const uint32_t frame_key = driver_seq != 0 ? driver_seq : sensors->stream_seq;
                    if (!time_up && frame_key != last_frame_key && now >= next_record_time) {
                        last_frame_key = frame_key;
                        client.record_sensors(*sensors);
                        frame_count++;
                        next_record_time += record_interval;
                        // Skip missed ticks after a stall instead of recording
                        // duplicates of the same frame.
                        if (next_record_time <= now) {
                            next_record_time = now + record_interval;
                        }
                    }

                    // Print tabular data every second, and once more on the final tick
                    if (time_up || std::chrono::duration_cast<std::chrono::milliseconds>(now - last_print_time).count() >= 1000) {
                        const auto& d = sensors->data;
                        
                        // Set a consistent floating-point output format
                        std::cout << std::fixed << std::setprecision(2);

                        // Status header
                        std::cout << "\n[" << std::setw(4) << elapsed << "s] Seq: " << sensors->seq 
                                  << " | Stream: " << sensors->stream_seq
                                  << " | Link: " << (sensors->link_state ? "UP" : "DOWN") 
                                  << " | Frames: " << frame_count << "\n";
                        std::cout << "------------------------------------------------------------------------------------------------------------\n";

                        // 1. IMU single line
                        std::cout << " IMU   | Yaw       | Pitch     | Roll      \n";
                        std::cout << " Data  | " 
                                  << std::setw(9) << std::setfill(' ') << d.imu.yaw << " | "
                                  << std::setw(9) << d.imu.pitch << " | "
                                  << std::setw(9) << d.imu.roll << "\n";

                        // 2. Barometer single line
                        std::cout << " Baro  | Press(Pa) | Temp(C)   \n";
                        std::cout << " Data  | " 
                                  << std::setw(10) << d.baro.pressure << " | "
                                  << std::setw(9) << d.baro.temperature << "\n";
                        std::cout << "------------------------------------------------------------------------------------------------------------\n";

                        // 3. Motors data table (2 rows)
                        std::cout << " Motors| Speed(t/s) | Angle(deg) | Current(A) |  Vol(V)   | Temp(C)   | Status\n";
                        for (int i = 0; i < 2; ++i) {
                            const auto& m = d.motors[i];
                            std::cout << "  M" << i << "   | " 
                                      << std::setw(10) << m.speed << " | "
                                      << std::setw(10) << m.angle_deg << " | "
                                      << std::setw(10) << m.current << " | "
                                      << std::setw(9)  << m.bus_voltage << " | "
                                      << std::setw(9)  << m.temperature << " | "
                                      << "0x" << std::hex << std::setw(2) << std::setfill('0') << (int)m.status << std::dec << std::setfill(' ') << "\n";
                        }
                        std::cout << "------------------------------------------------------------------------------------------------------------\n";

                        // 4. BMS battery information (divided into two groups: voltage & temperature group and capacity & status group)
                        if (d.bms.version > 0) {
                            std::cout << " BMS   | Volt(V)   | Curr(A)   | SOC(%)    | SOH(%)    | Cycles    | T1(C) | T2(C) | T3(C) | T4(C) | MOS(C) | ENV(C)\n";
                            std::cout << " Data  | " 
                                      << std::setw(9) << (d.bms.pack_voltage_mv / 1000.0f) << " | "
                                      << std::setw(9) << (d.bms.current_ma / 1000.0f) << " | "
                                      << std::setw(9) << (int)d.bms.soc << " | "
                                      << std::setw(9) << (int)d.bms.soh << " | "
                                      << std::setw(9) << d.bms.cycle_count << " | "
                                      << std::setw(5) << d.bms.temp[0] << " | "
                                      << std::setw(5) << d.bms.temp[1] << " | "
                                      << std::setw(5) << d.bms.temp[2] << " | "
                                      << std::setw(5) << d.bms.temp[3] << " | "
                                      << std::setw(6) << d.bms.mos_temp << " | "
                                      << std::setw(6) << d.bms.env_temp << "\n";

                            std::cout << " BMS   | Rem(Ah)   | Full(Ah)  | Runtime(s)| RunStat   | WorkMode  | ErrorCode | Balance\n";
                            std::cout << " Data  | " 
                                      << std::setw(9) << (d.bms.remaining_capacity_mah / 1000.0f) << " | "
                                      << std::setw(9) << (d.bms.full_capacity_mah / 1000.0f) << " | "
                                      << std::setw(9) << d.bms.runtime << " | "
                                      << "0x" << std::hex << std::setw(6) << d.bms.run_status << std::dec << " | "
                                      << std::setw(9) << (int)d.bms.work_mode << " | "
                                      << "0x" << std::hex << std::setw(7) << d.bms.error_code << std::dec << " | "
                                      << "0x" << std::hex << std::setw(8) << std::setfill('0') << d.bms.balance_status << std::dec << std::setfill(' ') << "\n";
                            std::cout << "------------------------------------------------------------------------------------------------------------\n";
                        }

                        // 5. BLE control box information (divided into two groups: mode & battery group and assist parameters group)
                        if (d.ble_heart.battery_power > 0) {
                            std::cout << " BLE   | Mode      | Scene     | Level(%)  | AutoRec   | Assist    | Bat(%)    | Life(km)  | Steps     | Turbo\n";
                            std::cout << " Data  | " 
                                      << std::setw(9) << (int)d.ble_heart.cmd_mode << " | "
                                      << std::setw(9) << (int)d.ble_heart.scene << " | "
                                      << std::setw(9) << (int)d.ble_heart.level_value << " | "
                                      << std::setw(9) << (d.ble_heart.auto_recognize ? "ON" : "OFF") << " | "
                                      << std::setw(9) << (d.ble_heart.assist_pause ? "Paused" : "Activated") << " | "
                                      << std::setw(9) << (int)d.ble_heart.battery_power << " | "
                                      << std::setw(9) << std::setprecision(1) << d.ble_heart.battery_life << " | "
                                      << std::setw(9) << d.ble_heart.step_count << " | "
                                      << (d.ble_heart.turbo_mode ? "ON" : "OFF") << "(" << (int)d.ble_heart.turbo_time << ")\n";

                            std::cout << " BLE   | L_Hip(%)  | L_Knee(%) | R_Hip(%)  | R_Knee(%) | DrvTemp(C)| BMSTemp(C)| Alarm0\n";
                            std::cout << " Data  | " 
                                      << std::setw(9) << (int)d.ble_heart.lh_assist_percent << " | "
                                      << std::setw(9) << (int)d.ble_heart.lk_assist_percent << " | "
                                      << std::setw(9) << (int)d.ble_heart.rh_assist_percent << " | "
                                      << std::setw(9) << (int)d.ble_heart.rk_assist_percent << " | "
                                      << std::setw(9) << d.ble_heart.driver_temp << " | "
                                      << std::setw(9) << (int)d.ble_heart.bms_temp << " | "
                                      << "0x" << std::hex << std::setw(8) << std::setfill('0') << d.ble_heart.alarm0 << std::dec << std::setfill(' ') << "\n";
                        }

                        std::cout << " BLE   | EaseScene | AccScene  | TrainScene\n";
                        std::cout << " Data  | 0x" << std::hex << std::setw(4) << std::setfill('0')
                                  << d.ble_heart.ease_scene_bit_switch << std::dec << std::setfill(' ')
                                  << " | 0x" << std::hex << std::setw(4) << std::setfill('0')
                                  << d.ble_heart.acc_scene_bit_switch << std::dec << std::setfill(' ')
                                  << " | 0x" << std::hex << std::setw(2) << std::setfill('0')
                                  << (int)d.ble_heart.train_scene_bit_switch << std::dec << std::setfill(' ') << "\n";
                        std::cout << "============================================================================================================\n\n";

                        last_print_time = now;
                    }
                }
            } else {
                if (first_frame) {
                     std::cout << "Waiting for first frame...\n";
                     first_frame = false;
                }
                if (last_link_state) {
                     std::cout << "\033[31m[LINK DOWN] Sensor link disconnected (timeout)!\033[0m\n";
                     last_link_state = false;
                }
            }

            // Time's up: the final second's table was printed above, exit the loop
            if (time_up) {
                std::cout << "Target duration reached.\n";
                break;
            }

            // 1ms polling to ensure accurate capture of every 100Hz seq change
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }

        std::cout << "\nStopping recording (flushing data to disk)...\n";
        client.stop_record();
        // Give the background Gzip compression thread some time to finish
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        // Expected record count: one sample at t=0 and one per interval afterwards.
        const int target_frames =
            static_cast<int>((static_cast<long long>(run_seconds) * 1000 - 1) / record_interval_ms) + 1;
        std::cout << "Total frames recorded: " << frame_count
                  << " (target " << target_frames << ")\n";
        if (frame_count < target_frames) {
            std::cout << "[INFO] Fewer records than requested: the sensor update rate is lower "
                         "than the requested interval.\n";
        }
        
        std::error_code ec;
        auto abs_path = std::filesystem::absolute(cfg.dir_path, ec);
        std::string final_path = ec ? cfg.dir_path : abs_path.string();
        std::cout << "\n[INFO] Recorded data saved to: " << final_path << "\n";
        std::cout << "[INFO] You can check the files with: ls -lh " << final_path << "\n";
    
        std::cout << "Demo finished successfully.\n";

    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }

    return 0;
}
