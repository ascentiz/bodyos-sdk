// =============================================================================
// @file        alarms.hpp
// @brief       BLE heart alarm bit definitions and parsing
// @author      Dennis Xie <xiezhaoli@roboct.com>
// @copyright   Copyright (c) 2026 Ascentiz / Roboct. All rights reserved.
//
// According to the protocol definition, BleHeartStatus.alarm0 is a 32-bit (uint32_t) bitmask.
// Each bit represents a specific alarm status. Some alarms will cause "no assist output, need to restart",
// which are high-risk alarms; some are only prompt alarms (such as wear alarms, can be restored by pressing the power button).
// =============================================================================
#pragma once
#include <cstdint>
#include <string>

namespace bodyos::alarms {

// =============================================================================
// Alarm Bit Definitions
// =============================================================================
constexpr uint32_t LEFT_HIP_CAN_COMMUNICATION_ERROR        = (1UL << 0U);  // LEFT HIP communication alarm, no assist output, requires restart
constexpr uint32_t RIGHT_HIP_CAN_COMMUNICATION_ERROR       = (1UL << 1U);  // RIGHT HIP communication alarm, no assist output, requires restart
constexpr uint32_t LEFT_KNEE_CAN_COMMUNICATION_ERROR       = (1UL << 2U);  // LEFT KNEE communication alarm, no assist output, requires restart
constexpr uint32_t RIGHT_KNEE_CAN_COMMUNICATION_ERROR      = (1UL << 3U);  // RIGHT KNEE communication alarm, no assist output, requires restart
constexpr uint32_t IMU_COMMUNICATION_ERROR                 = (1UL << 4U);  // IMU data read alarm, only a prompt, requires restart
constexpr uint32_t BAROMETER_COMMUNICATION_ERROR           = (1UL << 5U);  // Barometer data read alarm, only a prompt, requires restart
constexpr uint32_t BMS_COMMUNICATION_ERROR                 = (1UL << 6U);  // BMS communication alarm, only a prompt, requires restart
constexpr uint32_t EMMC_READ_WRITE_ERROR                   = (1UL << 7U);  // Storage alarm, only a prompt, requires restart
constexpr uint32_t CONTROL_BOX_CONNECTION_ERROR            = (1UL << 8U);  // Control box communication alarm, automatically recovers when the button box is plugged in
constexpr uint32_t WEAR_ERROR                              = (1UL << 9U);  // Wear alarm, can be restored by pressing the power button
constexpr uint32_t LEFT_HIP_MOTOR_HIGH_TEMPERATURE_ALARM   = (1UL << 10U); // LEFT HIP motor high temperature alarm, no assist output, requires restart
constexpr uint32_t RIGHT_HIP_MOTOR_HIGH_TEMPERATURE_ALARM  = (1UL << 11U); // RIGHT HIP motor high temperature alarm, no assist output, requires restart
constexpr uint32_t LEFT_KNEE_MOTOR_HIGH_TEMPERATURE_ALARM  = (1UL << 12U); // LEFT KNEE motor high temperature alarm, no assist output, requires restart
constexpr uint32_t RIGHT_KNEE_MOTOR_HIGH_TEMPERATURE_ALARM = (1UL << 13U); // RIGHT KNEE motor high temperature alarm, no assist output, requires restart
constexpr uint32_t LEFT_HIP_HIGH_SPEED_PROTECT_ERROR       = (1UL << 14U); // LEFT HIP motor high speed alarm, only a prompt, can be restored by pressing the power button
constexpr uint32_t RIGHT_HIP_HIGH_SPEED_PROTECT_ERROR      = (1UL << 15U); // RIGHT HIP motor high speed alarm, only a prompt, can be restored by pressing the power button
constexpr uint32_t LEFT_KNEE_HIGH_SPEED_PROTECT_ERROR      = (1UL << 16U); // LEFT KNEE motor high speed alarm, only a prompt, can be restored by pressing the power button
constexpr uint32_t RIGHT_KNEE_HIGH_SPEED_PROTECT_ERROR     = (1UL << 17U); // RIGHT KNEE motor high speed alarm, only a prompt, can be restored by pressing the power button
constexpr uint32_t LEFT_KNEE_ABSOLUTE_ENCODE_ERROR         = (1UL << 18U); // LEFT KNEE encoder alarm, not used
constexpr uint32_t RIGHT_KNEE_ABSOLUTE_ENCODE_ERROR        = (1UL << 19U); // RIGHT KNEE encoder alarm, not used
constexpr uint32_t HIP_KNEE_PERIPHERAL_TYPE_ERROR          = (1UL << 20U); // HIP KNEE peripheral type alarm, no assist output, requires restart
constexpr uint32_t HIP_KNEE_BIG_ANGLE_PROTECT_ERROR        = (1UL << 21U); // HIP KNEE motor large angle alarm, only a prompt, can be restored by pressing the power button
constexpr uint32_t DRIVER_ALARM_PROTECT_ERROR              = (1UL << 22U); // Driver alarm, no assist output, requires restart
constexpr uint32_t LEFT_KNEE_LEG_COMMUNICATION_ERROR       = (1UL << 23U); // LEFT KNEE 485 communication alarm, only a prompt, requires restart
constexpr uint32_t RIGHT_KNEE_LEG_COMMUNICATION_ERROR      = (1UL << 24U); // RIGHT KNEE 485 communication alarm, only a prompt, requires restart

// =============================================================================
// Critical Alarm Mask (Once triggered, it means no assist output, immediate safety measures or restart are required)
// =============================================================================
constexpr uint32_t CRITICAL_MASK = 
    LEFT_HIP_CAN_COMMUNICATION_ERROR | 
    RIGHT_HIP_CAN_COMMUNICATION_ERROR | 
    LEFT_KNEE_CAN_COMMUNICATION_ERROR | 
    RIGHT_KNEE_CAN_COMMUNICATION_ERROR |
    LEFT_HIP_MOTOR_HIGH_TEMPERATURE_ALARM | 
    RIGHT_HIP_MOTOR_HIGH_TEMPERATURE_ALARM |
    LEFT_KNEE_MOTOR_HIGH_TEMPERATURE_ALARM | 
    RIGHT_KNEE_MOTOR_HIGH_TEMPERATURE_ALARM |
    HIP_KNEE_PERIPHERAL_TYPE_ERROR | 
    DRIVER_ALARM_PROTECT_ERROR;

// =============================================================================
// Parse the alarm mask into a human-readable string
// =============================================================================
inline std::string to_string(uint32_t alarm_mask) {
    if (alarm_mask == 0) return "None";

    std::string result;
    auto append_alarm = [&result](const char* name) {
        if (!result.empty()) result += " | ";
        result += name;
    };

    if (alarm_mask & LEFT_HIP_CAN_COMMUNICATION_ERROR)           append_alarm("L_HIP_CAN_ERR");
    if (alarm_mask & RIGHT_HIP_CAN_COMMUNICATION_ERROR)          append_alarm("R_HIP_CAN_ERR");
    if (alarm_mask & LEFT_KNEE_CAN_COMMUNICATION_ERROR)          append_alarm("L_KNEE_CAN_ERR");
    if (alarm_mask & RIGHT_KNEE_CAN_COMMUNICATION_ERROR)         append_alarm("R_KNEE_CAN_ERR");
    if (alarm_mask & IMU_COMMUNICATION_ERROR)                    append_alarm("IMU_COMM_ERR");
    if (alarm_mask & BAROMETER_COMMUNICATION_ERROR)              append_alarm("BARO_COMM_ERR");
    if (alarm_mask & BMS_COMMUNICATION_ERROR)                    append_alarm("BMS_COMM_ERR");
    if (alarm_mask & EMMC_READ_WRITE_ERROR)                      append_alarm("EMMC_ERR");
    if (alarm_mask & CONTROL_BOX_CONNECTION_ERROR)               append_alarm("BOX_CONN_ERR");
    if (alarm_mask & WEAR_ERROR)                                 append_alarm("WEAR_ERR");
    if (alarm_mask & LEFT_HIP_MOTOR_HIGH_TEMPERATURE_ALARM)      append_alarm("L_HIP_OVER_TEMP");
    if (alarm_mask & RIGHT_HIP_MOTOR_HIGH_TEMPERATURE_ALARM)     append_alarm("R_HIP_OVER_TEMP");
    if (alarm_mask & LEFT_KNEE_MOTOR_HIGH_TEMPERATURE_ALARM)     append_alarm("L_KNEE_OVER_TEMP");
    if (alarm_mask & RIGHT_KNEE_MOTOR_HIGH_TEMPERATURE_ALARM)    append_alarm("R_KNEE_OVER_TEMP");
    if (alarm_mask & LEFT_HIP_HIGH_SPEED_PROTECT_ERROR)          append_alarm("L_HIP_HIGH_SPD");
    if (alarm_mask & RIGHT_HIP_HIGH_SPEED_PROTECT_ERROR)         append_alarm("R_HIP_HIGH_SPD");
    if (alarm_mask & LEFT_KNEE_HIGH_SPEED_PROTECT_ERROR)         append_alarm("L_KNEE_HIGH_SPD");
    if (alarm_mask & RIGHT_KNEE_HIGH_SPEED_PROTECT_ERROR)        append_alarm("R_KNEE_HIGH_SPD");
    if (alarm_mask & LEFT_KNEE_ABSOLUTE_ENCODE_ERROR)            append_alarm("L_KNEE_ENCODE_ERR");
    if (alarm_mask & RIGHT_KNEE_ABSOLUTE_ENCODE_ERROR)           append_alarm("R_KNEE_ENCODE_ERR");
    if (alarm_mask & HIP_KNEE_PERIPHERAL_TYPE_ERROR)             append_alarm("PERIPHERAL_TYPE_ERR");
    if (alarm_mask & HIP_KNEE_BIG_ANGLE_PROTECT_ERROR)           append_alarm("BIG_ANGLE_PROTECT");
    if (alarm_mask & DRIVER_ALARM_PROTECT_ERROR)                 append_alarm("DRIVER_PROTECT");
    if (alarm_mask & LEFT_KNEE_LEG_COMMUNICATION_ERROR)          append_alarm("L_KNEE_LEG_COMM_ERR");
    if (alarm_mask & RIGHT_KNEE_LEG_COMMUNICATION_ERROR)         append_alarm("R_KNEE_LEG_COMM_ERR");

    return result;
}

// Helper function: Quickly determine if the mask contains critical alarms
inline bool has_critical_alarm(uint32_t alarm_mask) {
    return (alarm_mask & CRITICAL_MASK) != 0;
}

} // namespace bodyos::alarms
