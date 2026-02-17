#pragma once

#include <string>
#include <vector>
#include <memory>
#include <thread>
#include <atomic>
#include <mutex>
#include <queue>
#include <chrono>
#include <fstream>
#include <iostream>
#include <functional>
#include <condition_variable>
#include "video_encoder.h"

namespace RecordingConfig {

// Simple frame structure for recording
struct VideoFrame {
    std::vector<uint8_t> data;  // Raw frame data (RGB24 format)
    int width;
    int height;
    int64_t timestamp;
    std::string camera_id;
    std::string store_id;
};

// Frame recorder that creates video files from captured frames
class FrameRecorder {
public:
    FrameRecorder();
    ~FrameRecorder();
    
    // Initialize the recorder
    bool initialize(const std::string& output_path, 
                   int width, int height, int fps, 
                   const std::string& format = "raw");
    
    // Start recording
    bool startRecording();
    
    // Stop recording
    bool stopRecording();
    
    // Add a frame to the recording
    bool addFrame(const VideoFrame& frame);
    
    // Check if recording is active
    bool isRecording() const { return recording_; }
    
    // Get recording statistics
    struct RecordingStats {
        int64_t total_frames;
        int64_t total_bytes;
        std::chrono::seconds duration;
        double average_fps;
        std::string output_path;
    };
    
    RecordingStats getStats() const;
    
    // Get the actual output path (may differ from input path due to format changes)
    std::string getOutputPath() const { return output_path_; }
    
    // Set frame callback for external frame sources
    using FrameCallback = std::function<void(VideoFrame&)>;
    void setFrameCallback(FrameCallback callback) { frame_callback_ = callback; }

private:
    // Recording state
    std::atomic<bool> recording_;
    std::string output_path_;
    int width_;
    int height_;
    int fps_;
    std::string format_;
    
    // Frame processing
    std::thread recording_thread_;
    std::queue<VideoFrame> frame_queue_;
    std::mutex frame_mutex_;
    std::condition_variable frame_cv_;
    
    // Statistics
    mutable std::mutex stats_mutex_;
    int64_t total_frames_;
    int64_t total_bytes_;
    std::chrono::steady_clock::time_point start_time_;
    
    // Video encoder
    std::unique_ptr<VideoEncoder> video_encoder_;
    
    // Callback
    FrameCallback frame_callback_;
    
    // Internal methods
    void recordingLoop();
    bool writeFrame(const VideoFrame& frame);
    void updateStats(int64_t frame_size);
    bool initializeVideoEncoder();
    void finalizeVideoEncoder();
    
    // Frame format conversion helpers
    std::vector<uint8_t> convertToRGB24(const std::vector<uint8_t>& input_data, 
                                       int input_width, int input_height);
    std::vector<uint8_t> resizeFrame(const std::vector<uint8_t>& input_data,
                                    int input_width, int input_height,
                                    int target_width, int target_height);
};

} // namespace RecordingConfig 