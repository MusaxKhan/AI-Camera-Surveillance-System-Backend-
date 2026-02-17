#include "video_capturer.h"
#include <iostream>
#include <chrono>

VideoCapturer::VideoCapturer() 
    : running_(false), frame_count_(0) {
}

VideoCapturer::~VideoCapturer() {
    stop();
}

bool VideoCapturer::initialize(const CaptureConfig& config) {
    config_ = config;
    return openInput();
}

bool VideoCapturer::openInput() {
    capture_ = std::make_unique<cv::VideoCapture>();
    
    // Try to open as camera index first
    if (config_.input_source == "0" || 
        (config_.input_source.length() == 1 && isdigit(config_.input_source[0]))) {
        int camera_index = std::stoi(config_.input_source);
        if (!capture_->open(camera_index)) {
            std::cerr << "Failed to open camera " << camera_index << std::endl;
            return false;
        }
    } else {
        // Try to open as file path
        if (!capture_->open(config_.input_source)) {
            std::cerr << "Failed to open video file: " << config_.input_source << std::endl;
            return false;
        }
    }

    // Set capture properties
    capture_->set(cv::CAP_PROP_FRAME_WIDTH, config_.width);
    capture_->set(cv::CAP_PROP_FRAME_HEIGHT, config_.height);
    capture_->set(cv::CAP_PROP_FPS, config_.fps);
    capture_->set(cv::CAP_PROP_BUFFERSIZE, 1);

    if (!capture_->isOpened()) {
        std::cerr << "Failed to open video input" << std::endl;
        return false;
    }

    std::cout << "Video input opened successfully" << std::endl;
    std::cout << "Resolution: " << capture_->get(cv::CAP_PROP_FRAME_WIDTH) 
              << "x" << capture_->get(cv::CAP_PROP_FRAME_HEIGHT) << std::endl;
    std::cout << "FPS: " << capture_->get(cv::CAP_PROP_FPS) << std::endl;

    return true;
}

void VideoCapturer::start() {
    if (running_) {
        std::cout << "Video capturer is already running" << std::endl;
        return;
    }

    if (!capture_ || !capture_->isOpened()) {
        std::cerr << "Video input not initialized" << std::endl;
        return;
    }

    running_ = true;
    start_time_ = std::chrono::steady_clock::now();
    frame_count_ = 0;
    
    capture_thread_ = std::thread(&VideoCapturer::captureLoop, this);
    std::cout << "Video capturer started" << std::endl;
}

void VideoCapturer::stop() {
    if (!running_) {
        return;
    }

    running_ = false;
    
    if (capture_thread_.joinable()) {
        capture_thread_.join();
    }

    if (capture_) {
        capture_->release();
    }

    std::cout << "Video capturer stopped" << std::endl;
}

bool VideoCapturer::isRunning() const {
    return running_;
}

void VideoCapturer::setFrameCallback(FrameCallback callback) {
    frame_callback_ = callback;
}

VideoCapturer::CaptureConfig VideoCapturer::getConfig() const {
    return config_;
}

void VideoCapturer::captureLoop() {
    cv::Mat frame;
    auto frame_interval = std::chrono::microseconds(1000000 / config_.fps);
    auto last_frame_time = std::chrono::steady_clock::now();

    while (running_) {
        auto current_time = std::chrono::steady_clock::now();
        
        // Frame rate limiting
        if (current_time - last_frame_time < frame_interval) {
            std::this_thread::sleep_for(std::chrono::microseconds(1000));
            continue;
        }

        if (capture_->read(frame)) {
            if (!frame.empty()) {
                processFrame(frame);
                last_frame_time = current_time;
            }
        } else {
            // End of video file or camera disconnected
            if (config_.input_source != "0" && !isdigit(config_.input_source[0])) {
                std::cout << "End of video file reached" << std::endl;
                break;
            }
        }
    }
}

void VideoCapturer::processFrame(const cv::Mat& frame) {
    frame_count_++;
    
    if (frame_callback_) {
        auto timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start_time_).count();
        frame_callback_(frame, timestamp);
    }
} 