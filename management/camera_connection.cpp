#include "camera_connection.h"
#include <iostream>
#include <chrono>
#include <sstream>

namespace CameraConnection {

CameraConnection::CameraConnection() {
    status_.connected = false;
    status_.response_time_ms = 0.0;
    status_.frame_width = 0;
    status_.frame_height = 0;
    status_.fps = 0.0;
}

CameraConnection::~CameraConnection() {
    disconnect();
}

bool CameraConnection::initialize(const CameraConfig& config) {
    config_ = config;
    
    if (!validateConfig()) {
        updateStatus(false, "Invalid camera configuration");
        return false;
    }
    
    connection_url_ = buildConnectionUrl();
    status_.connection_url = connection_url_;
    
    return true;
}

bool CameraConnection::connect() {
    if (!validateConfig()) {
        updateStatus(false, "Invalid camera configuration");
        return false;
    }
    
    try {
        auto start_time = std::chrono::high_resolution_clock::now();
        
        // Create video capture object
        video_capture_ = std::make_unique<cv::VideoCapture>(connection_url_);
        
        // Set timeout
        video_capture_->set(cv::CAP_PROP_OPEN_TIMEOUT_MSEC, config_.timeout_seconds * 1000);
        video_capture_->set(cv::CAP_PROP_READ_TIMEOUT_MSEC, config_.timeout_seconds * 1000);
        
        // Check if connection is successful
        if (!video_capture_->isOpened()) {
            updateStatus(false, "Failed to open camera connection");
            return false;
        }
        
        // Get camera properties
        status_.frame_width = static_cast<int>(video_capture_->get(cv::CAP_PROP_FRAME_WIDTH));
        status_.frame_height = static_cast<int>(video_capture_->get(cv::CAP_PROP_FRAME_HEIGHT));
        status_.fps = video_capture_->get(cv::CAP_PROP_FPS);
        
        auto end_time = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end_time - start_time);
        status_.response_time_ms = duration.count() / 1000.0;
        
        updateStatus(true);
        return true;
        
    } catch (const std::exception& e) {
        updateStatus(false, "Connection error: " + std::string(e.what()));
        return false;
    }
}

void CameraConnection::disconnect() {
    if (video_capture_) {
        video_capture_->release();
        video_capture_.reset();
    }
    updateStatus(false);
}

bool CameraConnection::isConnected() const {
    return status_.connected && video_capture_ && video_capture_->isOpened();
}

ConnectionStatus CameraConnection::getStatus() const {
    return status_;
}

bool CameraConnection::captureFrame(cv::Mat& frame) {
    if (!isConnected()) {
        return false;
    }
    
    try {
        return video_capture_->read(frame);
    } catch (const std::exception& e) {
        updateStatus(false, "Frame capture error: " + std::string(e.what()));
        return false;
    }
}

CameraConfig CameraConnection::getConfig() const {
    return config_;
}

ConnectionStatus CameraConnection::testConnection(const CameraConfig& config) {
    ConnectionStatus test_status;
    test_status.connected = false;
    test_status.response_time_ms = 0.0;
    test_status.frame_width = 0;
    test_status.frame_height = 0;
    test_status.fps = 0.0;
    
    // Build connection URL
    std::string test_url;
    if (config.protocol == "rtsp") {
        if (!config.username.empty() && !config.password.empty()) {
            test_url = "rtsp://" + config.username + ":" + config.password + "@" + 
                      config.ip_address + ":" + std::to_string(config.port) + "/" + config.stream_path;
        } else {
            test_url = "rtsp://" + config.ip_address + ":" + std::to_string(config.port) + "/" + config.stream_path;
        }
    } else if (config.protocol == "http") {
        test_url = "http://" + config.ip_address + ":" + std::to_string(config.port) + "/" + config.stream_path;
    } else if (config.protocol == "rtmp") {
        test_url = "rtmp://" + config.ip_address + ":" + std::to_string(config.port) + "/" + config.stream_path;
    } else {
        test_status.error_message = "Unsupported protocol: " + config.protocol;
        return test_status;
    }
    
    test_status.connection_url = test_url;
    
    try {
        auto start_time = std::chrono::high_resolution_clock::now();
        
        // Try to open connection
        cv::VideoCapture test_capture(test_url);
        
        if (!test_capture.isOpened()) {
            test_status.error_message = "Failed to open camera connection";
            return test_status;
        }
        
        // Get camera properties
        test_status.frame_width = static_cast<int>(test_capture.get(cv::CAP_PROP_FRAME_WIDTH));
        test_status.frame_height = static_cast<int>(test_capture.get(cv::CAP_PROP_FRAME_HEIGHT));
        test_status.fps = test_capture.get(cv::CAP_PROP_FPS);
        
        auto end_time = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end_time - start_time);
        test_status.response_time_ms = duration.count() / 1000.0;
        
        test_status.connected = true;
        test_capture.release();
        
    } catch (const std::exception& e) {
        test_status.error_message = "Connection test error: " + std::string(e.what());
    }
    
    return test_status;
}

std::string CameraConnection::buildConnectionUrl() const {
    std::stringstream url;
    
    if (config_.protocol == "rtsp") {
        url << "rtsp://";
        if (!config_.username.empty() && !config_.password.empty()) {
            url << config_.username << ":" << config_.password << "@";
        }
        url << config_.ip_address << ":" << config_.port << "/" << config_.stream_path;
    } else if (config_.protocol == "http") {
        url << "http://" << config_.ip_address << ":" << config_.port << "/" << config_.stream_path;
    } else if (config_.protocol == "rtmp") {
        url << "rtmp://" << config_.ip_address << ":" << config_.port << "/" << config_.stream_path;
    } else {
        // Default to RTSP
        url << "rtsp://" << config_.ip_address << ":" << config_.port << "/" << config_.stream_path;
    }
    
    return url.str();
}

bool CameraConnection::validateConfig() const {
    if (config_.camera_id.empty()) {
        return false;
    }
    
    if (config_.ip_address.empty()) {
        return false;
    }
    
    if (config_.port <= 0 || config_.port > 65535) {
        return false;
    }
    
    if (config_.protocol.empty()) {
        return false;
    }
    
    if (config_.stream_path.empty()) {
        return false;
    }
    
    return true;
}

void CameraConnection::updateStatus(bool connected, const std::string& error) {
    status_.connected = connected;
    status_.error_message = error;
}

} // namespace CameraConnection 