#pragma once

#include <string>
#include <map>
#include <memory>
#include <mutex>
#include <chrono>
#include <atomic>
#include <vector>
#include <functional>

#include "VideoStreamTransfer.grpc.pb.h"

// Forward declaration
namespace RecordingConfig {
    class RecordingManager;
}

// Forward declaration
class FrameBuffer;

using VideoStreamTransfer::FrameChunk;
using VideoStreamTransfer::StreamStatus;
using VideoStreamTransfer::StreamControl;

// Callback type for stream events
using StreamCallback = std::function<void(const std::string&, const FrameChunk&)>;

struct StreamInfo {
    std::string stream_id;
    std::string store_id;
    std::shared_ptr<FrameBuffer> buffer;
    std::chrono::steady_clock::time_point last_frame_time;
    int frame_count{0};
    int dropped_frames{0};
    bool is_active{true};
    
    // Statistics
    double fps;
    int buffer_usage;
    std::string status;
    std::map<std::string, std::string> metadata;
};

class StreamManager {
public:
    StreamManager();
    StreamManager(class ConfigLoader* config); // Constructor with config for storage setup
    ~StreamManager();
    
    bool addStream(const std::string& stream_id, const std::string& store_id, size_t buffer_size = 100);
    bool removeStream(const std::string& stream_id);
    bool addFrame(const std::string& stream_id, const FrameChunk& frame);
    std::shared_ptr<FrameChunk> getLatestFrame(const std::string& stream_id);
    std::vector<std::shared_ptr<FrameChunk>> getFrameHistory(const std::string& stream_id, size_t count);
    StreamStatus getStreamStatus(const std::string& stream_id);
    std::vector<StreamStatus> getAllStreamStatus();
    bool isStreamActive(const std::string& stream_id);
    void updateStreamStats(const std::string& stream_id, const FrameChunk& frame);
    
    // Stream callback
    void setStreamCallback(StreamCallback callback);
    
    // Cleanup
    void cleanupInactiveStreams(std::chrono::seconds timeout = std::chrono::seconds(60));
    
    // Recording integration - stream service handles recording locally
    bool startRecording(const std::string& camera_id, const std::string& theft_notification_id = "", 
                       const std::string& stream_type = "video_stream",
                       int duration_seconds = 30);
    bool stopRecording(const std::string& camera_id, const std::string& stream_type = "all");
    bool isRecording(const std::string& camera_id, const std::string& stream_type = "any") const;
    std::string getRecordingStatus(const std::string& camera_id) const;
    
    // Management service forwarding (deprecated - kept for backward compatibility)
    void setManagementServiceAddress(const std::string& address);
    void initializeManagementClient();
    
private:
    std::map<std::string, std::shared_ptr<FrameBuffer>> streams_;
    std::map<std::string, StreamInfo> stream_info_;
    mutable std::mutex streams_mutex_;
    
    // Recording manager - stream service handles recording locally
    std::shared_ptr<RecordingConfig::RecordingManager> recording_manager_;
    mutable std::mutex recording_mutex_;
    
    // Stream callback
    StreamCallback stream_callback_;
    
    // Running flag
    std::atomic<bool> running_{true};
    
    // Helper methods
    bool hasStream(const std::string& stream_id) const;
    double calculateFPS(const std::string& stream_id);
}; 