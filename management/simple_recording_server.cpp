#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <atomic>
#include <csignal>
#include <chrono>
#include <sstream>
#include <map>

#include "recording_config.h"

// Simple HTTP server simulation for recording endpoints
class SimpleRecordingServer {
public:
    SimpleRecordingServer() : running_(false) {
        // Initialize recording manager
        recording_manager_ = std::make_shared<RecordingConfig::RecordingManager>();
        
        // Set default recording settings
        RecordingConfig::RecordingSettings settings;
        settings.recording_duration_seconds = 30;
        settings.output_format = "raw";
        settings.video_quality = 80;
        settings.frame_rate = 25;
        settings.codec = "h264";
        recording_manager_->setRecordingSettings(settings);
        
        // Set local file storage provider
        auto local_provider = std::make_shared<RecordingConfig::LocalFileProvider>("recordings");
        recording_manager_->setStorageProvider(local_provider);
    }
    
    void start() {
        running_ = true;
        std::cout << "=== Simple Recording Server Starting ===" << std::endl;
        std::cout << "Recording API available at: http://localhost:8080" << std::endl;
        std::cout << "Available endpoints:" << std::endl;
        std::cout << "  POST /api/recording/{camera_id}/start - Start recording" << std::endl;
        std::cout << "  POST /api/recording/{camera_id}/stop - Stop recording" << std::endl;
        std::cout << "  GET  /api/recording/{camera_id}/status - Get recording status" << std::endl;
        std::cout << "  GET  /api/recording/status - Get all recording status" << std::endl;
        std::cout << "  GET  /health - Health check" << std::endl;
        std::cout << "Press Ctrl+C to stop" << std::endl;
        
        // Simulate HTTP server running
        while (running_) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
    
    void stop() {
        running_ = false;
        std::cout << "=== Simple Recording Server Stopping ===" << std::endl;
    }
    
    // Simulate HTTP endpoints
    std::string handleRequest(const std::string& method, const std::string& path, const std::string& body = "") {
        if (path == "/health") {
            return "{\"status\":\"healthy\",\"service\":\"recording\"}";
        }
        
        if (path.find("/api/recording/") == 0) {
            return handleRecordingRequest(method, path, body);
        }
        
        return "{\"error\":\"Not found\"}";
    }
    
private:
    std::string handleRecordingRequest(const std::string& method, const std::string& path, const std::string& body) {
        // Parse path: /api/recording/{camera_id}/{action}
        std::string path_part = path.substr(14); // Remove "/api/recording/"
        size_t slash_pos = path_part.find('/');
        
        if (slash_pos == std::string::npos) {
            return "{\"error\":\"Invalid path\"}";
        }
        
        std::string camera_id = path_part.substr(0, slash_pos);
        std::string action = path_part.substr(slash_pos + 1);
        
        if (action == "start") {
            if (method == "POST") {
                std::string theft_notification_id = "";
                // Simple JSON parsing for theft_notification_id
                if (body.find("\"theft_notification_id\"") != std::string::npos) {
                    size_t start = body.find("\"theft_notification_id\":\"") + 24;
                    size_t end = body.find("\"", start);
                    if (start != std::string::npos && end != std::string::npos) {
                        theft_notification_id = body.substr(start, end - start);
                    }
                }
                
                bool success = recording_manager_->startRecording(camera_id, theft_notification_id);
                if (success) {
                    return "{\"success\":true,\"message\":\"Recording started\",\"camera_id\":\"" + camera_id + "\"}";
                } else {
                    return "{\"success\":false,\"message\":\"Failed to start recording\"}";
                }
            }
        }
        else if (action == "stop") {
            if (method == "POST") {
                bool success = recording_manager_->stopRecording(camera_id);
                if (success) {
                    return "{\"success\":true,\"message\":\"Recording stopped\",\"camera_id\":\"" + camera_id + "\"}";
                } else {
                    return "{\"success\":false,\"message\":\"Failed to stop recording\"}";
                }
            }
        }
        else if (action == "status") {
            if (method == "GET") {
                std::string status = recording_manager_->getRecordingStatus(camera_id);
                bool is_recording = recording_manager_->isRecording(camera_id);
                return "{\"success\":true,\"camera_id\":\"" + camera_id + 
                       "\",\"status\":\"" + status + 
                       "\",\"is_recording\":" + (is_recording ? "true" : "false") + "}";
            }
        }
        
        return "{\"error\":\"Invalid action\"}";
    }
    
    std::atomic<bool> running_;
    std::shared_ptr<RecordingConfig::RecordingManager> recording_manager_;
};

std::atomic<bool> running(true);

void signalHandler(int signum) {
    std::cout << "\nReceived signal " << signum << ", shutting down..." << std::endl;
    running = false;
}

int main() {
    // Set up signal handling
    signal(SIGINT, signalHandler);
    signal(SIGTERM, signalHandler);
    
    SimpleRecordingServer server;
    
    // Start server in a separate thread
    std::thread server_thread([&server]() {
        server.start();
    });
    
    // Main loop
    while (running) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    
    // Shutdown
    server.stop();
    
    if (server_thread.joinable()) {
        server_thread.join();
    }
    
    std::cout << "Server stopped." << std::endl;
    return 0;
} 