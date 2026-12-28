// =============================================================================
// @file        boost_start_check.hpp
// @brief       Boost start condition checks
// @author      Dennis Xie <xiezhaoli@roboct.com>
// @copyright   Copyright (c) 2026 Ascentiz / Roboct. All rights reserved.
// =============================================================================
#pragma once
#include "bodyos/common/types.hpp"
#include <cstdint>

namespace bodyos {

constexpr uint8_t kBoostStartMinAssistLevelExclusive = 80;
constexpr uint8_t kBoostStartMinBatteryExclusive = 50;
constexpr uint8_t kBoostStartMinCooldownSecondsExclusive = 60;

struct BoostStartCheck {
    bool not_boost = false;
    bool assist_mode_ok = false;
    bool level_ok = false;
    bool battery_ok = false;
    bool ble_alarm_ok = false;
    bool cooldown_ok = false;

    uint8_t turbo_mode = 0;
    uint8_t cmd_mode = 0;
    uint8_t level_value = 0;
    uint8_t battery_power = 0;
    uint16_t bms_soc = 0;
    uint32_t alarm0 = 0;
    uint8_t turbo_time = 0;

    bool all_ok() const {
        return not_boost && assist_mode_ok && level_ok && battery_ok &&
               ble_alarm_ok && cooldown_ok;
    }
};

inline const char* boost_assist_mode_name(uint8_t mode) {
    switch (mode) {
        case 0: return "EASE";
        case 1: return "ACC";
        case 2: return "TRAIN";
        default: return "UNKNOWN";
    }
}

inline BoostStartCheck evaluate_boost_start_conditions(const AllSensors& sensors) {
    const auto& ble = sensors.data.ble_heart;
    const auto& bms = sensors.data.bms;

    BoostStartCheck check;
    check.not_boost = ble.turbo_mode == 0;
    check.assist_mode_ok = ble.cmd_mode == 0 || ble.cmd_mode == 1;
    check.level_ok = ble.level_value > kBoostStartMinAssistLevelExclusive;
    check.battery_ok = ble.battery_power > kBoostStartMinBatteryExclusive;
    check.ble_alarm_ok = ble.alarm0 == 0;
    check.cooldown_ok = ble.turbo_time > kBoostStartMinCooldownSecondsExclusive;

    check.turbo_mode = ble.turbo_mode;
    check.cmd_mode = ble.cmd_mode;
    check.level_value = ble.level_value;
    check.battery_power = ble.battery_power;
    check.bms_soc = bms.soc;
    check.alarm0 = ble.alarm0;
    check.turbo_time = ble.turbo_time;
    return check;
}

} // namespace bodyos
