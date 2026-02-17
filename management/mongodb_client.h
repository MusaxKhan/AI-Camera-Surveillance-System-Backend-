#pragma once

#include <string>
#include <vector>
#include <map>
#include <memory>
#include <functional>
#include <cstdint>

// Forward declarations for MongoDB
namespace mongo {
    class DBClientConnection;
}
// Note: BSONObj is used in return types, so we'll use a pointer or void* instead
// to avoid incomplete type issues

class MongoDBClient {
public:
    struct StreamRecord {
        std::string stream_id;
        std::string status;
        int64_t frame_count;
        double fps;
        int64_t start_time;
        std::map<std::string, std::string> metadata;
    };

    struct VideoMetadata {
        std::string metadata_id;  // UUID
        std::string camera_id;
        bool subscription_active;
        std::string stream_id;
        int64_t created_at;
        int64_t updated_at;
        std::map<std::string, std::string> setting;
    };

    struct CameraSettings {
        std::string camera_id;
        std::string name;
        std::string ip_address;
        int port;
        std::string protocol;  // rtsp, http, etc.
        std::string username;
        std::string password;
        std::string stream_path;  // e.g., "/live/av0"
        std::string resolution;   // e.g., "1920x1080"
        int fps;
        std::string codec;        // h264, h265, mjpeg, etc.
        bool enabled;
        std::map<std::string, std::string> additional_settings;
        int64_t created_at;
        int64_t updated_at;
    };

    using QueryCallback = std::function<void(const StreamRecord&)>;
    using MetadataCallback = std::function<void(const VideoMetadata&)>;
    using CameraSettingsCallback = std::function<void(const CameraSettings&)>;

    MongoDBClient();
    ~MongoDBClient();

    bool connect(const std::string& host, int port, const std::string& database);
    bool connect(const std::string& connection_uri, const std::string& database);
    void disconnect();
    bool isConnected() const;
    
    bool insertStreamRecord(const StreamRecord& record);
    bool updateStreamRecord(const std::string& stream_id, const StreamRecord& record);
    bool deleteStreamRecord(const std::string& stream_id);
    StreamRecord getStreamRecord(const std::string& stream_id);
    std::vector<StreamRecord> getAllStreamRecords();
    
    // Video metadata operations
    bool insertVideoMetadata(const VideoMetadata& metadata);
    bool updateVideoMetadata(const std::string& metadata_id, const VideoMetadata& metadata);
    bool deleteVideoMetadata(const std::string& metadata_id);
    VideoMetadata getVideoMetadata(const std::string& metadata_id);
    std::vector<VideoMetadata> getAllVideoMetadata();
    VideoMetadata getVideoMetadataByCameraId(const std::string& camera_id);
    
    // Camera settings operations
    bool insertCameraSettings(const CameraSettings& settings);
    bool updateCameraSettings(const std::string& camera_id, const CameraSettings& settings);
    bool deleteCameraSettings(const std::string& camera_id);
    CameraSettings getCameraSettings(const std::string& camera_id);
    std::vector<CameraSettings> getAllCameraSettings();
    std::vector<CameraSettings> getEnabledCameraSettings();
    
    void setQueryCallback(QueryCallback callback);
    void setMetadataCallback(MetadataCallback callback);
    void setCameraSettingsCallback(CameraSettingsCallback callback);

private:
    // Use void* to avoid incomplete type issues with std::unique_ptr
    // In a real implementation, this would be std::unique_ptr<mongo::DBClientConnection>
    void* connection_;  // Will be cast to mongo::DBClientConnection* when needed
    std::string database_name_;
    std::string collection_name_;
    std::string metadata_collection_name_;
    std::string camera_settings_collection_name_;
    QueryCallback query_callback_;
    MetadataCallback metadata_callback_;
    CameraSettingsCallback camera_settings_callback_;
    bool connected_;
    
    // BSON conversion methods - commented out due to incomplete type issues
    // These would be implemented with actual MongoDB driver
    // mongo::BSONObj recordToBSON(const StreamRecord& record);
    // StreamRecord bsonToRecord(const mongo::BSONObj& bson);
    // mongo::BSONObj metadataToBSON(const VideoMetadata& metadata);
    // VideoMetadata bsonToMetadata(const mongo::BSONObj& bson);
    // mongo::BSONObj cameraSettingsToBSON(const CameraSettings& settings);
    // CameraSettings bsonToCameraSettings(const mongo::BSONObj& bson);
    
public:
    // UUID generation utility (moved to public for use by API controller)
    std::string generateUUID();
}; 