// =============================================================================
// @file        direct_motor_control.cpp
// @brief       Motor low-level direct control demo
// @author      Dennis Xie <xiezhaoli@roboct.com>
// @copyright   Copyright (c) 2026 Ascentiz / Roboct. All rights reserved.
//
// Features:
//   1. Take over gait control of the underlying driver (gait_mode = 1).
//   2. Enable specified motors.
//   3. Demonstrate TORQUE control (VELOCITY/POSITION are temporarily disabled in the SDK).
//   4. Support -r read-only mode, -n specify motor, -v specify control value,
//      -t specify control duration in seconds (default: 5.0), -f/--freq specify
//      control frequency in Hz (default: 100, range: 100-500), and optional
//      -c/--cpu CPU affinity (for example: --cpu 2,3).
//   5. Include software and hardware level safety limits and exit protection.
// =============================================================================
#include "bodyos/app/client.hpp"
#include "bodyos/common/logger.hpp"
#include "bodyos/ipc/ipc_protocol.hpp"
#include <iostream>
#include <chrono>
#include <thread>
#include <csignal>
#include <atomic>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <cerrno>
#include <string>
#if defined(__linux__)
#include <sched.h>
#endif

std::atomic<bool> g_running{true};

#if defined(__linux__)
bool parse_cpu_list(const std::string& text, cpu_set_t& cpus) {
    CPU_ZERO(&cpus);
    size_t start = 0;
    while (true) {
        const size_t comma = text.find(',', start);
        const std::string token = text.substr(
            start, comma == std::string::npos ? std::string::npos : comma - start);
        if (token.empty()) return false;
        char* end = nullptr;
        errno = 0;
        const long cpu = std::strtol(token.c_str(), &end, 10);
        if (errno != 0 || end == token.c_str() || *end != '\0' ||
            cpu < 0 || cpu >= CPU_SETSIZE) {
            return false;
        }
        CPU_SET(static_cast<int>(cpu), &cpus);
        if (comma == std::string::npos) break;
        start = comma + 1;
        if (start >= text.size()) return false;
    }
    return true;
}
#endif

void apply_cpu_affinity(const std::string& cpu_list) {
#if defined(__linux__)
    cpu_set_t cpus;
    if (!parse_cpu_list(cpu_list, cpus)) {
        std::cerr << "[WARN] Invalid CPU list: " << cpu_list
                  << " (expected e.g. 2 or 2,3)\n";
        return;
    }
    if (::sched_setaffinity(0, sizeof(cpus), &cpus) != 0) {
        std::cerr << "[WARN] Failed to bind CPU affinity (" << cpu_list
                  << "): " << std::strerror(errno) << "\n";
    } else {
        std::cout << "Bound CPU affinity to CPU(s): " << cpu_list << "\n";
    }
#else
    (void)cpu_list;
    std::cerr << "[WARN] CPU affinity is only supported on Linux\n";
#endif
}

void signal_handler(int sig) {
    std::cout << "\nInterrupt signal (" << sig << ") received. Stopping motors...\n";
    g_running = false;
}

void print_direct_control_status(const bodyos::DirectControlStatus& status) {
    const auto reason = static_cast<bodyos::DirectControlExitReason>(status.exit_reason);
    std::cout << "    work_mode="
              << bodyos::work_mode_to_string(static_cast<bodyos::WorkMode>(status.work_mode))
              << " active=" << static_cast<int>(status.direct_control_active)
              << " link_connected=" << static_cast<int>(status.link_connected)
              << " exit_seq=" << status.exit_seq
              << " exit_reason=" << bodyos::direct_control_exit_reason_to_string(reason)
              << " (" << static_cast<int>(status.exit_reason) << ")\n";
    if (status.torque_clamped_mask != 0 || status.angle_limited_mask != 0 ||
        status.speed_limited_mask != 0) {
        std::cout << "    protection masks: torque_clamped=0x" << std::hex
                  << static_cast<int>(status.torque_clamped_mask)
                  << " angle_limited=0x" << static_cast<int>(status.angle_limited_mask)
                  << " speed_limited=0x" << static_cast<int>(status.speed_limited_mask)
                  << std::dec << "\n";
    }
}

bool confirm_direct_control() {
    std::cout << "\n[WARNING] Please ensure the device can be operated safely. "
                 "Wear or secure the device properly before continuing!\n"
              << "Continue? [y/N]: " << std::flush;
    std::string answer;
    if (!std::getline(std::cin, answer)) {
        std::cerr << "\n[ABORT] No confirmation from stdin; direct motor control cancelled.\n";
        return false;
    }
    return !answer.empty() && (answer[0] == 'y' || answer[0] == 'Y');
}

void print_usage(const char* prog_name) {
    std::cout << "Usage: " << prog_name << " [options]\n\n"
              << "Options:\n"
              << "  -h, --help            Show this help message\n"
              << "  -m, --mode <int>      Control mode: 0=TORQUE (1=VELOCITY and 2=POSITION are temporarily disabled)\n"
              << "  -n, --node <int>      Node mask (1=HipL, 2=HipR, 3=KneeL, 4=KneeR, 15=All. default: 15)\n"
              << "  -v, --value <float>   Target control value (default: 0.1)\n"
              << "                        - Speed limit: [-40.0, 40.0] turn/s\n"
              << "                        - Pos limit:   [-32.0, 32.0] turns\n"
              << "                        - Torque limit:[-2.0, 2.0] Nm\n"
              << "  -t, --time <float>    Control duration in seconds (default: 5.0)\n"
              << "  -f, --freq <int>      Control frequency in Hz (default: 100, range: 100-500)\n"
              << "  -c, --cpu <list>      Optional CPU affinity, e.g. 2 or 2,3\n"
              << "  -r, --read            Read current motor control mode and exit\n"
              << "\nExample:\n"
              << "  " << prog_name << " -m 0 -n 1 -v 2.0\n"
              << "  " << prog_name << " -m 0 -n 15 -v 1.0 -t 10 --cpu 2,3\n"
              << "  " << prog_name << " -m 0 -n 15 -v 1.0 -f 250\n"
              << "  " << prog_name << " -r\n";
}

int main(int argc, char** argv) {
    int control_mode = 0;
    uint8_t node_mask = 0x0F;
    bool read_only = false;
    float target_value = 0.1f;
    float duration_s = 5.0f;
    int control_freq_hz = 100;
    std::string cpu_list;

    // Parse command-line arguments
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "-h") == 0 || std::strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]); return 0;
        } else if (std::strcmp(argv[i], "-r") == 0 || std::strcmp(argv[i], "--read") == 0) {
            read_only = true;
        } else if ((std::strcmp(argv[i], "-m") == 0 || std::strcmp(argv[i], "--mode") == 0) && i + 1 < argc) {
            control_mode = std::atoi(argv[++i]);
            if (control_mode < 0 || control_mode > 2) {
                std::cerr << "Invalid control mode. Please specify 0, 1, or 2.\n";
                return 1;
            }
        } else if ((std::strcmp(argv[i], "-n") == 0 || std::strcmp(argv[i], "--node") == 0) && i + 1 < argc) {
            int n = std::atoi(argv[++i]);
            if (n >= 1 && n <= 4) {
                node_mask = bodyos::az::get_node_mask_by_id(n);
            } else if (n == 15 || n == 0x0F) {
                node_mask = 0x0F;
            } else {
                std::cerr << "Invalid node mask. Please specify 1~4 or 15.\n";
                return 1;
            }
        } else if ((std::strcmp(argv[i], "-v") == 0 || std::strcmp(argv[i], "--value") == 0) && i + 1 < argc) {
            target_value = std::atof(argv[++i]);
        } else if ((std::strcmp(argv[i], "-t") == 0 || std::strcmp(argv[i], "--time") == 0) && i + 1 < argc) {
            duration_s = static_cast<float>(std::atof(argv[++i]));
        } else if ((std::strcmp(argv[i], "-f") == 0 || std::strcmp(argv[i], "--freq") == 0) && i + 1 < argc) {
            const char* freq_text = argv[++i];
            char* end = nullptr;
            errno = 0;
            const long value = std::strtol(freq_text, &end, 10);
            if (errno != 0 || end == freq_text || *end != '\0') {
                std::cerr << "[SAFETY ERROR] Invalid control frequency; expected an integer Hz value.\n";
                return 1;
            }
            if (value < 100) {
                std::cerr << "[SAFETY ERROR] Control frequency must be at least 100 Hz!\n";
                return 1;
            }
            if (value > 500) {
                std::cerr << "[SAFETY ERROR] Control frequency must be at most 500 Hz!\n";
                return 1;
            }
            control_freq_hz = static_cast<int>(value);
        } else if ((std::strcmp(argv[i], "-c") == 0 || std::strcmp(argv[i], "--cpu") == 0) && i + 1 < argc) {
            cpu_list = argv[++i];
        } else {
            std::cerr << "Unknown argument: " << argv[i] << "\n";
            print_usage(argv[0]); return 1;
        }
    }

    // Velocity/position control interfaces are disabled in the SDK (return NOT_SUPPORTED);
    // this example only supports torque mode.
    if (control_mode != 0) {
        std::cerr << "[ERROR] VELOCITY (1) and POSITION (2) control are temporarily disabled; use -m 0.\n";
        return 1;
    }

    if (std::isnan(duration_s) || duration_s <= 0.0f) {
        std::cerr << "[SAFETY ERROR] Control duration must be greater than 0 seconds!\n";
        return 1;
    }

    // Safety protection: input value range limit
    if (control_mode == 0) { // Torque mode
        if (std::isnan(target_value) || target_value < -2.0f || target_value > 2.0f) {
            std::cerr << "[SAFETY ERROR] Torque value must be between -2.0 and 2.0 Nm!\n";
            return 1;
        }
    } else if (control_mode == 1) { // Velocity mode
        if (std::isnan(target_value) || target_value < -40.0f || target_value > 40.0f) {
            std::cerr << "[SAFETY ERROR] Speed value must be between -40.0 and 40.0 turn/s!\n";
            return 1;
        }
    } else if (control_mode == 2) { // Position mode
        if (std::isnan(target_value) || target_value < -32.0f || target_value > 32.0f) {
            std::cerr << "[SAFETY ERROR] Position value must be between -32.0 and 32.0 turns!\n";
            return 1;
        }
    }

    if (!read_only && !confirm_direct_control()) {
        return 1;
    }

    bodyos::LogConfig lcfg;
    lcfg.console = true;
    lcfg.level = bodyos::LogLevel::INFO;
    bodyos::Logger::instance().init(lcfg);

    // Set CPU affinity before creating BodyClient and its background threads so the
    // control loop and later threads inherit the mask.
    if (!cpu_list.empty()) {
        apply_cpu_affinity(cpu_list);
    }

    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);

    try {
        bodyos::BodyClient client(bodyos::ipc::DEFAULT_SOCK_PATH);
        std::cout << "Connected to BodyOS Daemon.\n";
        bool handback_required = false;
        bool disable_required = false;

        auto run = [&]() -> int {
            // =====================================================================
            // 1. Take over work mode
            // =====================================================================
            std::cout << "[1] Requesting USER_CONTROL WorkMode...\n";
            handback_required = true;
            bool mode_ok = false;
            bodyos::ErrorCode mode_result = bodyos::ErrorCode::UNKNOWN;
            for (int i = 0; i < 10; ++i) {
                mode_result = client.request_work_mode_status(bodyos::WorkMode::USER_CONTROL);
                if (mode_result == bodyos::ErrorCode::OK) {
                    mode_ok = true;
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
            }
            if (!mode_ok) {
                bodyos::print_work_mode_denied_reason(
                    client, bodyos::WorkMode::USER_CONTROL, mode_result);
                return 1;
            }
            if (client.get_work_mode() != bodyos::WorkMode::USER_CONTROL) {
                std::cerr << "[ERROR] USER_CONTROL mode was not confirmed.\n";
                return 1;
            }

            // =====================================================================
            // 2. Verify gait_mode = 1 (request_work_mode already set it in daemon)
            // =====================================================================
            std::cout << "[2] Verifying motor control takeover (gait_mode = 1)...\n";
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            uint8_t gait_mode = client.get_gait_mode();
            if (gait_mode != 1) {
                std::cerr << "    [ERROR] Failed to take over gait_mode!\n";
                return 1;
            }
            std::cout << "    Successfully took over control.\n";

            if (read_only) {
                std::cout << "[3] Reading current Motor Control Mode...\n";
                uint32_t mode_raw = client.read_config(bodyos::az::DriverConfigIndex::CONTROL_MODE);
                std::string mode_str = "UNKNOWN";
                switch (mode_raw) {
                    case 0: mode_str = "CURRENT (0)"; break;
                    case 1: mode_str = "VELOCITY (1)"; break;
                    case 2: mode_str = "POSITION_FILTER (2)"; break;
                    case 3: mode_str = "POSITION_PROFILE (3)"; break;
                }
                std::cout << "    Current Mode: " << mode_str << "\n";
                return 0;
            }

            // =====================================================================
            // 4. Set motor control mode
            // =====================================================================
            std::cout << "[4] Setting Motor Control Mode...\n";
            if (control_mode == 0) {
                client.set_motor_control_mode(bodyos::az::DriverControlMode::CURRENT);
            } else if (control_mode == 1) {
                client.set_motor_control_mode(bodyos::az::DriverControlMode::VELOCITY);
            } else if (control_mode == 2) {
                client.set_motor_control_mode(bodyos::az::DriverControlMode::POSITION_FILTER);
            }

            // =====================================================================
            // 5. Enable motors
            // =====================================================================
            std::cout << "[5] Enabling motors (mask: 0x" << std::hex << (int)node_mask << std::dec << ")...\n";
            disable_required = true;
            client.set_motor_enable(true, node_mask);
            std::this_thread::sleep_for(std::chrono::milliseconds(500));

            // =====================================================================
            // 6. Execute control (single-threaded synchronous mode, underlying layer ensured non-blocking by asynchronous queue)
            // =====================================================================
            const auto control_end = std::chrono::steady_clock::now() +
                std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                    std::chrono::duration<float>(duration_s));
            bool direct_control_lost = false;
            auto next_status_poll = std::chrono::steady_clock::now();
            auto poll_direct_control_status = [&]() -> bool {
                const auto now = std::chrono::steady_clock::now();
                if (now < next_status_poll) return true;
                next_status_poll = now + std::chrono::milliseconds(200);
                const auto status = client.get_direct_control_status();
                if (!status) {
                    std::cout << "[SAFETY] Failed to query direct control status; stopping control loop.\n";
                    direct_control_lost = true;
                    return false;
                }
                if (!status->direct_control_active ||
                    status->work_mode != static_cast<uint8_t>(bodyos::WorkMode::USER_CONTROL) ||
                    !status->link_connected) {
                    std::cout << "[SAFETY] Direct control ended on daemon; stopping control loop.\n";
                    print_direct_control_status(*status);
                    direct_control_lost = true;
                    return false;
                }
                return true;
            };

            if (control_mode == 0) {
                std::cout << "[6] Running TORQUE control at " << target_value << " Nm for "
                          << duration_s << "s (" << control_freq_hz << "Hz)...\n";
                float torque[4] = {target_value, target_value, target_value, target_value};
                const auto control_period = std::chrono::nanoseconds(1000000000LL / control_freq_hz);
                auto next_tick = std::chrono::steady_clock::now();
                while (g_running && std::chrono::steady_clock::now() < control_end) {
                    if (!poll_direct_control_status()) break;
                    try {
                        client.set_torque(node_mask, torque);
                    } catch (const std::exception& e) {
                        std::cerr << "[WARN] set_torque failed: " << e.what() << "\n";
                    }
                    next_tick += control_period;
                    const auto now = std::chrono::steady_clock::now();
                    if (next_tick > now) {
                        std::this_thread::sleep_until(next_tick);
                    } else {
                        next_tick = now;
                    }
                }
            }
            else if (control_mode == 1) {
                std::cout << "[6] Running VELOCITY control at " << target_value << " turn/s for "
                          << duration_s << "s...\n";
                float velocity[4] = {target_value, target_value, target_value, target_value};
                try {
                    client.set_velocity(node_mask, velocity);
                } catch (const std::exception& e) {
                    std::cerr << "[WARN] set_velocity failed: " << e.what() << "\n";
                }
                // Wait for the motor to reach the specified speed and maintain it
                while (g_running && std::chrono::steady_clock::now() < control_end) {
                    if (!poll_direct_control_status()) break;
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
            }
            else if (control_mode == 2) {
                std::cout << "[6] Running POSITION control to " << target_value << " turns for "
                          << duration_s << "s...\n";
                float position[4] = {target_value, target_value, target_value, target_value};
                try {
                    client.set_position(node_mask, position);
                } catch (const std::exception& e) {
                    std::cerr << "[WARN] set_position failed: " << e.what() << "\n";
                }
                // Wait for the motor to reach the specified position
                while (g_running && std::chrono::steady_clock::now() < control_end) {
                    if (!poll_direct_control_status()) break;
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
            }

            if (direct_control_lost) {
                std::cout << "[SAFETY] Daemon has already zeroed/disabled outputs; skipping client disable.\n";
                disable_required = false;
                handback_required = false;
                return 1;
            }

            // =====================================================================
            // 7. Safety exit protection
            // =====================================================================
            std::cout << "\n[7] Stopping motors and disengaging...\n";
            float zero[4] = {0.0f, 0.0f, 0.0f, 0.0f};

            // Force torque = 0 and disable motors before exiting
            try {
                client.set_torque(node_mask, zero);
                std::this_thread::sleep_for(std::chrono::milliseconds(100));

                client.set_motor_enable(false, node_mask);
                disable_required = false;
                std::cout << "Motors disabled. Demo finished successfully.\n";
            } catch (const std::exception& e) {
                // Catch exceptions during the exit phase to prevent abnormal program crash
                std::cerr << "[WARN] Failed to send stop command: " << e.what() << "\n";
                return 1;
            }

            return 0;
        };

        int result = 0;
        try {
            result = run();
        } catch (const std::exception& e) {
            std::cerr << "Error: " << e.what() << "\n";
            result = 1;
        }

        if (disable_required) {
            float zero[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            try {
                client.set_torque(node_mask, zero);
            } catch (const std::exception& e) {
                std::cerr << "[WARN] Failed to send zero torque: " << e.what() << "\n";
                result = 1;
            }
            try {
                client.set_motor_enable(false, node_mask);
            } catch (const std::exception& e) {
                std::cerr << "[ERROR] Failed to confirm motor disable: " << e.what() << "\n";
                result = 1;
            }
        }

        if (handback_required) {
            const char* stage = "requesting AZ_CONTROL";
            try {
                const auto mode_result =
                    client.request_work_mode_status(bodyos::WorkMode::AZ_CONTROL);
                if (mode_result != bodyos::ErrorCode::OK) {
                    bodyos::print_work_mode_denied_reason(
                        client, bodyos::WorkMode::AZ_CONTROL, mode_result);
                    result = 1;
                } else {
                    stage = "reading work mode";
                    auto mode = client.get_work_mode();
                    if (mode != bodyos::WorkMode::AZ_CONTROL) {
                        std::cerr << "[ERROR] AZ_CONTROL not confirmed; work mode is "
                                  << bodyos::work_mode_to_string(mode) << ".\n";
                        result = 1;
                    } else {
                        stage = "checking link status";
                        if (!client.link_is_connected()) {
                            std::cerr << "[WARN] Physical link disconnected; "
                                         "skipped gait mode readback.\n";
                            result = 1;
                        } else {
                            stage = "reading gait mode";
                            auto gait = client.get_gait_mode();
                            for (int attempt = 1; gait == 1 && attempt < 10; ++attempt) {
                                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                                gait = client.get_gait_mode();
                            }
                            if (gait != 0) {
                                std::cerr << "[ERROR] AZ_CONTROL confirmed, but gait mode response is "
                                          << static_cast<int>(gait) << " (expected 0).\n";
                                result = 1;
                            } else {
                                std::cout << "Control returned to the AZ device (gait mode 0).\n";
                            }
                        }
                    }
                }
            } catch (const std::exception& e) {
                std::cerr << "[ERROR] Failed while " << stage << ": " << e.what() << "\n";
                result = 1;
            }
        }
        return result;
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }

    return 0;
}