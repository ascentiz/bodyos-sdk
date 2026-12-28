// =============================================================================
// @file        csv_recorder.hpp
// @brief       Asynchronous CSV sensor recorder with gzip compression
// @author      Dennis Xie <xiezhaoli@roboct.com>
// @copyright   Copyright (c) 2026 Ascentiz / Roboct. All rights reserved.
// =============================================================================
#pragma once
#include <string>
#include <fstream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <atomic>
#include <chrono>
#include <filesystem>

namespace bodyos {

struct CsvRecordConfig {
    std::string file_prefix = "bodyos_sensor_log";
    std::string dir_path    = "/tmp/bodyos_data";
    size_t      max_file_size = 20 * 1024 * 1024; // 20 MB per file
    int         max_files     = 10;               // Keep at most 10 files
    uint32_t    duration_sec  = 0;                // Recording duration; 0 means unlimited
};

class CsvRecorder {
public:
    CsvRecorder(const CsvRecordConfig& cfg);
    ~CsvRecorder();

    void write_line(const std::string& line);
    bool is_running() const { return running_.load(); }
    void stop();

private:
    void worker_thread();
    void compress_thread();
    void rotate_file();
    bool compress_gzip(const std::string& src_path, const std::string& dst_path);

    CsvRecordConfig cfg_;
    std::ofstream   file_;
    size_t          current_size_ = 0;
    int             file_index_ = 0;
    std::string     current_file_path_;
    std::string     session_id_;

    // Writer thread state
    std::thread             worker_;
    std::mutex              mtx_;
    std::condition_variable cv_;
    std::queue<std::string> queue_;
    std::atomic<bool>       running_{true};

    // Compression thread state
    std::thread             compress_worker_;
    std::mutex              comp_mtx_;
    std::condition_variable comp_cv_;
    std::queue<std::string> compress_queue_;
    std::atomic<bool>       comp_running_{true};

    std::chrono::steady_clock::time_point start_time_;
};

} // namespace bodyos
