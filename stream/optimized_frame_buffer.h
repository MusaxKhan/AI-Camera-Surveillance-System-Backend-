#pragma once

#include "frame_buffer.h"
#include "frame_pool.h"
#include <atomic>
#include <vector>
#include <memory>

// Optimized frame buffer with frame pooling and reduced locking
class OptimizedFrameBuffer {
public:
    explicit OptimizedFrameBuffer(size_t max_size, std::shared_ptr<FramePool> pool = nullptr);
    ~OptimizedFrameBuffer();

    // Core operations
    bool addFrame(const FrameChunk& frame);
    std::shared_ptr<FrameChunk> getLatestFrame();
    std::vector<std::shared_ptr<FrameChunk>> getFrameHistory(size_t count);
    std::vector<std::shared_ptr<FrameChunk>> getAllFrames();
    
    // Buffer management
    void clear();
    size_t size() const;
    bool isEmpty() const;
    bool isFull() const;
    
    // Performance optimization
    void setFramePool(std::shared_ptr<FramePool> pool);
    std::shared_ptr<FramePool> getFramePool() const;
    
    // Statistics
    struct BufferStats {
        size_t total_frames_added = 0;
        size_t total_frames_dropped = 0;
        size_t current_size = 0;
        double avg_add_time_ms = 0.0;
        double avg_get_time_ms = 0.0;
        double frame_pool_utilization = 0.0;
    };
    
    BufferStats getStats() const;
    void resetStats();

private:
    // Lock-free circular buffer implementation
    //struct BufferSlot {
    //    //std::atomic<std::shared_ptr<FrameChunk>> frame{nullptr};
    //    std::shared_ptr<FrameChunk> frame{nullptr};
    //   std::atomic<bool> valid{false};
    //    std::atomic<uint64_t> sequence{0};
    //};

    struct BufferSlot {
        std::shared_ptr<FrameChunk> frame{nullptr};
        std::atomic<bool> in_use{false};
        std::atomic<bool> valid{false};
        std::atomic<uint64_t> sequence{0};

        BufferSlot() = default;

        // prevent copy
        BufferSlot(const BufferSlot&) = delete;
        BufferSlot& operator=(const BufferSlot&) = delete;

        // allow move
        BufferSlot(BufferSlot&& other) noexcept
            : frame(std::move(other.frame)) 
        {
            in_use.store(other.in_use.load(std::memory_order_relaxed), std::memory_order_relaxed);
            valid.store(other.valid.load(std::memory_order_relaxed), std::memory_order_relaxed);
            sequence.store(other.sequence.load(std::memory_order_relaxed), std::memory_order_relaxed);
        }

        BufferSlot& operator=(BufferSlot&& other) noexcept {
            if (this != &other) {
                frame = std::move(other.frame);
                in_use.store(other.in_use.load(std::memory_order_relaxed), std::memory_order_relaxed);
                valid.store(other.valid.load(std::memory_order_relaxed), std::memory_order_relaxed);
                sequence.store(other.sequence.load(std::memory_order_relaxed), std::memory_order_relaxed);
            }
            return *this;
        }
    };



    // Internal methods
    bool addFrameInternal(const FrameChunk& frame);
    std::shared_ptr<FrameChunk> getFrameAt(size_t index) const;
    void updateStats(double add_time_ms, double get_time_ms);
    
    // Buffer configuration
    const size_t max_size_;
    std::shared_ptr<FramePool> frame_pool_;
    
    // Lock-free buffer
    std::vector<BufferSlot> buffer_;
    std::atomic<size_t> head_{0};
    std::atomic<size_t> tail_{0};
    std::atomic<size_t> count_{0};
    std::atomic<uint64_t> sequence_counter_{0};
    
    // Statistics
    mutable std::mutex stats_mutex_;
    BufferStats stats_;
    
    // Performance tracking
    std::chrono::steady_clock::time_point last_stats_update_;
    
    // Thread safety (minimal locking)
    mutable std::mutex buffer_mutex_;  // Only for complex operations
}; 