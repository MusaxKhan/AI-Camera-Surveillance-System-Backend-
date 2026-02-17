#include "async_video_encoder.h"
#include <iostream>
#include <algorithm>
#include <filesystem>
#include <chrono>
#include <iomanip>

AsyncVideoEncoder::AsyncVideoEncoder() {
}

AsyncVideoEncoder::~AsyncVideoEncoder() {
    stop();
    finalize();
}

bool AsyncVideoEncoder::initialize(const EncoderConfig& config) {
    std::lock_guard<std::mutex> lock(config_mutex_);
    
    config_ = config;
    
    // Create output directory if it doesn't exist
    std::filesystem::path path(config_.output_path);
    if (!path.parent_path().empty()) {
        std::filesystem::create_directories(path.parent_path());
    }
    
    // Initialize video writer
    if (!initializeVideoWriter()) {
        std::cerr << "Failed to initialize video writer" << std::endl;
        return false;
    }
    
    initialized_.store(true);
    
    std::cout << "AsyncVideoEncoder initialized: " << config_.width << "x" << config_.height 
              << " @ " << config_.fps << "fps, codec: " << config_.codec 
              << ", queue size: " << config_.max_queue_size << std::endl;
    
    return true;
}

bool AsyncVideoEncoder::start() {
    if (!initialized_.load()) {
        std::cerr << "AsyncVideoEncoder not initialized" << std::endl;
        return false;
    }
    
    if (running_.load()) {
        std::cout << "AsyncVideoEncoder already running" << std::endl;
        return true;
    }
    
    running_.store(true);
    encoding_thread_ = std::thread(&AsyncVideoEncoder::encodingLoop, this);
    
    std::cout << "AsyncVideoEncoder started" << std::endl;
    return true;
}

bool AsyncVideoEncoder::stop() {
    if (!running_.load()) {
        return true;
    }
    
    running_.store(false);
    queue_cv_.notify_all();
    
    if (encoding_thread_.joinable()) {
        encoding_thread_.join();
    }
    
    std::cout << "AsyncVideoEncoder stopped" << std::endl;
    return true;
}

bool AsyncVideoEncoder::isInitialized() const {
    return initialized_.load();
}

bool AsyncVideoEncoder::isRunning() const {
    return running_.load();
}

bool AsyncVideoEncoder::addFrame(const cv::Mat& frame) {
    if (!running_.load()) {
        return false;
    }
    
    if (frame.empty()) {
        std::cerr << "Empty frame provided to AsyncVideoEncoder" << std::endl;
        return false;
    }
    
    std::lock_guard<std::mutex> lock(queue_mutex_);
    
    // Check if queue is full
    if (frame_queue_.size() >= config_.max_queue_size) {
        stats_.frames_dropped.fetch_add(1);
        std::cerr << "Frame queue full, dropping frame" << std::endl;
        return false;
    }
    
    // Add frame to queue
    QueuedFrame queued_frame;
    queued_frame.frame = frame.clone(); // Clone to avoid data race
    queued_frame.timestamp = std::chrono::steady_clock::now();
    queued_frame.sequence_number = sequence_counter_.fetch_add(1);
    
    frame_queue_.push(std::move(queued_frame));
    stats_.frames_queued.fetch_add(1);
    
    // Notify encoding thread
    queue_cv_.notify_one();
    
    // Update queue statistics
    updateQueueStats();
    
    return true;
}

bool AsyncVideoEncoder::addFrame(const std::vector<uint8_t>& frame_data, int width, int height) {
    cv::Mat frame = frameDataToMat(frame_data, width, height);
    if (frame.empty()) {
        return false;
    }
    
    return addFrame(frame);
}

bool AsyncVideoEncoder::finalize() {
    if (!initialized_.load()) {
        return false;
    }
    
    // Stop encoding thread
    stop();
    
    // Flush remaining frames
    std::vector<QueuedFrame> remaining_frames;
    {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        while (!frame_queue_.empty()) {
            remaining_frames.push_back(std::move(frame_queue_.front()));
            frame_queue_.pop();
        }
    }
    
    // Process remaining frames
    if (!remaining_frames.empty()) {
        processFrameBatch(remaining_frames);
    }
    
    // Cleanup video writer
    cleanupVideoWriter();
    
    initialized_.store(false);
    
    const auto& stats = getStats();
    std::cout << "AsyncVideoEncoder finalized. Total frames encoded: " << stats.frames_encoded.load() 
              << ", dropped: " << stats.frames_dropped.load() << std::endl;
    
    return true;
}

const AsyncVideoEncoder::EncoderStats& AsyncVideoEncoder::getStats() const {
    return stats_;
}

void AsyncVideoEncoder::resetStats() {
    stats_.frames_queued.store(0);
    stats_.frames_encoded.store(0);
    stats_.frames_dropped.store(0);
    stats_.avg_encoding_time_ms.store(0.0);
    stats_.queue_utilization.store(0.0);
    stats_.is_encoding.store(false);
}

void AsyncVideoEncoder::setConfig(const EncoderConfig& config) {
    std::lock_guard<std::mutex> lock(config_mutex_);
    config_ = config;
}

AsyncVideoEncoder::EncoderConfig AsyncVideoEncoder::getConfig() const {
    std::lock_guard<std::mutex> lock(config_mutex_);
    return config_;
}

void AsyncVideoEncoder::setFrameEncodedCallback(FrameEncodedCallback callback) {
    frame_encoded_callback_ = callback;
}

void AsyncVideoEncoder::encodingLoop() {
    std::vector<QueuedFrame> batch;
    batch.reserve(config_.batch_size);
    
    while (running_.load()) {
        // Collect frames for batch processing
        batch.clear();
        
        {
            std::unique_lock<std::mutex> lock(queue_mutex_);
            
            // Wait for frames or timeout
            if (queue_cv_.wait_for(lock, std::chrono::milliseconds(100), 
                                 [this] { return !frame_queue_.empty() || !running_.load(); })) {
                
                // Collect frames for batch
                size_t frames_to_collect = config_.enable_batch_encoding ? 
                    std::min(config_.batch_size, frame_queue_.size()) : 1;
                
                for (size_t i = 0; i < frames_to_collect && !frame_queue_.empty(); ++i) {
                    batch.push_back(std::move(frame_queue_.front()));
                    frame_queue_.pop();
                }
            }
        }
        
        // Process batch if we have frames
        if (!batch.empty()) {
            stats_.is_encoding.store(true);
            
            auto start_time = std::chrono::high_resolution_clock::now();
            bool success = processFrameBatch(batch);
            auto end_time = std::chrono::high_resolution_clock::now();
            
            auto encoding_time = std::chrono::duration_cast<std::chrono::microseconds>(end_time - start_time);
            updateEncodingStats(encoding_time.count() / 1000.0);
            
            if (success) {
                stats_.frames_encoded.fetch_add(batch.size());
                
                // Call callback if set
                if (frame_encoded_callback_) {
                    frame_encoded_callback_(config_.output_path, stats_.frames_encoded.load());
                }
            }
            
            stats_.is_encoding.store(false);
        }
        
        // Update queue statistics
        updateQueueStats();
    }
}

bool AsyncVideoEncoder::processFrameBatch(const std::vector<QueuedFrame>& batch) {
    std::lock_guard<std::mutex> lock(writer_mutex_);
    
    if (!video_writer_ || !video_writer_->isOpened()) {
        std::cerr << "Video writer not available for batch processing" << std::endl;
        return false;
    }
    
    for (const auto& queued_frame : batch) {
        // Check frame dimensions
        if (queued_frame.frame.cols != config_.width || queued_frame.frame.rows != config_.height) {
            std::cerr << "Frame dimensions mismatch in batch. Expected: " << config_.width << "x" << config_.height 
                      << ", Got: " << queued_frame.frame.cols << "x" << queued_frame.frame.rows << std::endl;
            continue;
        }
        
        // Write frame
        *video_writer_ << queued_frame.frame;
    }
    
    return true;
}

bool AsyncVideoEncoder::initializeVideoWriter() {
    std::lock_guard<std::mutex> lock(writer_mutex_);
    
    cv::Size frame_size(config_.width, config_.height);
    int codec = getCodecFromString(config_.codec);
    
    // Try to open with requested codec first
    video_writer_ = std::make_unique<cv::VideoWriter>(
        config_.output_path, codec, config_.fps, frame_size, true
    );
    
    if (!video_writer_->isOpened()) {
        std::cerr << "Failed to open video writer with codec " << config_.codec 
                  << ", falling back to MJPG" << std::endl;
        
        // Fallback to MJPG
        int mjpg_codec = cv::VideoWriter::fourcc('M', 'J', 'P', 'G');
        video_writer_ = std::make_unique<cv::VideoWriter>(
            config_.output_path, mjpg_codec, config_.fps, frame_size, true
        );
        
        if (!video_writer_->isOpened()) {
            std::cerr << "Failed to open video writer with MJPG fallback" << std::endl;
            return false;
        }
    }
    
    std::cout << "Video writer initialized successfully" << std::endl;
    return true;
}

void AsyncVideoEncoder::cleanupVideoWriter() {
    std::lock_guard<std::mutex> lock(writer_mutex_);
    
    if (video_writer_) {
        video_writer_->release();
        video_writer_.reset();
    }
}

cv::Mat AsyncVideoEncoder::frameDataToMat(const std::vector<uint8_t>& frame_data, int width, int height) {
    if (frame_data.size() != width * height * 3) {
        std::cerr << "Frame data size mismatch. Expected: " << width * height * 3 
                  << ", Got: " << frame_data.size() << std::endl;
        return cv::Mat();
    }
    
    // Create Mat from frame data (assuming RGB format)
    cv::Mat frame(height, width, CV_8UC3);
    std::memcpy(frame.data, frame_data.data(), frame_data.size());
    
    // Convert RGB to BGR (OpenCV uses BGR)
    cv::cvtColor(frame, frame, cv::COLOR_RGB2BGR);
    
    return frame;
}

int AsyncVideoEncoder::getCodecFromString(const std::string& codec) {
    if (codec == "H264" || codec == "h264" || codec == "avc1") {
        return cv::VideoWriter::fourcc('H', '2', '6', '4');
    }
    else if (codec == "MP4V" || codec == "mp4v") {
        return cv::VideoWriter::fourcc('M', 'P', '4', 'V');
    }
    else if (codec == "XVID" || codec == "xvid") {
        return cv::VideoWriter::fourcc('X', 'V', 'I', 'D');
    }
    else if (codec == "MJPG" || codec == "mjpg") {
        return cv::VideoWriter::fourcc('M', 'J', 'P', 'G');
    }
    else {
        std::cerr << "Unknown codec: " << codec << ", using MJPG" << std::endl;
        return cv::VideoWriter::fourcc('M', 'J', 'P', 'G');
    }
}

void AsyncVideoEncoder::updateEncodingStats(double encoding_time_ms) {
    double current_avg = stats_.avg_encoding_time_ms.load();
    double new_avg = (current_avg * 0.9) + (encoding_time_ms * 0.1);
    stats_.avg_encoding_time_ms.store(new_avg);
}

void AsyncVideoEncoder::updateQueueStats() {
    std::lock_guard<std::mutex> lock(queue_mutex_);
    double utilization = static_cast<double>(frame_queue_.size()) / config_.max_queue_size;
    stats_.queue_utilization.store(utilization);
} 