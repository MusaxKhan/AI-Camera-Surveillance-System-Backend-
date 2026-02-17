#pragma once

#include <memory>
#include <string>
#include <map>

#include "stream_controller.h"
#include "recording_controller_client.h"
#include "mongodb_client.h"
#include "web_service_client.h"
#include "recording_config.h"
#include "cors_middleware.h"
#include <crow.h>

class SecurityMiddleware;

class APIController {
public:
    APIController(std::shared_ptr<StreamControllerClient> stream_client,
                  std::shared_ptr<RecordingControllerClient> recording_client,
                  std::shared_ptr<MongoDBClient> db_client,
                  std::shared_ptr<WebServiceClient> web_client,
                  class ConfigLoader* config = nullptr,
                  crow::App<CORSMiddleware>* app = nullptr);
    ~APIController();

    void setupRoutes();
    
    // Stream management endpoints
    std::string startStream(const std::string& stream_id, const std::map<std::string, std::string>& params);
    std::string stopStream(const std::string& stream_id);
    std::string pauseStream(const std::string& stream_id);
    std::string resumeStream(const std::string& stream_id);
    std::string getStreamStatus(const std::string& stream_id);
    std::string listStreams();
    
    // Database endpoints
    std::string getStreamRecord(const std::string& stream_id);
    std::string getAllStreamRecords();
    std::string updateStreamRecord(const std::string& stream_id, const std::string& json_data);
    std::string deleteStreamRecord(const std::string& stream_id);
    
    // Video metadata endpoints
    std::string createVideoMetadata(const std::string& json_data);
    std::string getVideoMetadata(const std::string& metadata_id);
    std::string getVideoMetadataByCameraId(const std::string& camera_id);
    std::string getAllVideoMetadata();
    std::string updateVideoMetadata(const std::string& metadata_id, const std::string& json_data);
    std::string deleteVideoMetadata(const std::string& metadata_id);
    
    // Web service endpoints
    std::string callWebService(const std::string& endpoint, const std::string& method, const std::string& data);
    std::string getWebServiceInfo();
    
    // Camera settings endpoints (from web service)
    std::string getCameraSettings(const std::string& camera_id);
    std::string getAllCameraSettings();
    std::string getEnabledCameraSettings();
    std::string testCameraConnection(const std::string& camera_id);
    std::string syncCameraSettingsFromWebService();
    
    // Recording endpoints
    std::string startRecording(const std::string& camera_id, const std::string& theft_notification_id = "", const std::string& stream_type = "both", int duration_seconds = 0);
    std::string stopRecording(const std::string& camera_id, const std::string& stream_type = "all");
    std::string getRecordingStatus(const std::string& camera_id);
    std::string getAllRecordingStatus();
    std::string configureRecording(const std::string& json_data);
    std::string configureStorage(const std::string& json_data);
    
    // Threshold met endpoint
    std::string handleThresholdMet(const std::string& camera_id);
    
    // Test video stream endpoint
    std::string startTestVideoStream(const std::string& json_data);
    
    // Test video file serving endpoint
    crow::response serveTestVideoFile(const std::string& video_path);

private:
    std::shared_ptr<StreamControllerClient> stream_client_;
    std::shared_ptr<RecordingControllerClient> recording_client_;
    std::shared_ptr<MongoDBClient> db_client_;
    std::shared_ptr<WebServiceClient> web_client_;
    std::shared_ptr<RecordingConfig::RecordingManager> recording_manager_;
    std::unique_ptr<SecurityMiddleware> security_middleware_;
    crow::App<CORSMiddleware>* app_; // Reference to Crow app instance with CORS middleware
    class ConfigLoader* config_; // Configuration loader for accessing config values
    friend class RecordingSinkServerRunner; // allow access if needed
    
    std::string createJSONResponse(bool success, const std::string& message, const std::string& data = "");
    std::map<std::string, std::string> parseQueryParams(const std::string& query_string);
    
    // Extract headers from Crow request
    std::map<std::string, std::string> extractHeaders(const crow::request& req) const;
    
    // Validate request authentication
    bool validateAuth(const crow::request& req, const std::string& endpoint, std::string& error_message) const;
}; 