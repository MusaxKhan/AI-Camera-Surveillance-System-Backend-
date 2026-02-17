#pragma once

#include <string>
#include <memory>
#include <opencv2/opencv.hpp>

namespace CameraConnection {

    // Camera connection configuration
    struct CameraConfig {
        std::string camera_id;
        std::string ip_address;
        int port;
        std::string protocol;  // rtsp, http, rtmp
        std::string username;
        std::string password;
        std::string stream_path;
        int timeout_seconds;
        bool enabled;
    };

    // Camera connection status
    struct ConnectionStatus {
        bool connected;
        std::string error_message;
        double response_time_ms;
        int frame_width;
        int frame_height;
        double fps;
        std::string connection_url;
    };

    // Camera connection class
    class CameraConnection {
    public:
        CameraConnection();
        ~CameraConnection();

        // Initialize camera connection
        bool initialize(const CameraConfig& config);

        // Connect to camera
        bool connect();

        // Disconnect from camera
        void disconnect();

        // Check if connected
        bool isConnected() const;

        // Get connection status
        ConnectionStatus getStatus() const;

        // Capture a single frame
        bool captureFrame(cv::Mat& frame);

        // Get camera configuration
        CameraConfig getConfig() const;

        // Test connection without full initialization
        static ConnectionStatus testConnection(const CameraConfig& config);

    private:
        CameraConfig config_;
        std::unique_ptr<cv::VideoCapture> video_capture_;
        ConnectionStatus status_;
        std::string connection_url_;

        // Helper methods
        std::string buildConnectionUrl() const;
        bool validateConfig() const;
        void updateStatus(bool connected, const std::string& error = "");
    };

} // namespace CameraConnection 