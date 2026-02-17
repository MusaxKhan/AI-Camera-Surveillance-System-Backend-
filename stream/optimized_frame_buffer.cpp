#include "optimized_frame_buffer.h"
#include <iostream>
#include <chrono>
#include <algorithm>
#include <memory> 
#include <atomic>


OptimizedFrameBuffer::OptimizedFrameBuffer(size_t max_size, std::shared_ptr<FramePool> pool)
    : max_size_(max_size)
    , frame_pool_(pool)
    , last_stats_update_(std::chrono::steady_clock::now()) {
    
    // Initialize buffer slots
    buffer_.resize(max_size);
    
    // Initialize statistics
    stats_ = BufferStats{};
    
    std::cout << "OptimizedFrameBuffer initialized with size " << max_size 
              << ", frame pool: " << (frame_pool_ ? "enabled" : "disabled") << std::endl;
}

OptimizedFrameBuffer::~OptimizedFrameBuffer() {
    clear();
}

bool OptimizedFrameBuffer::addFrame(const FrameChunk& frame) {
    auto start_time = std::chrono::high_resolution_clock::now();
    
    bool result = addFrameInternal(frame);
    
    // Update performance statistics
    auto end_time = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end_time - start_time);
    updateStats(duration.count() / 1000.0, 0.0);
    
    return result;
}

bool OptimizedFrameBuffer::addFrameInternal(const FrameChunk& frame) {
    // Acquire frame from pool or create new one
    std::shared_ptr<FrameChunk> new_frame;
    
    if (frame_pool_) {
        new_frame = frame_pool_->acquireFrame();
        if (!new_frame) {
            // Pool is exhausted, create temporary frame
            new_frame = std::make_shared<FrameChunk>(frame);
            stats_.total_frames_dropped++;
        }
    } else {
        new_frame = std::make_shared<FrameChunk>(frame);
    }
    
    // Copy frame data efficiently
    //new_frame->frame_data = frame.frame_data;  // Use move semantics if possible
    new_frame->set_frame_data(frame.frame_data());
    //new_frame->timestamp = frame.timestamp;
    new_frame->set_timestamp(frame.timestamp());
    //new_frame->frame_number = frame.frame_number;
    new_frame->set_frame_number(frame.frame_number());
    //new_frame->is_key_frame = frame.is_key_frame;
    new_frame->set_is_key_frame(frame.is_key_frame());
    //new_frame->width = frame.width;
    new_frame->set_width(frame.width());
    //new_frame->height = frame.height;
    new_frame->set_height(frame.height());
    //new_frame->codec = frame.codec;
    new_frame->set_codec(frame.codec());
    //new_frame->format = frame.format;
    //new_frame->set_format(frame.format());
    
    // Lock-free insertion
    size_t current_head = head_.load(std::memory_order_relaxed);
    size_t current_tail = tail_.load(std::memory_order_relaxed);
    size_t current_count = count_.load(std::memory_order_relaxed);
    
    if (current_count >= max_size_) {
        // Buffer is full, overwrite oldest frame
        size_t old_tail = current_tail;
        size_t new_tail = (old_tail + 1) % max_size_;
        
        // Try to update tail atomically
        if (tail_.compare_exchange_strong(old_tail, new_tail, 
                                        std::memory_order_release, 
                                        std::memory_order_relaxed)) {
            // Successfully updated tail, now update head
            head_.store(new_tail, std::memory_order_release);
            
            // Release old frame to pool
            //auto old_frame = buffer_[old_tail].frame.exchange(nullptr, std::memory_order_release);
            auto old_frame = std::atomic_exchange(&buffer_[old_tail].frame, std::shared_ptr<FrameChunk>(nullptr));
            if (old_frame && frame_pool_) {
                frame_pool_->releaseFrame(old_frame);
            }
        } else {
            // Another thread updated tail, retry
            return addFrameInternal(frame);
        }
    } else {
        // Buffer has space, just update head
        size_t new_head = (current_head + 1) % max_size_;
        head_.store(new_head, std::memory_order_release);
        count_.fetch_add(1, std::memory_order_release);
    }
    
    // Store the new frame
    size_t insert_pos = (head_.load(std::memory_order_relaxed) - 1 + max_size_) % max_size_;
    uint64_t sequence = sequence_counter_.fetch_add(1, std::memory_order_relaxed);
    
    //buffer_[insert_pos].frame.store(new_frame, std::memory_order_release);
    std::atomic_store(&buffer_[insert_pos].frame, new_frame);
    buffer_[insert_pos].valid.store(true, std::memory_order_release);
    buffer_[insert_pos].sequence.store(sequence, std::memory_order_release);
    
    stats_.total_frames_added++;
    stats_.current_size = count_.load(std::memory_order_relaxed);
    
    if (frame_pool_) {
        stats_.frame_pool_utilization = frame_pool_->getUtilizationRate();
    }
    
    return true;
}

    std::shared_ptr<FrameChunk> OptimizedFrameBuffer::getLatestFrame() {
    auto start_time = std::chrono::high_resolution_clock::now();
    
    size_t current_count = count_.load(std::memory_order_acquire);
    if (current_count == 0) {
        return nullptr;
    }
    
    size_t latest_index = (head_.load(std::memory_order_acquire) - 1 + max_size_) % max_size_;
    auto result = getFrameAt(latest_index);
    
    // Update performance statistics
    auto end_time = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end_time - start_time);
    updateStats(0.0, duration.count() / 1000.0);
    
    return result;
}

std::vector<std::shared_ptr<FrameChunk>> OptimizedFrameBuffer::getFrameHistory(size_t count) {
    auto start_time = std::chrono::high_resolution_clock::now();
    
    std::vector<std::shared_ptr<FrameChunk>> result;
    size_t current_count = count_.load(std::memory_order_acquire);
    
    if (current_count == 0) {
        return result;
    }
    
    count = std::min(count, current_count);
    result.reserve(count);
    
    size_t current_head = head_.load(std::memory_order_acquire);
    
    for (size_t i = 0; i < count; ++i) {
        size_t index = (current_head - 1 - i + max_size_) % max_size_;
        auto frame = getFrameAt(index);
        if (frame) {
            result.push_back(frame);
        }
    }
    
    // Update performance statistics
    auto end_time = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end_time - start_time);
    updateStats(0.0, duration.count() / 1000.0);
    
    return result;
}

std::vector<std::shared_ptr<FrameChunk>> OptimizedFrameBuffer::getAllFrames() {
    auto start_time = std::chrono::high_resolution_clock::now();
    
    std::vector<std::shared_ptr<FrameChunk>> result;
    size_t current_count = count_.load(std::memory_order_acquire);
    
    if (current_count == 0) {
        return result;
    }
    
    result.reserve(current_count);
    
    size_t current_head = head_.load(std::memory_order_acquire);
    size_t current_tail = tail_.load(std::memory_order_acquire);
    
    if (current_head > current_tail) {
        // No wrap-around
        for (size_t i = current_tail; i < current_head; ++i) {
            auto frame = getFrameAt(i);
            if (frame) {
                result.push_back(frame);
            }
        }
    } else {
        // Wrap-around occurred
        for (size_t i = current_tail; i < max_size_; ++i) {
            auto frame = getFrameAt(i);
            if (frame) {
                result.push_back(frame);
            }
        }
        for (size_t i = 0; i < current_head; ++i) {
            auto frame = getFrameAt(i);
            if (frame) {
                result.push_back(frame);
            }
        }
    }
    
    // Update performance statistics
    auto end_time = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end_time - start_time);
    updateStats(0.0, duration.count() / 1000.0);
    
    return result;
}

void OptimizedFrameBuffer::clear() {
    std::lock_guard<std::mutex> lock(buffer_mutex_);
    
    // Release all frames to pool
    if (frame_pool_) {
        for (auto& slot : buffer_) {
            //auto frame = slot.frame.exchange(nullptr, std::memory_order_release);
            auto frame = std::atomic_exchange(&slot.frame, std::shared_ptr<FrameChunk>(nullptr));
            if (frame) {
                frame_pool_->releaseFrame(frame);
            }
            slot.valid.store(false, std::memory_order_release);
        }
    }
    
    // Reset buffer state
    head_.store(0, std::memory_order_release);
    tail_.store(0, std::memory_order_release);
    count_.store(0, std::memory_order_release);
    sequence_counter_.store(0, std::memory_order_release);
    
    stats_.current_size = 0;
}

size_t OptimizedFrameBuffer::size() const {
    return count_.load(std::memory_order_acquire);
}

bool OptimizedFrameBuffer::isEmpty() const {
    return count_.load(std::memory_order_acquire) == 0;
}

bool OptimizedFrameBuffer::isFull() const {
    return count_.load(std::memory_order_acquire) >= max_size_;
}

void OptimizedFrameBuffer::setFramePool(std::shared_ptr<FramePool> pool) {
    frame_pool_ = pool;
}

std::shared_ptr<FramePool> OptimizedFrameBuffer::getFramePool() const {
    return frame_pool_;
}

OptimizedFrameBuffer::BufferStats OptimizedFrameBuffer::getStats() const {
    std::lock_guard<std::mutex> lock(stats_mutex_);
    return stats_;
}

void OptimizedFrameBuffer::resetStats() {
    std::lock_guard<std::mutex> lock(stats_mutex_);
    stats_ = BufferStats{};
}

std::shared_ptr<FrameChunk> OptimizedFrameBuffer::getFrameAt(size_t index) const {
    if (index >= max_size_) {
        return nullptr;
    }
    
    // Check if slot is valid
    if (!buffer_[index].valid.load(std::memory_order_acquire)) {
        return nullptr;
    }
    
    // Get frame with proper memory ordering
    //auto frame = buffer_[index].frame.load(std::memory_order_acquire);
    auto frame = std::atomic_load(&buffer_[index].frame);
    // Verify frame is still valid (sequence check)
    uint64_t sequence = buffer_[index].sequence.load(std::memory_order_acquire);
    if (sequence == 0) {
        return nullptr;
    }
    return frame;
}

void OptimizedFrameBuffer::updateStats(double add_time_ms, double get_time_ms) {
    std::lock_guard<std::mutex> lock(stats_mutex_);
    
    if (add_time_ms > 0) {
        stats_.avg_add_time_ms = (stats_.avg_add_time_ms * 0.9) + (add_time_ms * 0.1);
    }
    
    if (get_time_ms > 0) {
        stats_.avg_get_time_ms = (stats_.avg_get_time_ms * 0.9) + (get_time_ms * 0.1);
    }
    
    // Update frame pool utilization
    if (frame_pool_) {
        stats_.frame_pool_utilization = frame_pool_->getUtilizationRate();
    }
} 