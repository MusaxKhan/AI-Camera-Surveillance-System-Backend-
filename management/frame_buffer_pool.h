#pragma once

#include <vector>
#include <queue>
#include <mutex>
#include <memory>
#include <atomic>
#include <functional>

class FrameBufferPool {
public:
    struct PoolConfig {
        size_t initial_pool_size;
        size_t max_pool_size;
        size_t buffer_size;  // Default RGB frame size
        bool enable_growth;
        bool enable_shrink;
        double shrink_threshold;  // Shrink when utilization < 30%

        PoolConfig()
            : initial_pool_size(50),
              max_pool_size(200),
              buffer_size(640 * 480 * 3),
              enable_growth(true),
              enable_shrink(false),
              shrink_threshold(0.3) {}
    };

    struct PoolStats {
        std::atomic<size_t> total_buffers{0};
        std::atomic<size_t> available_buffers{0};
        std::atomic<size_t> in_use_buffers{0};
        std::atomic<size_t> total_allocations{0};
        std::atomic<size_t> total_reuses{0};
        std::atomic<double> utilization_rate{0.0};
        std::atomic<double> avg_allocation_time_ms{0.0};
        
        // Make move-only
        PoolStats() = default;
        PoolStats(const PoolStats&) = delete;
        PoolStats& operator=(const PoolStats&) = delete;
        PoolStats(PoolStats&&) = default;
        PoolStats& operator=(PoolStats&&) = default;
    };

    explicit FrameBufferPool(const PoolConfig& config = PoolConfig());
    ~FrameBufferPool();

    // Buffer management
    std::vector<uint8_t>* acquireBuffer();
    void releaseBuffer(std::vector<uint8_t>* buffer);
    
    // Pool management
    void preallocate(size_t count);
    void clear();
    void shrink();
    void resize(size_t new_size);

    // Statistics
    const PoolStats& getStats() const;
    void resetStats();
    double getUtilizationRate() const;
    size_t getTotalCount() const;
    size_t getAvailableCount() const;
    size_t getInUseCount() const;

    // Configuration
    void setConfig(const PoolConfig& config);
    PoolConfig getConfig() const;

    // Callbacks
    using BufferAcquiredCallback = std::function<void(std::vector<uint8_t>*)>;
    using BufferReleasedCallback = std::function<void(std::vector<uint8_t>*)>;
    
    void setBufferAcquiredCallback(BufferAcquiredCallback callback);
    void setBufferReleasedCallback(BufferReleasedCallback callback);

private:
    // Configuration
    PoolConfig config_;
    mutable std::mutex config_mutex_;

    // Buffer storage
    std::vector<std::unique_ptr<std::vector<uint8_t>>> all_buffers_;
    std::queue<std::vector<uint8_t>*> available_buffers_;
    mutable std::mutex pool_mutex_;

    // Statistics
    mutable PoolStats stats_;
    std::atomic<size_t> allocation_counter_{0};

    // Callbacks
    BufferAcquiredCallback buffer_acquired_callback_;
    BufferReleasedCallback buffer_released_callback_;

    // Internal methods
    std::vector<uint8_t>* createNewBuffer();
    void updateStats();
    void updateUtilizationRate();
}; 