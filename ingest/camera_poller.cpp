#include "camera_poller.h"
#include <iostream>
#include <sstream>
#include <algorithm>
#include <bsoncxx/types.hpp>

CameraPoller::CameraPoller() 
    : poll_interval_seconds_(3600)
    , running_(false)
    , curl_handle_(nullptr)
    , mongo_client_(nullptr)
{
}

CameraPoller::~CameraPoller() {
    stop();
    if (curl_handle_) {
        curl_easy_cleanup(curl_handle_);
    }
    if (mongo_client_) {
        delete mongo_client_;
    }
}

bool CameraPoller::initialize(const std::string& api_url,
                              const std::string& api_key,
                              const std::string& mongodb_uri,
                              const std::string& mongodb_database,
                              int poll_interval_seconds) {
    api_url_ = api_url;
    api_key_ = api_key;
    mongodb_uri_ = mongodb_uri;
    mongodb_database_ = mongodb_database;
    poll_interval_seconds_ = poll_interval_seconds;
    
    // Initialize CURL
    curl_global_init(CURL_GLOBAL_ALL);
    curl_handle_ = curl_easy_init();
    if (!curl_handle_) {
        std::cerr << "[CAMERA-POLLER] ✗ Failed to initialize CURL" << std::endl;
        return false;
    }
    
    // Initialize MongoDB
    try {
        mongocxx::uri uri(mongodb_uri_);
        mongo_client_ = new mongocxx::client(uri);
        mongo_database_ = (*mongo_client_)[mongodb_database_];
        camera_settings_collection_ = mongo_database_["camera_settings"];
        std::cout << "[CAMERA-POLLER] ✓ Initialized MongoDB connection" << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "[CAMERA-POLLER] ✗ Failed to initialize MongoDB: " << e.what() << std::endl;
        return false;
    }
    
    std::cout << "[CAMERA-POLLER] ✓ Initialized" << std::endl;
    std::cout << "[CAMERA-POLLER]   API URL: " << api_url_ << std::endl;
    std::cout << "[CAMERA-POLLER]   Poll Interval: " << poll_interval_seconds_ << " seconds" << std::endl;
    
    return true;
}

void CameraPoller::start() {
    if (running_) {
        return;
    }
    
    running_ = true;
    poll_thread_ = std::thread(&CameraPoller::pollLoop, this);
    std::cout << "[CAMERA-POLLER] → Started polling thread" << std::endl;
}

void CameraPoller::stop() {
    if (!running_) {
        return;
    }
    
    running_ = false;
    if (poll_thread_.joinable()) {
        poll_thread_.join();
    }
    std::cout << "[CAMERA-POLLER] ✓ Stopped" << std::endl;
}

bool CameraPoller::isRunning() const {
    return running_;
}

std::vector<CameraInfo> CameraPoller::getCamerasToIngest() {
    std::lock_guard<std::mutex> lock(cameras_mutex_);
    std::vector<CameraInfo> cameras_to_ingest;
    
    for (const auto& camera : cameras_) {
        if (camera.enabled) {
            auto it = camera_ingesting_status_.find(camera.camera_id);
            bool is_ingesting = (it != camera_ingesting_status_.end() && it->second);
            if (!is_ingesting) {
                cameras_to_ingest.push_back(camera);
            }
        }
    }
    
    return cameras_to_ingest;
}

std::vector<CameraInfo> CameraPoller::getCamerasFromMongoDB() {
    std::vector<CameraInfo> cameras_to_ingest;
    
    if (!mongo_client_) {
        std::cerr << "[CAMERA-POLLER] ✗ MongoDB client not initialized" << std::endl;
        return cameras_to_ingest;
    }
    
    try {
        using bsoncxx::builder::basic::make_document;
        using bsoncxx::builder::basic::kvp;
        
        std::cout << "[CAMERA-POLLER] 🔍 Querying MongoDB for enabled cameras..." << std::endl;
        
        // Query for enabled cameras
        auto filter = make_document(kvp("enabled", true));
        auto cursor = camera_settings_collection_.find(filter.view());
        
        std::lock_guard<std::mutex> lock(cameras_mutex_);
        
        int total_found = 0;
        int file_protocol_count = 0;
        
        for (auto&& doc : cursor) {
            total_found++;
            try {
                CameraInfo camera;
                
                // Parse camera from MongoDB document
                if (doc["camera_id"]) {
                    camera.camera_id = std::string(doc["camera_id"].get_string().value);
                }
                if (doc["name"]) {
                    camera.name = std::string(doc["name"].get_string().value);
                }
                if (doc["organization_id"]) {
                    camera.organization_id = std::string(doc["organization_id"].get_string().value);
                }
                if (doc["site_id"]) {
                    camera.site_id = std::string(doc["site_id"].get_string().value);
                }
                if (doc["location"]) {
                    camera.location = std::string(doc["location"].get_string().value);
                }
                if (doc["ip_address"]) {
                    camera.ip_address = std::string(doc["ip_address"].get_string().value);
                }
                if (doc["port"]) {
                    camera.port = doc["port"].get_int32().value;
                }
                if (doc["username"]) {
                    camera.username = std::string(doc["username"].get_string().value);
                }
                if (doc["password"]) {
                    camera.password = std::string(doc["password"].get_string().value);
                }
                if (doc["protocol"]) {
                    camera.protocol = std::string(doc["protocol"].get_string().value);
                }
                if (doc["stream_path"]) {
                    camera.stream_path = std::string(doc["stream_path"].get_string().value);
                }
                if (doc["enabled"]) {
                    camera.enabled = doc["enabled"].get_bool().value;
                }
                
                // Parse additional_settings if present
                if (doc["additional_settings"] && doc["additional_settings"].type() == bsoncxx::type::k_document) {
                    auto additional_doc = doc["additional_settings"].get_document().view();
                    for (auto&& elem : additional_doc) {
                        if (elem.type() == bsoncxx::type::k_string) {
                            camera.additional_settings[std::string(elem.key())] = std::string(elem.get_string().value);
                        }
                    }
                }
                
                // Check if camera is already being ingested
                auto it = camera_ingesting_status_.find(camera.camera_id);
                bool is_ingesting = (it != camera_ingesting_status_.end() && it->second);
                
                // Log camera details, especially for file protocol
                if (camera.protocol == "file") {
                    std::cout << "[CAMERA-POLLER] 📁 Found file protocol camera:" << std::endl;
                    std::cout << "[CAMERA-POLLER]   Camera ID: " << camera.camera_id << std::endl;
                    std::cout << "[CAMERA-POLLER]   Name: " << camera.name << std::endl;
                    std::cout << "[CAMERA-POLLER]   File path: " << camera.ip_address << std::endl;
                    std::cout << "[CAMERA-POLLER]   Already ingesting: " << (is_ingesting ? "yes" : "no") << std::endl;
                    file_protocol_count++;
                }
                
                if (!is_ingesting && camera.enabled) {
                    cameras_to_ingest.push_back(camera);
                    std::cout << "[CAMERA-POLLER]   ✓ Added to ingest queue: " << camera.camera_id << std::endl;
                } else if (is_ingesting) {
                    std::cout << "[CAMERA-POLLER]   ⏭️  Skipping (already ingesting): " << camera.camera_id << std::endl;
                }
            } catch (const std::exception& e) {
                std::cerr << "[CAMERA-POLLER] ⚠️  Failed to parse camera from MongoDB: " << e.what() << std::endl;
            }
        }
        
        std::cout << "[CAMERA-POLLER] 📊 MongoDB query complete:" << std::endl;
        std::cout << "[CAMERA-POLLER]   Total enabled cameras found: " << total_found << std::endl;
        std::cout << "[CAMERA-POLLER]   File protocol cameras: " << file_protocol_count << std::endl;
        std::cout << "[CAMERA-POLLER]   New cameras to ingest: " << cameras_to_ingest.size() << std::endl;
        
        if (!cameras_to_ingest.empty()) {
            std::cout << "[CAMERA-POLLER] → Found " << cameras_to_ingest.size() << " new cameras in MongoDB to ingest" << std::endl;
        }
    } catch (const std::exception& e) {
        std::cerr << "[CAMERA-POLLER] ✗ Error reading cameras from MongoDB: " << e.what() << std::endl;
    }
    
    return cameras_to_ingest;
}

void CameraPoller::markCameraIngesting(const std::string& camera_id, bool ingesting) {
    std::lock_guard<std::mutex> lock(cameras_mutex_);
    camera_ingesting_status_[camera_id] = ingesting;
}

void CameraPoller::pollLoop() {
    // Poll immediately on start
    fetchCamerasFromAPI();
    
    while (running_) {
        std::this_thread::sleep_for(std::chrono::seconds(poll_interval_seconds_));
        
        if (!running_) {
            break;
        }
        
        std::cout << "[CAMERA-POLLER] → Polling cameras from API..." << std::endl;
        fetchCamerasFromAPI();
    }
}

bool CameraPoller::fetchCamerasFromAPI() {
    if (!curl_handle_) {
        return false;
    }
    
    // Reset CURL handle
    curl_easy_reset(curl_handle_);
    
    // Set URL
    curl_easy_setopt(curl_handle_, CURLOPT_URL, api_url_.c_str());
    
    // Set timeout
    curl_easy_setopt(curl_handle_, CURLOPT_TIMEOUT, 30L);
    
    // Set SSL verification (enable for production)
    curl_easy_setopt(curl_handle_, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl_handle_, CURLOPT_SSL_VERIFYHOST, 2L);
    
    // Set up response handling
    std::string response_body;
    curl_easy_setopt(curl_handle_, CURLOPT_WRITEFUNCTION, writeCallback);
    curl_easy_setopt(curl_handle_, CURLOPT_WRITEDATA, &response_body);
    
    // Add Authorization header if API key is provided
    struct curl_slist* headers = nullptr;
    if (!api_key_.empty()) {
        std::string auth_header = "Authorization: Bearer " + api_key_;
        headers = curl_slist_append(headers, auth_header.c_str());
        curl_easy_setopt(curl_handle_, CURLOPT_HTTPHEADER, headers);
    }
    
    // Execute request
    CURLcode res = curl_easy_perform(curl_handle_);
    
    // Clean up headers
    if (headers) {
        curl_slist_free_all(headers);
    }
    
    if (res != CURLE_OK) {
        std::cerr << "[CAMERA-POLLER] ✗ Failed to fetch cameras: " << curl_easy_strerror(res) << std::endl;
        return false;
    }
    
    long response_code;
    curl_easy_getinfo(curl_handle_, CURLINFO_RESPONSE_CODE, &response_code);
    
    if (response_code != 200) {
        std::cerr << "[CAMERA-POLLER] ✗ API returned error: HTTP " << response_code << std::endl;
        return false;
    }
    
    // Parse JSON response
    try {
        nlohmann::json json_response = nlohmann::json::parse(response_body);
        
        if (!json_response.contains("items") || !json_response["items"].is_array()) {
            std::cerr << "[CAMERA-POLLER] ✗ Invalid response format: missing 'items' array" << std::endl;
            return false;
        }
        
        std::vector<CameraInfo> new_cameras;
        int new_camera_count = 0;
        
        for (const auto& camera_json : json_response["items"]) {
            try {
                CameraInfo camera = parseCameraFromJSON(camera_json);
                
                // Check if camera is new (not in MongoDB)
                if (!isCameraInMongoDB(camera.camera_id)) {
                    std::cout << "[CAMERA-POLLER] → New camera detected: " << camera.camera_id 
                              << " (" << camera.name << ")" << std::endl;
                    if (storeCameraInMongoDB(camera)) {
                        new_camera_count++;
                    }
                } else {
                    // Update existing camera settings
                    storeCameraInMongoDB(camera);
                }
                
                new_cameras.push_back(camera);
            } catch (const std::exception& e) {
                std::cerr << "[CAMERA-POLLER] ⚠️  Failed to parse camera: " << e.what() << std::endl;
            }
        }
        
        // Update cameras list
        {
            std::lock_guard<std::mutex> lock(cameras_mutex_);
            cameras_ = new_cameras;
        }
        
        std::cout << "[CAMERA-POLLER] ✓ Fetched " << new_cameras.size() << " cameras (" 
                  << new_camera_count << " new)" << std::endl;
        
        return true;
    } catch (const std::exception& e) {
        std::cerr << "[CAMERA-POLLER] ✗ Failed to parse JSON response: " << e.what() << std::endl;
        return false;
    }
}

bool CameraPoller::storeCameraInMongoDB(const CameraInfo& camera) {
    try {
        using bsoncxx::builder::basic::kvp;
        using bsoncxx::builder::basic::make_document;
        
        // Build the main document using a builder
        bsoncxx::builder::basic::document doc_builder;
        doc_builder.append(kvp("camera_id", camera.camera_id));
        doc_builder.append(kvp("name", camera.name));
        doc_builder.append(kvp("organization_id", camera.organization_id));
        doc_builder.append(kvp("site_id", camera.site_id));
        doc_builder.append(kvp("location", camera.location));
        doc_builder.append(kvp("ip_address", camera.ip_address));
        doc_builder.append(kvp("port", camera.port));
        doc_builder.append(kvp("username", camera.username));
        doc_builder.append(kvp("password", camera.password));
        doc_builder.append(kvp("protocol", camera.protocol));
        doc_builder.append(kvp("stream_path", camera.stream_path));
        doc_builder.append(kvp("enabled", camera.enabled));
        doc_builder.append(kvp("created_at", bsoncxx::types::b_date(std::chrono::system_clock::now())));
        doc_builder.append(kvp("updated_at", bsoncxx::types::b_date(std::chrono::system_clock::now())));
        
        // Add additional settings as a sub-document
        if (!camera.additional_settings.empty()) {
            bsoncxx::builder::basic::document additional_doc;
            for (const auto& [key, value] : camera.additional_settings) {
                additional_doc.append(kvp(key, value));
            }
            doc_builder.append(kvp("additional_settings", additional_doc.extract()));
        }
        
        // Use upsert to update if exists, insert if new
        mongocxx::options::update options;
        options.upsert(true);
        
        auto filter = make_document(kvp("camera_id", camera.camera_id));
        auto update_doc = make_document(kvp("$set", doc_builder.extract()));
        auto result = camera_settings_collection_.update_one(
            filter.view(),
            update_doc.view(),
            options
        );
        
        if (result) {
            return result->modified_count() > 0 || result->upserted_id().has_value();
        }
        return false;
    } catch (const std::exception& e) {
        std::cerr << "[CAMERA-POLLER] ✗ Failed to store camera in MongoDB: " << e.what() << std::endl;
        return false;
    }
}

bool CameraPoller::isCameraInMongoDB(const std::string& camera_id) {
    try {
        using bsoncxx::builder::basic::make_document;
        using bsoncxx::builder::basic::kvp;
        
        auto filter = make_document(kvp("camera_id", camera_id));
        auto result = camera_settings_collection_.find_one(filter.view());
        return result.has_value();
    } catch (const std::exception& e) {
        std::cerr << "[CAMERA-POLLER] ⚠️  Error checking camera in MongoDB: " << e.what() << std::endl;
        return false;
    }
}

CameraInfo CameraPoller::parseCameraFromJSON(const nlohmann::json& camera_json) {
    CameraInfo camera;
    
    // Extract basic fields
    camera.camera_id = camera_json.value("_id", "");
    camera.name = camera_json.value("name", "");
    camera.organization_id = camera_json.value("organizationId", "");
    camera.site_id = camera_json.value("siteId", "");
    camera.location = camera_json.value("location", "");
    
    // Extract IP and port (prefer cameraSetting if available)
    if (camera_json.contains("cameraSetting") && camera_json["cameraSetting"].is_object()) {
        const auto& setting = camera_json["cameraSetting"];
        camera.ip_address = setting.value("ipAddress", "");
        if (setting.contains("port") && setting["port"].is_number()) {
            camera.port = static_cast<int>(setting["port"].get<double>());
        }
        camera.username = setting.value("userName", "");
        camera.password = setting.value("password", "");
    } else {
        // Fallback to top-level fields
        camera.ip_address = camera_json.value("ip", "");
        if (camera_json.contains("port") && camera_json["port"].is_number()) {
            camera.port = static_cast<int>(camera_json["port"].get<double>());
        }
        camera.username = camera_json.value("username", "");
        camera.password = camera_json.value("password", "");
    }
    
    // Determine protocol from IP address or default to RTSP
    if (camera.ip_address.find("rtsp://") == 0) {
        camera.protocol = "rtsp";
    } else if (camera.ip_address.find("http://") == 0 || camera.ip_address.find("https://") == 0) {
        camera.protocol = "http";
    } else {
        camera.protocol = "rtsp";  // Default to RTSP for IP cameras
    }
    
    // Build stream path (default to common RTSP paths)
    camera.stream_path = "/live/av0";  // Default RTSP path
    
    // Extract status to determine if enabled
    std::string status = camera_json.value("status", "");
    camera.enabled = (status != "disabled" && status != "inactive");
    
    // Store additional settings
    if (camera_json.contains("tags") && camera_json["tags"].is_array()) {
        std::string tags_str;
        for (const auto& tag : camera_json["tags"]) {
            if (!tags_str.empty()) tags_str += ",";
            tags_str += tag.get<std::string>();
        }
        camera.additional_settings["tags"] = tags_str;
    }
    
    return camera;
}

std::string CameraPoller::buildCameraSourceURL(const CameraInfo& camera) {
    if (camera.protocol == "rtsp") {
        if (camera.username.empty() || camera.password.empty()) {
            return "rtsp://" + camera.ip_address + ":" + std::to_string(camera.port) + camera.stream_path;
        } else {
            return "rtsp://" + camera.username + ":" + camera.password + "@" + 
                   camera.ip_address + ":" + std::to_string(camera.port) + camera.stream_path;
        }
    } else if (camera.protocol == "http") {
        return camera.ip_address + ":" + std::to_string(camera.port) + camera.stream_path;
    } else {
        // Default to RTSP
        return "rtsp://" + camera.ip_address + ":" + std::to_string(camera.port) + camera.stream_path;
    }
}

size_t CameraPoller::writeCallback(void* contents, size_t size, size_t nmemb, std::string* userp) {
    size_t total_size = size * nmemb;
    userp->append((char*)contents, total_size);
    return total_size;
}

