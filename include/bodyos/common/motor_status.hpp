// =============================================================================
// @file        motor_status.hpp
// @brief       Motor status bitmask parsing
// @author      Dennis Xie <xiezhaoli@roboct.com>
// @copyright   Copyright (c) 2026 Ascentiz / Roboct. All rights reserved.
//
// According to protocol 2.1.2, DriverStatusCode is a 16-bit status word.
// This file provides functions to convert the status word to a human-readable string and to check for fatal errors.
// =============================================================================
#pragma once
#include <cstdint>
#include <string>

namespace bodyos {

// Protocol 2.1.2 status bit definitions
constexpr uint16_t MOTOR_STATUS_SWITCHED_ON          = (1 << 0);  // 1=Motor enabled (RUN state)
constexpr uint16_t MOTOR_STATUS_TARGET_REACHED       = (1 << 1);  // 1=Target position reached
constexpr uint16_t MOTOR_STATUS_CURRENT_LIMIT_ACTIVE = (1 << 2);  // 1=Current limit active
constexpr uint16_t MOTOR_STATUS_ADC_SELFTEST_FATAL   = (1 << 3);  // 1=ADC self-test fatal error
constexpr uint16_t MOTOR_STATUS_ENCODER_OFFLINE      = (1 << 4);  // 1=Encoder offline
constexpr uint16_t MOTOR_STATUS_OVER_VOLTAGE         = (1 << 5);  // 1=Over-voltage fault
constexpr uint16_t MOTOR_STATUS_UNDER_VOLTAGE        = (1 << 6);  // 1=Under-voltage fault
constexpr uint16_t MOTOR_STATUS_OVER_CURRENT         = (1 << 7);  // 1=Over-current fault
constexpr uint16_t MOTOR_STATUS_OVER_TEMP            = (1 << 8);  // 1=Over-temperature fault

// Fatal error mask (once triggered, the motor usually cannot operate normally and needs to be stopped immediately)
constexpr uint16_t MOTOR_STATUS_FATAL_MASK = 
    MOTOR_STATUS_ADC_SELFTEST_FATAL |
    MOTOR_STATUS_ENCODER_OFFLINE |
    MOTOR_STATUS_OVER_VOLTAGE |
    MOTOR_STATUS_UNDER_VOLTAGE |
    MOTOR_STATUS_OVER_CURRENT |
    MOTOR_STATUS_OVER_TEMP;

// @brief Parse the 16-bit motor status word into a human-readable string.
// @param status The raw motor status value.
// @return For example, "SWITCHED_ON | TARGET_REACHED", returns "NONE" if no flags are set.
inline std::string motor_status_to_string(uint16_t status) {
    if (status == 0) return "NONE";

    std::string result;
    auto append = [&result](const char* name) {
        if (!result.empty()) result += " | ";
        result += name;
    };

    if (status & MOTOR_STATUS_SWITCHED_ON)          append("SWITCHED_ON");
    if (status & MOTOR_STATUS_TARGET_REACHED)       append("TARGET_REACHED");
    if (status & MOTOR_STATUS_CURRENT_LIMIT_ACTIVE) append("CURRENT_LIMIT");
    if (status & MOTOR_STATUS_ADC_SELFTEST_FATAL)   append("ADC_SELFTEST_FATAL");
    if (status & MOTOR_STATUS_ENCODER_OFFLINE)      append("ENCODER_OFFLINE");
    if (status & MOTOR_STATUS_OVER_VOLTAGE)         append("OVER_VOLTAGE");
    if (status & MOTOR_STATUS_UNDER_VOLTAGE)        append("UNDER_VOLTAGE");
    if (status & MOTOR_STATUS_OVER_CURRENT)         append("OVER_CURRENT");
    if (status & MOTOR_STATUS_OVER_TEMP)            append("OVER_TEMP");

    // If there are undefined bits set (protocol upgrade or corruption), print unknown bits
    if (result.empty() || (status & ~0x01FF)) {
        if (!result.empty()) result += " | ";
        result += "UNKNOWN_BITS";
    }

    return result;
}

// @brief Check if the motor status contains a fatal error.
inline bool has_motor_fatal_error(uint16_t status) {
    return (status & MOTOR_STATUS_FATAL_MASK) != 0;
}

} // namespace bodyos
