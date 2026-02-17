#include "../include/usb_video_adapter.h"
#include <iostream>
#include <algorithm>

USBVideoAdapter::USBVideoAdapter() 
    : running_(false), connected_(false), frame_count_(0), current_fps_(0.0), last_frame_count_(0) {
}

USBVideoAdapter::~USBVideoAdapter() {
    stop();
}

bool USBVideoAdapter::initialize(const AdapterConfig& config) {
    config_ = config;
    
    // Parse camera index from source_url
    int camera_index = 0;
    try {
        if (!config_.source_url.empty()) {
            camera_index = std::stoi(config_.source_url);
        }
    } catch (const std::exception& e) {
        std::cerr << "Invalid camera index in source_url: " << config_.source_url << std::endl;
        return false;
    }
    
    // Test camera connection
    capture_ = std::make_unique<cv::VideoCapture>(camera_index);
    if (!capture_->isOpened()) {
        std::cerr << "Failed to open USB camera at index " << camera_index << std::endl;
        return false;
    }
    
    // Set camera properties
    capture_->set(cv::CAP_PROP_FRAME_WIDTH, config_.width);
    capture_->set(cv::CAP_PROP_FRAME_HEIGHT, config_.height);
    capture_->set(cv::CAP_PROP_FPS, config_.fps);
    
    // Verify actual camera properties
    int actual_width = static_cast<int>(capture_->get(cv::CAP_PROP_FRAME_WIDTH));
    int actual_height = static_cast<int>(capture_->get(cv::CAP_PROP_FRAME_HEIGHT));
    double actual_fps = capture_->get(cv::CAP_PROP_FPS);
    
    std::cout << "USB camera initialized: " << actual_width << "x" << actual_height 
              << " @ " << actual_fps << "fps (index: " << camera_index << ")" << std::endl;
    
    return true;
}

bool USBVideoAdapter::start() {
    if (running_) {
        std::cout << "USB adapter already running" << std::endl;
        return true;
    }
    
    if (!capture_ || !capture_->isOpened()) {
        std::cerr << "USB camera not initialized" << std::endl;
        return false;
    }
    
    running_ = true;
    connected_ = true;
    frame_count_ = 0;
    start_time_ = std::chrono::steady_clock::now();
    last_fps_update_ = start_time_;
    
    capture_thread_ = std::thread(&USBVideoAdapter::captureLoop, this);
    
    if (status_callback_) {
        status_callback_(true, "USB camera started");
    }
    
    std::cout << "USB camera started" << std::endl;
    return true;
}

void USBVideoAdapter::stop() {
    if (!running_) {
        return;
    }
    
    running_ = false;
    connected_ = false;
    
    if (capture_thread_.joinable()) {
        capture_thread_.join();
    }
    
    if (capture_) {
        capture_->release();
    }
    
    if (status_callback_) {
        status_callback_(false, "USB camera stopped");
    }
    
    std::cout << "USB camera stopped" << std::endl;
}

bool USBVideoAdapter::isRunning() const {
    return running_;
}

bool USBVideoAdapter::isConnected() const {
    return connected_ && capture_ && capture_->isOpened();
}

void USBVideoAdapter::setFrameCallback(FrameCallback callback) {
    frame_callback_ = callback;
}

void USBVideoAdapter::setStatusCallback(StatusCallback callback) {
    status_callback_ = callback;
}

VideoAdapter::AdapterConfig USBVideoAdapter::getConfig() const {
    return config_;
}

std::string USBVideoAdapter::getProtocol() const {
    return "usb";
}

int64_t USBVideoAdapter::getFrameCount() const {
    return frame_count_;
}

double USBVideoAdapter::getFPS() const {
    return current_fps_;
}

std::string USBVideoAdapter::getStatus() const {
    if (!running_) {
        return "stopped";
    }
    
    std::string status = "running";
    if (connected_) {
        status += " (connected)";
    } else {
        status += " (disconnected)";
    }
    
    status += " - FPS: " + std::to_string(current_fps_);
    status += ", Frames: " + std::to_string(frame_count_);
    
    return status;
}

void USBVideoAdapter::captureLoop() {
    cv::Mat frame;
    int frame_number = 0;
    
    while (running_) {
        if (!capture_->read(frame)) {
            std::cerr << "Failed to read frame from USB camera" << std::endl;
            connected_ = false;
            if (status_callback_) {
                status_callback_(false, "USB camera disconnected");
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }
        
        if (frame.empty()) {
            continue;
        }
        
        connected_ = true;
        
        // Convert frame to RGB
        auto frame_data = matToRGB(frame);
        auto timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        
        // Create video frame
        VideoFrame video_frame;
        video_frame.data = frame_data;
        video_frame.timestamp = timestamp;
        video_frame.frame_number = frame_number;
        video_frame.is_key_frame = (frame_number % 30 == 0); // Key frame every 30 frames
        video_frame.width = frame.cols;
        video_frame.height = frame.rows;
        video_frame.codec = config_.codec;
        video_frame.format = "RGB";
        
        // Send frame via callback
        if (frame_callback_) {
            frame_callback_(video_frame);
        }
        
        frame_count_++;
        frame_number++;
        
        // Update FPS calculation
        updateFPS();
    }
}

std::vector<uint8_t> USBVideoAdapter::matToRGB(const cv::Mat& frame) {
    cv::Mat rgb_frame;
    
    // Convert BGR to RGB
    cv::cvtColor(frame, rgb_frame, cv::COLOR_BGR2RGB);
    
    // Convert to vector
    std::vector<uint8_t> frame_data;
    if (rgb_frame.isContinuous()) {
        frame_data.assign(rgb_frame.data, rgb_frame.data + rgb_frame.total() * rgb_frame.channels());
    } else {
        for (int i = 0; i < rgb_frame.rows; ++i) {
            frame_data.insert(frame_data.end(), 
                            rgb_frame.ptr<uint8_t>(i), 
                            rgb_frame.ptr<uint8_t>(i) + rgb_frame.cols * rgb_frame.channels());
        }
    }
    
    return frame_data;
}

void USBVideoAdapter::updateFPS() {
    auto now = std::chrono::steady_clock::now();
    auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - last_fps_update_).count();
    
    if (elapsed >= 1) { // Update FPS every second
        int64_t frames_in_period = frame_count_ - last_frame_count_;
        current_fps_ = static_cast<double>(frames_in_period) / elapsed;
        
        last_frame_count_ = frame_count_;
        last_fps_update_ = now;
    }
} 