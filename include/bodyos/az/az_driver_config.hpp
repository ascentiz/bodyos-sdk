// =============================================================================
// @file        az_driver_config.hpp
// @brief       AZ driver status, control modes and configuration parameter definitions
// @author      Dennis Xie <xiezhaoli@roboct.com>
// @copyright   Copyright (c) 2026 Ascentiz / Roboct. All rights reserved.
//
// Based on the "Compute Box CANFD Communication Protocol Specification":
//   - 2.1.2 Status word bit definitions
//   - 2.1.3 Control mode definitions
//   - 2.1.4 Configuration parameter index table
// =============================================================================
#pragma once
#include "bodyos/common/errors.hpp"
#include <cstdint>
#include <string>
#include <map>

namespace bodyos::az {

// =============================================================================
// 1.4 Motor node ID definitions (bitmask)
// Upper 4 bits (bit7..bit4) are reserved; lower 4 bits (bit3..bit0) map to the 4 motor nodes.
// A command can set at most 4 nodes.
// =============================================================================
// Bitmask for each node
constexpr uint8_t NODE_HIP_LEFT   = 0x01; // bit0: left hip
constexpr uint8_t NODE_HIP_RIGHT  = 0x02; // bit1: right hip
constexpr uint8_t NODE_KNEE_LEFT  = 0x04; // bit2: left knee
constexpr uint8_t NODE_KNEE_RIGHT = 0x08; // bit3: right knee

// Combined masks
constexpr uint8_t NODE_ALL        = 0x0F; // All 4 nodes
constexpr uint8_t NODE_NONE       = 0x00; // No node (protocol: all zeros means all nodes share the same data, only the first 15 bytes are valid)

// Start offset of each node in the 60B control payload (0..3 = left hip/right hip/left knee/right knee).
// The 4/19/34/49 values in the protocol notes are whole-frame offsets including the 4-byte AZ header; subtract AZ_HDR_SIZE for the payload.
constexpr size_t NODE_INDEX[4] = {0, 15, 30, 45};

// Motors are installed symmetrically left/right; externally everything uses the right side (m1 right hip, m3 right knee) as the reference:
// Left nodes m0 (left hip) and m2 (left knee) have their angle/velocity/current feedback negated for external use,
// and torque/velocity/position commands are likewise negated for these two nodes before sending.
constexpr uint8_t NODE_MIRRORED = NODE_HIP_LEFT | NODE_KNEE_LEFT; // 0x05: m0 and m2

inline bool is_mirrored_node(int index) {
    return index >= 0 && index < 4 && (NODE_MIRRORED & (1u << index)) != 0;
}

// Returns the sign between the node's external reference and hardware direction: -1 for left, +1 for right.
inline float node_mirror_sign(int index) {
    return is_mirrored_node(index) ? -1.0f : 1.0f;
}

inline bool is_valid_node_mask(uint8_t mask) {
    return (mask == NODE_HIP_LEFT || mask == NODE_HIP_RIGHT || 
        mask == NODE_KNEE_LEFT || mask == NODE_KNEE_RIGHT || 
           mask == NODE_ALL || mask == NODE_NONE);
}

// Convenience helper for the business layer to get a mask from motor_id (0..3):
inline uint8_t get_node_mask_by_id(int motor_id) {
    if (motor_id < 1 || motor_id > 4) 
        throw BodyOsError("Invalid motor_id, must be 1~4", ErrorCode::INVALID_PARAM);
    return static_cast<uint8_t>(1 << (motor_id - 1));
}

// =============================================================================
// 2.1.3 Control Mode definitions
// =============================================================================
enum class DriverControlMode : uint8_t {
    CURRENT          = 0, // Current mode
    VELOCITY         = 1, // Velocity mode
    POSITION_FILTER  = 2, // Position filter mode
    POSITION_PROFILE = 3, // Position profile control mode (trajectory planning)
};

// =============================================================================
// 2.1.4 Configuration parameter index table (Config Index)
// =============================================================================
enum class DriverConfigIndex : uint32_t {
    INVERT_MOTOR_DIR        = 1,
    INERTIA                 = 2,
    TORQUE_CONSTANT         = 3,
    MOTOR_POLE_PAIRS        = 4,
    MOTOR_PHASE_RESISTANCE  = 5,
    MOTOR_PHASE_INDUCTANCE  = 6,
    CURRENT_LIMIT           = 7,
    VELOCITY_LIMIT          = 8,
    CALIB_CURRENT           = 9,
    CALIB_VOLTAGE           = 10,
    CONTROL_MODE            = 11,
    POS_GAIN                = 12,
    VEL_GAIN                = 13,
    VEL_INTEGRATOR_GAIN     = 14,
    CURRENT_CTRL_BW         = 15,
    ANTICOGGING_ENABLE      = 16,
    SYNC_TARGET_ENABLE      = 17,
    TARGET_VELOCITY_WINDOW  = 18,
    TARGET_POSITION_WINDOW  = 19,
    TORQUE_RAMP_RATE        = 20,
    VELOCITY_RAMP_RATE      = 21,
    POSITION_FILTER_BW      = 22,
    PROFILE_VELOCITY        = 23,
    PROFILE_ACCEL           = 24,
    PROFILE_DECEL           = 25,
    PROTECT_UNDER_VOLTAGE   = 26,
    PROTECT_OVER_VOLTAGE    = 27,
    PROTECT_OVER_CURRENT    = 28,
    PROTECT_IBUS_MAX        = 29,
    NODE_ID                 = 30,
    CAN_BAUDRATE            = 31,
};

// Data type enum
enum class ParamType {
    INT32,
    FLOAT
};

// Configuration parameter metadata
struct ConfigParamInfo {
    std::string name;       // Parameter name
    ParamType   type;       // Data type
};

// Configuration parameter map
inline const std::map<DriverConfigIndex, ConfigParamInfo>& get_config_map() {
    static const std::map<DriverConfigIndex, ConfigParamInfo> param_map = {
        {DriverConfigIndex::INVERT_MOTOR_DIR,       {"invert_motor_dir",       ParamType::INT32}},
        {DriverConfigIndex::INERTIA,                {"inertia",                ParamType::FLOAT}},
        {DriverConfigIndex::TORQUE_CONSTANT,        {"torque_constant",        ParamType::FLOAT}},
        {DriverConfigIndex::MOTOR_POLE_PAIRS,       {"motor_pole_pairs",       ParamType::INT32}},
        {DriverConfigIndex::MOTOR_PHASE_RESISTANCE, {"motor_phase_resistance", ParamType::FLOAT}},
        {DriverConfigIndex::MOTOR_PHASE_INDUCTANCE, {"motor_phase_inductance", ParamType::FLOAT}},
        {DriverConfigIndex::CURRENT_LIMIT,          {"current_limit",          ParamType::FLOAT}},
        {DriverConfigIndex::VELOCITY_LIMIT,         {"velocity_limit",         ParamType::FLOAT}},
        {DriverConfigIndex::CALIB_CURRENT,          {"calib_current",          ParamType::FLOAT}},
        {DriverConfigIndex::CALIB_VOLTAGE,          {"calib_voltage",          ParamType::FLOAT}},
        {DriverConfigIndex::CONTROL_MODE,           {"control_mode",           ParamType::INT32}},
        {DriverConfigIndex::POS_GAIN,               {"pos_gain",               ParamType::FLOAT}},
        {DriverConfigIndex::VEL_GAIN,               {"vel_gain",               ParamType::FLOAT}},
        {DriverConfigIndex::VEL_INTEGRATOR_GAIN,    {"vel_integrator_gain",    ParamType::FLOAT}},
        {DriverConfigIndex::CURRENT_CTRL_BW,        {"current_ctrl_bw",        ParamType::FLOAT}},
        {DriverConfigIndex::ANTICOGGING_ENABLE,     {"anticogging_enable",     ParamType::INT32}},
        {DriverConfigIndex::SYNC_TARGET_ENABLE,     {"sync_target_enable",     ParamType::INT32}},
        {DriverConfigIndex::TARGET_VELOCITY_WINDOW, {"target_velocity_window", ParamType::FLOAT}},
        {DriverConfigIndex::TARGET_POSITION_WINDOW, {"target_position_window", ParamType::FLOAT}},
        {DriverConfigIndex::TORQUE_RAMP_RATE,       {"torque_ramp_rate",       ParamType::FLOAT}},
        {DriverConfigIndex::VELOCITY_RAMP_RATE,     {"velocity_ramp_rate",     ParamType::FLOAT}},
        {DriverConfigIndex::POSITION_FILTER_BW,     {"position_filter_bw",     ParamType::FLOAT}},
        {DriverConfigIndex::PROFILE_VELOCITY,       {"profile_velocity",       ParamType::FLOAT}},
        {DriverConfigIndex::PROFILE_ACCEL,          {"profile_accel",          ParamType::FLOAT}},
        {DriverConfigIndex::PROFILE_DECEL,          {"profile_decel",          ParamType::FLOAT}},
        {DriverConfigIndex::PROTECT_UNDER_VOLTAGE,  {"protect_under_voltage",  ParamType::FLOAT}},
        {DriverConfigIndex::PROTECT_OVER_VOLTAGE,   {"protect_over_voltage",   ParamType::FLOAT}},
        {DriverConfigIndex::PROTECT_OVER_CURRENT,   {"protect_over_current",   ParamType::FLOAT}},
        {DriverConfigIndex::PROTECT_IBUS_MAX,       {"protect_ibus_max",       ParamType::FLOAT}},
        {DriverConfigIndex::NODE_ID,                {"node_id",                ParamType::INT32}},
        {DriverConfigIndex::CAN_BAUDRATE,           {"can_baudrate",           ParamType::INT32}},
    };
    return param_map;
}

} // namespace bodyos::az
