// =============================================================================
// @file        ibody.hpp
// @brief       BodyOS abstract business interface
// @author      Dennis Xie <xiezhaoli@roboct.com>
// @copyright   Copyright (c) 2026 Ascentiz / Roboct. All rights reserved.
//
// Purpose:
//   Defines the IBody pure virtual interface, the common base class of Body
//   (single-process direct connection) and BodyClient (multi-process over IPC).
//   Third-party users program against IBody and can switch seamlessly between
//   direct and IPC modes.
//
//   Interfaces are grouped into:
//     1. Driver control (velocity/torque/position, etc.)
//     2. Configuration read/write and gait mode settings
//     3. Auto-report toggles
//     4. Active queries (trigger CAN transactions and fetch in real time)
//     5. Cache reads (non-blocking; latest snapshot from the daemon receive thread)
// =============================================================================
#pragma once
#include "bodyos/common/types.hpp"
#include "bodyos/az/az_driver_config.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace bodyos {

class IBody {
public:
    virtual ~IBody() = default;

    // =============================================================================
    // Device and controller link status
    // =============================================================================
    virtual bool link_is_connected() const = 0;

    // =============================================================================
    // Driver control
    // =============================================================================
    virtual void set_motor_enable(bool enable, uint8_t node_mask = 0x0F) = 0;
    virtual void set_torque(uint8_t node_mask, const float nm[4]) = 0;
    virtual void set_velocity(uint8_t node_mask, const float turn_s[4]) = 0;
    virtual void set_position(uint8_t node_mask, const float turn[4]) = 0;
    virtual void clear_error(uint8_t node_mask = 0x0F) = 0;
    virtual void save_config() = 0;

    // =============================================================================
    // Configuration and gait
    // =============================================================================
    virtual uint32_t read_config(az::DriverConfigIndex idx) = 0;
    virtual void write_config_int(az::DriverConfigIndex idx, int32_t value) = 0;
    virtual void write_config_float(az::DriverConfigIndex idx, float value) = 0;
    virtual void set_gait_mode(uint8_t mode) = 0;
    virtual uint8_t get_gait_mode() = 0;
    virtual std::string get_firmware_version() = 0;

    // =============================================================================
    // Full control of BLE assist/BOOST/expert modes
    // =============================================================================
    virtual std::optional<BleAsistSetReqAck> ble_set_assist(const BleAsistSetReqAck& req) = 0;
    virtual std::optional<BleBoostModeReqAck> ble_set_boost(const BleBoostModeReqAck& req) = 0;
    virtual std::optional<BleExpertModeReqAck> ble_set_expert(const BleExpertModeReqAck& req) = 0;
    virtual std::optional<BleExpertModeParamGetAck> ble_get_expert() = 0;

    // =============================================================================
    // Cache reads (non-blocking; return the latest full snapshot from memory)
    // =============================================================================
    virtual std::optional<AllSensors> latest_sensors() const = 0;
};

} // namespace bodyos
