#pragma once

#include <vector>
#include <queue>
#include <memory>
#include <mutex>
#include <atomic>
#include <functional>
#include "frame_buffer.h"

// Forward declaration
struct FrameChunk;

// Frame pool for efficient frame allocation and reuse
class FramePool {
public:
    // Configuration for frame pool
    struct PoolConfig {
        size_t initial_pool_size;      // Initial number of frames to pre-allocate
        size_t max_pool_size;         // Maximum pool size
        size_t frame_buffer_size;  // Default frame size (RGB)
        bool enable_growth;           // Allow pool to grow if needed
        size_t growth_factor;            // Growth factor when expanding
        
        // Default constructor with default values
        PoolConfig() : initial_pool_size(100), max_pool_size(1000), 
                      frame_buffer_size(640 * 480 * 3), enable_growth(true), growth_factor(2) {}
    };

    explicit FramePool(const PoolConfig& config = PoolConfig());
    ~FramePool();

    // Frame allocation and deallocation
    std::shared_ptr<FrameChunk> acquireFrame();
    void releaseFrame(std::shared_ptr<FrameChunk> frame);
    
    // Pool management
    void preallocate(size_t count);
    void clear();
    void shrink();
    
    // Statistics
    size_t getAvailableCount() const;
    size_t getTotalCount() const;
    size_t getInUseCount() const;
    double getUtilizationRate() const;
    
    // Configuration
    void setConfig(const PoolConfig& config);
    PoolConfig getConfig() const;

private:
    // Custom deleter for shared_ptr to return frames to pool
    struct FrameDeleter {
        FramePool* pool;
        explicit FrameDeleter(FramePool* p) : pool(p) {}
        void operator()(FrameChunk* frame) {
            if (pool) {
                pool->returnFrameToPool(frame);
            } else {
                delete frame;
            }
        }
    };

    // Internal methods
    void returnFrameToPool(FrameChunk* frame);
    std::shared_ptr<FrameChunk> createNewFrame();
    void expandPool(size_t additional_count);

    // Pool configuration
    PoolConfig config_;
    
    // Frame storage
    std::queue<FrameChunk*> available_frames_;
    std::vector<std::unique_ptr<FrameChunk>> all_frames_;
    
    // Statistics
    mutable std::mutex stats_mutex_;
    std::atomic<size_t> in_use_count_{0};
    std::atomic<size_t> total_created_{0};
    std::atomic<size_t> total_reused_{0};
    
    // Thread safety
    mutable std::mutex pool_mutex_;
    
    // Performance tracking
    std::chrono::steady_clock::time_point last_stats_update_;
    double avg_allocation_time_ms_;
    double avg_release_time_ms_;
}; 