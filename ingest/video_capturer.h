#pragma once

#include <opencv2/opencv.hpp>
#include <string>
#include <memory>
#include <functional>
#include <thread>
#include <atomic>

class VideoCapturer {
public:
    struct CaptureConfig {
        int width = 1920;
        int height = 1080;
        int fps = 30;
        std::string input_source = "0"; // 0 for webcam, or file path
        std::string codec = "h264";
        int bitrate = 2000000; // 2Mbps
    };

    using FrameCallback = std::function<void(const cv::Mat&, int64_t)>;

    VideoCapturer();
    ~VideoCapturer();

    bool initialize(const CaptureConfig& config);
    void start();
    void stop();
    bool isRunning() const;
    
    void setFrameCallback(FrameCallback callback);
    CaptureConfig getConfig() const;

private:
    void captureLoop();
    bool openInput();
    void processFrame(const cv::Mat& frame);

    CaptureConfig config_;
    std::unique_ptr<cv::VideoCapture> capture_;
    std::thread capture_thread_;
    std::atomic<bool> running_;
    FrameCallback frame_callback_;
    int64_t frame_count_;
    std::chrono::steady_clock::time_point start_time_;
}; 