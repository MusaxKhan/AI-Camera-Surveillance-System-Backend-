#include "frame_pool.h"
#include "frame_buffer.h"
#include <iostream>
#include <chrono>
#include <algorithm>

FramePool::FramePool(const PoolConfig& config)
    : config_(config)
    , last_stats_update_(std::chrono::steady_clock::now())
    , avg_allocation_time_ms_(0.0)
    , avg_release_time_ms_(0.0) {
    
    // Pre-allocate initial frames
    preallocate(config_.initial_pool_size);
    
    std::cout << "FramePool initialized with " << config_.initial_pool_size 
              << " frames, max size: " << config_.max_pool_size << std::endl;
}

FramePool::~FramePool() {
    clear();
}

std::shared_ptr<FrameChunk> FramePool::acquireFrame() {
    auto start_time = std::chrono::high_resolution_clock::now();
    
    std::lock_guard<std::mutex> lock(pool_mutex_);
    
    std::shared_ptr<FrameChunk> frame;
    
    if (!available_frames_.empty()) {
        // Reuse existing frame
        FrameChunk* raw_frame = available_frames_.front();
        available_frames_.pop();
        
        frame = std::shared_ptr<FrameChunk>(raw_frame, FrameDeleter(this));
        total_reused_.fetch_add(1);
    } else {
        // Create new frame if pool can grow
        if (config_.enable_growth && all_frames_.size() < config_.max_pool_size) {
            frame = createNewFrame();
        } else {
            // Pool is full, return nullptr
            std::cerr << "FramePool: No frames available and pool is full" << std::endl;
            return nullptr;
        }
    }
    
    in_use_count_.fetch_add(1);
    
    // Update performance statistics
    auto end_time = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end_time - start_time);
    avg_allocation_time_ms_ = (avg_allocation_time_ms_ * 0.9) + (duration.count() / 1000.0 * 0.1);
    
    return frame;
}

void FramePool::releaseFrame(std::shared_ptr<FrameChunk> frame) {
    if (!frame) {
        return;
    }
    
    auto start_time = std::chrono::high_resolution_clock::now();
    
    // Reset frame data
    //frame->data.clear();
    frame->set_frame_data("");
    //frame->timestamp = 0;
    frame->set_timestamp(0);
    //frame->frame_number = 0;
    frame->set_frame_number(0);
    //frame->is_key_frame = false;
    frame->set_is_key_frame(false);
    //frame->width = 0;
    frame->set_width(0);
    //frame->height = 0;
    frame->set_height(0);
    //frame->codec.clear();
    frame->set_codec("");
    //frame->format.clear();
    //frame->
    
    // Return to pool (this will be called by the custom deleter)
    frame.reset();
    
    // Update performance statistics
    auto end_time = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end_time - start_time);
    avg_release_time_ms_ = (avg_release_time_ms_ * 0.9) + (duration.count() / 1000.0 * 0.1);
}

void FramePool::preallocate(size_t count) {
    std::lock_guard<std::mutex> lock(pool_mutex_);
    
    size_t current_size = all_frames_.size();
    size_t to_allocate = std::min(count, config_.max_pool_size - current_size);
    
    for (size_t i = 0; i < to_allocate; ++i) {
        auto frame = std::make_unique<FrameChunk>();
        //frame->data.reserve(config_.frame_buffer_size);
        
        
        available_frames_.push(frame.get());
        all_frames_.push_back(std::move(frame));
    }
    
    total_created_.fetch_add(to_allocate);
    
    std::cout << "FramePool: Pre-allocated " << to_allocate << " frames. "
              << "Total: " << all_frames_.size() << ", Available: " << available_frames_.size() << std::endl;
}

void FramePool::clear() {
    std::lock_guard<std::mutex> lock(pool_mutex_);
    
    while (!available_frames_.empty()) {
        available_frames_.pop();
    }
    
    all_frames_.clear();
    in_use_count_.store(0);
    
    std::cout << "FramePool: Cleared all frames" << std::endl;
}

void FramePool::shrink() {
    std::lock_guard<std::mutex> lock(pool_mutex_);
    
    size_t current_size = all_frames_.size();
    size_t target_size = std::max(config_.initial_pool_size, 
                                 static_cast<size_t>(current_size * 0.5));
    
    if (current_size <= target_size) {
        return;
    }
    
    size_t to_remove = current_size - target_size;
    
    // Remove frames from the end of all_frames_ vector
    for (size_t i = 0; i < to_remove; ++i) {
        if (!all_frames_.empty()) {
            all_frames_.pop_back();
        }
    }
    
    // Rebuild available_frames_ queue
    while (!available_frames_.empty()) {
        available_frames_.pop();
    }
    
    for (auto& frame : all_frames_) {
        available_frames_.push(frame.get());
    }
    
    std::cout << "FramePool: Shrunk from " << current_size << " to " << all_frames_.size() << " frames" << std::endl;
}

size_t FramePool::getAvailableCount() const {
    std::lock_guard<std::mutex> lock(pool_mutex_);
    return available_frames_.size();
}

size_t FramePool::getTotalCount() const {
    std::lock_guard<std::mutex> lock(pool_mutex_);
    return all_frames_.size();
}

size_t FramePool::getInUseCount() const {
    return in_use_count_.load();
}

double FramePool::getUtilizationRate() const {
    size_t total = getTotalCount();
    if (total == 0) {
        return 0.0;
    }
    
    size_t in_use = getInUseCount();
    return static_cast<double>(in_use) / static_cast<double>(total);
}

void FramePool::setConfig(const PoolConfig& config) {
    std::lock_guard<std::mutex> lock(pool_mutex_);
    config_ = config;
}

FramePool::PoolConfig FramePool::getConfig() const {
    std::lock_guard<std::mutex> lock(pool_mutex_);
    return config_;
}

void FramePool::returnFrameToPool(FrameChunk* frame) {
    if (!frame) {
        return;
    }
    
    std::lock_guard<std::mutex> lock(pool_mutex_);
    
    // Check if pool is not full
    if (available_frames_.size() < config_.max_pool_size) {
        available_frames_.push(frame);
        in_use_count_.fetch_sub(1);
    } else {
        // Pool is full, delete the frame
        delete frame;
        in_use_count_.fetch_sub(1);
    }
}

std::shared_ptr<FrameChunk> FramePool::createNewFrame() {
    auto frame = std::make_unique<FrameChunk>();
    //frame->data.reserve(config_.frame_buffer_size);
    if (config_.frame_buffer_size > 0) {
        frame->mutable_frame_data()->reserve(config_.frame_buffer_size);
    }
    
    FrameChunk* raw_frame = frame.get();
    all_frames_.push_back(std::move(frame));
    
    total_created_.fetch_add(1);
    
    return std::shared_ptr<FrameChunk>(raw_frame, FrameDeleter(this));
}

void FramePool::expandPool(size_t additional_count) {
    if (!config_.enable_growth) {
        return;
    }
    
    size_t current_size = all_frames_.size();
    size_t new_size = std::min(current_size * config_.growth_factor, config_.max_pool_size);
    size_t to_add = new_size - current_size;
    
    if (to_add > 0) {
        preallocate(to_add);
    }
} 