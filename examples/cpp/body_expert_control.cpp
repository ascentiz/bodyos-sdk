// =============================================================================
// @file        body_expert_control.cpp
// @brief       BLE expert mode control demo
// @author      Dennis Xie <xiezhaoli@roboct.com>
// @copyright   Copyright (c) 2026 Ascentiz / Roboct. All rights reserved.
//
// Features:
//   1. Ensures the gait mode is taken over by the AZ device.
//   2. Receives user input for expert mode parameters (smooth coeff, base assist, step speed, etc.).
//   3. Uses the SDK's silent sync mechanism to only send modified parameters, keeping the rest as device defaults.
//   4. Supports --read/-r option to read and print current expert parameters from local cache.
// =============================================================================
#include "bodyos/app/client.hpp"
#include "bodyos/common/logger.hpp"
#include "bodyos/ipc/ipc_protocol.hpp"
#include <iostream>
#include <chrono>
#include <thread>
#include <iomanip>
#include <cstdlib>
#include <cstring>
#include <string>
#include <optional>

void print_usage(const char* prog_name) {
    std::cout << "Usage: " << prog_name << " [options]\n\n"
              << "Options:\n"
              << "  -h, --help            Show this help message\n"
              << "  -r, --read            Read current expert parameters from cache and exit\n"
              << "  -m, --mode <int>      Assist mode (0 or 1)\n"
              << "  -s, --smooth <int>    Assist smooth coeff (-200 ~ 200)\n"
              << "  -b, --base <int>      Assist base (-200 ~ 200)\n"
              << "  -v, --speed <int>     Step speed (-200 ~ 200)\n"
              << "  -f, --freq <int>      Step freq (-200 ~ 200)\n"
              << "  -p, --resp <int>      Assist response level (-200 ~ 200)\n"
              << "  -c, --coeff <int>     Assist coeff (-20 ~ 20)\n"
              << "\nExamples:\n"
              << "  " << prog_name << " -r\n"
              << "  " << prog_name << " -s 50 -b 10\n";
}

// Print current expert mode parameters
void print_expert_status(const bodyos::BleExpertModeReqAck& expert) {
    std::cout << "------ Current BLE Expert Status (From Cache) ------\n";
    std::cout << "Device Type   : " << (int)expert.device_type << "\n";
    std::cout << "Cooling Mode  : " << (int)expert.expert_mode << "\n";
    std::cout << "Phase         : " << (int)expert.begin_phase << " ~ " << (int)expert.end_phase << "\n";
    std::cout << "Assist L/R    : " << (int)expert.assist_percent_left << "% / " 
              << (int)expert.assist_percent_right << "%\n";
    std::cout << "Assist Mode   : " << (int)expert.assist_mode << "\n";
              
    std::cout << "[Core Params]\n";
    std::cout << "  Smooth Coeff: " << expert.assist_smooth_coeff << "\n";
    std::cout << "  Base Assist : " << expert.assist_base << "\n";
    std::cout << "  Step Speed  : " << expert.step_speed << "\n";
    std::cout << "  Step Freq   : " << expert.step_freq << "\n";
    std::cout << "  Resp Level  : " << expert.assist_resp_level << "\n";
    std::cout << "  Assist Coeff: " << expert.assist_coeff << "\n";
    std::cout << "----------------------------------------------------\n";
}

int main(int argc, char** argv) {
    bool read_only = false;
    
    // use optional to distinguish between "not passed" and "passed 0"
    std::optional<int16_t> mode, smooth, base, speed, freq, resp, coeff;

    // parse command line arguments
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "-h") == 0 || std::strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        } else if (std::strcmp(argv[i], "-r") == 0 || std::strcmp(argv[i], "--read") == 0) {
            read_only = true;
        } else if (std::strcmp(argv[i], "-m") == 0 || std::strcmp(argv[i], "--mode") == 0 && i + 1 < argc) {
            auto m = static_cast<uint8_t>(std::atoi(argv[++i]));
            if (m != 0 && m != 1) {
                std::cerr << "Error: mode must be 0 or 1.\n";
                return 1;
            }
            mode = m;
        } else if (std::strcmp(argv[i], "-s") == 0 || std::strcmp(argv[i], "--smooth") == 0 && i + 1 < argc) {
            auto sm = static_cast<int16_t>(std::atoi(argv[++i]));
            if (sm < -200 || sm > 200) {
                std::cerr << "Error: smooth must be in [-200, 200].\n";
                return 1;
            }
            smooth = sm;
        } else if (std::strcmp(argv[i], "-b") == 0 || std::strcmp(argv[i], "--base") == 0 && i + 1 < argc) {
            auto b = static_cast<int16_t>(std::atoi(argv[++i]));
            if (b < -200 || b > 200) {
                std::cerr << "Error: base must be in [-200, 200].\n";
                return 1;
            }
            base = b;
        } else if (std::strcmp(argv[i], "-v") == 0 || std::strcmp(argv[i], "--speed") == 0 && i + 1 < argc) {
            auto sp = static_cast<int16_t>(std::atoi(argv[++i]));
            if (sp < -200 || sp > 200) {
                std::cerr << "Error: speed must be in [-200, 200].\n";
                return 1;
            }
            speed = sp;
        } else if (std::strcmp(argv[i], "-f") == 0 || std::strcmp(argv[i], "--freq") == 0 && i + 1 < argc) {
            auto f = static_cast<int16_t>(std::atoi(argv[++i]));
            if (f < -200 || f > 200) {
                std::cerr << "Error: freq must be in [-200, 200].\n";
                return 1;
            }
            freq = f;
        } else if (std::strcmp(argv[i], "-p") == 0 || std::strcmp(argv[i], "--resp") == 0 && i + 1 < argc) {
            auto r = static_cast<int16_t>(std::atoi(argv[++i]));
            if (r < -200 || r > 200) {
                std::cerr << "Error: resp must be in [-200, 200].\n";
                return 1;
            }
            resp = r;
        } else if (std::strcmp(argv[i], "-c") == 0 || std::strcmp(argv[i], "--coeff") == 0 && i + 1 < argc) {
            auto c = static_cast<int16_t>(std::atoi(argv[++i]));
            if (c < -20 || c > 20) {
                std::cerr << "Error: coeff must be in [-20, 20].\n";
                return 1;
            }
            coeff = c;
        } else {
            std::cerr << "Unknown argument: " << argv[i] << "\n";
            print_usage(argv[0]);
            return 1;
        }
    }

    // if no write parameters are passed and -r is not specified, print usage and exit
    if (!mode && !read_only && !smooth && !base && !speed && !freq && !resp && !coeff) {
        print_usage(argv[0]); 
        return 1;
    }

    bodyos::LogConfig lcfg;
    lcfg.console = true;
    lcfg.level = bodyos::LogLevel::INFO;
    bodyos::Logger::instance().init(lcfg);

    try {
        // 1. connect to daemon
        bodyos::BodyClient client(bodyos::ipc::DEFAULT_SOCK_PATH);
        std::cout << "Connected to BodyOS Daemon.\n";

        // =====================================================================
        // 2. request AZ_CONTROL work mode (only needed for write/control operations)
        // =====================================================================
        if (!read_only) {
            std::cout << "Requesting AZ_CONTROL work mode...\n";
            const auto mode_result =
                client.request_work_mode_status(bodyos::WorkMode::AZ_CONTROL);
            if (mode_result != bodyos::ErrorCode::OK) {
                bodyos::print_work_mode_denied_reason(
                    client, bodyos::WorkMode::AZ_CONTROL, mode_result);
                return 1;
            }
        } else {
            std::cout << "Read-only mode: data collection is allowed in any WorkMode; no mode request needed.\n";
        }
        std::cout << "Current work mode: " << bodyos::work_mode_to_string(client.get_work_mode()) << "\n";

        // wait 500ms for the backend heartbeat to sync cached data
        std::this_thread::sleep_for(std::chrono::milliseconds(500));

        // =====================================================================
        // mode 1: read-only parameters (directly from local memory cache, zero latency)
        // =====================================================================
        if (read_only) {
            auto expert_status = client.fetch_ble_expert_status();
            if (expert_status) {
                print_expert_status(*expert_status);
            } else {
                std::cerr << "[ERROR] No expert data cached yet. Make sure device is connected.\n";
                return 1;
            }
            return 0;
        }

        // =====================================================================
        // mode 2: set parameters
        // =====================================================================
        
        // 3. check and set gait mode control (AZ takeover is 0)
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

        // 4. set parameters
        std::cout << "\n[1] Setting Expert Mode...\n";
        if (mode)   std::cout << "    Target Mode:         " << *mode << "\n";
        if (smooth) std::cout << "    Target Smooth Coeff: " << *smooth << "\n";
        if (base)   std::cout << "    Target Base:         " << *base << "\n";
        if (speed)  std::cout << "    Target Step Speed:   " << *speed << "\n";
        if (freq)   std::cout << "    Target Step Freq:    " << *freq << "\n";
        if (resp)   std::cout << "    Target Resp Level:   " << *resp << "\n";
        if (coeff)  std::cout << "    Target Coeff:        " << *coeff << "\n";

        // Call SDK interface, underlying layer automatically merges cache and initiates CAN communication
        client.update_ble_expert(mode, smooth, base, speed, freq, resp, coeff);
        
        std::cout << "    Expert Mode updated successfully.\n";

        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        std::cout << "\nDemo finished successfully.\n";

    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }

    return 0;
}
