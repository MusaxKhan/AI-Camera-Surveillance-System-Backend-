#include "video_encoder.h"
#include <iostream>
#include <filesystem>

VideoEncoder::VideoEncoder() 
    : width_(0), height_(0), fps_(25.0), bitrate_(4000000), 
      codec_("H264"), frame_count_(0), initialized_(false), quality_(80) {
}

VideoEncoder::~VideoEncoder() {
    if (initialized_) {
        finalize();
    }
}

bool VideoEncoder::initialize(const std::string& output_path, 
                             int width, int height, 
                             double fps,
                             int bitrate,
                             const std::string& codec) {
    // Store parameters
    output_path_ = output_path;
    width_ = width;
    height_ = height;
    fps_ = fps;
    bitrate_ = bitrate;
    codec_ = codec;
    frame_count_ = 0;
    
    // Create output directory if it doesn't exist
    std::filesystem::path path(output_path);
    std::filesystem::create_directories(path.parent_path());
    
    // Try the requested codec first
    int opencv_codec = getCodecFromString(codec);
    if (opencv_codec == -1) {
        std::cerr << "Unsupported codec: " << codec << std::endl;
        return false;
    }
    
    // Initialize video writer
    cv::Size frame_size(width, height);
    video_writer_.open(output_path, opencv_codec, fps, frame_size, true);
    //std::cout<<codec<<std::endl;
    //std::cout<<cv::getBuildInformation()<<std::endl;
    // If the requested codec fails, try MJPG as fallback
    std::cout<<output_path<<std::endl;

    if (!video_writer_.isOpened()) 
    {
        std::cout << "Failed to open video writer with " << codec << " codec, trying MJPG fallback..." << std::endl;
        
        // Try MJPG codec
        output_path_ = path.parent_path().string() + "\\" + path.stem().string() + ".avi";
        int mjpg_codec = cv::VideoWriter::fourcc('M', 'J', 'P', 'G');
        video_writer_.open(output_path_, mjpg_codec, fps, frame_size, true);
        
        if (!video_writer_.isOpened()) {
            std::cout<<output_path_<<std::endl;        
            std::cerr << "Failed to open video writer with MJPG fallback for: " << output_path_ << std::endl;
            return false;
        }
        
        codec_ = "MJPG";  // Update to reflect actual codec used
        std::cout << "Using MJPG fallback codec" << std::endl;
    }
    
    initialized_ = true;
    std::cout << "Video encoder initialized: " << width << "x" << height 
              << " @ " << fps << "fps, codec: " << codec_ << std::endl;
    
    return true;
}

bool VideoEncoder::addFrame(const std::vector<uint8_t>& frame_data, int width, int height) {
    if (!initialized_) {
        std::cerr << "Video encoder not initialized" << std::endl;
        return false;
    }
    
    // Convert frame data to OpenCV Mat
    cv::Mat frame = frameDataToMat(frame_data, width, height);
    if (frame.empty()) {
        std::cerr << "Failed to convert frame data to Mat" << std::endl;
        return false;
    }
    
    return addFrame(frame);
}

bool VideoEncoder::addFrame(const cv::Mat& frame) {
    if (!initialized_) {
        std::cerr << "Video encoder not initialized" << std::endl;
        return false;
    }
    
    if (frame.empty()) {
        std::cerr << "Empty frame provided" << std::endl;
        return false;
    }
    
    // Check frame dimensions
    if (frame.cols != width_ || frame.rows != height_) {
        std::cerr << "Frame dimensions mismatch. Expected: " << width_ << "x" << height_ 
                  << ", Got: " << frame.cols << "x" << frame.rows << std::endl;
        return false;
    }
    
    // Write frame
    video_writer_ << frame;
    frame_count_++;
    
    return true;
}

bool VideoEncoder::finalize() {
    if (!initialized_) {
        return false;
    }
    
    video_writer_.release();
    initialized_ = false;
    
    std::cout << "Video encoder finalized. Total frames: " << frame_count_ 
              << ", Duration: " << getDuration() << "s" << std::endl;
    
    return true;
}

bool VideoEncoder::isInitialized() const {
    return initialized_;
}

int VideoEncoder::getFrameCount() const {
    return frame_count_;
}

double VideoEncoder::getDuration() const {
    if (fps_ <= 0) return 0.0;
    return static_cast<double>(frame_count_) / fps_;
}

std::string VideoEncoder::getOutputPath() const {
    return output_path_;
}

void VideoEncoder::setQuality(int quality) {
    quality_ = std::max(0, std::min(100, quality));
}

void VideoEncoder::setBitrate(int bitrate) {
    bitrate_ = bitrate;
}

void VideoEncoder::setFPS(double fps) {
    fps_ = fps;
}

cv::Mat VideoEncoder::frameDataToMat(const std::vector<uint8_t>& frame_data, int width, int height) {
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

int VideoEncoder::getCodecFromString(const std::string& codec) {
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
        std::cerr << "Unsupported codec: " << codec << std::endl;
        return -1;
    }
} 