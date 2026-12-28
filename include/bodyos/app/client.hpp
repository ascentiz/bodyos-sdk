// =============================================================================
// @file        client.hpp
// @brief       BodyOS SDK client header with full Doxygen documentation
// @author      Dennis Xie <xiezhaoli@roboct.com>
// @copyright   Copyright (c) 2026 Ascentiz / Roboct. All rights reserved.
//
// Applicable scenarios:
//   Third-party developers or internal R&D personnel control the AZ body via C++.
//   Supports 1000Hz high-frequency control, asynchronous dual-channel data acquisition, work mode mutual exclusion protection,
//   incremental BLE parameter configuration, real-time alarm monitoring, and asynchronous CSV recording.
// =============================================================================
#pragma once
#include "bodyos/app/csv_recorder.hpp"
#include "bodyos/app/ibody.hpp"
#include "bodyos/az/az_driver_config.hpp"
#include "bodyos/common/boost_start_check.hpp"
#include "bodyos/common/errors.hpp"
#include <string>
#include <mutex>
#include <optional>
#include <vector>
#include <thread>
#include <atomic>
#include <array>
#include <chrono>
#include <condition_variable>
#include <deque>

namespace bodyos {

// @brief BodyOS Client SDK main class.
//
// @details
// @details
// Provides a complete interface for communication with the bodyos-daemon. Uses a dual Socket architecture:
// 1. **Control channel**: Synchronously sends control commands, configuration commands, and query commands.
// 2. **Streaming channel**: The background daemon actively pushes full sensor data to the client at high frequency (e.g., 100Hz).
//
// Through the internal memory cache and lazy loading mechanism, `latest_sensors()` achieves microsecond-level ultra-fast reading,
// completely avoiding IPC network communication overhead, perfectly fitting the 1000Hz main control loop.
class BodyClient : public IBody {
public:
    // @brief Constructor, establishes IPC control connection with the daemon.
    // @param sock_path Unix Socket path for the control channel, typically "/run/bodyos/bodyos.sock" by default.
    // @throws BodyOsError Throws an exception if socket creation or connection fails.
    explicit BodyClient(const std::string& sock_path);

    // @brief Connect using explicit control and streaming socket paths.
    BodyClient(const std::string& sock_path, const std::string& stream_sock_path);

    // @brief Destructor, safely closes the IPC connection and background streaming thread.
    ~BodyClient() override;

    // =============================================================================
    // System and link status
    // =============================================================================

    // @brief Check if the robot's physical sensor link is normal.
    // @details The underlying daemon considers the link disconnected when no expected module has a fresh report within
    //          max(3 * configured report period, 1.5 seconds); direct control mode relaxes the minimum to 5 seconds
    //          until each module reports once after leaving direct control.
    // @return true if connected, false if the link is disconnected.
    bool link_is_connected() const override;

    // @brief Get the connected device model name from the BLE heartbeat device type.
    // @details Reads the local sensor cache (starting the stream if needed) and maps
    //          BLE heartbeat device_type to its model name, e.g. "KIT_AZHL_AZHR".
    // @return Device model name, or "UNKNOWN_BLE_DEV_TYPE" when no data or the type is unknown.
    std::string get_device_model() const;

    // @brief Request to switch control work mode.
    // @details
    // Data collection and read-only queries are always allowed in every work mode and may be
    // used by multiple processes/clients; they do not require requesting a mode. Control
    // interfaces (BLE assist/boost/expert settings and driver/force-control passthrough) are
    // usable only by the single process that currently owns control.
    //
    // Mode description (priority: USER_CONTROL > AZ_CONTROL > NONE):
    // - `WorkMode::NONE`: Lowest priority; control writes are rejected.
    // - `WorkMode::AZ_CONTROL`: Default mode at daemon startup; AZ device takes over. Physical
    //   keys are available only in AZ_CONTROL while control belongs to the default key process.
    // - `WorkMode::USER_CONTROL`: Highest priority; user-defined low-level control.
    //
    // Control ownership/lease:
    // - At boot, control belongs to the default key-response control process (daemon internal).
    // - While the default key process owns control, a new process requesting AZ_CONTROL or
    //   USER_CONTROL is granted ownership.
    // - While a non-default process owns control, requests from other processes are rejected.
    // - The owner PID holds a lease renewed by any IPC request; when the owner process exits,
    //   disconnects, or its lease expires, control automatically returns to the default key
    //   process in AZ_CONTROL and BLE assist/expert defaults are reinitialized.
    // - Explicitly switching to NONE releases ownership back to the default key process.
    // @param mode Target control work mode.
    // @param lease_ms Control lease duration in milliseconds (0 = daemon default 5000ms;
    //                 daemon clamps to 100..600000ms).
    // @return true if the request is approved, false if the request is rejected (e.g., physical
    //         link not ready or control is currently owned by another process).
    bool request_work_mode(bodyos::WorkMode mode, uint32_t lease_ms = 0);

    // @brief Low-level work mode request that returns the daemon error code.
    // @details Unlike request_work_mode(), this method does not log and does not convert the
    //          result to bool. Callers can map the returned ErrorCode to a user-facing reason:
    //          - ErrorCode::OK: request approved.
    //          - ErrorCode::MODE_SWITCH_DENIED: control is owned by another process or the
    //            requested priority is not allowed.
    //          - ErrorCode::TIMEOUT: physical link is disconnected or the daemon timed out.
    //          - ErrorCode::INVALID_PARAM: invalid mode or lease payload.
    //          - ErrorCode::UNKNOWN: empty/unexpected daemon response.
    //          Transport failures are returned as their BodyOsError code.
    // @param mode Target control work mode.
    // @param lease_ms Control lease duration in milliseconds (0 = daemon default 5000ms).
    // @return ErrorCode result of the request.
    bodyos::ErrorCode request_work_mode_status(bodyos::WorkMode mode, uint32_t lease_ms = 0);

    // @brief Query the current work mode.
    // @return The current WorkMode enum.
    bodyos::WorkMode get_work_mode() const;

    // @brief Query direct-control status without changing control ownership.
    // @details Returns the current work mode, link state, whether USER_CONTROL is active,
    // the last exit reason/sequence, and the latest protection masks. Callers can poll this
    // at a low rate (for example every 200ms) while sending fire-and-forget torque frames.
    // As with any IPC request, a call from the current control owner renews its lease.
    // @return Status snapshot, or std::nullopt when the daemon cannot be reached.
    std::optional<DirectControlStatus> get_direct_control_status() const;

    // =============================================================================
    // Driver control (high-frequency calls)
    // =============================================================================

    // @brief Set the motor enable state.
    // @param enable true to enable, false to disable.
    // @param node_mask Node bitmask, 0x01=left hip, 0x02=right hip, 0x04=left knee, 0x08=right knee, 0x0F=all.
    void set_motor_enable(bool enable, uint8_t node_mask = 0x0F) override;

    // @brief Set the target torque for the motor.
    // @param node_mask Node bitmask.
    // @param nm Torque array, unit Nm (length 4).
    void set_torque(uint8_t node_mask, const float nm[4]) override;

    // @brief Set the target velocity for the motor.
    // @note  Temporarily disabled. Always throws BodyOsError with ErrorCode::NOT_SUPPORTED
    //        and sends nothing to the daemon. Remove the guard in client.cpp to re-enable.
    // @param node_mask Node bitmask.
    // @param turn_s Velocity array, unit turns per second turn/s (length 4).
    void set_velocity(uint8_t node_mask, const float turn_s[4]) override;

    // @brief Set the target position for the motor.
    // @note  Temporarily disabled. Always throws BodyOsError with ErrorCode::NOT_SUPPORTED
    //        and sends nothing to the daemon. Remove the guard in client.cpp to re-enable.
    // @param node_mask Node bitmask.
    // @param turn Position array, unit turns turn (length 4).
    void set_position(uint8_t node_mask, const float turn[4]) override;

    // @brief Clear the driver's error state.
    // @param node_mask Node bitmask.
    void clear_error(uint8_t node_mask = 0x0F) override;

    // @brief Save the current configuration to the driver's Flash.
    void save_config() override;

    // @brief Set the underlying gait algorithm mode.
    // @param mode 0=Device automatic algorithm, 1=User (compute box) takeover.
    // @throws BodyOsError if the requested mode cannot be confirmed.
    void set_gait_mode(uint8_t mode) override;

    // @brief Get the underlying gait algorithm mode.
    // @return 0=Device automatic algorithm, 1=User (compute box) takeover.
    uint8_t get_gait_mode() override;

    // @brief Get the firmware version of the underlying controller.
    // @return Version string, e.g., "1.2".
    std::string get_firmware_version() override;

    // =============================================================================
    // Configuration read/write
    // =============================================================================

    // @brief Read the driver configuration item.
    // @param idx Configuration item index.
    // @return The read uint32 raw value.
    uint32_t read_config(az::DriverConfigIndex idx) override;

    // @brief Write an integer driver configuration item.
    // @note Currently, the SDK only allows writing `CONTROL_MODE`.
    // @param idx Configuration item index.
    // @param value Integer value.
    // @throws BodyOsError If attempting to write a non-CONTROL_MODE configuration item, throws an invalid argument exception.
    void write_config_int(az::DriverConfigIndex idx, int32_t value) override;

    // @brief Write a floating-point driver configuration item.
    // @note The SDK currently imposes restrictions on this interface.
    void write_config_float(az::DriverConfigIndex idx, float value) override;

    // @brief Intelligently set the motor control mode.
    // @details
    // Internally, the current configuration will be automatically read. If the mode is the same, it will return directly;
    // If it is different, the configuration will be sent and read back for verification to ensure that the underlying layer has successfully switched.
    // @param mode Target control mode (e.g., VELOCITY, POSITION_FILTER, CURRENT, etc.).
    // @throws BodyOsError If the read-back verification fails.
    void set_motor_control_mode(az::DriverControlMode mode);

    // =============================================================================
    // Sensor data reading
    // =============================================================================

    // @brief [High-frequency recommended] Get the latest full sensor snapshot.
    // @details
    // The first call will automatically start the background data streaming thread (Lazy Load).
    // Data is read directly from the local memory cache, with no IPC overhead, returning in microseconds, making it very suitable for a 1000Hz control loop.
    // If the client processes slowly, the daemon will automatically discard old frames and always return the latest data.
    // @return Returns AllSensors on success, or nullopt if disconnected or no data is available during startup.
    std::optional<AllSensors> latest_sensors() const override;

    // =============================================================================
    // BLE Control Box Configuration (Underlying Structure Issuance)
    // =============================================================================

    // @brief Directly issue the BLE assist configuration structure.
    std::optional<BleAsistSetReqAck> ble_set_assist(const BleAsistSetReqAck& req) override;

    // @brief Directly issue the BLE Boost configuration structure.
    std::optional<BleBoostModeReqAck> ble_set_boost(const BleBoostModeReqAck& req) override;

    // @brief Directly issue the BLE expert mode configuration structure.
    std::optional<BleExpertModeReqAck> ble_set_expert(const BleExpertModeReqAck& req) override;

    // @brief Read the full BLE expert mode parameters.
    std::optional<BleExpertModeParamGetAck> ble_get_expert() override;

    // =============================================================================
    // BLE Control Box Configuration (Incremental Modification, Third-Party Recommended)
    // =============================================================================

    // @brief Incrementally update BLE assist parameters.
    // @details
    // Internally, the current heartbeat status will be used as the baseline, only overriding the non-empty parameters passed in, and keeping the original values for parameters not passed.
    // @param mode Assist mode: 0=EASE, 1=ACC, 2=TRAIN.
    // @param scene Sports scene: EASE/ACC(0~10), TRAIN(0~3).
    // @param level Assist gear: 0~100%.
    // @param pause 0=Running, 1=Paused/Stopped.
    // @param auto_recognize Sport scene automatic-recognition switch: 0=Off, 1=On.
    // @param ease_scene_bit_switch EASE scene bit switch: 11-bit mask, 0x000F~0x07FF; low 4 bits are fixed to 1.
    // @param acc_scene_bit_switch ACC scene bit switch: 11-bit mask, 0x000F~0x07FF; low 4 bits are fixed to 1.
    // @param train_scene_bit_switch TRAIN scene bit switch: 4-bit mask, 0x03~0x0F; low 2 bits are fixed to 1.
    // @throws BodyOsError If an illegal mode, scene, level, switch, or bit mask is passed, an INVALID_PARAM exception will be thrown.
    void update_ble_assist(
        std::optional<uint8_t> mode = std::nullopt,
        std::optional<uint8_t> scene = std::nullopt,
        std::optional<uint8_t> level = std::nullopt,
        std::optional<uint8_t> pause = std::nullopt,
        std::optional<uint8_t> auto_recognize = std::nullopt,
        std::optional<uint16_t> ease_scene_bit_switch = std::nullopt,
        std::optional<uint16_t> acc_scene_bit_switch = std::nullopt,
        std::optional<uint8_t> train_scene_bit_switch = std::nullopt
    );

    // @brief Incrementally update BLE Boost mode.
    void update_ble_boost(uint8_t active = 0); // 0-Start, 1-Stop BOOST

    // @brief Incrementally update BLE expert parameters.
    // @details Internally, the full parameters will be silently pulled from the underlying layer, only overriding the passed-in parameters.
    void update_ble_expert(
        std::optional<uint8_t> mode = std::nullopt,
        std::optional<int16_t> smooth = std::nullopt,
        std::optional<int16_t> base = std::nullopt,
        std::optional<int16_t> speed = std::nullopt,
        std::optional<int16_t> freq = std::nullopt,
        std::optional<int16_t> resp_level = std::nullopt,
        std::optional<int16_t> coeff = std::nullopt
    );

    // =============================================================================
    // BLE Status Retrieval (Read from Memory Cache)
    // =============================================================================

    // @brief Get the current assist status cache (ultra-fast, non-blocking).
    std::optional<BleAsistSetReqAck> fetch_ble_assist_status();

    // @brief Get the current Boost status cache (ultra-fast, non-blocking).
    std::optional<BleBoostModeReqAck> fetch_ble_boost_status();

    // @brief Check current Boost start conditions from the latest sensor cache.
    // @return Returns nullopt if no sensor data is cached yet.
    std::optional<BoostStartCheck> check_boost_start_conditions() const;

    // @brief Get the current expert mode status cache (ultra-fast, non-blocking).
    std::optional<BleExpertModeReqAck> fetch_ble_expert_status();

    // =============================================================================
    // Alarm Monitoring
    // =============================================================================

    // @brief Get the current alarm mask.
    // @return 32-bit mask, 0 indicates no alarms.
    uint32_t get_ble_alarms() const;

    // @brief Get a human-readable alarm string.
    // @return e.g., "L_HIP_CAN_ERR | R_KNEE_OVER_TEMP", returns "None" if no alarms.
    std::string get_ble_alarms_string() const;

    // @brief Check if there are critical alarms (e.g., communication disconnection, over-temperature).
    // @details It is recommended to call this in a 1000Hz control loop. If true, emergency stop logic should be executed immediately.
    // @return true if there are critical alarms.
    bool has_critical_alarms() const;

    // @brief Get the raw status code of the specified motor.
    // @param motor_id Motor ID (1~4).
    // @return 16-bit status word. Returns 0 if no data is available.
    uint16_t get_motor_status(uint8_t motor_id) const;

    // @brief Get the status string interpretation of the specified motor.
    // @param motor_id Motor ID (1~4).
    // @return e.g., "SWITCHED_ON | TARGET_REACHED".
    std::string get_motor_status_string(uint8_t motor_id) const;

    // @brief Check if the specified motor has fatal errors (encoder offline, overcurrent, overvoltage, etc.).
    bool has_motor_fatal_error(uint8_t motor_id) const;

    // =============================================================================
    // Communication Quality Statistics
    // =============================================================================

    // @brief Return a snapshot of IPC RTT, sensor-stream frame, and per-module report statistics.
    // @details Push-stream loss is inferred from AllSensors::stream_seq jumps; per-module
    // cadence is derived from AllSensors::module_seq changes. These are SDK observations,
    // not exact CAN-bus or hardware RTT loss.
    CommunicationStats get_communication_stats() const;

    // @brief Reset communication statistics and start a new measurement window.
    void reset_communication_stats();

    // =============================================================================
    // Data Asynchronous Recording
    // =============================================================================

    // @brief Start background asynchronous CSV recording.
    // @param cfg Recording configuration (path, prefix, maximum file size, maximum retention count, etc.).
    void start_record(const CsvRecordConfig& cfg);

    // @brief Stop recording and safely flush to disk.
    void stop_record();

    // @brief Write the current sensor data to the recording queue (non-blocking).
    // @param s Full sensor data.
    void record_sensors(const AllSensors& s);

private:
    // @brief Low-level IPC communication wrapper.
    std::vector<uint8_t> request(uint8_t type, const uint8_t* payload, uint16_t len, bool wait_reply = true);

    // =============================================================================
    // Stream Thread Management
    // =============================================================================
    void start_stream();
    void stop_stream();
    void ensure_stream_started() const;
    void stream_receiver_thread();

    // =============================================================================
    // Asynchronous Control Sending Thread
    // =============================================================================
    void tx_worker();

    // =============================================================================
    // BLE Cache Synchronization Mechanism
    // =============================================================================
    void sync_ble_cache();
    void sync_ble_expert_cache();
    void record_ipc_rtt(uint64_t elapsed_us);
    void record_ipc_timeout();
    void record_stream_frame(uint32_t seq);
    void record_module_seq(const uint32_t module_seq[8]);

    // =============================================================================
    // Network and Concurrency Control
    // =============================================================================
    int         fd_ = -1;
    uint16_t    req_id_ = 0;
    mutable std::mutex mtx_; // Protect IPC request-response mutex
    
    std::mutex  req_id_mtx_; // Protect req_id_ increment (thread-safe)
    std::mutex  sync_req_mtx_;  // Protect synchronous request read socket process (prevent simultaneous packet reading)
    
    std::unique_ptr<CsvRecorder> csv_recorder_;
    // CSV columns are fixed on the first write: motor columns depend on BLE device type; m2_ts is recorded only when debug timestamps are enabled.
    bool    csv_header_written_ = false;
    uint8_t csv_motor_mask_ = 0x0F;
    bool    csv_record_m2_ts_ = false;

    // =============================================================================
    // BLE Independent Cache and Status Lock
    // =============================================================================
    mutable std::mutex ble_mtx_;
    BleAsistSetReqAck   ble_assist_cache_;
    BleBoostModeReqAck  ble_boost_cache_;
    BleExpertModeReqAck ble_expert_cache_;

    // =============================================================================
    // Streaming and Background Reception
    // =============================================================================
    int stream_fd_ = -1;
    std::string stream_sock_path_;
    std::thread stream_thread_;
    std::atomic<bool> stream_running_{false};
    mutable std::mutex stream_data_mtx_; // Protect microsecond-level fast data copy
    AllSensors stream_cache_{};          // Local sensor data mirror
    mutable std::mutex stream_start_mtx_;// Lazy-loading anti-race lock
    mutable bool stream_started_ = false; 
    mutable std::mutex communication_mtx_;
    uint64_t ipc_requests_ = 0;
    uint64_t ipc_timeouts_ = 0;
    uint64_t ipc_rtt_total_us_ = 0;
    uint64_t ipc_rtt_max_us_ = 0;
    uint64_t ipc_rtt_total_deviation_us_ = 0;
    uint64_t ipc_rtt_samples_ = 0;
    uint64_t stream_frames_received_ = 0;
    uint64_t stream_frames_expected_ = 0;
    uint64_t stream_frames_lost_ = 0;
    uint64_t stream_interval_total_us_ = 0;
    uint64_t stream_interval_samples_ = 0;
    uint64_t stream_interval_jitter_total_us_ = 0;
    uint64_t stream_interval_jitter_max_us_ = 0;
    bool has_stream_seq_ = false;
    bool has_stream_interval_ = false;
    uint32_t previous_stream_seq_ = 0;
    uint64_t previous_stream_interval_us_ = 0;
    std::chrono::steady_clock::time_point previous_stream_time_{};
    std::array<uint64_t, 128> ipc_rtt_ring_{};
    std::array<uint64_t, 128> stream_jitter_ring_{};
    size_t ipc_rtt_ring_count_ = 0;
    size_t ipc_rtt_ring_index_ = 0;
    size_t stream_jitter_ring_count_ = 0;
    size_t stream_jitter_ring_index_ = 0;
    // Per-module report statistics (index = az::ModuleId, see AllSensors::module_seq).
    std::array<uint32_t, 8> previous_module_seq_{};
    std::array<bool, 8> has_module_seq_{};
    std::array<uint64_t, 8> module_reports_{};
    std::array<uint64_t, 8> module_interval_total_us_{};
    std::array<uint64_t, 8> module_interval_samples_{};
    std::array<uint64_t, 8> module_jitter_total_us_{};
    std::array<uint64_t, 8> module_jitter_samples_{};
    std::array<uint64_t, 8> module_interval_max_us_{};
    std::array<bool, 8> has_module_interval_{};
    std::array<uint64_t, 8> previous_module_interval_us_{};
    std::array<std::chrono::steady_clock::time_point, 8> module_last_time_{};
    // =============================================================================
    // Asynchronous Control Sending
    // =============================================================================
    std::thread tx_thread_;
    std::mutex tx_mtx_;
    std::condition_variable tx_cv_;
    std::deque<std::vector<uint8_t>> tx_queue_; // Store complete packets
    bool tx_running_{true};
};

} // namespace bodyos