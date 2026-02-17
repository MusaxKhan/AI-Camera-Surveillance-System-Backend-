#pragma once

#include <string>
#include <vector>
#include <map>
#include <atomic>
#include <thread>
#include <mutex>
#include <chrono>
#include <memory>
#include <curl/curl.h>
#include <nlohmann/json.hpp>
#include <mongocxx/client.hpp>
#include <mongocxx/instance.hpp>
#include <mongocxx/uri.hpp>
#include <bsoncxx/builder/basic/document.hpp>
#include <bsoncxx/builder/basic/kvp.hpp>
#include <bsoncxx/json.hpp>

struct CameraInfo {
    std::string camera_id;
    std::string name;
    std::string organization_id;
    std::string site_id;
    std::string location;
    std::string ip_address;
    int port;
    std::string username;
    std::string password;
    std::string protocol;  // rtsp, http, etc.
    std::string stream_path;
    bool enabled;
    std::map<std::string, std::string> additional_settings;
};

class CameraPoller {
public:
    CameraPoller();
    ~CameraPoller();

    bool initialize(const std::string& api_url, 
                   const std::string& api_key,
                   const std::string& mongodb_uri,
                   const std::string& mongodb_database,
                   int poll_interval_seconds = 3600);
    
    void start();
    void stop();
    bool isRunning() const;
    
    // Get list of cameras that need to be ingested (from in-memory cache)
    std::vector<CameraInfo> getCamerasToIngest();
    
    // Get list of cameras directly from MongoDB that need to be ingested
    std::vector<CameraInfo> getCamerasFromMongoDB();
    
    // Mark camera as being ingested
    void markCameraIngesting(const std::string& camera_id, bool ingesting);

private:
    void pollLoop();
    bool fetchCamerasFromAPI();
    bool storeCameraInMongoDB(const CameraInfo& camera);
    bool isCameraInMongoDB(const std::string& camera_id);
    CameraInfo parseCameraFromJSON(const nlohmann::json& camera_json);
    std::string buildCameraSourceURL(const CameraInfo& camera);
    
    static size_t writeCallback(void* contents, size_t size, size_t nmemb, std::string* userp);
    
    std::string api_url_;
    std::string api_key_;
    std::string mongodb_uri_;
    std::string mongodb_database_;
    int poll_interval_seconds_;
    
    std::atomic<bool> running_;
    std::thread poll_thread_;
    std::mutex cameras_mutex_;
    std::vector<CameraInfo> cameras_;
    std::map<std::string, bool> camera_ingesting_status_;  // camera_id -> is_ingesting
    
    CURL* curl_handle_;
    mongocxx::client* mongo_client_;
    mongocxx::database mongo_database_;
    mongocxx::collection camera_settings_collection_;
};


