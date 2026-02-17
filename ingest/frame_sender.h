#pragma once

#include <grpcpp/grpcpp.h>
#include <memory>
#include <string>
#include <functional>
#include <thread>
#include <atomic>
#include <queue>
#include <mutex>
#include <condition_variable>
#include <chrono>

#include "VideoStreamTransfer.grpc.pb.h"

using grpc::Channel;
using grpc::ClientContext;
using grpc::ClientWriter;
using grpc::Status;
using VideoStreamTransfer::FrameStream;
using VideoStreamTransfer::FrameChunk;
using VideoStreamTransfer::ControlResponse;

class FrameSender {
public:
    struct SenderConfig {
        std::string server_address = "video.stream.huvio.ai:443";
        std::string stream_id = "default";
        std::string camera_id = "camera_0";
        std::string store_id = "store_0";
        int max_queue_size = 100;
        bool enable_compression = true;
        bool use_ssl = false;
    };

    using StatusCallback = std::function<void(bool, const std::string&)>;

    FrameSender();
    ~FrameSender();

    bool initialize(const SenderConfig& config);
    void updateConfig(const SenderConfig& new_config); // Update config without reconnecting
    bool sendFrame(const std::vector<uint8_t>& frame_data, int64_t timestamp, int32_t frame_number, bool is_key_frame);
    void stop();
    bool isConnected() const;
    
    void setStatusCallback(StatusCallback callback);
    SenderConfig getConfig() const;

private:
    void connectionLoop();
    bool establishConnection();
    void processQueue();
    void cleanup();

    SenderConfig config_;
    StatusCallback status_callback_;
    
    std::shared_ptr<Channel> channel_;
    std::unique_ptr<FrameStream::Stub> stub_;
    std::unique_ptr<ClientWriter<FrameChunk>> writer_;
    std::unique_ptr<ClientContext> context_;
    std::unique_ptr<ControlResponse> response_; // Store response for SendFrames RPC
    
    std::queue<FrameChunk> frame_queue_;
    std::mutex queue_mutex_;
    std::condition_variable queue_cv_;
    
    std::thread connection_thread_;
    std::thread processing_thread_;
    std::atomic<bool> running_;
    std::atomic<bool> connected_;
    
    int sequence_number_;
    
    // Frame statistics for logging
    std::atomic<int> sent_frame_count_;
    std::atomic<size_t> sent_total_bytes_;
    std::chrono::steady_clock::time_point last_log_time_;
}; 