#pragma once

#include "video_adapter.h"
#include <thread>
#include <random>
#include <chrono>

class MockVideoAdapter : public VideoAdapter {
public:
    MockVideoAdapter();
    ~MockVideoAdapter();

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
    void generateFrameLoop();
    std::vector<uint8_t> generateMockFrame(int width, int height, int frame_number);
    void updateFPS();

    AdapterConfig config_;
    FrameCallback frame_callback_;
    StatusCallback status_callback_;
    
    std::thread frame_thread_;
    std::atomic<bool> running_;
    std::atomic<bool> connected_;
    std::atomic<int64_t> frame_count_;
    
    std::chrono::steady_clock::time_point start_time_;
    std::chrono::steady_clock::time_point last_fps_update_;
    double current_fps_;
    int64_t last_frame_count_;
    
    std::random_device rd_;
    std::mt19937 gen_;
}; 