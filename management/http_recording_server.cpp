#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <atomic>
#include <csignal>
#include <chrono>

#include "recording_config.h"
#include <crow.h>

// Real HTTP server for recording endpoints
class HTTPRecordingServer {
public:
    HTTPRecordingServer() : running_(false) {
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
        
        setupRoutes();
    }
    
    void start() {
        running_ = true;
        std::cout << "=== HTTP Recording Server Starting ===" << std::endl;
        std::cout << "Recording API available at: http://localhost:8080" << std::endl;
        std::cout << "Available endpoints:" << std::endl;
        std::cout << "  POST /api/recording/{camera_id}/start - Start recording" << std::endl;
        std::cout << "  POST /api/recording/{camera_id}/stop - Stop recording" << std::endl;
        std::cout << "  GET  /api/recording/{camera_id}/status - Get recording status" << std::endl;
        std::cout << "  GET  /api/recording/status - Get all recording status" << std::endl;
        std::cout << "  GET  /health - Health check" << std::endl;
        std::cout << "Press Ctrl+C to stop" << std::endl;
        
        // Start Crow server
        app.port(8080).multithreaded().run_async();
        
        // Keep server running
        while (running_) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
    
    void stop() {
        running_ = false;
        std::cout << "=== HTTP Recording Server Stopping ===" << std::endl;
    }
    
private:
    void setupRoutes() {
        // Health check endpoint
        CROW_ROUTE(app, "/health")
        .methods("GET"_method)
        ([]() {
            return crow::response(200, "application/json", 
                "{\"status\":\"healthy\",\"service\":\"recording\",\"timestamp\":\"" + 
                std::to_string(std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count()) + "\"}");
        });
        
        // Start recording endpoint
        CROW_ROUTE(app, "/api/recording/<string>/start")
        .methods("POST"_method)
        ([this](const std::string& camera_id, const crow::request& req) {
            std::string theft_notification_id = "";
            
            // Parse JSON body for theft notification ID
            if (!req.body.empty()) {
                try {
                    auto json = crow::json::load(req.body);
                    if (json.has("theft_notification_id")) {
                        theft_notification_id = json["theft_notification_id"].s();
                    }
                } catch (...) {
                    // Ignore parsing errors, use empty theft notification ID
                }
            }
            
            bool success = recording_manager_->startRecording(camera_id, theft_notification_id);
            
            if (success) {
                std::string response = "{\"success\":true,\"message\":\"Recording started\",\"camera_id\":\"" + 
                                     camera_id + "\",\"theft_notification_id\":\"" + theft_notification_id + "\"}";
                return crow::response(200, "application/json", response);
            } else {
                return crow::response(400, "application/json", 
                    "{\"success\":false,\"message\":\"Failed to start recording\",\"camera_id\":\"" + camera_id + "\"}");
            }
        });
        
        // Stop recording endpoint
        CROW_ROUTE(app, "/api/recording/<string>/stop")
        .methods("POST"_method)
        ([this](const std::string& camera_id) {
            bool success = recording_manager_->stopRecording(camera_id);
            
            if (success) {
                std::string response = "{\"success\":true,\"message\":\"Recording stopped\",\"camera_id\":\"" + camera_id + "\"}";
                return crow::response(200, "application/json", response);
            } else {
                return crow::response(400, "application/json", 
                    "{\"success\":false,\"message\":\"Failed to stop recording\",\"camera_id\":\"" + camera_id + "\"}");
            }
        });
        
        // Get recording status endpoint
        CROW_ROUTE(app, "/api/recording/<string>/status")
        .methods("GET"_method)
        ([this](const std::string& camera_id) {
            std::string status = recording_manager_->getRecordingStatus(camera_id);
            bool is_recording = recording_manager_->isRecording(camera_id);
            
            std::string response = "{\"success\":true,\"camera_id\":\"" + camera_id + 
                                 "\",\"status\":\"" + status + 
                                 "\",\"is_recording\":" + (is_recording ? "true" : "false") + "}";
            
            return crow::response(200, "application/json", response);
        });
        
        // Get all recording status endpoint
        CROW_ROUTE(app, "/api/recording/status")
        .methods("GET"_method)
        ([this]() {
            auto active_recordings = recording_manager_->getActiveRecordings();
            
            std::string response = "[";
            for (size_t i = 0; i < active_recordings.size(); ++i) {
                if (i > 0) response += ",";
                std::string status = recording_manager_->getRecordingStatus(active_recordings[i]);
                response += "{\"camera_id\":\"" + active_recordings[i] + 
                           "\",\"status\":\"" + status + "\",\"is_recording\":true}";
            }
            response += "]";
            
            return crow::response(200, "application/json", response);
        });
        
        // Configure recording settings endpoint
        CROW_ROUTE(app, "/api/recording/configure")
        .methods("POST"_method)
        ([this](const crow::request& req) {
            try {
                auto json = crow::json::load(req.body);
                
                RecordingConfig::RecordingSettings settings;
                
                if (json.has("recording_duration_seconds")) {
                    settings.recording_duration_seconds = json["recording_duration_seconds"].i();
                }
                if (json.has("output_format")) {
                    settings.output_format = json["output_format"].s();
                }
                if (json.has("video_quality")) {
                    settings.video_quality = json["video_quality"].i();
                }
                if (json.has("frame_rate")) {
                    settings.frame_rate = json["frame_rate"].i();
                }
                if (json.has("codec")) {
                    settings.codec = json["codec"].s();
                }
                
                recording_manager_->setRecordingSettings(settings);
                
                return crow::response(200, "application/json", 
                    "{\"success\":true,\"message\":\"Recording settings updated\"}");
                    
            } catch (...) {
                return crow::response(400, "application/json", 
                    "{\"success\":false,\"message\":\"Invalid JSON format\"}");
            }
        });
    }
    
    std::atomic<bool> running_;
    std::shared_ptr<RecordingConfig::RecordingManager> recording_manager_;
    crow::SimpleApp app;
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
    
    HTTPRecordingServer server;
    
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