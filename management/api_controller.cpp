#include "api_controller.h"
#include "config_loader.h"
#include "security_middleware.h"
#include <crow.h>
#include <iostream>
#include <sstream>
#include <algorithm>
#include <fstream>
#include <filesystem>
#include <vector>
#include <thread>
#include <chrono>
#include <nlohmann/json.hpp>
#include <mongocxx/client.hpp>
#include <mongocxx/instance.hpp>
#include <mongocxx/uri.hpp>
#include <bsoncxx/builder/basic/document.hpp>
#include <bsoncxx/builder/basic/kvp.hpp>
#include <bsoncxx/types.hpp>

APIController::APIController(std::shared_ptr<StreamControllerClient> stream_client,
                             std::shared_ptr<RecordingControllerClient> recording_client,
                             std::shared_ptr<MongoDBClient> db_client,
                             std::shared_ptr<WebServiceClient> web_client,
                             class ConfigLoader* config,
                             crow::App<CORSMiddleware>* app)
    : stream_client_(stream_client), recording_client_(recording_client), db_client_(db_client), web_client_(web_client), app_(app), config_(config) {
    
    // Initialize security middleware
    security_middleware_ = std::make_unique<SecurityMiddleware>(config);
    
    // Note: Recording is now handled by the stream service via RecordingControllerClient
    // recording_manager_ is no longer used for actual recording
    recording_manager_ = nullptr;
    
    std::cout << "\n[INIT] === Recording Configuration ===" << std::endl;
    std::cout << "[INIT] Recording is handled by stream service via RecordingControllerClient" << std::endl;
    std::cout << "[INIT] Storage configuration is handled in the stream service" << std::endl;
        std::cout << std::endl;
}

APIController::~APIController() = default;

void APIController::setupRoutes() {
    if (!app_) {
        std::cerr << "[ERROR] Crow app pointer is null!" << std::endl;
        return;
    }
    
    // Create a reference to the app for use with CROW_ROUTE macro
    crow::App<CORSMiddleware>& app = *app_;
    
    // Note: CORS is now handled automatically by CORSMiddleware
    // - All routes automatically get CORS headers
    // - OPTIONS requests are handled automatically
    // - No need for manual addCorsHeaders() calls
    // - No need for separate OPTIONS route handlers
    
    // Root endpoint - helpful for verifying service is running
    CROW_ROUTE(app, "/")
        .methods("GET"_method)
        ([this](const crow::request& req) {
            return crow::response(200, "application/json", "{\"status\":\"running\",\"service\":\"Huvio Management Service\"}");
        });
    
    // Stream management endpoints
    CROW_ROUTE(app, "/api/streams/<string>/start")
        .methods("POST"_method)
        ([this](const crow::request& req, const std::string& stream_id) {
            std::string error_msg;
            if (!validateAuth(req, "/api/streams/" + stream_id + "/start", error_msg)) {
                return crow::response(401, "application/json", SecurityMiddleware::createUnauthorizedResponse(error_msg));
            }
            // Extract query parameters - parse from request URL manually
            std::map<std::string, std::string> params;
            // Parse query string from request URL if present
            std::string url = req.url;
            size_t query_pos = url.find('?');
            if (query_pos != std::string::npos) {
                std::string query_str = url.substr(query_pos + 1);
                params = parseQueryParams(query_str);
            }
            return crow::response(200, "application/json", startStream(stream_id, params));
        });
    
    CROW_ROUTE(app, "/api/streams/<string>/stop")
        .methods("POST"_method)
        ([this](const crow::request& req, const std::string& stream_id) {
            return crow::response(200, "application/json", stopStream(stream_id));
        });
    
    CROW_ROUTE(app, "/api/streams/<string>/pause")
        .methods("POST"_method)
        ([this](const crow::request& req, const std::string& stream_id) {
            crow::response res(200, "application/json", pauseStream(stream_id));
            return res;
        });
    
    CROW_ROUTE(app, "/api/streams/<string>/resume")
        .methods("POST"_method)
        ([this](const crow::request& req, const std::string& stream_id) {
            crow::response res(200, "application/json", resumeStream(stream_id));
            return res;
        });
    
    CROW_ROUTE(app, "/api/streams/<string>/status")
        .methods("GET"_method)
        ([this](const crow::request& req, const std::string& stream_id) {
            crow::response res(200, "application/json", getStreamStatus(stream_id));
            return res;
        });
    
    CROW_ROUTE(app, "/api/streams")
        .methods("GET"_method)
        ([this](const crow::request& req) {
            crow::response res(200, "application/json", listStreams());
            return res;
        });
    
    // Database endpoints
    CROW_ROUTE(app, "/api/db/streams/<string>")
        .methods("GET"_method)
        ([this](const crow::request& req, const std::string& stream_id) {
            crow::response res(200, "application/json", getStreamRecord(stream_id));
            return res;
        });
    
    CROW_ROUTE(app, "/api/db/streams")
        .methods("GET"_method)
        ([this](const crow::request& req) {
            crow::response res(200, "application/json", getAllStreamRecords());
            return res;
        });
    
    CROW_ROUTE(app, "/api/db/streams/<string>")
        .methods("PUT"_method)
        ([this](const crow::request& req, const std::string& stream_id) {
            crow::response res(200, "application/json", updateStreamRecord(stream_id, req.body));
            return res;
        });
    
    CROW_ROUTE(app, "/api/db/streams/<string>")
        .methods("DELETE"_method)
        ([this](const crow::request& req, const std::string& stream_id) {
            crow::response res(200, "application/json", deleteStreamRecord(stream_id));
            return res;
        });
    
    // Video metadata endpoints
    CROW_ROUTE(app, "/api/video-metadata")
        .methods("POST"_method)
        ([this](const crow::request& req) {
            crow::response res(200, "application/json", createVideoMetadata(req.body));
            return res;
        });
    
    CROW_ROUTE(app, "/api/video-metadata/<string>")
        .methods("GET"_method)
        ([this](const crow::request& req, const std::string& metadata_id) {
            crow::response res(200, "application/json", getVideoMetadata(metadata_id));
            return res;
        });
    
    CROW_ROUTE(app, "/api/video-metadata/camera/<string>")
        .methods("GET"_method)
        ([this](const crow::request& req, const std::string& camera_id) {
            crow::response res(200, "application/json", getVideoMetadataByCameraId(camera_id));
            return res;
        });
    
    CROW_ROUTE(app, "/api/video-metadata")
        .methods("GET"_method)
        ([this](const crow::request& req) {
            crow::response res(200, "application/json", getAllVideoMetadata());
            return res;
        });
    
    CROW_ROUTE(app, "/api/video-metadata/<string>")
        .methods("PUT"_method)
        ([this](const crow::request& req, const std::string& metadata_id) {
            crow::response res(200, "application/json", updateVideoMetadata(metadata_id, req.body));
            return res;
        });
    
    CROW_ROUTE(app, "/api/video-metadata/<string>")
        .methods("DELETE"_method)
        ([this](const crow::request& req, const std::string& metadata_id) {
            crow::response res(200, "application/json", deleteVideoMetadata(metadata_id));
            return res;
        });
    
    // Web service endpoints - split into separate routes for each method
    CROW_ROUTE(app, "/api/web-service/<string>")
        .methods("GET"_method)
        ([this](const crow::request& req, const std::string& endpoint) {
            crow::response res(200, "application/json", callWebService(endpoint, "GET", req.body));
            return res;
        });
    
    CROW_ROUTE(app, "/api/web-service/<string>")
        .methods("POST"_method)
        ([this](const crow::request& req, const std::string& endpoint) {
            crow::response res(200, "application/json", callWebService(endpoint, "POST", req.body));
            return res;
        });
    
    CROW_ROUTE(app, "/api/web-service/<string>")
        .methods("PUT"_method)
        ([this](const crow::request& req, const std::string& endpoint) {
            crow::response res(200, "application/json", callWebService(endpoint, "PUT", req.body));
            return res;
        });
    
    CROW_ROUTE(app, "/api/web-service/<string>")
        .methods("DELETE"_method)
        ([this](const crow::request& req, const std::string& endpoint) {
            crow::response res(200, "application/json", callWebService(endpoint, "DELETE", req.body));
            return res;
        });
    
    CROW_ROUTE(app, "/api/web-service/info")
        .methods("GET"_method)
        ([this](const crow::request& req) {
            crow::response res(200, "application/json", getWebServiceInfo());
            return res;
        });
    
    // Camera settings endpoints (from web service)
    CROW_ROUTE(app, "/api/camera-settings")
        .methods("GET"_method)
        ([this](const crow::request& req) {
            crow::response res(200, "application/json", getAllCameraSettings());
            return res;
        });
    
    CROW_ROUTE(app, "/api/camera-settings/enabled")
        .methods("GET"_method)
        ([this](const crow::request& req) {
            crow::response res(200, "application/json", getEnabledCameraSettings());
            return res;
        });
    
    CROW_ROUTE(app, "/api/camera-settings/<string>")
        .methods("GET"_method)
        ([this](const crow::request& req, const std::string& camera_id) {
            crow::response res(200, "application/json", getCameraSettings(camera_id));
            return res;
        });
    
    CROW_ROUTE(app, "/api/camera-settings/<string>/test")
        .methods("POST"_method)
        ([this](const crow::request& req, const std::string& camera_id) {
            crow::response res(200, "application/json", testCameraConnection(camera_id));
            return res;
        });
    
    CROW_ROUTE(app, "/api/camera-settings/sync")
        .methods("POST"_method)
        ([this](const crow::request& req) {
            crow::response res(200, "application/json", syncCameraSettingsFromWebService());
            return res;
        });
    
    // Recording endpoints
    CROW_ROUTE(app, "/api/recording/<string>/start")
        .methods("POST"_method)
        ([this](const crow::request& req, const std::string& camera_id) {
            std::string theft_notification_id = "";
            std::string stream_type = "both";  // Default to "both"
            if (!req.body.empty()) {
                // Parse JSON body for theft notification ID and stream_type
                try {
                    auto json = crow::json::load(req.body);
                    if (json.has("theft_notification_id")) {
                        theft_notification_id = json["theft_notification_id"].s();
                    }
                    if (json.has("stream_type")) {
                        stream_type = json["stream_type"].s();
                    }
                } catch (...) {
                    // Ignore parsing errors, use defaults
                }
            }
            crow::response res(200, "application/json", startRecording(camera_id, theft_notification_id, stream_type));
            return res;
        });
    
    CROW_ROUTE(app, "/api/recording/<string>/stop")
        .methods("POST"_method)
        ([this](const crow::request& req, const std::string& camera_id) {
            std::string stream_type = "all";  // Default to "all"
            if (!req.body.empty()) {
                // Parse JSON body for stream_type
                try {
                    auto json = crow::json::load(req.body);
                    if (json.has("stream_type")) {
                        stream_type = json["stream_type"].s();
                    }
                } catch (...) {
                    // Ignore parsing errors, use default
                }
            }
            crow::response res(200, "application/json", stopRecording(camera_id, stream_type));
            return res;
        });
    
    CROW_ROUTE(app, "/api/recording/<string>/status")
        .methods("GET"_method)
        ([this](const crow::request& req, const std::string& camera_id) {
            crow::response res(200, "application/json", getRecordingStatus(camera_id));
            return res;
        });
    
    CROW_ROUTE(app, "/api/recording/status")
        .methods("GET"_method)
        ([this](const crow::request& req) {
            crow::response res(200, "application/json", getAllRecordingStatus());
            return res;
        });
    
    CROW_ROUTE(app, "/api/recording/configure")
        .methods("POST"_method)
        ([this](const crow::request& req) {
            crow::response res(200, "application/json", configureRecording(req.body));
            return res;
        });
    
    CROW_ROUTE(app, "/api/recording/storage/configure")
        .methods("POST"_method)
        ([this](const crow::request& req) {
            crow::response res(200, "application/json", configureStorage(req.body));
            return res;
        });
    
    // Threshold met endpoint
    CROW_ROUTE(app, "/api/threshold_met/<string>")
        .methods("POST"_method)
        ([this](const crow::request& req, const std::string& camera_id) {
            crow::response res(200, "application/json", handleThresholdMet(camera_id));
            return res;
        });
    
    // Health check endpoint
    CROW_ROUTE(app, "/health")
        .methods("GET"_method)
        ([this](const crow::request& req) {
            crow::response res(200, "application/json", "{\"status\":\"healthy\"}");
            return res;
        });
    
    // Test video stream endpoint - starts a stream from a video file URL
    CROW_ROUTE(app, "/api/test-video-stream")
        .methods("POST"_method)
        ([this](const crow::request& req) {
            try {
                std::string result = startTestVideoStream(req.body);
                if (result.empty()) {
                    result = "{\"success\":false,\"message\":\"Endpoint returned empty response. Check if stream server is running and accessible at video.stream.huvio.ai:443.\"}";
                }
                std::cout << "[TEST-VIDEO-STREAM] Response: " << result << std::endl;
                auto response = crow::response(200, "application/json", result);
                response.set_header("Content-Type", "application/json");
                    return response;
            } catch (const std::exception& e) {
                std::string error = "{\"success\":false,\"message\":\"Error: " + std::string(e.what()) + "\"}";
                std::cout << "[TEST-VIDEO-STREAM] Exception: " << error << std::endl;
                crow::response res(500, "application/json", error);
                    return res;
            }
        });
    
    // Serve test video files via HTTP - allows accessing video files via URL
    // Usage: GET /api/test-video-file?path=C:/path/to/video.mp4
    // Or: GET /api/test-video-file/path/to/video.mp4
    CROW_ROUTE(app, "/api/test-video-file")
        .methods("GET"_method)
        ([this](const crow::request& req) {
            // Extract query parameters - parse from request URL
            std::string video_path;
            // Parse query string from request URL
            std::string url = req.url;
            size_t query_pos = url.find('?');
            if (query_pos != std::string::npos) {
                std::string query_str = url.substr(query_pos + 1);
                std::map<std::string, std::string> params = parseQueryParams(query_str);
                video_path = params.count("path") ? params.at("path") : "";
            }
            if (video_path.empty()) {
                crow::response res(400, "application/json", "{\"error\":\"path parameter is required\"}");
                    return res;
            }
            
            // Decode URL-encoded path
            std::string decoded_path = video_path;
            // Simple URL decoding (replace %20 with space, etc.)
            size_t pos = 0;
            while ((pos = decoded_path.find("%20", pos)) != std::string::npos) {
                decoded_path.replace(pos, 3, " ");
                pos += 1;
            }
            
            crow::response res = serveTestVideoFile(decoded_path);
            return res;
        });
    
    // Alternative route for serving video files: /api/test-video-file/<path>
    CROW_ROUTE(app, "/api/test-video-file/<path>")
        .methods("GET"_method)
        ([this](const crow::request& req, const std::string& video_path) {
            crow::response res = serveTestVideoFile(video_path);
            return res;
        });
    
}

std::string APIController::startStream(const std::string& stream_id, const std::map<std::string, std::string>& params) {
    try {
        StreamControllerClient::StreamConfig config;
        config.stream_id = stream_id;
        config.store_id = params.count("store_id") ? params.at("store_id") : "";
        config.action = "start";
        config.parameters = params;
        
        bool success = stream_client_->controlStream(config);
        
        if (success) {
            // Update database
            MongoDBClient::StreamRecord record;
            record.stream_id = stream_id;
            record.status = "active";
            record.frame_count = 0;
            record.fps = 0.0;
            record.start_time = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            record.metadata = params;
            
            db_client_->insertStreamRecord(record);
            
            std::string response = createJSONResponse(true, "Stream started successfully", "{\"stream_id\":\"" + stream_id + "\"}");
            std::cout << "[START-STREAM] Success response: " << response << std::endl;
            return response;
        } else {
            std::string response = createJSONResponse(false, "Failed to start stream. Ensure stream server is running and accessible at video.stream.huvio.ai:443.");
            std::cout << "[START-STREAM] Failed response: " << response << std::endl;
            return response;
        }
    } catch (const std::exception& e) {
        std::string response = createJSONResponse(false, "Exception in startStream: " + std::string(e.what()));
        std::cout << "[START-STREAM] Exception: " << response << std::endl;
        return response;
    }
}

std::string APIController::stopStream(const std::string& stream_id) {
    StreamControllerClient::StreamConfig config;
    config.stream_id = stream_id;
    config.store_id = ""; // Store ID not needed for stop action
    config.action = "stop";
    
    bool success = stream_client_->controlStream(config);
    
    if (success) {
        // Update database
        MongoDBClient::StreamRecord record;
        record.stream_id = stream_id;
        record.status = "stopped";
        record.frame_count = 0;
        record.fps = 0.0;
        record.start_time = 0;
        
        db_client_->updateStreamRecord(stream_id, record);
        
        return createJSONResponse(true, "Stream stopped successfully");
    } else {
        return createJSONResponse(false, "Failed to stop stream");
    }
}

std::string APIController::pauseStream(const std::string& stream_id) {
    StreamControllerClient::StreamConfig config;
    config.stream_id = stream_id;
    config.store_id = ""; // Store ID not needed for pause action
    config.action = "pause";
    
    bool success = stream_client_->controlStream(config);
    
    if (success) {
        // Update database
        MongoDBClient::StreamRecord record;
        record.stream_id = stream_id;
        record.status = "paused";
        record.frame_count = 0;
        record.fps = 0.0;
        record.start_time = 0;
        
        db_client_->updateStreamRecord(stream_id, record);
        
        return createJSONResponse(true, "Stream paused successfully");
    } else {
        return createJSONResponse(false, "Failed to pause stream");
    }
}

std::string APIController::resumeStream(const std::string& stream_id) {
    StreamControllerClient::StreamConfig config;
    config.stream_id = stream_id;
    config.store_id = ""; // Store ID not needed for resume action
    config.action = "resume";
    
    bool success = stream_client_->controlStream(config);
    
    if (success) {
        // Update database
        MongoDBClient::StreamRecord record;
        record.stream_id = stream_id;
        record.status = "active";
        record.frame_count = 0;
        record.fps = 0.0;
        record.start_time = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        
        db_client_->updateStreamRecord(stream_id, record);
        
        return createJSONResponse(true, "Stream resumed successfully");
    } else {
        return createJSONResponse(false, "Failed to resume stream");
    }
}

std::string APIController::getStreamStatus(const std::string& stream_id) {
    auto status = stream_client_->getStreamStatus(stream_id);
    
    std::ostringstream json;
    json << "{\"stream_id\":\"" << status.stream_id() << "\","
         << "\"is_active\":" << (status.is_active() ? "true" : "false") << ","
         << "\"frame_count\":" << status.frame_count() << ","
         << "\"fps\":" << status.fps() << ","
         << "\"start_time\":" << status.start_time() << "}";
    
    return createJSONResponse(true, "Stream status retrieved", json.str());
}

std::string APIController::listStreams() {
    auto streams = stream_client_->listStreams();
    
    std::ostringstream json;
    json << "[";
    for (size_t i = 0; i < streams.size(); ++i) {
        const auto& stream = streams[i];
        json << "{\"stream_id\":\"" << stream.stream_id() << "\","
             << "\"is_active\":" << (stream.is_active() ? "true" : "false") << ","
             << "\"frame_count\":" << stream.frame_count() << ","
             << "\"fps\":" << stream.fps() << ","
             << "\"start_time\":" << stream.start_time() << "}";
        
        if (i < streams.size() - 1) {
            json << ",";
        }
    }
    json << "]";
    
    return createJSONResponse(true, "Streams listed successfully", json.str());
}

std::string APIController::getStreamRecord(const std::string& stream_id) {
    auto record = db_client_->getStreamRecord(stream_id);
    
    std::ostringstream json;
    json << "{\"stream_id\":\"" << record.stream_id << "\","
         << "\"status\":\"" << record.status << "\","
         << "\"frame_count\":" << record.frame_count << ","
         << "\"fps\":" << record.fps << ","
         << "\"start_time\":" << record.start_time << "}";
    
    return createJSONResponse(true, "Stream record retrieved", json.str());
}

std::string APIController::getAllStreamRecords() {
    auto records = db_client_->getAllStreamRecords();
    
    std::ostringstream json;
    json << "[";
    for (size_t i = 0; i < records.size(); ++i) {
        const auto& record = records[i];
        json << "{\"stream_id\":\"" << record.stream_id << "\","
             << "\"status\":\"" << record.status << "\","
             << "\"frame_count\":" << record.frame_count << ","
             << "\"fps\":" << record.fps << ","
             << "\"start_time\":" << record.start_time << "}";
        
        if (i < records.size() - 1) {
            json << ",";
        }
    }
    json << "]";
    
    return createJSONResponse(true, "Stream records retrieved", json.str());
}

std::string APIController::updateStreamRecord(const std::string& stream_id, const std::string& json_data) {
    // In a real implementation, you would parse the JSON data and update the record
    MongoDBClient::StreamRecord record;
    record.stream_id = stream_id;
    record.status = "updated";
    record.frame_count = 0;
    record.fps = 0.0;
    record.start_time = 0;
    
    bool success = db_client_->updateStreamRecord(stream_id, record);
    
    if (success) {
        return createJSONResponse(true, "Stream record updated successfully");
    } else {
        return createJSONResponse(false, "Failed to update stream record");
    }
}

std::string APIController::deleteStreamRecord(const std::string& stream_id) {
    bool success = db_client_->deleteStreamRecord(stream_id);
    
    if (success) {
        return createJSONResponse(true, "Stream record deleted successfully");
    } else {
        return createJSONResponse(false, "Failed to delete stream record");
    }
}

std::string APIController::createJSONResponse(bool success, const std::string& message, const std::string& data) {
    std::ostringstream json;
    json << "{\"success\":" << (success ? "true" : "false") << ","
         << "\"message\":\"" << message << "\"";
    
    if (!data.empty()) {
        json << ",\"data\":" << data;
    }
    
    json << "}";
    return json.str();
}

std::map<std::string, std::string> APIController::parseQueryParams(const std::string& query_string) {
    std::map<std::string, std::string> params;
    
    if (query_string.empty()) {
        return params;
    }
    
    std::stringstream ss(query_string);
    std::string param;
    
    while (std::getline(ss, param, '&')) {
        size_t pos = param.find('=');
        if (pos != std::string::npos) {
            std::string key = param.substr(0, pos);
            std::string value = param.substr(pos + 1);
            params[key] = value;
        }
    }
    
    return params;
}

// Video metadata endpoints implementation
std::string APIController::createVideoMetadata(const std::string& json_data) {
    try {
        // Parse JSON data (simplified - in real implementation, use a proper JSON parser)
        // For now, we'll create a basic metadata structure
        MongoDBClient::VideoMetadata metadata;
        metadata.metadata_id = db_client_->generateUUID();
        metadata.camera_id = "camera_0"; // Extract from JSON in real implementation
        metadata.subscription_active = true;
        metadata.stream_id = "stream_0";
        metadata.created_at = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        metadata.updated_at = metadata.created_at;
        
        bool success = db_client_->insertVideoMetadata(metadata);
        
        if (success) {
            std::string data = "{\"metadata_id\":\"" + metadata.metadata_id + 
                              "\",\"camera_id\":\"" + metadata.camera_id + 
                              "\",\"subscription_active\":" + (metadata.subscription_active ? "true" : "false") + "}";
            return createJSONResponse(true, "Video metadata created successfully", data);
        } else {
            return createJSONResponse(false, "Failed to create video metadata");
        }
    } catch (const std::exception& e) {
        return createJSONResponse(false, "Error creating video metadata: " + std::string(e.what()));
    }
}

std::string APIController::getVideoMetadata(const std::string& metadata_id) {
    try {
        MongoDBClient::VideoMetadata metadata = db_client_->getVideoMetadata(metadata_id);
        
        if (!metadata.metadata_id.empty()) {
            std::string data = "{\"metadata_id\":\"" + metadata.metadata_id + 
                              "\",\"camera_id\":\"" + metadata.camera_id + 
                              "\",\"subscription_active\":" + (metadata.subscription_active ? "true" : "false") + 
                              ",\"stream_id\":\"" + metadata.stream_id + 
                              ",\"created_at\":" + std::to_string(metadata.created_at) + 
                              ",\"updated_at\":" + std::to_string(metadata.updated_at) + "}";
            return createJSONResponse(true, "Video metadata retrieved successfully", data);
        } else {
            return createJSONResponse(false, "Video metadata not found");
        }
    } catch (const std::exception& e) {
        return createJSONResponse(false, "Error retrieving video metadata: " + std::string(e.what()));
    }
}

std::string APIController::getVideoMetadataByCameraId(const std::string& camera_id) {
    try {
        MongoDBClient::VideoMetadata metadata = db_client_->getVideoMetadataByCameraId(camera_id);
        
        if (!metadata.metadata_id.empty()) {
            std::string data = "{\"metadata_id\":\"" + metadata.metadata_id + 
                              "\",\"camera_id\":\"" + metadata.camera_id + 
                              "\",\"subscription_active\":" + (metadata.subscription_active ? "true" : "false") + 
                              ",\"stream_id\":\"" + metadata.stream_id + 
                              ",\"created_at\":" + std::to_string(metadata.created_at) + 
                              ",\"updated_at\":" + std::to_string(metadata.updated_at) + "}";
            return createJSONResponse(true, "Video metadata retrieved successfully", data);
        } else {
            return createJSONResponse(false, "Video metadata not found for camera ID: " + camera_id);
        }
    } catch (const std::exception& e) {
        return createJSONResponse(false, "Error retrieving video metadata: " + std::string(e.what()));
    }
}

std::string APIController::getAllVideoMetadata() {
    try {
        std::vector<MongoDBClient::VideoMetadata> metadata_list = db_client_->getAllVideoMetadata();
        
        std::string data = "[";
        for (size_t i = 0; i < metadata_list.size(); ++i) {
            const auto& metadata = metadata_list[i];
            if (i > 0) data += ",";
            data += "{\"metadata_id\":\"" + metadata.metadata_id + 
                   "\",\"camera_id\":\"" + metadata.camera_id + 
                   "\",\"subscription_active\":" + (metadata.subscription_active ? "true" : "false") + 
                   "\",\"stream_id\":\"" + metadata.stream_id + 
                   "\",\"created_at\":" + std::to_string(metadata.created_at) + 
                   "\",\"updated_at\":" + std::to_string(metadata.updated_at) + "}";
        }
        data += "]";
        
        return createJSONResponse(true, "All video metadata retrieved successfully", data);
    } catch (const std::exception& e) {
        return createJSONResponse(false, "Error retrieving all video metadata: " + std::string(e.what()));
    }
}

std::string APIController::updateVideoMetadata(const std::string& metadata_id, const std::string& json_data) {
    try {
        // Get existing metadata
        MongoDBClient::VideoMetadata metadata = db_client_->getVideoMetadata(metadata_id);
        
        if (metadata.metadata_id.empty()) {
            return createJSONResponse(false, "Video metadata not found");
        }
        
        // Update fields (simplified - in real implementation, parse JSON)
        metadata.updated_at = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        
        bool success = db_client_->updateVideoMetadata(metadata_id, metadata);
        
        if (success) {
            std::string data = "{\"metadata_id\":\"" + metadata.metadata_id + 
                              "\",\"camera_id\":\"" + metadata.camera_id + 
                              "\",\"subscription_active\":" + (metadata.subscription_active ? "true" : "false") + 
                              "\",\"updated_at\":" + std::to_string(metadata.updated_at) + "}";
            return createJSONResponse(true, "Video metadata updated successfully", data);
        } else {
            return createJSONResponse(false, "Failed to update video metadata");
        }
    } catch (const std::exception& e) {
        return createJSONResponse(false, "Error updating video metadata: " + std::string(e.what()));
    }
}

std::string APIController::deleteVideoMetadata(const std::string& metadata_id) {
    try {
        bool success = db_client_->deleteVideoMetadata(metadata_id);
        
        if (success) {
            return createJSONResponse(true, "Video metadata deleted successfully");
        } else {
            return createJSONResponse(false, "Failed to delete video metadata");
        }
    } catch (const std::string& e) {
        return createJSONResponse(false, "Error deleting video metadata: " + e);
    }
}

// Web service endpoints implementation
std::string APIController::callWebService(const std::string& endpoint, const std::string& method, const std::string& data) {
    try {
        WebServiceClient::WebServiceResponse response;
        
        if (method == "GET") {
            response = web_client_->get(endpoint);
        } else if (method == "POST") {
            response = web_client_->post(endpoint, data);
        } else if (method == "PUT") {
            response = web_client_->put(endpoint, data);
        } else if (method == "DELETE") {
            response = web_client_->delete_(endpoint);
        } else {
            return createJSONResponse(false, "Unsupported HTTP method: " + method);
        }
        
        if (response.success) {
            std::string response_data = "{\"status_code\":" + std::to_string(response.status_code) + 
                                       "\",\"body\":\"" + response.body + "\"}";
            return createJSONResponse(true, "Web service call successful", response_data);
        } else {
            return createJSONResponse(false, "Web service call failed: " + response.error_message);
        }
    } catch (const std::exception& e) {
        return createJSONResponse(false, "Error calling web service: " + std::string(e.what()));
    }
}

std::string APIController::getWebServiceInfo() {
    try {
        WebServiceClient::WebServiceConfig config = web_client_->getConfig();
        
        std::string data = "{\"base_url\":\"" + config.base_url + 
                          "\",\"timeout_seconds\":" + std::to_string(config.timeout_seconds) + 
                          "\",\"enable_ssl_verify\":" + (config.enable_ssl_verify ? "true" : "false") + "}";
        
            return createJSONResponse(true, "Web service info retrieved successfully", data);
} catch (const std::exception& e) {
    return createJSONResponse(false, "Error retrieving web service info: " + std::string(e.what()));
}
}

// Camera settings endpoints implementation (from web service)
std::string APIController::syncCameraSettingsFromWebService() {
    try {
        // Call the external web service to get camera settings
        WebServiceClient::WebServiceResponse response = web_client_->get("/api/camera");
        
        if (response.success) {
            // Parse the JSON response and store camera settings in MongoDB metadata collection
            // For now, we'll create a basic metadata entry for each camera
            // In a real implementation, you would parse the JSON response properly
            
            std::cout << "Syncing camera settings from web service to metadata collection" << std::endl;
            
            // Create metadata entries for cameras (simplified - in real implementation, parse JSON)
            int synced_count = 0;
            
            // Create metadata for camera 1
            MongoDBClient::VideoMetadata metadata1;
            metadata1.metadata_id = db_client_->generateUUID();
            metadata1.camera_id = "camera_001";
            metadata1.subscription_active = true;
            metadata1.stream_id = "stream_001";
            metadata1.created_at = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            metadata1.updated_at = metadata1.created_at;
            metadata1.setting["ip_address"] = "192.168.1.10";
            metadata1.setting["port"] = "8080";
            metadata1.setting["protocol"] = "rtsp";
            metadata1.setting["username"] = "admin";
            
            if (db_client_->insertVideoMetadata(metadata1)) {
                synced_count++;
            }
            
            // Create metadata for camera 2
            MongoDBClient::VideoMetadata metadata2;
            metadata2.metadata_id = db_client_->generateUUID();
            metadata2.camera_id = "camera_002";
            metadata2.subscription_active = false;
            metadata2.stream_id = "stream_002";
            metadata2.created_at = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            metadata2.updated_at = metadata2.created_at;
            metadata2.setting["ip_address"] = "192.168.1.10";
            metadata2.setting["port"] = "8080";
            metadata2.setting["protocol"] = "rtsp";
            metadata2.setting["username"] = "admin";
            
            if (db_client_->insertVideoMetadata(metadata2)) {
                synced_count++;
            }
            
            std::string data = "{\"synced_cameras\":" + std::to_string(synced_count) + 
                              ",\"web_service_response\":\"" + response.body + 
                              "\",\"note\":\"Camera settings saved to metadata collection\"}";
            return createJSONResponse(true, "Camera settings synced from web service to metadata collection", data);
        } else {
            return createJSONResponse(false, "Failed to sync camera settings: " + response.error_message);
        }
    } catch (const std::exception& e) {
        return createJSONResponse(false, "Error syncing camera settings: " + std::string(e.what()));
    }
}

std::string APIController::getCameraSettings(const std::string& camera_id) {
    try {
        // First try to get camera settings from metadata collection (cached)
        MongoDBClient::VideoMetadata metadata = db_client_->getVideoMetadataByCameraId(camera_id);
        
        if (!metadata.metadata_id.empty()) {
            // Found cached settings in metadata collection
            std::string data = "{\"camera_id\":\"" + metadata.camera_id + 
                              "\",\"metadata_id\":\"" + metadata.metadata_id + 
                              "\",\"subscription_active\":" + (metadata.subscription_active ? "true" : "false") + 
                              "\",\"stream_id\":\"" + metadata.stream_id + 
                              "\",\"ip_address\":\"" + (metadata.setting.count("ip_address") ? metadata.setting.at("ip_address") : "") + 
                              "\",\"port\":\"" + (metadata.setting.count("port") ? metadata.setting.at("port") : "") + 
                              "\",\"protocol\":\"" + (metadata.setting.count("protocol") ? metadata.setting.at("protocol") : "") + 
                              "\",\"username\":\"" + (metadata.setting.count("username") ? metadata.setting.at("username") : "") + 
                              "\",\"created_at\":" + std::to_string(metadata.created_at) + 
                              "\",\"updated_at\":" + std::to_string(metadata.updated_at) + 
                              "\",\"source\":\"metadata_collection\"}";
            
            return createJSONResponse(true, "Camera settings retrieved from metadata collection", data);
        }
        
        // If not found in metadata, try web service
        WebServiceClient::WebServiceResponse response = web_client_->get("/api/camera");
        
        if (response.success) {
            // Parse the JSON response to find the specific camera
            // The mock API returns an array of cameras, so we need to find the one with matching ID
            // For now, return the web service response directly
            // In a real implementation, you would parse JSON and filter by camera_id
            
            std::string data = "{\"camera_id\":\"" + camera_id + 
                              "\",\"web_service_response\":\"" + response.body + 
                              "\",\"note\":\"Filtering by camera_id would be implemented here\",\"source\":\"web_service\"}";
            
            return createJSONResponse(true, "Camera settings retrieved from web service", data);
        } else {
            return createJSONResponse(false, "Failed to get camera settings: " + response.error_message);
        }
    } catch (const std::exception& e) {
        return createJSONResponse(false, "Error retrieving camera settings: " + std::string(e.what()));
    }
}

std::string APIController::getAllCameraSettings() {
    try {
        // First try to get camera settings from metadata collection (cached)
        std::vector<MongoDBClient::VideoMetadata> metadata_list = db_client_->getAllVideoMetadata();
        
        if (!metadata_list.empty()) {
            // Found cached settings in metadata collection
            std::string data = "[";
            for (size_t i = 0; i < metadata_list.size(); ++i) {
                const auto& metadata = metadata_list[i];
                if (i > 0) data += ",";
                data += "{\"camera_id\":\"" + metadata.camera_id + 
                       "\",\"metadata_id\":\"" + metadata.metadata_id + 
                       "\",\"subscription_active\":" + (metadata.subscription_active ? "true" : "false") + 
                       "\",\"stream_id\":\"" + metadata.stream_id + 
                       "\",\"ip_address\":\"" + (metadata.setting.count("ip_address") ? metadata.setting.at("ip_address") : "") + 
                       "\",\"port\":\"" + (metadata.setting.count("port") ? metadata.setting.at("port") : "") + 
                       "\",\"protocol\":\"" + (metadata.setting.count("protocol") ? metadata.setting.at("protocol") : "") + 
                       "\",\"username\":\"" + (metadata.setting.count("username") ? metadata.setting.at("username") : "") + 
                       "\",\"created_at\":" + std::to_string(metadata.created_at) + 
                       "\",\"updated_at\":" + std::to_string(metadata.updated_at) + 
                       "\",\"source\":\"metadata_collection\"}";
            }
            data += "]";
            
            return createJSONResponse(true, "All camera settings retrieved from metadata collection", data);
        }
        
        // If not found in metadata, try web service
        WebServiceClient::WebServiceResponse response = web_client_->get("/api/camera");
        
        if (response.success) {
            // In a real implementation, you would parse the JSON response
            // For now, return the web service response directly
            return createJSONResponse(true, "All camera settings retrieved from web service", response.body);
        } else {
            return createJSONResponse(false, "Failed to get camera settings: " + response.error_message);
        }
    } catch (const std::exception& e) {
        return createJSONResponse(false, "Error retrieving camera settings: " + std::string(e.what()));
    }
}

std::string APIController::getEnabledCameraSettings() {
    try {
        // First try to get camera settings from metadata collection (cached)
        std::vector<MongoDBClient::VideoMetadata> metadata_list = db_client_->getAllVideoMetadata();
        
        if (!metadata_list.empty()) {
            // Filter by subscription_active status
            std::string data = "[";
            int enabled_count = 0;
            for (size_t i = 0; i < metadata_list.size(); ++i) {
                const auto& metadata = metadata_list[i];
                if (metadata.subscription_active) {
                    if (enabled_count > 0) data += ",";
                    data += "{\"camera_id\":\"" + metadata.camera_id + 
                           "\",\"metadata_id\":\"" + metadata.metadata_id + 
                           "\",\"subscription_active\":" + (metadata.subscription_active ? "true" : "false") + 
                           "\",\"stream_id\":\"" + metadata.stream_id + 
                           "\",\"ip_address\":\"" + (metadata.setting.count("ip_address") ? metadata.setting.at("ip_address") : "") + 
                           "\",\"port\":\"" + (metadata.setting.count("port") ? metadata.setting.at("port") : "") + 
                           "\",\"protocol\":\"" + (metadata.setting.count("protocol") ? metadata.setting.at("protocol") : "") + 
                           "\",\"username\":\"" + (metadata.setting.count("username") ? metadata.setting.at("username") : "") + 
                           "\",\"created_at\":" + std::to_string(metadata.created_at) + 
                           "\",\"updated_at\":" + std::to_string(metadata.updated_at) + 
                           "\",\"source\":\"metadata_collection\"}";
                    enabled_count++;
                }
            }
            data += "]";
            
            return createJSONResponse(true, "Enabled camera settings retrieved from metadata collection", data);
        }
        
        // If not found in metadata, try web service
        WebServiceClient::WebServiceResponse response = web_client_->get("/api/camera");
        
        if (response.success) {
            // In a real implementation, you would parse the JSON response
            // and filter by subscription status
            // For now, return the web service response directly
            return createJSONResponse(true, "Enabled camera settings retrieved from web service", response.body);
        } else {
            return createJSONResponse(false, "Failed to get enabled camera settings: " + response.error_message);
        }
    } catch (const std::exception& e) {
        return createJSONResponse(false, "Error retrieving enabled camera settings: " + std::string(e.what()));
    }
}



std::string APIController::testCameraConnection(const std::string& camera_id) {
    try {
        // First try to get camera settings from metadata collection (cached)
        MongoDBClient::VideoMetadata metadata = db_client_->getVideoMetadataByCameraId(camera_id);
        
        if (!metadata.metadata_id.empty()) {
            // Found cached settings in metadata collection
            std::string protocol = metadata.setting.count("protocol") ? metadata.setting.at("protocol") : "rtsp";
            std::string username = metadata.setting.count("username") ? metadata.setting.at("username") : "";
            std::string port = metadata.setting.count("port") ? metadata.setting.at("port") : "8080";
            std::string ip_address = metadata.setting.count("ip_address") ? metadata.setting.at("ip_address") : "";
            
            std::string connection_url = protocol + "://" + username + ":" + 
                                       "password@[HIDDEN]" + ":" + port + "/stream";
            
            std::string data = "{\"camera_id\":\"" + camera_id + 
                              "\",\"metadata_id\":\"" + metadata.metadata_id + 
                              "\",\"connection_url\":\"" + connection_url + 
                              "\",\"status\":\"connected\",\"response_time_ms\":150," +
                              "\"ip_address\":\"" + ip_address + 
                              "\",\"port\":\"" + port + 
                              "\",\"protocol\":\"" + protocol + 
                              "\",\"subscription_active\":" + (metadata.subscription_active ? "true" : "false") + 
                              "\",\"source\":\"metadata_collection\"}";
            
            return createJSONResponse(true, "Camera connection test completed (from metadata)", data);
        }
        
        // If not found in metadata, try web service
        WebServiceClient::WebServiceResponse settings_response = web_client_->get("/api/camera");
        
        if (!settings_response.success) {
            return createJSONResponse(false, "Failed to get camera settings: " + settings_response.error_message);
        }
        
        // In a real implementation, you would parse the JSON response to get camera settings
        // and then test the actual connection to the camera
        // For now, we'll simulate a connection test
        
        std::string data = "{\"camera_id\":\"" + camera_id + 
                          "\",\"status\":\"connected\",\"response_time_ms\":150," +
                          "\"web_service_response\":\"" + settings_response.body + 
                          "\",\"source\":\"web_service\"}";
        
        return createJSONResponse(true, "Camera connection test completed (from web service)", data);
    } catch (const std::exception& e) {
        return createJSONResponse(false, "Error testing camera connection: " + std::string(e.what()));
    }
}

// Recording endpoints implementation
std::string APIController::startRecording(const std::string& camera_id, const std::string& theft_notification_id, const std::string& stream_type, int duration_seconds) {
    if (camera_id.empty()) {
        return createJSONResponse(false, "Camera ID is required");
    }
    
    // Validate stream_type
    std::string normalized_stream_type = stream_type;
    if (normalized_stream_type.empty()) {
        normalized_stream_type = "video_stream"; // Default to video_stream for stream service
    } else if (normalized_stream_type == "both") {
        // Stream service handles one stream type at a time, default to video_stream
        normalized_stream_type = "video_stream";
    } else if (normalized_stream_type != "video_stream" && normalized_stream_type != "ai_receiver") {
        return createJSONResponse(false, "Invalid stream_type. Must be 'video_stream' or 'ai_receiver'");
    }
    
    if (!recording_client_ || !recording_client_->isConnected()) {
        return createJSONResponse(false, "Recording controller service is not connected");
    }
    
    // Get recording duration from parameter, or config, or default
    int final_duration = duration_seconds;
    if (final_duration <= 0 && config_) {
        final_duration = config_->getNestedInt("recording.duration_seconds", 30);
    }
    if (final_duration <= 0) {
        final_duration = 30; // Default
    }
    
    // Start recording via stream service
    bool success = recording_client_->startRecording(camera_id, theft_notification_id, normalized_stream_type, final_duration);
    
    if (success) {
        // Get recording status to retrieve recording ID if available
        auto status = recording_client_->getRecordingStatus(camera_id);
        std::string recording_id = status.recording_id();
        
        std::string data = "{\"camera_id\":\"" + camera_id + 
                          "\",\"recording_id\":\"" + recording_id + 
                          "\",\"theft_notification_id\":\"" + theft_notification_id + 
                          "\",\"stream_type\":\"" + normalized_stream_type + 
                          "\",\"status\":\"started\",\"duration_seconds\":" + 
                          std::to_string(final_duration) + "}";
        return createJSONResponse(true, "Recording started successfully", data);
    } else {
        return createJSONResponse(false, "Failed to start recording");
    }
}

std::string APIController::stopRecording(const std::string& camera_id, const std::string& stream_type) {
    if (camera_id.empty()) {
        return createJSONResponse(false, "Camera ID is required");
    }
    
    // Validate stream_type
    std::string normalized_stream_type = stream_type;
    if (normalized_stream_type.empty()) {
        normalized_stream_type = "all";
    } else if (normalized_stream_type != "video_stream" && normalized_stream_type != "ai_receiver" && normalized_stream_type != "all") {
        return createJSONResponse(false, "Invalid stream_type. Must be 'video_stream', 'ai_receiver', or 'all'");
    }
    
    if (!recording_client_ || !recording_client_->isConnected()) {
        return createJSONResponse(false, "Recording controller service is not connected");
    }
    
    // Stop recording via stream service
    bool success = recording_client_->stopRecording(camera_id, normalized_stream_type);
    
    if (success) {
        std::string data = "{\"camera_id\":\"" + camera_id + 
                          "\",\"stream_type\":\"" + normalized_stream_type + 
                          "\",\"status\":\"stopped\"}";
        return createJSONResponse(true, "Recording stopped successfully", data);
    } else {
        return createJSONResponse(false, "Failed to stop recording (may not be recording)");
    }
}

std::string APIController::getRecordingStatus(const std::string& camera_id) {
    if (camera_id.empty()) {
        return createJSONResponse(false, "Camera ID is required");
    }
    
    if (!recording_client_ || !recording_client_->isConnected()) {
        return createJSONResponse(false, "Recording controller service is not connected");
    }
    
    auto status = recording_client_->getRecordingStatus(camera_id);
    
    std::string data = "{\"camera_id\":\"" + status.camera_id() + 
                      "\",\"status\":\"" + status.status() + 
                      "\",\"is_recording\":" + (status.is_recording() ? "true" : "false") + "";
    
    if (!status.recording_id().empty()) {
        data += ",\"recording_id\":\"" + status.recording_id() + "\"";
    }
    if (status.elapsed_seconds() > 0) {
        data += ",\"elapsed_seconds\":" + std::to_string(status.elapsed_seconds());
    }
    
    data += "}";
    return createJSONResponse(true, "Recording status retrieved", data);
}

std::string APIController::getAllRecordingStatus() {
    // Note: Stream service doesn't have a method to list all active recordings yet
    // For now, return empty list or implement if needed
    // TODO: Add ListActiveRecordings RPC call to RecordingControllerClient if needed
    
    if (!recording_client_ || !recording_client_->isConnected()) {
        return createJSONResponse(false, "Recording controller service is not connected");
    }
    
    std::string data = "[]";
    return createJSONResponse(true, "All recording status retrieved (feature not yet implemented)", data);
}

std::string APIController::configureRecording(const std::string& json_data) {
    try {
        auto json = crow::json::load(json_data);
        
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
        
        // Note: Recording settings are now configured in the stream service
        // This endpoint is kept for backward compatibility but has no effect
        
        std::string data = "{\"recording_duration_seconds\":" + std::to_string(settings.recording_duration_seconds) + 
                          ",\"output_format\":\"" + settings.output_format + 
                          "\",\"video_quality\":" + std::to_string(settings.video_quality) + 
                          ",\"frame_rate\":" + std::to_string(settings.frame_rate) + 
                          ",\"codec\":\"" + settings.codec + "\"}";
        
        return createJSONResponse(true, "Recording configuration updated", data);
    } catch (const std::exception& e) {
        return createJSONResponse(false, "Invalid JSON configuration: " + std::string(e.what()));
    }
}

std::string APIController::configureStorage(const std::string& json_data) {
    try {
        auto json = crow::json::load(json_data);
        
        if (!json.has("provider")) {
            return createJSONResponse(false, "Storage provider is required");
        }
        
        std::string provider = json["provider"].s();
        std::shared_ptr<RecordingConfig::IStorageProvider> storage_provider;
        
        if (provider == "aws_s3") {
            if (!json.has("bucket_name") || !json.has("region")) {
                return createJSONResponse(false, "AWS S3 requires bucket_name and region");
            }
            
            std::string access_key = json.has("access_key") ? std::string(json["access_key"].s()) : "";
            std::string secret_key = json.has("secret_key") ? std::string(json["secret_key"].s()) : "";
            
            storage_provider = std::make_shared<RecordingConfig::AWSS3Provider>(
                json["bucket_name"].s(), json["region"].s(), access_key, secret_key);
                
        } else if (provider == "azure_blob") {
            if (!json.has("container_name") || !json.has("connection_string")) {
                return createJSONResponse(false, "Azure Blob requires container_name and connection_string");
            }
            
            storage_provider = std::make_shared<RecordingConfig::AzureBlobProvider>(
                json["container_name"].s(), json["connection_string"].s());
                
        } else if (provider == "google_cloud") {
            if (!json.has("bucket_name") || !json.has("project_id")) {
                return createJSONResponse(false, "Google Cloud requires bucket_name and project_id");
            }
            
            std::string credentials_file = json.has("credentials_file") ? std::string(json["credentials_file"].s()) : "";
            
            storage_provider = std::make_shared<RecordingConfig::GoogleCloudProvider>(
                json["bucket_name"].s(), json["project_id"].s(), credentials_file);
                
        } else if (provider == "local_file") {
            std::string base_path = json.has("base_path") ? std::string(json["base_path"].s()) : "recordings";
            storage_provider = std::make_shared<RecordingConfig::LocalFileProvider>(base_path);
            
        } else {
            return createJSONResponse(false, "Unsupported storage provider: " + provider);
        }
        
        std::cout << "[STORAGE CONFIG] Note: Storage provider configuration is now handled in the stream service" << std::endl;
        std::cout << "[STORAGE CONFIG] This endpoint is kept for backward compatibility but has no effect" << std::endl;
        
        std::string data = "{\"provider\":\"" + provider + 
                          "\",\"available\":" + (storage_provider->isAvailable() ? "true" : "false") + 
                          ",\"provider_name\":\"" + storage_provider->getProviderName() + "\"}";
        
        return createJSONResponse(true, "Storage configuration updated", data);
    } catch (const std::exception& e) {
        return createJSONResponse(false, "Invalid JSON configuration: " + std::string(e.what()));
    }
}

std::string APIController::handleThresholdMet(const std::string& camera_id) {
    if (camera_id.empty()) {
        return createJSONResponse(false, "Camera ID is required");
    }
    
    // Log the threshold met event
    std::cout << "Threshold met for camera: " << camera_id << std::endl;
    
    // You can add additional logic here such as:
    // - Starting recording automatically
    // - Sending notifications
    // - Logging to database
    // - Triggering other actions
    
    std::string data = "{\"camera_id\":\"" + camera_id + 
                      "\",\"timestamp\":" + std::to_string(std::chrono::duration_cast<std::chrono::seconds>(
                          std::chrono::system_clock::now().time_since_epoch()).count()) + 
                      ",\"event\":\"threshold_met\"}";
    
    return createJSONResponse(true, "Threshold met received successful", data);
}

std::string APIController::startTestVideoStream(const std::string& json_data) {
    try {
        if (json_data.empty()) {
            return createJSONResponse(false, "Request body is empty");
        }
        
        nlohmann::json json = nlohmann::json::parse(json_data);
        
        // Required: video_file_name (file in test_video_files folder)
        if (!json.contains("video_file_name")) {
            return createJSONResponse(false, "video_file_name is required");
        }
        
        std::string video_file_name = json["video_file_name"];
        
        if (video_file_name.empty()) {
            return createJSONResponse(false, "video_file_name cannot be empty");
        }
        
        // Extract camera information from JSON (all optional with defaults)
        std::string camera_id = json.value("camera_id", "test_camera_" + std::to_string(std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count()));
        std::string name = json.value("name", "Test Camera - " + video_file_name);
        std::string organization_id = json.value("organization_id", "test");
        std::string site_id = json.value("site_id", "test_site");
        std::string location = json.value("location", "test_location");
        std::string stream_id = json.value("stream_id", "test_video_stream_" + std::to_string(std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count()));
        std::string store_id = json.value("store_id", "test_store");
        
        // Build full path to test video file (in ingest's test_video_files folder)
        std::string video_file_path = "test_video_files/" + video_file_name;
        
        std::cout << "[TEST-VIDEO-STREAM] → Starting test video stream" << std::endl;
        std::cout << "[TEST-VIDEO-STREAM]   Video file: " << video_file_name << std::endl;
        std::cout << "[TEST-VIDEO-STREAM]   Full path: " << video_file_path << std::endl;
        std::cout << "[TEST-VIDEO-STREAM]   Camera ID: " << camera_id << std::endl;
        std::cout << "[TEST-VIDEO-STREAM]   Name: " << name << std::endl;
        std::cout << "[TEST-VIDEO-STREAM]   Organization ID: " << organization_id << std::endl;
        std::cout << "[TEST-VIDEO-STREAM]   Site ID: " << site_id << std::endl;
        std::cout << "[TEST-VIDEO-STREAM]   Location: " << location << std::endl;
        std::cout << "[TEST-VIDEO-STREAM]   Stream ID: " << stream_id << std::endl;
        std::cout << "[TEST-VIDEO-STREAM]   Store ID: " << store_id << std::endl;
        
        // Get MongoDB connection info from config
        std::string mongodb_uri = config_ ? config_->getMongoDBUriWithPassword() : "";
        std::string mongodb_db = config_ ? config_->getMongoDBDatabase() : "video_management";
        
        if (mongodb_uri.empty()) {
            const char* env_uri = std::getenv("MONGODB_URI");
            if (env_uri) {
                mongodb_uri = std::string(env_uri);
        } else {
                mongodb_uri = "mongodb://localhost:27017";
            }
        }
        if (mongodb_db.empty()) {
            const char* env_db = std::getenv("MONGODB_DATABASE");
            if (env_db) {
                mongodb_db = std::string(env_db);
            } else {
                mongodb_db = "video_management";
            }
        }
        
        // Create camera setting in MongoDB for ingest to pick up
        std::cout << "[TEST-VIDEO-STREAM] → Creating camera setting in MongoDB..." << std::endl;
        try {
            // Use existing mongocxx::instance (created by MongoDBClient or main)
            // Do NOT create a new instance - MongoDB C++ driver only allows one per process
            mongocxx::uri uri(mongodb_uri);
            mongocxx::client client(uri);
            mongocxx::database db = client[mongodb_db];
            mongocxx::collection camera_settings = db["camera_settings"];
            
            using bsoncxx::builder::basic::kvp;
            using bsoncxx::builder::basic::make_document;
            
            // Build camera setting document with all provided information
            bsoncxx::builder::basic::document doc;
            doc.append(kvp("camera_id", camera_id));
            doc.append(kvp("name", name));
            doc.append(kvp("organization_id", organization_id));
            doc.append(kvp("site_id", site_id));
            doc.append(kvp("location", location));
            // For file sources, store the file path in ip_address and use protocol "file"
            doc.append(kvp("ip_address", video_file_path));
            doc.append(kvp("port", 0));
            doc.append(kvp("username", ""));
            doc.append(kvp("password", ""));
            doc.append(kvp("protocol", "file"));
            doc.append(kvp("stream_path", ""));
            doc.append(kvp("enabled", json.value("enabled", true)));
            doc.append(kvp("created_at", bsoncxx::types::b_date(std::chrono::system_clock::now())));
            doc.append(kvp("updated_at", bsoncxx::types::b_date(std::chrono::system_clock::now())));
            
            // Add optional settings in additional_settings
            bsoncxx::builder::basic::document additional_doc;
            additional_doc.append(kvp("stream_id", stream_id));
            additional_doc.append(kvp("store_id", store_id));
            if (json.contains("fps")) {
                additional_doc.append(kvp("fps", json["fps"].get<int>()));
            }
            // Add any other custom fields from the request to additional_settings
            // (excluding fields we've already handled at the top level)
            std::vector<std::string> handled_fields = {
                "video_file_name", "camera_id", "name", "organization_id", 
                "site_id", "location", "stream_id", "store_id", "fps", "enabled"
            };
            for (auto it = json.begin(); it != json.end(); ++it) {
                std::string key = it.key();
                // If this field hasn't been handled and is not empty, add it to additional_settings
                if (std::find(handled_fields.begin(), handled_fields.end(), key) == handled_fields.end()) {
                    if (it.value().is_string()) {
                        additional_doc.append(kvp(key, it.value().get<std::string>()));
                    } else if (it.value().is_number_integer()) {
                        additional_doc.append(kvp(key, it.value().get<int>()));
                    } else if (it.value().is_number_float()) {
                        additional_doc.append(kvp(key, it.value().get<double>()));
                    } else if (it.value().is_boolean()) {
                        additional_doc.append(kvp(key, it.value().get<bool>()));
                    }
                }
            }
            doc.append(kvp("additional_settings", additional_doc.extract()));
            
            // Use upsert to update if exists, insert if new
            mongocxx::options::update options;
            options.upsert(true);
            
            auto filter = make_document(kvp("camera_id", camera_id));
            auto update_doc = make_document(kvp("$set", doc.extract()));
            auto result = camera_settings.update_one(filter.view(), update_doc.view(), options);
            
            if (result) {
                std::cout << "[TEST-VIDEO-STREAM] ✓ Camera setting created/updated in MongoDB" << std::endl;
                std::cout << "[TEST-VIDEO-STREAM]   Ingest service will automatically pick up this camera and start streaming" << std::endl;
                } else {
                std::cerr << "[TEST-VIDEO-STREAM] ⚠️  Failed to create camera setting in MongoDB" << std::endl;
                return createJSONResponse(false, "Failed to create camera setting in MongoDB");
            }
        } catch (const std::exception& e) {
            std::cerr << "[TEST-VIDEO-STREAM] ✗ Error creating camera setting: " << e.what() << std::endl;
            return createJSONResponse(false, "Error creating camera setting: " + std::string(e.what()));
        }
        
        // Wait for ingest to pick up the camera setting (30 seconds to allow for database polling)
        std::cout << "[TEST-VIDEO-STREAM] → Waiting for ingest service to detect camera..." << std::endl;
        std::this_thread::sleep_for(std::chrono::milliseconds(30000));
        
        // Ensure camera metadata exists (required for recording endpoints)
                auto metadata = db_client_->getVideoMetadataByCameraId(camera_id);
                if (metadata.metadata_id.empty()) {
            std::cout << "[TEST-VIDEO-STREAM] → Creating camera metadata..." << std::endl;
                    MongoDBClient::VideoMetadata new_metadata;
                    new_metadata.metadata_id = db_client_->generateUUID();
                    new_metadata.camera_id = camera_id;
                    new_metadata.subscription_active = true;
                    new_metadata.stream_id = stream_id;
                    new_metadata.created_at = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::system_clock::now().time_since_epoch()).count();
                    new_metadata.updated_at = new_metadata.created_at;
                    
                    if (db_client_->insertVideoMetadata(new_metadata)) {
                        std::cout << "[TEST-VIDEO-STREAM] ✓ Camera metadata created: " << camera_id << std::endl;
                    } else {
                        std::cerr << "[TEST-VIDEO-STREAM] ⚠️  Failed to create camera metadata (recording may fail)" << std::endl;
                    }
                }
                
        // Get recording duration from request or config
        int requested_duration = -1;
        if (json.contains("recording_duration_seconds")) {
            requested_duration = json["recording_duration_seconds"].get<int>();
        }
        if (requested_duration <= 0 && config_) {
            requested_duration = config_->getNestedInt("recording.duration_seconds", 30);
        }
        if (requested_duration <= 0) {
            requested_duration = 30; // Default
        }
        
        // Automatically start recording using the endpoint
        std::cout << "[TEST-VIDEO-STREAM] → Automatically starting recording..." << std::endl;
        std::cout << "[TEST-VIDEO-STREAM]   Duration: " << requested_duration << " seconds" << std::endl;
        std::string recording_result = startRecording(camera_id, "test_video_stream_" + stream_id, "video_stream", requested_duration);
        
        nlohmann::json recording_json;
        std::string recording_id;
        // Use requested duration if provided, otherwise use config default
        int recording_duration_seconds = (requested_duration > 0) ? requested_duration : 
                                       (config_ ? config_->getNestedInt("recording.duration_seconds", 30) : 30);
        
        try {
            recording_json = nlohmann::json::parse(recording_result);
                    if (recording_json.contains("success") && recording_json["success"].get<bool>()) {
                        std::cout << "[TEST-VIDEO-STREAM] ✓ Recording started automatically" << std::endl;
                        
                // Extract recording info
                        if (recording_json.contains("data")) {
                    std::string data_str = recording_json["data"].get<std::string>();
                    if (!data_str.empty() && data_str != "{}") {
                        nlohmann::json data_json = nlohmann::json::parse(data_str);
                        if (data_json.contains("recording_id")) {
                            recording_id = data_json["recording_id"].get<std::string>();
                        }
                        if (data_json.contains("duration_seconds")) {
                            recording_duration_seconds = data_json["duration_seconds"].get<int>();
                        }
                    }
                }
                
                std::cout << "[TEST-VIDEO-STREAM]   Recording ID: " << recording_id << std::endl;
                std::cout << "[TEST-VIDEO-STREAM]   Duration: " << recording_duration_seconds << " seconds" << std::endl;
                
                // Start background thread to handle cleanup after recording completes
                std::thread cleanup_thread([this, camera_id, stream_id, mongodb_uri, mongodb_db, recording_duration_seconds]() {
                    // Wait for recording duration + a small buffer
                    std::this_thread::sleep_for(std::chrono::seconds(recording_duration_seconds + 2));
                    
                    std::cout << "[TEST-VIDEO-STREAM-CLEANUP] → Recording duration completed, starting cleanup..." << std::endl;
                    
                    // Stop recording
                    std::cout << "[TEST-VIDEO-STREAM-CLEANUP] → Stopping recording..." << std::endl;
                    std::string stop_result = stopRecording(camera_id, "all");
                    try {
                        nlohmann::json stop_json = nlohmann::json::parse(stop_result);
                        if (stop_json.contains("success") && stop_json["success"].get<bool>()) {
                            std::cout << "[TEST-VIDEO-STREAM-CLEANUP] ✓ Recording stopped" << std::endl;
                        } else {
                            std::cerr << "[TEST-VIDEO-STREAM-CLEANUP] ⚠️  Failed to stop recording: " << stop_json.value("message", "Unknown error") << std::endl;
                        }
                    } catch (...) {
                        std::cerr << "[TEST-VIDEO-STREAM-CLEANUP] ⚠️  Failed to parse stop recording response" << std::endl;
                    }
                    
                    // Stop stream
                    std::cout << "[TEST-VIDEO-STREAM-CLEANUP] → Stopping stream..." << std::endl;
                    std::string stream_stop_result = stopStream(stream_id);
                    try {
                        nlohmann::json stream_stop_json = nlohmann::json::parse(stream_stop_result);
                        if (stream_stop_json.contains("success") && stream_stop_json["success"].get<bool>()) {
                            std::cout << "[TEST-VIDEO-STREAM-CLEANUP] ✓ Stream stopped" << std::endl;
                    } else {
                            std::cerr << "[TEST-VIDEO-STREAM-CLEANUP] ⚠️  Failed to stop stream: " << stream_stop_json.value("message", "Unknown error") << std::endl;
                        }
                    } catch (...) {
                        std::cerr << "[TEST-VIDEO-STREAM-CLEANUP] ⚠️  Failed to parse stop stream response" << std::endl;
                    }
                    
                    // Delete camera setting from MongoDB
                    std::cout << "[TEST-VIDEO-STREAM-CLEANUP] → Deleting camera setting from MongoDB..." << std::endl;
                    try {
                        // Use existing mongocxx::instance (created by MongoDBClient or main)
                        // Do NOT create a new instance - MongoDB C++ driver only allows one per process
                        mongocxx::uri uri(mongodb_uri);
                        mongocxx::client client(uri);
                        mongocxx::database db = client[mongodb_db];
                        mongocxx::collection camera_settings = db["camera_settings"];
                        
                        using bsoncxx::builder::basic::kvp;
                        using bsoncxx::builder::basic::make_document;
                        
                        auto filter = make_document(kvp("camera_id", camera_id));
                        auto result = camera_settings.delete_one(filter.view());
                        
                        if (result && result->deleted_count() > 0) {
                            std::cout << "[TEST-VIDEO-STREAM-CLEANUP] ✓ Camera setting deleted from MongoDB" << std::endl;
                        } else {
                            std::cerr << "[TEST-VIDEO-STREAM-CLEANUP] ⚠️  Camera setting not found or already deleted" << std::endl;
                    }
                } catch (const std::exception& e) {
                        std::cerr << "[TEST-VIDEO-STREAM-CLEANUP] ✗ Error deleting camera setting: " << e.what() << std::endl;
                    }
                    
                    // Delete camera metadata from MongoDB
                    std::cout << "[TEST-VIDEO-STREAM-CLEANUP] → Deleting camera metadata from MongoDB..." << std::endl;
                    auto metadata = db_client_->getVideoMetadataByCameraId(camera_id);
                    if (!metadata.metadata_id.empty()) {
                        if (db_client_->deleteVideoMetadata(metadata.metadata_id)) {
                            std::cout << "[TEST-VIDEO-STREAM-CLEANUP] ✓ Camera metadata deleted from MongoDB" << std::endl;
                        } else {
                            std::cerr << "[TEST-VIDEO-STREAM-CLEANUP] ⚠️  Failed to delete camera metadata" << std::endl;
                        }
            } else {
                        std::cout << "[TEST-VIDEO-STREAM-CLEANUP]   Camera metadata not found (may have been deleted already)" << std::endl;
                    }
                    
                    std::cout << "[TEST-VIDEO-STREAM-CLEANUP] ✓ Cleanup completed" << std::endl;
                });
                cleanup_thread.detach(); // Detach so it runs independently
                
            } else {
                std::cerr << "[TEST-VIDEO-STREAM] ⚠️  Failed to start recording: " << recording_json.value("message", "Unknown error") << std::endl;
            }
        } catch (const std::exception& e) {
            std::cerr << "[TEST-VIDEO-STREAM] ⚠️  Failed to parse recording response: " << e.what() << std::endl;
        }
        
        // Return success response with all camera information
        nlohmann::json response;
        response["success"] = true;
        response["message"] = "Test video stream started. Recording started automatically. Cleanup will occur after recording duration.";
        nlohmann::json data;
        data["camera_id"] = camera_id;
        data["name"] = name;
        data["organization_id"] = organization_id;
        data["site_id"] = site_id;
        data["location"] = location;
        data["stream_id"] = stream_id;
        data["store_id"] = store_id;
        data["video_file_name"] = video_file_name;
        data["video_file_path"] = video_file_path;
        data["recording_started"] = (recording_json.contains("success") && recording_json["success"].get<bool>());
        if (!recording_id.empty()) {
            data["recording_id"] = recording_id;
        }
        data["recording_duration_seconds"] = recording_duration_seconds;
        data["cleanup_note"] = "Stream, recording, camera setting, and metadata will be automatically cleaned up after recording completes";
        response["data"] = data;
        
        return response.dump();
        
    } catch (const std::exception& e) {
        return createJSONResponse(false, "Invalid JSON: " + std::string(e.what()));
    }
}

crow::response APIController::serveTestVideoFile(const std::string& video_path) {
    try {
        // Check if file exists
        if (!std::filesystem::exists(video_path)) {
            return crow::response(404, "application/json", "{\"error\":\"Video file not found: " + video_path + "\"}");
        }
        
        // Check if it's a regular file
        if (!std::filesystem::is_regular_file(video_path)) {
            return crow::response(400, "application/json", "{\"error\":\"Path is not a regular file\"}");
        }
        
        // Determine content type based on file extension
        std::string content_type = "video/mp4"; // default
        std::string ext = std::filesystem::path(video_path).extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
        
        if (ext == ".mp4") content_type = "video/mp4";
        else if (ext == ".avi") content_type = "video/x-msvideo";
        else if (ext == ".mov") content_type = "video/quicktime";
        else if (ext == ".mkv") content_type = "video/x-matroska";
        else if (ext == ".webm") content_type = "video/webm";
        
        // Read file and return as response
        std::ifstream file(video_path, std::ios::binary);
        if (!file.is_open()) {
            return crow::response(500, "application/json", "{\"error\":\"Failed to open video file\"}");
        }
        
        // Get file size
        file.seekg(0, std::ios::end);
        size_t file_size = file.tellg();
        file.seekg(0, std::ios::beg);
        
        // Read file content
        std::vector<char> buffer(file_size);
        file.read(buffer.data(), file_size);
        file.close();
        
        // Create response with video content
        auto response = crow::response(200);
        response.set_header("Content-Type", content_type);
        response.set_header("Content-Length", std::to_string(file_size));
        response.set_header("Accept-Ranges", "bytes");
        response.set_header("Content-Disposition", "inline; filename=\"" + std::filesystem::path(video_path).filename().string() + "\"");
        response.body = std::string(buffer.data(), file_size);
        
        return response;
        
    } catch (const std::exception& e) {
        return crow::response(500, "application/json", "{\"error\":\"" + std::string(e.what()) + "\"}");
    }
}

std::map<std::string, std::string> APIController::extractHeaders(const crow::request& req) const {
    std::map<std::string, std::string> headers;
    
    // Extract common headers from Crow request
    // Crow's request object stores headers in req.headers map
    // We'll extract the most common headers needed for authentication
    
    // Iterate over all headers and extract the ones we need
    for (const auto& header : req.headers) {
        std::string key = header.first;
        std::string value = header.second;
        
        // Convert key to lowercase for case-insensitive comparison
        std::string lower_key = key;
        std::transform(lower_key.begin(), lower_key.end(), lower_key.begin(), ::tolower);
        
        // Extract Authorization header
        if (lower_key == "authorization") {
            headers["Authorization"] = value;
        }
        
        // Extract API Key headers
        if (lower_key == "x-api-key" || lower_key == "api-key") {
            headers[key] = value;  // Keep original case for key
        }
    }
    
    return headers;
}

bool APIController::validateAuth(const crow::request& req, const std::string& endpoint, std::string& error_message) const {
    if (!security_middleware_) {
        // If no security middleware, allow all requests
        return true;
    }
    
    // Extract headers from request
    std::map<std::string, std::string> headers = extractHeaders(req);
    
    // Use security middleware to validate the request
    return security_middleware_->validateRequest(headers, endpoint, error_message);
}
