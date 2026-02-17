#include "frame_buffer_pool.h"
#include <iostream>
#include <chrono>
#include <algorithm>
#include <thread>

FrameBufferPool::FrameBufferPool(const PoolConfig& config)
    : config_(config) {
    
    // Pre-allocate initial buffers
    preallocate(config_.initial_pool_size);
    
    std::cout << "FrameBufferPool initialized with " << config_.initial_pool_size 
              << " buffers, max size: " << config_.max_pool_size 
              << ", buffer size: " << config_.buffer_size << " bytes" << std::endl;
}

FrameBufferPool::~FrameBufferPool() {
    clear();
}

std::vector<uint8_t>* FrameBufferPool::acquireBuffer() {
    auto start_time = std::chrono::high_resolution_clock::now();
    
    std::lock_guard<std::mutex> lock(pool_mutex_);
    
    std::vector<uint8_t>* buffer = nullptr;
    
    if (!available_buffers_.empty()) {
        // Reuse existing buffer
        buffer = available_buffers_.front();
        available_buffers_.pop();
        stats_.total_reuses.fetch_add(1);
    } else {
        // Create new buffer if pool can grow
        if (config_.enable_growth && all_buffers_.size() < config_.max_pool_size) {
            buffer = createNewBuffer();
        } else {
            // Pool is full, return nullptr
            std::cerr << "FrameBufferPool: No buffers available and pool is full" << std::endl;
            return nullptr;
        }
    }
    
    // Update statistics
    stats_.in_use_buffers.fetch_add(1);
    stats_.total_allocations.fetch_add(1);
    
    // Update timing statistics
    auto end_time = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end_time - start_time);
    double current_avg = stats_.avg_allocation_time_ms.load();
    double new_avg = (current_avg * 0.9) + (duration.count() / 1000.0 * 0.1);
    stats_.avg_allocation_time_ms.store(new_avg);
    
    // Call callback if set
    if (buffer_acquired_callback_) {
        buffer_acquired_callback_(buffer);
    }
    
    updateStats();
    
    return buffer;
}

void FrameBufferPool::releaseBuffer(std::vector<uint8_t>* buffer) {
    if (!buffer) {
        return;
    }
    
    std::lock_guard<std::mutex> lock(pool_mutex_);
    
    // Clear buffer content
    buffer->clear();
    buffer->resize(config_.buffer_size);
    
    // Return to available pool
    available_buffers_.push(buffer);
    
    // Update statistics
    stats_.in_use_buffers.fetch_sub(1);
    
    // Call callback if set
    if (buffer_released_callback_) {
        buffer_released_callback_(buffer);
    }
    
    updateStats();
    
    // Check if we should shrink the pool
    if (config_.enable_shrink) {
        double utilization = getUtilizationRate();
        if (utilization < config_.shrink_threshold && all_buffers_.size() > config_.initial_pool_size) {
            // Shrink in a separate operation to avoid deadlock
            std::thread([this]() { shrink(); }).detach();
        }
    }
}

void FrameBufferPool::preallocate(size_t count) {
    std::lock_guard<std::mutex> lock(pool_mutex_);
    
    size_t current_size = all_buffers_.size();
    size_t to_add = std::min(count, config_.max_pool_size - current_size);
    
    for (size_t i = 0; i < to_add; ++i) {
        auto buffer = createNewBuffer();
        available_buffers_.push(buffer);
    }
    
    updateStats();
    
    std::cout << "Preallocated " << to_add << " buffers. Total: " << all_buffers_.size() << std::endl;
}

void FrameBufferPool::clear() {
    std::lock_guard<std::mutex> lock(pool_mutex_);
    
    all_buffers_.clear();
    while (!available_buffers_.empty()) {
        available_buffers_.pop();
    }
    
    updateStats();
}

void FrameBufferPool::shrink() {
    std::lock_guard<std::mutex> lock(pool_mutex_);
    
    size_t current_size = all_buffers_.size();
    size_t target_size = std::max(config_.initial_pool_size, 
                                 static_cast<size_t>(current_size * 0.7)); // Reduce by 30%
    
    if (current_size <= target_size) {
        return;
    }
    
    // Remove excess buffers from the end of all_buffers_
    size_t to_remove = current_size - target_size;
    
    // Find buffers that are not in use
    std::vector<std::vector<uint8_t>*> available_buffers_list;
    while (!available_buffers_.empty()) {
        available_buffers_list.push_back(available_buffers_.front());
        available_buffers_.pop();
    }
    
    // Remove excess buffers
    for (size_t i = 0; i < to_remove && !available_buffers_list.empty(); ++i) {
        auto buffer_to_remove = available_buffers_list.back();
        available_buffers_list.pop_back();
        
        // Remove from all_buffers_
        auto it = std::find_if(all_buffers_.begin(), all_buffers_.end(),
                              [buffer_to_remove](const std::unique_ptr<std::vector<uint8_t>>& ptr) {
                                  return ptr.get() == buffer_to_remove;
                              });
        
        if (it != all_buffers_.end()) {
            all_buffers_.erase(it);
        }
    }
    
    // Restore remaining available buffers
    for (auto* buffer : available_buffers_list) {
        available_buffers_.push(buffer);
    }
    
    updateStats();
    
    std::cout << "Shrunk pool from " << current_size << " to " << all_buffers_.size() << " buffers" << std::endl;
}

void FrameBufferPool::resize(size_t new_size) {
    std::lock_guard<std::mutex> lock(pool_mutex_);
    
    size_t current_size = all_buffers_.size();
    
    if (new_size > current_size) {
        // Grow pool
        preallocate(new_size - current_size);
    } else if (new_size < current_size) {
        // Shrink pool
        size_t to_remove = current_size - new_size;
        
        // Remove excess available buffers
        while (!available_buffers_.empty() && to_remove > 0) {
            available_buffers_.pop();
            to_remove--;
        }
        
        // If we still need to remove more, we can't (buffers are in use)
        if (to_remove > 0) {
            std::cerr << "Cannot resize pool: " << to_remove << " buffers are still in use" << std::endl;
        }
    }
    
    updateStats();
}

const FrameBufferPool::PoolStats& FrameBufferPool::getStats() const {
    return stats_;
}

void FrameBufferPool::resetStats() {
    stats_.total_allocations.store(0);
    stats_.total_reuses.store(0);
    stats_.avg_allocation_time_ms.store(0.0);
}

double FrameBufferPool::getUtilizationRate() const {
    return stats_.utilization_rate.load();
}

size_t FrameBufferPool::getTotalCount() const {
    return stats_.total_buffers.load();
}

size_t FrameBufferPool::getAvailableCount() const {
    return stats_.available_buffers.load();
}

size_t FrameBufferPool::getInUseCount() const {
    return stats_.in_use_buffers.load();
}

void FrameBufferPool::setConfig(const PoolConfig& config) {
    std::lock_guard<std::mutex> lock(config_mutex_);
    config_ = config;
}

FrameBufferPool::PoolConfig FrameBufferPool::getConfig() const {
    std::lock_guard<std::mutex> lock(config_mutex_);
    return config_;
}

void FrameBufferPool::setBufferAcquiredCallback(BufferAcquiredCallback callback) {
    buffer_acquired_callback_ = callback;
}

void FrameBufferPool::setBufferReleasedCallback(BufferReleasedCallback callback) {
    buffer_released_callback_ = callback;
}

std::vector<uint8_t>* FrameBufferPool::createNewBuffer() {
    auto buffer = std::make_unique<std::vector<uint8_t>>();
    buffer->resize(config_.buffer_size);
    
    auto* raw_buffer = buffer.get();
    all_buffers_.push_back(std::move(buffer));
    
    return raw_buffer;
}

void FrameBufferPool::updateStats() {
    stats_.total_buffers.store(all_buffers_.size());
    stats_.available_buffers.store(available_buffers_.size());
    updateUtilizationRate();
}

void FrameBufferPool::updateUtilizationRate() {
    size_t total = stats_.total_buffers.load();
    size_t in_use = stats_.in_use_buffers.load();
    
    if (total > 0) {
        double utilization = static_cast<double>(in_use) / total;
        stats_.utilization_rate.store(utilization);
    } else {
        stats_.utilization_rate.store(0.0);
    }
} 