// =============================================================================
// @file        ipc_protocol.hpp
// @brief       IPC frame definitions
// @author      Dennis Xie <xiezhaoli@roboct.com>
// @copyright   Copyright (c) 2026 Ascentiz / Roboct. All rights reserved.
// =============================================================================
#pragma once
#include <cstdint>
#include <cstddef>

namespace bodyos::ipc {

enum class MsgType : uint8_t {
    // Driver control and configuration
    SET_MOTOR_ENABLE        = 0x01,
    SET_TORQUE              = 0x02,
    SET_VELOCITY            = 0x03,
    SET_POSITION            = 0x04,
    CLEAR_ERROR             = 0x05,
    WRITE_CONFIG            = 0x06,
    READ_CONFIG             = 0x07,
    SAVE_CONFIG             = 0x08,
    SET_GAIT_MODE           = 0x50,
    GET_GAIT_MODE           = 0x51,
    GET_FW_VERSION          = 0x52,
    SET_DRIVER_AUTO_REPORT  = 0x53,

    ENABLE_DEFAULT_REPORTS  = 0x60,
    
    // Active queries
    GET_IMU                 = 0x61,
    GET_IMU_QUA             = 0x62,
    GET_BARO                = 0x63,
    GET_BMS                 = 0x64,
    GET_LEG                 = 0x65,
    
    // Cache reads
    GET_LATEST_SENSORS       = 0x70,
    GET_BLE_HEART            = 0x71,
    GET_LINK_STATUS          = 0x72,

     // BLE assist control
    BLE_SET_ASSIST          = 0x80,
    BLE_SET_BOOST           = 0x81,
    BLE_SET_EXPERT          = 0x82,
    BLE_GET_EXPERT_PARAM    = 0x83,

    // User work mode
    REQUEST_WORK_MODE       = 0x90, // Request a work mode switch
    GET_WORK_MODE           = 0x91, // Query the current work mode
    GET_DIRECT_CONTROL_STATUS = 0x92, // Query direct-control status, exit reason and limit masks
};

constexpr size_t MAX_PAYLOAD = 512; // Increased because the AllSensors struct is about 284 bytes
constexpr size_t HEADER_SIZE = 6;

struct Header {
    uint8_t  msg_type;
    uint8_t  reserved; // response: daemon ErrorCode (0=OK); request: 0
    uint16_t payload_len;
    uint16_t req_id;
};

constexpr const char* DEFAULT_SOCK_PATH = "/run/bodyos/bodyos.sock"; // Control and queries (bidirectional)
constexpr const char* STREAM_SOCK_PATH = "/run/bodyos/bodyos_stream.sock"; // High-frequency sensor streaming (daemon sends, client receives)

} // namespace bodyos::ipc
