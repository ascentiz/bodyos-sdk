// =============================================================================
// @file        communication_shm.hpp
// @brief       POSIX shared-memory communication utilities
// @author      Dennis Xie <xiezhaoli@roboct.com>
// @copyright   Copyright (c) 2026 Ascentiz / Roboct. All rights reserved.
//
// Provides lock-free, fixed-size shared-memory segments for daemon-to-SDK
// snapshots and future cross-process business data. Each segment uses a
// seqlock sequence and a single trivially copyable payload layout.
// =============================================================================
#pragma once

#include "bodyos/common/types.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <type_traits>

namespace bodyos::communication_shm {

constexpr uint32_t MAGIC = 0x424F5344u;
constexpr uint32_t VERSION = 1u;
constexpr const char* DEFAULT_NAME = "/bodyos_communication_stats";

// Returns the segment name from BODYOS_COMM_SHM_PATH, or DEFAULT_NAME.
const char* configured_name();

// Generic POSIX shared-memory segment.
// Layout: [uint64_t seqlock][payload bytes...].
// Payload must be trivially copyable and fixed-size for lock-free copy.
// use separate segment names for separate business domains.
class SegmentWriter {
public:
    // Creates or opens a named segment with an exact fixed payload size.
    SegmentWriter(const std::string& name, size_t payload_size);
    ~SegmentWriter();

    SegmentWriter(const SegmentWriter&) = delete;
    SegmentWriter& operator=(const SegmentWriter&) = delete;

    // Returns true after successful shm_open/ftruncate/mmap initialization.
    bool valid() const;
    // Publishes bytes with a seqlock; payload_size must exactly match the segment.
    bool publish(const void* payload, size_t payload_size);

    // Typed convenience publish for trivially copyable fixed-size structures.
    template<typename T>
    bool publish(const T& payload) {
        static_assert(std::is_trivially_copyable<T>::value,
                      "Shared-memory payload must be trivially copyable");
        return publish(static_cast<const void*>(&payload), sizeof(T));
    }

private:
    int fd_ = -1;
    void* mapping_ = nullptr;
    size_t payload_size_ = 0;
    size_t mapping_size_ = 0;
    std::string name_;
};

class SegmentReader {
public:
    // Opens an existing named segment with an exact fixed payload size.
    SegmentReader(const std::string& name, size_t payload_size);
    ~SegmentReader();

    SegmentReader(const SegmentReader&) = delete;
    SegmentReader& operator=(const SegmentReader&) = delete;

    // Returns true after successful shared-memory mapping and size validation.
    bool valid() const;
    // Reads one consistent payload; returns false when seqlock conflicts persist.
    bool read(void* payload, size_t payload_size) const;

    // Typed convenience read for trivially copyable fixed-size structures.
    template<typename T>
    bool read(T& payload) const {
        static_assert(std::is_trivially_copyable<T>::value,
                      "Shared-memory payload must be trivially copyable");
        return read(static_cast<void*>(&payload), sizeof(T));
    }

private:
    int fd_ = -1;
    void* mapping_ = nullptr;
    size_t payload_size_ = 0;
    size_t mapping_size_ = 0;
};

class Writer {
public:
    // Uses the environment-configured communication snapshot segment name.
    Writer();
    // Uses a caller-specified communication snapshot segment name.
    explicit Writer(const std::string& name);
    ~Writer();

    Writer(const Writer&) = delete;
    Writer& operator=(const Writer&) = delete;

    // Returns true after successful communication snapshot segment initialization.
    bool valid() const;
    // Atomically publishes one communication snapshot via seqlock.
    void publish(const SharedCommunicationStats& snapshot);

private:
    int fd_ = -1;
    void* mapping_ = nullptr;
    std::string name_;
};

class Reader {
public:
    // Opens the environment-configured communication snapshot segment.
    Reader();
    // Opens a caller-specified communication snapshot segment.
    explicit Reader(const std::string& name);
    ~Reader();

    Reader(const Reader&) = delete;
    Reader& operator=(const Reader&) = delete;

    // Returns true after successful mapping and layout validation.
    bool valid() const;
    // Returns one consistent communication snapshot; false on retry exhaustion or mismatch.
    bool read(SharedCommunicationStats& snapshot) const;

private:
    int fd_ = -1;
    void* mapping_ = nullptr;
};

} // namespace bodyos::communication_shm
