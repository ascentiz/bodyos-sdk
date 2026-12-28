// =============================================================================
// @file        body_assist_control.cpp
// @brief       BLE assist mode control demo
// @author      Dennis Xie <xiezhaoli@roboct.com>
// @copyright   Copyright (c) 2026 Ascentiz / Roboct. All rights reserved.
//
// Features:
//   1. Ensures the gait mode is taken over by the AZ device.
//   2. Receives user-input assist parameters (mode, scene, level, pause state).
//   3. Utilizes the SDK's incremental update mechanism to send only modified
//      parameters, preserving original device values for others.
//   4. Supports the --read/-r flag to read and print current assist parameters
//      directly from the local cache.
// =============================================================================
#include "bodyos/app/client.hpp"
#include "bodyos/common/logger.hpp"
#include "bodyos/ipc/ipc_protocol.hpp"
#include <bitset>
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
              << "  -r, --read            Read current assist parameters and exit\n"
              << "  -m, --mode <int>      Assist mode: 0=EASE, 1=ACC, 2=TRAIN\n"
              << "  -s, --scene <int>     Target scene: 0~10 depends on mode, EASE/ACC: 0~10, TRAIN: 0~3\n"
              << "  -l, --level <int>     Assist level: 0~100%\n"
              << "  -p, --pause <int>     Assist pause: 0=Active, 1=Pause\n"
              << "  -a, --auto <int>      Auto-recognize: 0=Off, 1=On\n"
              << "  -e, --ease <hex>      EASE scene bit-switch: 0x000F~0x07FF (low 4 bits fixed 1)\n"
              << "  -c, --acc <hex>       ACC scene bit-switch: 0x000F~0x07FF (low 4 bits fixed 1)\n"
              << "  -t, --train <hex>     TRAIN scene bit-switch: 0x03~0x0F (low 2 bits fixed 1)\n"
              << "\nExamples:\n"
              << "  " << prog_name << " -r\n"
              << "  " << prog_name << " -m 0 -s 2 -l 50 -p 0\n"
              << "  " << prog_name << " -a 0 -e 0x0000 -c 0x0000 -t 0x00\n";
}

void print_assist_status(const bodyos::BleAsistSetReqAck& assist) {
    std::cout << "------ Current Assist Status ------\n";
    std::cout << "Device Type   : " << (int)assist.device_type << "\n";
    std::cout << "Cmd Type      : 0x" << std::hex << (int)assist.cmd_type << std::dec << "\n";
    std::cout << "Cmd Length    : " << (int)assist.cmd_len << "\n";
    std::cout << "Assist Mode   : " << (int)assist.cmd_mode << " (0=EASE, 1=ACC, 2=TRAIN)\n";
    std::cout << "Scene         : " << (int)assist.scene << "\n";
    std::cout << "Assist Level  : " << (int)assist.level_value << "%\n";
    std::cout << "Assist Status : " << (assist.asist_pause ? "Paused" : "Activated") << " (" << (int)assist.asist_pause << ")\n";
    std::cout << "Auto Recognize: " << (assist.auto_recognize ? "ON" : "OFF") << " (" << (int)assist.auto_recognize << ")\n";
    std::cout << "Ease Scenes   : 0x" << std::hex << assist.ease_scene_bit_switch << std::dec
              << " (0b" << std::bitset<16>(assist.ease_scene_bit_switch) << ")\n";
    std::cout << "Acc Scenes    : 0x" << std::hex << assist.acc_scene_bit_switch << std::dec
              << " (0b" << std::bitset<16>(assist.acc_scene_bit_switch) << ")\n";
    std::cout << "Train Scene   : 0x" << std::hex << (int)assist.train_scene_bit_switch << std::dec
              << " (0b" << std::bitset<8>(assist.train_scene_bit_switch) << ")\n";
    
    std::cout << "Reserved      : 0x" 
              << std::hex << std::setfill('0') << std::setw(2) << (int)assist.reserved[0] 
              << " 0x" << std::setw(2) << (int)assist.reserved[1] 
              << std::dec << std::setfill(' ') << "\n";
              
    std::cout << "--------------------------------\n";
}

int main(int argc, char** argv) {
    bool read_only = false;
    
    // use std::optional to distinguish between "not passed" and "passed 0"
    std::optional<uint8_t> target_mode;
    std::optional<uint8_t> target_scene;
    std::optional<uint8_t> target_level;
    std::optional<uint8_t> target_pause;
    std::optional<uint8_t> target_auto;
    std::optional<uint16_t> target_ease;
    std::optional<uint16_t> target_acc;
    std::optional<uint8_t> target_train;

    // parse command line arguments
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "-h") == 0 || std::strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        } else if (std::strcmp(argv[i], "-r") == 0 || std::strcmp(argv[i], "--read") == 0) {
            read_only = true;
        } else if ((std::strcmp(argv[i], "-m") == 0 || std::strcmp(argv[i], "--mode") == 0) && i + 1 < argc) {
            uint8_t m = static_cast<uint8_t>(std::atoi(argv[++i]));
            if (m != 0 && m != 1 && m != 2) {
                std::cerr << "Error: Invalid mode. Must be 0(EASE), 1(ACC), or 2(TRAIN).\n";
                return 1;
            }
            target_mode = m;
        } else if ((std::strcmp(argv[i], "-s") == 0 || std::strcmp(argv[i], "--scene") == 0) && i + 1 < argc) {
            target_scene = static_cast<uint8_t>(std::atoi(argv[++i]));
        } else if ((std::strcmp(argv[i], "-l") == 0 || std::strcmp(argv[i], "--level") == 0) && i + 1 < argc) {
            auto l = static_cast<uint8_t>(std::atoi(argv[++i]));
            if (l > 100) {
                std::cerr << "Error: Invalid level. Must be 0~100.\n";
                return 1;
            }
            target_level = l;
        } else if ((std::strcmp(argv[i], "-p") == 0 || std::strcmp(argv[i], "--pause") == 0) && i + 1 < argc) {
            auto p = static_cast<uint8_t>(std::atoi(argv[++i]));
            if (p != 0 && p != 1) {
                std::cerr << "Error: Invalid pause state. Must be 0(activated) or 1(paused).\n";
                return 1;
            }
            target_pause = p;
        } else if ((std::strcmp(argv[i], "-a") == 0 || std::strcmp(argv[i], "--auto") == 0) && i + 1 < argc) {
            auto a = std::atoi(argv[++i]);
            if (a != 0 && a != 1) {
                std::cerr << "Error: Invalid auto-recognize. Must be 0(off) or 1(on).\n";
                return 1;
            }
            target_auto = static_cast<uint8_t>(a);
        } else if ((std::strcmp(argv[i], "-e") == 0 || std::strcmp(argv[i], "--ease") == 0) && i + 1 < argc) {
            try {
                unsigned long v = std::stoul(argv[++i], nullptr, 16);
                if (v > 0x07FF || (v & 0x000F) != 0x000F) throw std::out_of_range("EASE scene bit-switch");
                target_ease = static_cast<uint16_t>(v);
            } catch (...) {
                std::cerr << "Error: Invalid EASE scene bit-switch. Use 0x000F~0x07FF; low 4 bits must remain 1.\n";
                return 1;
            }
        } else if ((std::strcmp(argv[i], "-c") == 0 || std::strcmp(argv[i], "--acc") == 0) && i + 1 < argc) {
            try {
                unsigned long v = std::stoul(argv[++i], nullptr, 16);
                if (v > 0x07FF || (v & 0x000F) != 0x000F) throw std::out_of_range("ACC scene bit-switch");
                target_acc = static_cast<uint16_t>(v);
            } catch (...) {
                std::cerr << "Error: Invalid ACC scene bit-switch. Use 0x000F~0x07FF; low 4 bits must remain 1.\n";
                return 1;
            }
        } else if ((std::strcmp(argv[i], "-t") == 0 || std::strcmp(argv[i], "--train") == 0) && i + 1 < argc) {
            try {
                unsigned long v = std::stoul(argv[++i], nullptr, 16);
                if (v > 0x0F || (v & 0x03) != 0x03) throw std::out_of_range("TRAIN scene bit-switch");
                target_train = static_cast<uint8_t>(v);
            } catch (...) {
                std::cerr << "Error: Invalid TRAIN scene bit-switch. Use 0x03~0x0F; low 2 bits must remain 1.\n";
                return 1;
            }
        } else {
            std::cerr << "Unknown argument: " << argv[i] << "\n";
            print_usage(argv[0]);
            return 1;
        }
    }

    // use optional's has_value() to check if the user passed the parameter
    if (!read_only && !target_mode.has_value() && !target_scene.has_value() && 
        !target_level.has_value() && !target_pause.has_value() &&
        !target_auto.has_value() && !target_ease.has_value() &&
        !target_acc.has_value() && !target_train.has_value()) {
        print_usage(argv[0]); 
        return 1;
    }

    // scene validation (intercept before connecting to the SDK)
    if (target_scene.has_value()) {
        if (target_mode.has_value()) {
            if ((*target_mode == 0 || *target_mode == 1) && *target_scene > 10) {
                std::cerr << "Error: Invalid scene. EASE/ACC mode scene must be 0~10.\n";
                return 1;
            } else if (*target_mode == 2 && *target_scene > 3) {
                std::cerr << "Error: Invalid scene. TRAIN mode scene must be 0~3.\n";
                return 1;
            }
        } else {
            std::cerr << "Warning: Scene provided without mode. It will be validated against the device's current mode.\n";
        }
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

        // Daemon already enables automatic reporting on startup, wait 500ms for data (heartbeat) to be ready
        std::this_thread::sleep_for(std::chrono::milliseconds(500));

        if (read_only) {
            auto assist_status = client.fetch_ble_assist_status();
            if (assist_status) {
                print_assist_status(*assist_status);
            } else {
                std::cerr << "[ERROR] Link disconnected or no Assist data received yet.\n";
                return 1;
            }
            return 0;
        }

        // =====================================================================
        // 3. check and set gait mode control
        // =====================================================================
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

        // =====================================================================
        // 4. set assist mode, scene, level, and switch
        // =====================================================================
        std::cout << "\n[1] Setting Assist Mode...\n";
        if (target_mode)    std::cout << "    Target Mode: " << (int)*target_mode << "\n";
        if (target_scene)   std::cout << "    Target Scene: " << (int)*target_scene << "\n";
        if (target_level)   std::cout << "    Target Level: " << (int)*target_level << "%\n";
        if (target_pause)   std::cout << "    Target Pause: " << (int)*target_pause << "\n";
        if (target_auto)    std::cout << "    Target Auto Recognize: " << (int)*target_auto << "\n";
        if (target_ease)    std::cout << "    Target Ease Scenes: 0x" << std::hex << std::setw(4) << std::setfill('0')
                            << *target_ease << std::dec << std::setfill(' ') << "\n";
        if (target_acc)     std::cout << "    Target Acc Scenes: 0x" << std::hex << std::setw(4) << std::setfill('0')
                            << *target_acc << std::dec << std::setfill(' ') << "\n";
        if (target_train)   std::cout << "    Target Train Scene: 0x" << std::hex << std::setw(2) << std::setfill('0')
                            << (int)*target_train << std::dec << std::setfill(' ') << "\n";

        // just pass optional objects
        client.update_ble_assist(target_mode, target_scene, target_level, target_pause,
                                 target_auto, target_ease, target_acc, target_train);
        
        std::cout << "    Assist Mode updated successfully.\n";

        std::this_thread::sleep_for(std::chrono::seconds(1));
        std::cout << "\nDemo finished successfully.\n";

    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }

    return 0;
}
