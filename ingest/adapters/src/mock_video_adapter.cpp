#include "../include/mock_video_adapter.h"
#include <iostream>
#include <algorithm>

MockVideoAdapter::MockVideoAdapter() 
    : running_(false), connected_(false), frame_count_(0), current_fps_(0.0), last_frame_count_(0),
      gen_(rd_()) {
}

MockVideoAdapter::~MockVideoAdapter() {
    stop();
}

bool MockVideoAdapter::initialize(const AdapterConfig& config) {
    config_ = config;
    
    if (config_.width <= 0 || config_.height <= 0 || config_.fps <= 0) {
        std::cerr << "Invalid mock adapter configuration" << std::endl;
        return false;
    }
    
    std::cout << "Mock adapter initialized: " << config_.width << "x" << config_.height 
              << " @ " << config_.fps << "fps" << std::endl;
    
    return true;
}

bool MockVideoAdapter::start() {
    if (running_) {
        std::cout << "Mock adapter already running" << std::endl;
        return true;
    }
    
    running_ = true;
    connected_ = true;
    frame_count_ = 0;
    start_time_ = std::chrono::steady_clock::now();
    last_fps_update_ = start_time_;
    
    frame_thread_ = std::thread(&MockVideoAdapter::generateFrameLoop, this);
    
    if (status_callback_) {
        status_callback_(true, "Mock adapter started");
    }
    
    std::cout << "Mock adapter started" << std::endl;
    return true;
}

void MockVideoAdapter::stop() {
    if (!running_) {
        return;
    }
    
    running_ = false;
    connected_ = false;
    
    if (frame_thread_.joinable()) {
        frame_thread_.join();
    }
    
    if (status_callback_) {
        status_callback_(false, "Mock adapter stopped");
    }
    
    std::cout << "Mock adapter stopped" << std::endl;
}

bool MockVideoAdapter::isRunning() const {
    return running_;
}

bool MockVideoAdapter::isConnected() const {
    return connected_;
}

void MockVideoAdapter::setFrameCallback(FrameCallback callback) {
    frame_callback_ = callback;
}

void MockVideoAdapter::setStatusCallback(StatusCallback callback) {
    status_callback_ = callback;
}

VideoAdapter::AdapterConfig MockVideoAdapter::getConfig() const {
    return config_;
}

std::string MockVideoAdapter::getProtocol() const {
    return "mock";
}

int64_t MockVideoAdapter::getFrameCount() const {
    return frame_count_;
}

double MockVideoAdapter::getFPS() const {
    return current_fps_;
}

std::string MockVideoAdapter::getStatus() const {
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

void MockVideoAdapter::generateFrameLoop() {
    const auto target_frame_duration = std::chrono::microseconds(1000000 / config_.fps);
    int frame_number = 0;
    
    while (running_) {
        auto frame_start = std::chrono::steady_clock::now();
        
        // Generate mock frame
        auto frame_data = generateMockFrame(config_.width, config_.height, frame_number);
        auto timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        
        // Create video frame
        VideoFrame frame;
        frame.data = frame_data;
        frame.timestamp = timestamp;
        frame.frame_number = frame_number;
        frame.is_key_frame = (frame_number % 30 == 0); // Key frame every 30 frames
        frame.width = config_.width;
        frame.height = config_.height;
        frame.codec = config_.codec;
        frame.format = "RGB";
        
        // Send frame via callback
        if (frame_callback_) {
            frame_callback_(frame);
        }
        
        frame_count_++;
        frame_number++;
        
        // Update FPS calculation
        updateFPS();
        
        // Maintain target FPS
        auto frame_end = std::chrono::steady_clock::now();
        auto frame_duration = std::chrono::duration_cast<std::chrono::microseconds>(frame_end - frame_start);
        
        if (frame_duration < target_frame_duration) {
            std::this_thread::sleep_for(target_frame_duration - frame_duration);
        }
    }
}

std::vector<uint8_t> MockVideoAdapter::generateMockFrame(int width, int height, int frame_number) {
    std::vector<uint8_t> frame_data;
    frame_data.reserve(width * height * 3); // RGB data
    
    std::uniform_int_distribution<> dis(0, 255);
    
    // Generate pattern based on frame number
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            // Create animated pattern
            uint8_t r = (x + frame_number) % 256;
            uint8_t g = (y + frame_number) % 256;
            uint8_t b = (x + y + frame_number) % 256;
            
            // Add some noise
            r = std::min(255, std::max(0, r + dis(gen_) - 128));
            g = std::min(255, std::max(0, g + dis(gen_) - 128));
            b = std::min(255, std::max(0, b + dis(gen_) - 128));
            
            frame_data.push_back(r);
            frame_data.push_back(g);
            frame_data.push_back(b);
        }
    }
    
    return frame_data;
}

void MockVideoAdapter::updateFPS() {
    auto now = std::chrono::steady_clock::now();
    auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - last_fps_update_).count();
    
    if (elapsed >= 1) { // Update FPS every second
        int64_t frames_in_period = frame_count_ - last_frame_count_;
        current_fps_ = static_cast<double>(frames_in_period) / elapsed;
        
        last_frame_count_ = frame_count_;
        last_fps_update_ = now;
    }
} 