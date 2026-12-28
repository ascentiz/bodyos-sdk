// =============================================================================
// @file        body_boost_control.cpp
// @brief       BLE boost mode control demo
// @author      Dennis Xie <xiezhaoli@roboct.com>
// @copyright   Copyright (c) 2026 Ascentiz / Roboct. All rights reserved.
//
// Features:
//   1. Ensures the gait mode is taken over by the AZ device.
//   2. Sends a boost mode request (boost_mode: 0 = start boost, 1 = stop boost).
//   3. Supports --read/-r option to read the current boost status from local cache.
//   4. Supports --check/-c option to inspect unmet boost-start conditions.
// =============================================================================
#include "bodyos/app/client.hpp"
#include "bodyos/common/alarms.hpp"
#include "bodyos/common/logger.hpp"
#include "bodyos/ipc/ipc_protocol.hpp"
#include <iostream>
#include <iomanip>
#include <chrono>
#include <thread>
#include <cstdlib>
#include <cstring>
#include <optional>

void print_usage(const char* prog_name) {
    std::cout << "Usage: " << prog_name << " [options]\n\n"
              << "Options:\n"
              << "  -h, --help            Show this help message\n"
              << "  -r, --read            Read current boost status from cache and exit\n"
              << "  -c, --check           Check boost start conditions and exit\n"
              << "  --start               Start boost (send boost_mode=0)\n"
              << "  --stop                Stop boost (send boost_mode=1)\n"
              << "\nExamples:\n"
              << "  " << prog_name << " -r\n"
              << "  " << prog_name << " --check\n"
              << "  " << prog_name << " --start\n"
              << "  " << prog_name << " --stop\n";
}

void print_boost_status(const bodyos::BleBoostModeReqAck& boost) {
    const char* state = boost.boost_mode == 0 ? "start"
                      : boost.boost_mode == 1 ? "stop"
                                              : "unknown";
    std::cout << "------ Current BLE Boost Status (From Cache) ------\n";
    std::cout << "Device Type   : " << (int)boost.device_type << "\n";
    std::cout << "Boost State   : " << state
              << " (boost_mode=" << (int)boost.boost_mode << ")\n";
    std::cout << "---------------------------------------------------\n";
}

void print_boost_start_check(const bodyos::BoostStartCheck& check) {
    const auto mark = [](bool ok) { return ok ? "OK  " : "FAIL"; };
    std::cout << "------ Boost Start Conditions ------\n";
    std::cout << "[" << mark(check.not_boost) << "] Not in boost mode (require turbo_mode=0): turbo_mode="
              << (int)check.turbo_mode << "\n";
    std::cout << "[" << mark(check.assist_mode_ok) << "] Assist mode EASE or ACC: cmd_mode="
              << (int)check.cmd_mode << " (" << bodyos::boost_assist_mode_name(check.cmd_mode) << ")\n";
    std::cout << "[" << mark(check.level_ok) << "] Assist level > 80%: level_value="
              << (int)check.level_value << "%\n";
    std::cout << "[" << mark(check.battery_ok) << "] Battery > 50%: battery_power="
              << (int)check.battery_power << "% (BMS soc=" << check.bms_soc << "%)\n";
    std::cout << "[" << mark(check.ble_alarm_ok) << "] No heartbeat error code (require alarm0=0): alarm0=0x"
              << std::hex << std::setw(8) << std::setfill('0') << check.alarm0
              << std::dec << std::setfill(' ') << " ("
              << bodyos::alarms::to_string(check.alarm0) << ")\n";
    std::cout << "[" << mark(check.cooldown_ok) << "] Cooldown > 60s: turbo_time="
              << (int)check.turbo_time << "s\n";
    std::cout << "Summary: " << (check.all_ok() ? "READY to start boost" : "NOT READY to start boost")
              << "\n";
    std::cout << "------------------------------------\n";
}

std::optional<bodyos::BoostStartCheck> wait_for_boost_start_check(
    bodyos::BodyClient& client, int timeout_ms) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    for (;;) {
        if (auto check = client.check_boost_start_conditions()) return check;
        if (std::chrono::steady_clock::now() >= deadline) return std::nullopt;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
}

std::optional<bodyos::AllSensors> wait_for_boost_mode(bodyos::BodyClient& client,
                                                      uint8_t expected_mode,
                                                      int timeout_ms) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    std::optional<bodyos::AllSensors> last;
    for (;;) {
        if (auto sensors = client.latest_sensors()) {
            last = sensors;
            if (sensors->data.ble_heart.turbo_mode == expected_mode) {
                return sensors;
            }
        }
        if (std::chrono::steady_clock::now() >= deadline) return last;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
}

int main(int argc, char** argv) {
    bool read_only = false;
    bool check_only = false;
    std::optional<uint8_t> boost_action;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "-h") == 0 || std::strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        } else if (std::strcmp(argv[i], "-r") == 0 || std::strcmp(argv[i], "--read") == 0) {
            read_only = true;
        } else if (std::strcmp(argv[i], "-c") == 0 || std::strcmp(argv[i], "--check") == 0) {
            check_only = true;
        } else if (std::strcmp(argv[i], "--start") == 0) {
            boost_action = 0;
        } else if (std::strcmp(argv[i], "--stop") == 0) {
            boost_action = 1;
        } else {
            std::cerr << "Unknown argument: " << argv[i] << "\n";
            print_usage(argv[0]);
            return 1;
        }
    }

    if (read_only && check_only) {
        std::cerr << "Error: --read and --check cannot be used together.\n";
        return 1;
    }
    if (boost_action && (read_only || check_only)) {
        std::cerr << "Error: --start/--stop cannot be used together with --read/--check.\n";
        return 1;
    }
    if (!boost_action && !read_only && !check_only) {
        print_usage(argv[0]);
        return 1;
    }

    bodyos::LogConfig lcfg;
    lcfg.console = true;
    lcfg.level = bodyos::LogLevel::INFO;
    bodyos::Logger::instance().init(lcfg);

    try {
        bodyos::BodyClient client(bodyos::ipc::DEFAULT_SOCK_PATH);
        std::cout << "Connected to BodyOS Daemon.\n";

        if (!read_only && !check_only) {
            std::cout << "Requesting AZ_CONTROL work mode...\n";
            const auto mode_result =
                client.request_work_mode_status(bodyos::WorkMode::AZ_CONTROL);
            if (mode_result != bodyos::ErrorCode::OK) {
                bodyos::print_work_mode_denied_reason(
                    client, bodyos::WorkMode::AZ_CONTROL, mode_result);
                return 1;
            }
        } else if (check_only) {
            std::cout << "Check mode: data collection is allowed in any WorkMode; no mode request needed.\n";
        } else {
            std::cout << "Read-only mode: data collection is allowed in any WorkMode; no mode request needed.\n";
        }
        std::cout << "Current work mode: " << bodyos::work_mode_to_string(client.get_work_mode()) << "\n";

        // wait for the backend heartbeat to sync cached data
        std::this_thread::sleep_for(std::chrono::milliseconds(500));

        if (read_only) {
            auto status = client.fetch_ble_boost_status();
            if (!status) {
                std::cerr << "[ERROR] No boost data cached yet. Make sure device is connected.\n";
                return 1;
            }
            print_boost_status(*status);
            return 0;
        }

        if (check_only) {
            auto check = wait_for_boost_start_check(client, 1500);
            if (!check) {
                std::cerr << "[ERROR] No sensor data cached yet. Make sure device is connected.\n";
                return 1;
            }
            print_boost_start_check(*check);
            return check->all_ok() ? 0 : 1;
        }

        std::cout << "\n[0] Checking Gait Mode Control...\n";
        uint8_t gait_mode = client.get_gait_mode();
        if (gait_mode != 0) {
            std::cout << "    Current mode is " << static_cast<int>(gait_mode)
                      << " (Not AZ). Setting to AZ control (0)...\n";
            client.set_gait_mode(0);

            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            gait_mode = client.get_gait_mode();
            if (gait_mode != 0) {
                std::cerr << "    [ERROR] Failed to take over gait mode! Expected 0, got "
                          << static_cast<int>(gait_mode) << ". Exiting.\n";
                return 1;
            }
            std::cout << "    Successfully took over gait mode (AZ control).\n";
        } else {
            std::cout << "    Gait mode is already AZ control (0).\n";
        }

        std::cout << "\n[1] Sending Boost Control...\n";
        std::cout << "    Boost action: " << (*boost_action == 0 ? "start" : "stop")
                  << " (boost_mode=" << static_cast<int>(*boost_action) << ")\n";
        client.update_ble_boost(*boost_action);
        std::cout << "    Boost request sent.\n";

        const uint8_t expected_mode = (*boost_action == 0) ? 1 : 0;
        auto sensors = wait_for_boost_mode(client, expected_mode, 2000);
        if (sensors && sensors->data.ble_heart.turbo_mode == expected_mode) {
            std::cout << "    Boost state confirmed: turbo_mode="
                      << static_cast<int>(expected_mode) << "\n";
        } else if (*boost_action == 0) {
            std::cout << "    Boost start was not observed.\n";
            if (auto check = client.check_boost_start_conditions()) {
                print_boost_start_check(*check);
            } else {
                std::cerr << "[ERROR] No sensor data cached yet; cannot check boost start conditions.\n";
            }
        } else {
            std::cout << "    Boost stop was not observed (turbo_mode="
                      << (sensors ? static_cast<int>(sensors->data.ble_heart.turbo_mode) : -1)
                      << ").\n";
        }
        std::cout << "\nDemo finished.\n";

    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }

    return 0;
}
