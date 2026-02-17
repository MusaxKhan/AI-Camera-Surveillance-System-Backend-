#pragma once

#include "video_adapter.h"
#include <thread>
#include <atomic>
#include <string>
#include <opencv2/opencv.hpp>

class FileVideoAdapter : public VideoAdapter {
public:
    FileVideoAdapter();
    ~FileVideoAdapter();

    // VideoAdapter interface implementation
    bool initialize(const AdapterConfig& config) override;
    bool start() override;
    void stop() override;
    bool isRunning() const override;
    bool isConnected() const override;
    
    void setFrameCallback(FrameCallback callback) override;
    void setStatusCallback(StatusCallback callback) override;
    
    AdapterConfig getConfig() const override;
    std::string getProtocol() const override;
    
    int64_t getFrameCount() const override;
    double getFPS() const override;
    std::string getStatus() const override;

private:
    void playbackLoop();
    std::vector<uint8_t> matToRGB(const cv::Mat& frame);
    void updateFPS();

    AdapterConfig config_;
    FrameCallback frame_callback_;
    StatusCallback status_callback_;
    
    std::unique_ptr<cv::VideoCapture> capture_;
    std::thread playback_thread_;
    std::atomic<bool> running_;
    std::atomic<bool> connected_;
    std::atomic<int64_t> frame_count_;
    
    std::chrono::steady_clock::time_point start_time_;
    std::chrono::steady_clock::time_point last_fps_update_;
    double current_fps_;
    int64_t last_frame_count_;
    
    // File-specific properties
    double file_fps_;
    int total_frames_;
    bool loop_playback_;
}; 