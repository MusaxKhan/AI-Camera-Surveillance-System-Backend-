#include "frame_recorder.h"
#include <iostream>
#include <algorithm>
#include <filesystem>
#include <iomanip>
#include <sstream>
#include <opencv2/opencv.hpp>   // core OpenCV stuff (Mat, imdecode, imwrite, etc.)

namespace RecordingConfig {

FrameRecorder::FrameRecorder() 
    : recording_(false), width_(640), height_(480), fps_(25), format_("raw"),
      total_frames_(0), total_bytes_(0) {
}

FrameRecorder::~FrameRecorder() {
    stopRecording();
}

bool FrameRecorder::initialize(const std::string& output_path, 
                              int width, int height, int fps, 
                              const std::string& format) {
    output_path_ = output_path;
    width_ = width;
    height_ = height;
    fps_ = fps;
    format_ = format;
    
    // Create output directory if it doesn't exist
    std::filesystem::path path(output_path);
    if (!path.parent_path().empty()) {
        std::filesystem::create_directories(path.parent_path());
    }
    
    std::cout << "Frame recorder initialized: " << width_ << "x" << height_ 
              << " @ " << fps_ << "fps, format: " << format_ << std::endl;
    return true;
}

bool FrameRecorder::startRecording() {
    if (recording_) {
        std::cout << "Recording already in progress" << std::endl;
        return true;
    }
    
    if (!initializeVideoEncoder()) {
        std::cerr << "Failed to initialize video encoder" << std::endl;
        return false;
    }
    
    recording_ = true;
    total_frames_ = 0;
    total_bytes_ = 0;
    start_time_ = std::chrono::steady_clock::now();
    
    // Start recording thread
    recording_thread_ = std::thread(&FrameRecorder::recordingLoop, this);
    
    std::cout << "Started frame recording to: " << output_path_ << std::endl;
    return true;
}

bool FrameRecorder::stopRecording() {
    if (!recording_) {
        return true;
    }
    
    recording_ = false;
    frame_cv_.notify_all();
    
    if (recording_thread_.joinable()) {
        recording_thread_.join();
    }
    
    finalizeVideoEncoder();

    //std::this_thread::sleep_for(std::chrono::milliseconds(50));
    
    std::cout << "Stopped frame recording. Total frames: " << total_frames_ << std::endl;
    return true;
}

// bool FrameRecorder::stopRecording() {
//     if (!recording_) return true;

//     recording_ = false;
//     frame_cv_.notify_all();

//     if (recording_thread_.joinable()) {
//         recording_thread_.join();
//         std::cout << "[DEBUG] Recording thread joined" << std::endl;
//     }

//     finalizeVideoEncoder();
//     std::this_thread::sleep_for(std::chrono::milliseconds(100));  // ensure OS releases handle
//     std::cout << "[DEBUG] finalizeVideoEncoder complete, ready to copy file" << std::endl;

//     std::cout << "Stopped frame recording. Total frames: " << total_frames_ << std::endl;
//     return true;
// }


bool FrameRecorder::addFrame(const VideoFrame& frame) {
    if (!recording_) {
        return false;
    }
    
    std::lock_guard<std::mutex> lock(frame_mutex_);
    frame_queue_.push(frame);
    frame_cv_.notify_one();
    
    return true;
}

void FrameRecorder::recordingLoop() {
    while (recording_) {
        VideoFrame frame;
        bool got_frame = false;
        
        {
            std::unique_lock<std::mutex> lock(frame_mutex_);
            if (frame_cv_.wait_for(lock, std::chrono::milliseconds(100), 
                                 [this] { return !frame_queue_.empty() || !recording_; })) {
                if (!frame_queue_.empty()) {
                    frame = frame_queue_.front();
                    frame_queue_.pop();
                    got_frame = true;
                }
            }
        }
        
        if (got_frame) {
            writeFrame(frame);
        }
    }
}

// bool FrameRecorder::writeFrame(const VideoFrame& frame) {
//     if (!video_encoder_ || !video_encoder_->isInitialized()) {
//         return false;
//     }
    
//     // Convert frame to target format if needed
//     std::vector<uint8_t> frame_data = frame.data;
    
//     // Resize frame if dimensions don't match
//     if (frame.width != width_ || frame.height != height_) {
//         frame_data = resizeFrame(frame.data, frame.width, frame.height, width_, height_);
//     }
    
//     // Add frame to video encoder
//     bool success = video_encoder_->addFrame(frame_data, width_, height_);
    
//     if (success) {
//         updateStats(frame_data.size());
//     }
    
//     return success;
// }

bool FrameRecorder::writeFrame(const VideoFrame& frame) {
    if (!video_encoder_ || !video_encoder_->isInitialized()) {
        return false;
    }

    // 🔹 Decode JPEG to raw BGR image
    cv::Mat img = cv::imdecode(frame.data, cv::IMREAD_COLOR);
    if (img.empty()) {
        std::cerr << "[FrameRecorder] Failed to decode JPEG frame for camera: "
                  << frame.camera_id << std::endl;
        return false;
    }

    // 🔹 Resize if needed
    if (img.cols != width_ || img.rows != height_) {
        cv::resize(img, img, cv::Size(width_, height_));
    }

    // 🔹 Pass raw frame to encoder
    bool success = video_encoder_->addFrame(img);

    if (success) {
        updateStats(frame.data.size());
    }

    return success;
}


void FrameRecorder::updateStats(int64_t frame_size) {
    std::lock_guard<std::mutex> lock(stats_mutex_);
    total_frames_++;
    total_bytes_ += frame_size;
}

FrameRecorder::RecordingStats FrameRecorder::getStats() const {
    std::lock_guard<std::mutex> lock(stats_mutex_);
    
    RecordingStats stats;
    stats.total_frames = total_frames_;
    stats.total_bytes = total_bytes_;
    stats.output_path = output_path_;
    
    if (start_time_.time_since_epoch().count() > 0) {
        auto now = std::chrono::steady_clock::now();
        stats.duration = std::chrono::duration_cast<std::chrono::seconds>(now - start_time_);
        if (stats.duration.count() > 0) {
            stats.average_fps = static_cast<double>(total_frames_) / stats.duration.count();
        } else {
            stats.average_fps = 0.0;
        }
    } else {
        stats.duration = std::chrono::seconds(0);
        stats.average_fps = 0.0;
    }
    
    return stats;
}

bool FrameRecorder::initializeVideoEncoder() {
    // Create video encoder
    video_encoder_ = std::make_unique<VideoEncoder>();
    
    // Determine codec based on format
    std::string codec = "H264";
    if (format_ == "mjpg") {
        codec = "MJPG";
    } else if (format_ == "xvid") {
        codec = "XVID";
    }
    
    // Fix file extension for MJPG
    std::string output_path = output_path_;
    if (format_ == "mjpg") {
        // Change extension to .avi for MJPG
        std::filesystem::path path(output_path_);
        output_path = path.parent_path().string() + "/" + path.stem().string() + ".avi";
        // Update the stored output path to match the actual file
        output_path_ = output_path;
    }
    
    // Calculate bitrate based on quality (4-8 Mbps for HD)
    int bitrate = 4000000;  // 4 Mbps default
    if (width_ * height_ > 1920 * 1080) {
        bitrate = 8000000;  // 8 Mbps for 4K
    }
    
    // Initialize video encoder
    bool success = video_encoder_->initialize(output_path, width_, height_, fps_, bitrate, codec);
    
    if (success) {
        std::cout << "Video encoder initialized with " << codec << " codec" << std::endl;
    } else {
        std::cerr << "Failed to initialize video encoder" << std::endl;
    }
    
    return success;
}

void FrameRecorder::finalizeVideoEncoder() {
    if (video_encoder_ && video_encoder_->isInitialized()) {
        video_encoder_->finalize();  // make sure this blocks until all I/O is complete
        video_encoder_.reset();       // destroy encoder object
        //std::cout << "[DEBUG] Video encoder fully finalized and reset" << std::endl;
    }
}


std::vector<uint8_t> FrameRecorder::convertToRGB24(const std::vector<uint8_t>& input_data, 
                                                   int input_width, int input_height) {
    // Simple conversion - assumes input is already RGB24
    // In a real implementation, you'd handle different input formats
    return input_data;
}

std::vector<uint8_t> FrameRecorder::resizeFrame(const std::vector<uint8_t>& input_data,
                                                int input_width, int input_height,
                                                int target_width, int target_height) {
    if (input_width == target_width && input_height == target_height) {
        return input_data;
    }
    
    // Simple nearest-neighbor resize for RGB24 data
    std::vector<uint8_t> output_data(target_width * target_height * 3);
    
    for (int y = 0; y < target_height; y++) {
        for (int x = 0; x < target_width; x++) {
            // Map target coordinates to source coordinates
            int src_x = (x * input_width) / target_width;
            int src_y = (y * input_height) / target_height;
            
            // Clamp to source bounds
            src_x = std::min(src_x, input_width - 1);
            src_y = std::min(src_y, input_height - 1);
            
            // Copy RGB values
            int src_idx = (src_y * input_width + src_x) * 3;
            int dst_idx = (y * target_width + x) * 3;
            
            output_data[dst_idx] = input_data[src_idx];     // R
            output_data[dst_idx + 1] = input_data[src_idx + 1]; // G
            output_data[dst_idx + 2] = input_data[src_idx + 2]; // B
        }
    }
    
    return output_data;
}

} // namespace RecordingConfig 