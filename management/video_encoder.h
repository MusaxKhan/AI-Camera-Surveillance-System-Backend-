#pragma once

#include <string>
#include <vector>
#include <memory>
#include <opencv2/opencv.hpp>
#include <opencv2/videoio.hpp>

class VideoEncoder {
public:
    VideoEncoder();
    ~VideoEncoder();
    
    // Initialize the encoder
    bool initialize(const std::string& output_path, 
                   int width, int height, 
                   double fps = 25.0,
                   int bitrate = 4000000,  // 4 Mbps
                   const std::string& codec = "H264");
    
    // Add a frame to the video
    bool addFrame(const std::vector<uint8_t>& frame_data, int width, int height);
    
    // Add a frame from OpenCV Mat
    bool addFrame(const cv::Mat& frame);
    
    // Finalize the video file
    bool finalize();
    
    // Check if encoder is initialized
    bool isInitialized() const;
    
    // Get current frame count
    int getFrameCount() const;
    
    // Get current video duration in seconds
    double getDuration() const;
    
    // Get output file path
    std::string getOutputPath() const;
    
    // Set video quality (0-100)
    void setQuality(int quality);
    
    // Set bitrate
    void setBitrate(int bitrate);
    
    // Set FPS
    void setFPS(double fps);

private:
    cv::VideoWriter video_writer_;
    std::string output_path_;
    int width_;
    int height_;
    double fps_;
    int bitrate_;
    std::string codec_;
    int frame_count_;
    bool initialized_;
    int quality_;
    
    // Convert frame data to OpenCV Mat
    cv::Mat frameDataToMat(const std::vector<uint8_t>& frame_data, int width, int height);
    
    // Get OpenCV codec from string
    int getCodecFromString(const std::string& codec);
}; 