#include "../include/file_video_adapter.h"
#include <iostream>
#include <chrono>
#include <thread>
#include <filesystem>

FileVideoAdapter::FileVideoAdapter()
    : running_(false)
    , connected_(false)
    , frame_count_(0)
    , current_fps_(0.0)
    , last_frame_count_(0)
    , file_fps_(0.0)
    , total_frames_(0)
    , loop_playback_(true) {
}

FileVideoAdapter::~FileVideoAdapter() {
    stop();
}

bool FileVideoAdapter::initialize(const AdapterConfig& config) {
    config_ = config;
    
    // Validate file path
    if (config_.source_url.empty()) {
        std::cerr << "Empty file path provided" << std::endl;
        return false;
    }
    
    // Check if file exists
    if (!std::filesystem::exists(config_.source_url)) {
        std::cerr << "Video file does not exist: " << config_.source_url << std::endl;
        return false;
    }
    
    // Check if it's a regular file
    if (!std::filesystem::is_regular_file(config_.source_url)) {
        std::cerr << "Path is not a regular file: " << config_.source_url << std::endl;
        return false;
    }
    
    // Try to open the video file to validate it
    auto test_capture = std::make_unique<cv::VideoCapture>(config_.source_url);
    if (!test_capture->isOpened()) {
        std::cerr << "Failed to open video file: " << config_.source_url << std::endl;
        return false;
    }
    
    // Get video properties
    file_fps_ = test_capture->get(cv::CAP_PROP_FPS);
    total_frames_ = static_cast<int>(test_capture->get(cv::CAP_PROP_FRAME_COUNT));
    
    if (file_fps_ <= 0) {
        std::cerr << "Invalid FPS in video file: " << file_fps_ << std::endl;
        return false;
    }
    
    if (total_frames_ <= 0) {
        std::cerr << "Invalid frame count in video file: " << total_frames_ << std::endl;
        return false;
    }
    
    // Check loop playback setting from protocol-specific config
    auto loop_it = config_.protocol_specific.find("loop");
    if (loop_it != config_.protocol_specific.end()) {
        loop_playback_ = (loop_it->second == "true" || loop_it->second == "1");
    }
    
    std::cout << "File adapter initialized with: " << config_.source_url << std::endl;
    std::cout << "  FPS: " << file_fps_ << ", Frames: " << total_frames_ << std::endl;
    std::cout << "  Loop playback: " << (loop_playback_ ? "enabled" : "disabled") << std::endl;
    
    return true;
}

bool FileVideoAdapter::start() {
    if (running_.load()) {
        std::cout << "File adapter already running" << std::endl;
        return true;
    }
    
    // Create video capture
    capture_ = std::make_unique<cv::VideoCapture>(config_.source_url);
    if (!capture_->isOpened()) {
        std::cerr << "Failed to open video file for playback: " << config_.source_url << std::endl;
        return false;
    }
    
    running_.store(true);
    connected_.store(true);
    frame_count_.store(0);
    start_time_ = std::chrono::steady_clock::now();
    last_fps_update_ = start_time_;
    
    // Start playback thread
    playback_thread_ = std::thread(&FileVideoAdapter::playbackLoop, this);
    
    std::cout << "File adapter started" << std::endl;
    return true;
}

void FileVideoAdapter::stop() {
    if (!running_.load()) {
        return;
    }
    
    running_.store(false);
    connected_.store(false);
    
    if (playback_thread_.joinable()) {
        playback_thread_.join();
    }
    
    if (capture_) {
        capture_->release();
        capture_.reset();
    }
    
    std::cout << "File adapter stopped" << std::endl;
}

bool FileVideoAdapter::isRunning() const {
    return running_.load();
}

bool FileVideoAdapter::isConnected() const {
    return connected_.load();
}

void FileVideoAdapter::setFrameCallback(FrameCallback callback) {
    frame_callback_ = callback;
}

void FileVideoAdapter::setStatusCallback(StatusCallback callback) {
    status_callback_ = callback;
}

VideoAdapter::AdapterConfig FileVideoAdapter::getConfig() const {
    return config_;
}

std::string FileVideoAdapter::getProtocol() const {
    return "file";
}

int64_t FileVideoAdapter::getFrameCount() const {
    return frame_count_.load();
}

double FileVideoAdapter::getFPS() const {
    return current_fps_;
}

std::string FileVideoAdapter::getStatus() const {
    if (!running_.load()) {
        return "stopped";
    }
    if (!connected_.load()) {
        return "disconnected";
    }
    return "playing";
}

void FileVideoAdapter::playbackLoop() {
    if (!capture_ || !capture_->isOpened()) {
        std::cerr << "Video capture not initialized" << std::endl;
        return;
    }
    
    cv::Mat frame;
    int current_frame_pos = 0;
    auto frame_interval = std::chrono::microseconds(static_cast<long long>(1000000.0 / file_fps_));
    auto last_frame_time = std::chrono::steady_clock::now();
    
    if (status_callback_) {
        status_callback_(true, "Started video file playback");
    }
    
    while (running_.load()) {
        // Read frame
        if (!capture_->read(frame)) {
            if (current_frame_pos >= total_frames_) {
                // End of file reached
                if (loop_playback_) {
                    // Loop back to beginning
                    capture_->set(cv::CAP_PROP_POS_FRAMES, 0);
                    current_frame_pos = 0;
                    std::cout << "Looping video file" << std::endl;
                    continue;
                } else {
                    // Stop playback
                    std::cout << "End of video file reached" << std::endl;
                    break;
                }
            } else {
                // Error reading frame
                std::cerr << "Error reading frame at position " << current_frame_pos << std::endl;
                break;
            }
        }
        
        // Convert frame to RGB
        std::vector<uint8_t> rgb_data = matToRGB(frame);
        
        // Create VideoFrame
        VideoFrame video_frame;
        video_frame.data = std::move(rgb_data);
        video_frame.timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        video_frame.frame_number = frame_count_.load();
        video_frame.is_key_frame = (current_frame_pos % static_cast<int>(file_fps_) == 0); // Approximate key frames
        video_frame.width = config_.width;
        video_frame.height = config_.height;
        video_frame.codec = "unknown"; // OpenCV doesn't provide codec info easily
        video_frame.format = "RGB";
        
        // Call frame callback
        if (frame_callback_) {
            frame_callback_(video_frame);
        }
        
        frame_count_.fetch_add(1);
        current_frame_pos++;
        updateFPS();
        
        // Maintain playback timing
        auto now = std::chrono::steady_clock::now();
        auto elapsed = now - last_frame_time;
        if (elapsed < frame_interval) {
            std::this_thread::sleep_for(frame_interval - elapsed);
        }
        last_frame_time = std::chrono::steady_clock::now();
    }
    
    connected_.store(false);
    if (status_callback_) {
        status_callback_(false, "Video file playback ended");
    }
}

std::vector<uint8_t> FileVideoAdapter::matToRGB(const cv::Mat& frame) {
    if (frame.empty()) {
        return std::vector<uint8_t>();
    }
    
    cv::Mat rgb_frame;
    
    // Convert BGR to RGB if needed
    if (frame.channels() == 3) {
        cv::cvtColor(frame, rgb_frame, cv::COLOR_BGR2RGB);
    } else if (frame.channels() == 1) {
        cv::cvtColor(frame, rgb_frame, cv::COLOR_GRAY2RGB);
    } else {
        // Assume it's already RGB or handle other formats
        rgb_frame = frame.clone();
    }
    
    // Resize if needed
    if (rgb_frame.cols != config_.width || rgb_frame.rows != config_.height) {
        cv::Mat resized_frame;
        cv::resize(rgb_frame, resized_frame, cv::Size(config_.width, config_.height));
        rgb_frame = resized_frame;
    }
    
    // Convert to vector
    std::vector<uint8_t> rgb_data;
    rgb_data.reserve(config_.width * config_.height * 3);
    
    for (int y = 0; y < rgb_frame.rows; y++) {
        const uint8_t* row = rgb_frame.ptr<uint8_t>(y);
        rgb_data.insert(rgb_data.end(), row, row + rgb_frame.cols * 3);
    }
    
    return rgb_data;
}

void FileVideoAdapter::updateFPS() {
    auto now = std::chrono::steady_clock::now();
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_fps_update_).count();
    
    if (elapsed >= 1000) {  // Update FPS every second
        int64_t current_count = frame_count_.load();
        int64_t frame_diff = current_count - last_frame_count_;
        current_fps_ = (frame_diff * 1000.0) / elapsed;
        
        last_frame_count_ = current_count;
        last_fps_update_ = now;
    }
} 