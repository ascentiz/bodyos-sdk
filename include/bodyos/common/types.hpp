// =============================================================================
// @file        types.hpp
// @brief       BodyOS business layer data structures and configuration
// @author      Dennis Xie <xiezhaoli@roboct.com>
// @copyright   Copyright (c) 2026 Ascentiz / Roboct. All rights reserved.
// =============================================================================
#pragma once
#include <cstdint>
#include <string>

namespace bodyos {

// Minimum link timeout (milliseconds). Each module uses max(3 * configured report period, LINK_TIMEOUT_MS);
// in direct control mode (gait_mode=1) the minimum is relaxed to 5 seconds and stays relaxed until each
// module reports once after leaving direct control. The physical link is disconnected when no expected
// module has a fresh heartbeat.
constexpr int LINK_TIMEOUT_MS = 1500;


// Must be 1-byte aligned to ensure complete consistency with Python's struct parsing.
#pragma pack(push, 1)
// Driver

struct MotorStatus {
    // Motors are mounted symmetrically. All values are expressed with the right
    // side as the reference, so speed/angle_deg/current of the left motors
    // (motors[0] = left hip, motors[2] = left knee) are sign-inverted.
    float    speed;          // turn/s（raw/1000）
    float    angle_deg;      // Angle (raw/1000 × 360 / gear reduction ratio)
    float    hall;           // Hall (raw/1000)
    float    bus_voltage;    // Bus voltage V (raw/1000)
    uint16_t status;         // Status word (raw, reserved integer)
    float    temperature;    // Temperature ℃ (raw/10)
    float    current;        // Current A (raw/1000)
    uint8_t  reserved;       // reserved
};

// IMU (Inertial Measurement Unit)
struct ImuData {
    float yaw, pitch, roll;
    float gyro[3];
    float lin_acc[3];
    float mag[3];
    float acc[3];
};

// IMU Quaternion
struct ImuQuaData {
    double q_w, q_x, q_y, q_z; // Quaternion
};

// Barometer
struct BaroStatus {
    float pressure;     // Pressure, unit Pa
    float temperature;  // Temperature, unit ℃
};

// Battery Management System (BMS)
struct BmsStatus {
    uint16_t version;                   // Version
    uint32_t pack_voltage_mv;           // Pack voltage, unit mV
    uint32_t current_ma;                // Current, unit mA
    uint16_t soc;                       // State of charge, unit %
    uint16_t soh;                       // State of health, unit %
    uint32_t remaining_capacity_mah;    // Remaining capacity, unit mAh
    uint32_t full_capacity_mah;         // Full capacity, unit mAh
    uint16_t cycle_count;               // Cycle count, unit times
    uint32_t runtime;                   // Runtime
    uint32_t run_status;                // Run status
    uint16_t temp[4];                   // Temperature 1~4, unit ℃
    uint16_t mos_temp;                  // MOS temperature, unit ℃ 
    uint16_t env_temp;                  // Environment temperature, unit ℃
    uint32_t recovery_mah;              // Recovery capacity, unit mAh
    uint16_t work_mode;                 // Work mode
    uint16_t error_code;                // Error code
    uint32_t balance_status;            // Cell balance status
};

// Leg Board
struct LegStatus {
    float left_leg[7];      // Left leg: yaw, pitch, roll, linear acceleration X/Y/Z, angle
    float right_leg[7];     // Right leg: yaw, pitch, roll, linear acceleration X/Y/Z, angle
};

// =============================================================================
// =============================================================================
// BLE Extended Protocol
// =============================================================================
// BLE Heartbeat Packet
struct BleHeartStatus {
	uint8_t device_type;            // Device type
	uint8_t cmd_type;               // Command identifier
    uint8_t cmd_len;                // Command length
	uint64_t timestamp_ms;          // Timestamp in milliseconds
	uint8_t cmd_mode;               // Assist mode: 00--Flat, 01--Uphill, 02--Downhill
	uint8_t scene;                  // Sport scene: 00--Flat, 01--Uphill, 02--Downhill
	uint8_t auto_recognize;         // Sport scene auto-recognition switch: 0--Off, 1--On
	uint8_t level_value;            // Assist gear (percentage): 0~100% stepless
	uint8_t battery_power;          // Battery remaining power percentage 0~100%
	uint32_t alarm0;                // System alarm
	uint8_t alarm1[4];              // Motor alarm (valid when bit 22 of alarm0 is 1, alarm1[2]-Left hip, alarm1[3]-Right hip)
	uint32_t step_count;            // Step count
	float battery_life;             // Remaining battery range (km)
	uint8_t assist_pause;           // 00-Assist on, 01-Assist paused
	uint8_t master_brightness;      // Main control light brightness
	uint8_t box_brightness;         // Button box light brightness
	uint16_t ease_scene_bit_switch; // EASE scene switch
	uint16_t acc_scene_bit_switch;  // ACC scene switch
	uint8_t train_scene_bit_switch; // TRAIN scene switch
	uint8_t lh_assist_percent;      // Left hip assist coefficient
	uint8_t lk_assist_percent;      // Left knee assist coefficient
	uint8_t rh_assist_percent;      // Right hip assist coefficient
	uint8_t rk_assist_percent;      // Right knee assist coefficient
	uint8_t protocol_version_major; // Communication protocol major version
	uint8_t protocol_version_minor; // Communication protocol minor version
	uint8_t led_show_mode;          // LED display mode (normal mode, colorblind mode)
	uint8_t turbo_mode;             // Turbo mode status: 0--Off, 1--On
	uint8_t turbo_time;             // Remaining turbo time
	uint32_t driver_temp;           // Maximum driver temperature, unit 0.1 ℃
	uint8_t bms_temp;               // Maximum BMS temperature
};

// BLE Assist Setting Request Acknowledgment
struct BleAsistSetReqAck {
    uint8_t device_type;            // Device type
	uint8_t cmd_type;               // Command identifier
    uint8_t cmd_len;                // Command length
    uint8_t cmd_mode;               // Assist mode: 0-EASE, 1-ACC, 2-TRAIN
    uint8_t auto_recognize;         // Sport scene auto-recognition switch: 0--Off, 1--On
    uint8_t scene;                  // Sport scene: EASE and ACC 0-Standing 1-Slow walk 2-Walk 3-Fast walk 4-Run 5-Long run 6-Uphill 7-Downhill 8-Upstairs 9-Downstairs 10-Cycling TRAIN 0-Squat 1-High leg lift 2-Push-up 3-Frog jump
    uint8_t level_value;            // Assist gear (percentage): 0~100% stepless
    uint8_t asist_pause;            // 0-Assist on, 1-Assist paused
    uint16_t ease_scene_bit_switch;     // EASE scene switch
    uint16_t acc_scene_bit_switch;      // ACC scene switch
    uint8_t train_scene_bit_switch;     // TRAIN scene switch
    uint8_t reserved[2];                // Reserved
};

// BLE BOOST Mode Request Acknowledgment
struct BleBoostModeReqAck {
    uint8_t device_type;            // Device type
    uint8_t cmd_type;               // Command identifier
    uint8_t cmd_len;                // Command length
    uint8_t boost_mode;             // 0--Start, 1--Stop boost mode
};

// BLE Expert Mode Request Acknowledgment
struct BleExpertModeReqAck {
    uint8_t device_type;            // Device type
    uint8_t cmd_type;               // Command identifier
    uint8_t cmd_len;                // Command length
    uint8_t expert_mode;            // Performance cooling mode (3 types)
    uint8_t begin_phase;            // Begin phase
    uint8_t end_phase;              // End phase
    uint8_t assist_percent_left;    // Left leg assist percentage
    uint8_t assist_percent_right;   // Right leg assist percentage
    uint8_t assist_mode;            // Mode (0-easy, 1-acc)
    int16_t assist_smooth_coeff;    // Assist smooth coefficient (-200 ~ 200)
    int16_t assist_base;            // Base assist (-200 ~ 200)
    int16_t step_speed;             // Step speed (-200 ~ 200)
    int16_t step_freq;              // Step frequency (-200 ~ 200)
    int16_t assist_resp_level;      // Assist response level (-200 ~ 200)
    int16_t assist_coeff;           // Assist coefficient (-20 ~ 20)
};

// BLE Expert Mode Parameter Get Request
struct BleExpertModeParamGetReq {
    uint8_t device_type;            // Device type
    uint8_t cmd_type;               // Command identifier
    uint8_t cmd_len;                // Command length
    uint8_t reserved;               // Reserved
};

// BLE Expert Mode Parameter Get Acknowledgment
struct BleExpertModeParamGetAck {
    uint8_t device_type;            // Device type
    uint8_t cmd_type;               // Command identifier
    uint8_t cmd_len;                // Command length
    uint8_t expert_mode;            // Performance cooling mode (3 types)
    uint8_t begin_phase;            // Begin phase
    uint8_t end_phase;              // End phase
    uint8_t assist_percent_left;    // Left leg assist percentage
    uint8_t assist_percent_right;   // Right leg assist percentage
    int16_t assist_smooth_coeff_easy;    // Easy assist smooth coefficient (-200 ~ 200)
    int16_t assist_base_easy;            // Easy base assist (-200 ~ 200)
    int16_t step_speed_easy;             // Easy step speed (-200 ~ 200)
    int16_t step_freq_easy;              // Easy step frequency (-200 ~ 200)
    int16_t assist_resp_level_easy;      // Easy assist response level (-200 ~ 200)
    int16_t assist_coeff_easy;           // Easy assist coefficient (-20 ~ 20)
    int16_t assist_smooth_coeff_acc;     // Acc assist smooth coefficient (-200 ~ 200)
    int16_t assist_base_acc;             // Acc base assist (-200 ~ 200)
    int16_t step_speed_acc;              // Acc step speed (-200 ~ 200)
    int16_t step_freq_acc;               // Acc step frequency (-200 ~ 200)
    int16_t assist_resp_level_acc;       // Acc assist response level (-200 ~ 200)
    int16_t assist_coeff_acc;            // Acc assist coefficient (-20 ~ 20)
};
// =============================================================================

// Module metadata
struct SensorData {
    BleHeartStatus ble_heart;
    ImuData     imu;
    ImuQuaData  imu_qua;
    MotorStatus motors[4];
    BaroStatus  baro;
    BmsStatus   bms;
    LegStatus   leg;
};

// Snapshot with metadata (structure used for IPC transmission)
struct AllSensors {
    uint32_t    seq;            // Message sequence number (multi moudules update)
    uint32_t    timestamp_us;   // Message timestamp (microseconds)
    uint8_t     link_state;     // Link state (0: disconnected, 1: connected)
    SensorData  data;           // All business sensor data
    uint32_t stream_seq;        // Stream broadcast sequence; independent of module update seq
    // Per-module report sequence, indexed by az::ModuleId:
    // 0=reserved, 1=driver, 2=barometer, 3=imu, 4=ble, 5=bms, 6=leg.
    // Each entry increments whenever that module's sensor report is accepted.
    uint32_t module_seq[8];
    uint64_t m2_ts;             // Debug: big-endian uint64 stored in driver m2's first 4 fields (0 unless BODYOS_DEBUG_DRIVER_TS is enabled)
};

// Per-sensor-module data communication quality, indexed by az::ModuleId:
// 0=reserved, 1=driver, 2=barometer, 3=imu, 4=ble, 5=bms, 6=leg.
// Values are derived from AllSensors::module_seq changes observed in stream
// snapshots; they show daemon-side sensor report cadence, not CAN-bus loss.
struct ModuleCommunicationStats {
    // Number of module report frames observed during this window (module_seq delta).
    uint64_t reports = 0;
    // Average report rate in Hz, 0 when fewer than two reports were observed.
    double rate_hz = 0.0;
    // Average interval between module reports, in microseconds.
    double interval_avg_us = 0.0;
    // Average absolute change between adjacent report intervals, in microseconds.
    double interval_jitter_avg_us = 0.0;
    // Maximum observed gap between module updates, in microseconds.
    double interval_max_us = 0.0;
    // Age of the most recent report at snapshot time, in milliseconds. -1 if never seen.
    double last_age_ms = -1.0;
    // true once this module has produced at least one report in this window.
    bool seen = false;
};

// SDK communication quality snapshot. Values are calculated locally by the
// client; they do not add protocol fields or hardware transactions.
struct CommunicationStats {
    // Number of synchronous IPC requests included in this measurement window.
    uint64_t ipc_requests = 0;
    // Number of synchronous IPC requests that timed out or had connection failures.
    uint64_t ipc_timeouts = 0;
    // Average synchronous IPC round-trip time, in microseconds.
    double ipc_rtt_avg_us = 0.0;
    // 95th-percentile synchronous IPC round-trip time, in microseconds.
    double ipc_rtt_p95_us = 0.0;
    // Average absolute deviation of IPC round-trip samples, in microseconds.
    // This is a sample jitter estimate, not a hardware/CAN RTT.
    double ipc_rtt_jitter_us = 0.0;

    // Number of complete AllSensors frames received by the client stream thread.
    uint64_t stream_frames_received = 0;
    // Number of complete stream frames inferred from stream_seq during this window.
    uint64_t stream_frames_expected = 0;
    // Number of stream frames lost from stream_seq jumps during this window.
    uint64_t stream_frames_lost = 0;
    // Stream loss ratio = lost / expected, in the range [0.0, 1.0].
    // This is an SDK stream estimate, not an exact physical CAN-bus loss rate.
    double stream_loss_rate = 0.0;
    // Average interval between consecutive complete stream frames, in microseconds.
    double stream_interval_avg_us = 0.0;
    // Average absolute change between adjacent stream interval samples,
    // in microseconds.
    double stream_interval_jitter_avg_us = 0.0;
    // 95th-percentile absolute change between adjacent stream interval samples,
    // in microseconds.
    double stream_interval_jitter_p95_us = 0.0;
    // true only when the latest stream snapshot reports link_state == 1.
    bool link_connected = false;
    // Per-module report cadence from AllSensors::module_seq, indexed by az::ModuleId.
    ModuleCommunicationStats module_stats[8];
};

// Lock-free daemon-to-SDK shared communication snapshot.
// The sequence field is a seqlock: even = stable snapshot, odd = publishing.
// This layout is intentionally stable and reserved fields are kept for stage-2
// hardware transport statistics (CAN/SPI/serial RX/TX counters).
struct SharedCommunicationStats {
    uint64_t sequence = 0;
    uint32_t magic = 0;
    uint32_t version = 0;
    uint32_t header_size = 0;
    uint64_t daemon_pid = 0;
    uint64_t published_monotonic_ns = 0;

    uint64_t ipc_requests = 0;
    uint64_t ipc_timeouts = 0;
    uint64_t ipc_processing_total_us = 0;
    uint64_t ipc_processing_count = 0;

    uint64_t stream_broadcast_frames = 0;
    uint64_t stream_broadcast_dropped_writes = 0;
    uint64_t stream_broadcast_client_count = 0;

    // Stage 2 hardware transport placeholders.
    uint64_t hardware_rx_frames = 0;
    uint64_t hardware_rx_errors = 0;
    uint64_t hardware_tx_attempts = 0;
    uint64_t hardware_tx_failures = 0;
    uint8_t link_connected = 0;
    uint8_t reserved_flags = 0;
    uint8_t reserved[54] = {};
};
#pragma pack(pop)

enum class CanBackend {
    SOCKETCAN,
    SERIAL,
    SPI,
};

enum class SerialCanProtocol {
    TRANSPARENT_WITH_ID,
};

enum class SpiProtocol {
    MCP2518FD,
    BINARY,
};

// Safety limits for USER_CONTROL (direct joint control).
// - Torque commands are clamped to [-max_torque_nm, max_torque_nm] (the current-limit
//   requirement maps to torque because the driver is currently torque-controlled).
// - Joint angle (gear-reduced MotorStatus::angle_deg) outside
//   [min_joint_angle_deg, max_joint_angle_deg] or |MotorStatus::speed| above
//   max_motor_speed_turn_s forces that joint's commanded torque to 0.
// - Driver fault, over-temperature, link/driver timeout, BLE critical alarm, or a stalled
//   torque command stream exits USER_CONTROL automatically; the open flow must be repeated.
struct DirectControlLimits {
    float max_torque_nm = 2.0f;
    float min_joint_angle_deg = -40.0f;
    float max_joint_angle_deg = 112.5f;
    float max_motor_speed_turn_s = 20.0f;
    float max_motor_temp_c = 85.0f;
    uint32_t command_timeout_ms = 1000;
};

// Reason for the most recent exit from USER_CONTROL.
enum class DirectControlExitReason : uint8_t {
    NONE = 0,
    NORMAL = 1,
    COMMAND_TIMEOUT = 2,
    DRIVER_REPORT_TIMEOUT = 3,
    LINK_DISCONNECTED = 4,
    DRIVER_FAULT = 5,
    MOTOR_OVER_TEMPERATURE = 6,
    BLE_ALARM = 7,
    BLE_OVER_TEMPERATURE = 8,
    LEASE_EXPIRED = 9,
    OWNER_DISCONNECTED = 10,
};

inline const char* direct_control_exit_reason_to_string(DirectControlExitReason reason) {
    switch (reason) {
        case DirectControlExitReason::NONE: return "none";
        case DirectControlExitReason::NORMAL: return "normal exit";
        case DirectControlExitReason::COMMAND_TIMEOUT: return "control command timeout";
        case DirectControlExitReason::DRIVER_REPORT_TIMEOUT: return "driver report timeout";
        case DirectControlExitReason::LINK_DISCONNECTED: return "physical link disconnected";
        case DirectControlExitReason::DRIVER_FAULT: return "driver fault";
        case DirectControlExitReason::MOTOR_OVER_TEMPERATURE: return "motor over-temperature";
        case DirectControlExitReason::BLE_ALARM: return "BLE critical alarm";
        case DirectControlExitReason::BLE_OVER_TEMPERATURE: return "BLE driver over-temperature";
        case DirectControlExitReason::LEASE_EXPIRED: return "work mode lease expired";
        case DirectControlExitReason::OWNER_DISCONNECTED: return "control owner disconnected";
        default: return "unknown";
    }
}

// Snapshot returned by GET_DIRECT_CONTROL_STATUS.
#pragma pack(push, 1)
struct DirectControlStatus {
    uint8_t work_mode = 0;               // WorkMode enum value
    uint8_t link_connected = 0;          // 1 if physical sensor link is up
    uint8_t direct_control_active = 0;   // 1 if USER_CONTROL is currently active
    uint8_t exit_reason = 0;             // DirectControlExitReason of last exit
    uint32_t exit_seq = 0;               // Increments on every direct-control exit
    uint8_t torque_clamped_mask = 0;     // Last torque clamp node mask
    uint8_t angle_limited_mask = 0;      // Last angle-limit node mask
    uint8_t speed_limited_mask = 0;      // Last speed-limit node mask
    uint8_t reserved = 0;
};
#pragma pack(pop)

struct Config {
    CanBackend can_backend = CanBackend::SERIAL;

    std::string can_ifname   = "can0";
    uint32_t    can_bitrate  = 1'000'000;
    uint32_t    can_dbitrate = 2'000'000;

    std::string    serial_path     = "/dev/ttyAMA4";
    uint32_t       serial_baudrate = 2'000'000;
    SerialCanProtocol serial_protocol = SerialCanProtocol::TRANSPARENT_WITH_ID;

    std::string spidev_path      = "/dev/spidev0.0";
    uint32_t    spi_speed_hz     = 10'000'000;
    uint8_t     spi_mode         = 0;
    uint8_t     spi_cs_gpio      = 8;
    SpiProtocol spi_protocol     = SpiProtocol::MCP2518FD;
    uint32_t    spi_can_bitrate  = 1'000'000;
    uint32_t    spi_can_dbitrate = 2'000'000;

    uint32_t cycle_hz     = 1000;
    int      rt_priority  = 60;
    int      cpu_affinity = 3;

    // Joint gear ratio (can be overridden by the top-level gear_ratio in the hardware profile); converts motor-side angle to joint angle.
    float gear_ratio = 8.0f;

    // Direct-control safety protection parameters (can be overridden by the direct_control section in the hardware profile).
    DirectControlLimits direct_control;

    // Per-module auto-report periods (ms), which determine the update density of the AllSensors snapshot.
    // Smaller periods produce denser data and higher CAN bus load; can be overridden by the reports section in the hardware profile.
    // Each period is sent directly as the module's auto-report command (in ms) without conversion.
    struct ReportPeriods {
        uint16_t driver_ms    = 10;   // 4 drivers (including motor angles)
        uint16_t imu_ms       = 10;
        uint16_t barometer_ms = 20;
        uint16_t ble_ms       = 1000;
        uint16_t bms_ms       = 1000;
        uint16_t leg_ms       = 100;
    } reports;
};

// Control work mode. Data collection / read-only queries are always allowed and may be used
// by multiple processes/clients in every mode. Priority: USER_CONTROL > AZ_CONTROL > NONE.
// Daemon starts in AZ_CONTROL; control initially belongs to the default key-response process.
// Value 1 was reserved for the removed DATA_COLLECT pseudo-mode.
enum class WorkMode : uint8_t {
    NONE          = 0, // Lowest priority; control writes rejected
    AZ_CONTROL    = 2, // Default mode; AZ computing box control (take over gait); keys available
    USER_CONTROL  = 3, // Highest priority; user direct control (return gait)
};
// Convert work mode to string
inline const char* work_mode_to_string(WorkMode mode) {
    switch (mode) {
        case WorkMode::NONE:         return "NONE";
        case WorkMode::AZ_CONTROL:   return "AZ_CONTROL";
        case WorkMode::USER_CONTROL: return "USER_CONTROL";
        default:                     return "UNKNOWN";
    }
}

} // namespace bodyos
