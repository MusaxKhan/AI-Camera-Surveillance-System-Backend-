#pragma once

#include "video_adapter.h"
#include <thread>
#include <atomic>
#include <string>

// Forward declaration for FFmpeg structures
extern "C" {
    struct AVFormatContext;
    struct AVCodecContext;
    struct AVFrame;
    struct AVPacket;
    struct SwsContext;
}

class RTSPVideoAdapter : public VideoAdapter {
public:
    RTSPVideoAdapter();
    ~RTSPVideoAdapter();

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
    void receiveLoop();
    bool setupFFmpeg();
    void cleanupFFmpeg();
    std::vector<uint8_t> frameToRGB(const AVFrame* frame);
    void updateFPS();

    AdapterConfig config_;
    FrameCallback frame_callback_;
    StatusCallback status_callback_;
    
    std::thread receive_thread_;
    std::atomic<bool> running_;
    std::atomic<bool> connected_;
    std::atomic<int64_t> frame_count_;
    
    std::chrono::steady_clock::time_point start_time_;
    std::chrono::steady_clock::time_point last_fps_update_;
    double current_fps_;
    int64_t last_frame_count_;
    
    // FFmpeg structures
    AVFormatContext* format_ctx_;
    AVCodecContext* codec_ctx_;
    AVFrame* frame_;
    AVPacket* packet_;
    struct SwsContext* sws_ctx_;
    int video_stream_index_;
    bool ffmpeg_initialized_;
}; 