#include "frame_buffer.h"
#include <algorithm>

FrameBuffer::FrameBuffer(size_t max_size) 
    : max_size_(max_size), head_(0), tail_(0), count_(0) {
    buffer_.resize(max_size);
}

FrameBuffer::~FrameBuffer() = default;

bool FrameBuffer::addFrame(const FrameChunk& frame) {
    std::lock_guard<std::mutex> lock(buffer_mutex_);
    
    auto new_frame = std::make_shared<FrameChunk>(frame);
    
    if (isFull()) {
        // Buffer is full, overwrite oldest frame
        buffer_[tail_] = new_frame;
        tail_ = (tail_ + 1) % max_size_;
        head_ = (head_ + 1) % max_size_;
    } else {
        // Buffer has space
        buffer_[head_] = new_frame;
        head_ = (head_ + 1) % max_size_;
        count_++;
    }
    
    return true;
}

std::shared_ptr<FrameChunk> FrameBuffer::getLatestFrame() const {
    std::lock_guard<std::mutex> lock(buffer_mutex_);
    
    if (isEmpty()) {
        return nullptr;
    }
    
    size_t latest_index = (head_ - 1 + max_size_) % max_size_;
    return buffer_[latest_index];
}

std::vector<std::shared_ptr<FrameChunk>> FrameBuffer::getFrameHistory(size_t count) const {
    std::lock_guard<std::mutex> lock(buffer_mutex_);
    
    std::vector<std::shared_ptr<FrameChunk>> result;
    
    if (isEmpty()) {
        return result;
    }
    
    count = std::min(count, count_);
    result.reserve(count);
    
    for (size_t i = 0; i < count; ++i) {
        size_t index = (head_ - 1 - i + max_size_) % max_size_;
        if (buffer_[index]) {
            result.push_back(buffer_[index]);
        }
    }
    
    return result;
}

std::vector<std::shared_ptr<FrameChunk>> FrameBuffer::getAllFrames() const {
    std::lock_guard<std::mutex> lock(buffer_mutex_);
    
    std::vector<std::shared_ptr<FrameChunk>> result;
    result.reserve(count_);
    
    if (isEmpty()) {
        return result;
    }
    
    if (head_ > tail_) {
        // No wrap-around
        for (size_t i = tail_; i < head_; ++i) {
            if (buffer_[i]) {
                result.push_back(buffer_[i]);
            }
        }
    } else {
        // Wrap-around occurred
        for (size_t i = tail_; i < max_size_; ++i) {
            if (buffer_[i]) {
                result.push_back(buffer_[i]);
            }
        }
        for (size_t i = 0; i < head_; ++i) {
            if (buffer_[i]) {
                result.push_back(buffer_[i]);
            }
        }
    }
    
    return result;
}

size_t FrameBuffer::size() const {
    return count_;
}

size_t FrameBuffer::maxSize() const {
    return max_size_;
}

bool FrameBuffer::isEmpty() const {
    return count_ == 0;
}

bool FrameBuffer::isFull() const {
    return count_ == max_size_;
}

void FrameBuffer::clear() {
    std::lock_guard<std::mutex> lock(buffer_mutex_);
    
    buffer_.clear();
    buffer_.resize(max_size_);
    head_ = 0;
    tail_ = 0;
    count_ = 0;
} 