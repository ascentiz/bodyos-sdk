// =============================================================================
// @file        errors.hpp
// @brief       BodyOS error code and exception definitions
// @author      Dennis Xie <xiezhaoli@roboct.com>
// @copyright   Copyright (c) 2026 Ascentiz / Roboct. All rights reserved.
//
// Functionality:
//   Defines the unified ErrorCode enum and BodyOsError exception class for the entire project.
//   All layers (Driver / AZ Protocol / Application / IPC) throw BodyOsError,
//   and the upper layer can obtain the error code and description information through catch (BodyOsError&).
//   The error code is consistent with the semantics of the status field in the ACK of the AZ protocol.
// =============================================================================
#pragma once
#include "bodyos/common/types.hpp"
#include <cstdint>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>

namespace bodyos {

enum class ErrorCode : uint8_t {
    OK               = 0,    // Success
    UNKNOWN          = 1,    // Unknown error
    CRC_ERROR        = 2,    // CRC check failed
    TIMEOUT          = 3,    // Transaction timeout
    INVALID_MOTOR    = 4,    // Invalid motor number
    INVALID_PARAM    = 5,    // Invalid parameter
    MOTOR_FAULT      = 6,    // Motor fault
    NOT_INITIALIZED  = 7,    // Not initialized (device not opened / cache is empty)
    BUSY             = 8,    // Device busy
    FRAME_TOO_LARGE  = 9,    // Frame too large
    REASSEMBLY_FAIL  = 10,   // Reassembly failed
    SAVE_CONFIG_FAIL = 11,   // Failed to save motor configuration to flash
    CLEAR_ERR_FAIL   = 12,   // Failed to clear motor error
    INVALID_OPERATION = 13,  // Operation not allowed in the current mode
    MODE_SWITCH_DENIED = 14, // Mode switch request denied
    NOT_SUPPORTED     = 15,  // Interface temporarily disabled
};

inline const char* work_mode_denied_reason(ErrorCode code) {
    switch (code) {
        case ErrorCode::MODE_SWITCH_DENIED:
            return "control is currently owned by another process, or the requested priority is not allowed";
        case ErrorCode::TIMEOUT:
            return "physical link is disconnected or the daemon request timed out";
        case ErrorCode::INVALID_PARAM:
            return "invalid work mode or lease parameter";
        case ErrorCode::INVALID_OPERATION:
            return "operation is not allowed in the current state";
        default:
            return "daemon rejected the work mode request";
    }
}

template <typename ClientType>
inline void print_work_mode_denied_reason(ClientType& client,
                                          WorkMode requested,
                                          ErrorCode code) {
    std::cerr << "[ERROR] Failed to obtain "
              << work_mode_to_string(requested) << " work mode: "
              << work_mode_denied_reason(code) << " (error code "
              << static_cast<int>(code) << ").\n";
    if (code == ErrorCode::MODE_SWITCH_DENIED) {
        WorkMode current_mode = WorkMode::NONE;
        try {
            current_mode = client.get_work_mode();
        } catch (const std::exception&) {
        }
        std::cerr << "        Current work mode: "
                  << work_mode_to_string(current_mode)
                  << "; only one process can own control, wait for the owner to exit or "
                     "release control, then retry.\n";
    }
    std::cerr << "        Note: read-only data collection/query works in every work mode and "
                 "does not require control ownership.\n";
}

class BodyOsError : public std::runtime_error {
public:
    BodyOsError(const std::string& msg, ErrorCode code = ErrorCode::UNKNOWN)
        : std::runtime_error(msg), code_(code) {}
    ErrorCode code() const noexcept { return code_; }
private:
    ErrorCode code_;
};

} // namespace bodyos

