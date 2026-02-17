#pragma once

#include <queue>
#include <mutex>
#include <memory>
#include <chrono>
#include <vector>
#include "VideoStreamTransfer.grpc.pb.h"

using VideoStreamTransfer::FrameChunk;

class FrameBuffer {
public:
    explicit FrameBuffer(size_t max_size = 100);
    ~FrameBuffer();
    
    bool addFrame(const FrameChunk& frame);
    std::shared_ptr<FrameChunk> getLatestFrame() const;
    std::vector<std::shared_ptr<FrameChunk>> getFrameHistory(size_t count) const;
    std::vector<std::shared_ptr<FrameChunk>> getAllFrames() const;
    void clear();
    size_t size() const;
    bool isEmpty() const;
    bool isFull() const;
    size_t maxSize() const;
    size_t getCount() const;
    size_t getUsage() const;
    
private:
    std::vector<std::shared_ptr<FrameChunk>> buffer_;
    mutable std::mutex buffer_mutex_;
    size_t max_size_;
    size_t head_;
    size_t tail_;
    size_t count_;
}; 