#pragma once

#include <string>
#include <memory>
#include <functional>
#include <map>
#include <set>
#include <deque>
#include <chrono>
#include <thread>
#include <atomic>
#include <mutex>
#include <vector>

namespace RecordingConfig {
    
    class WasabiProvider;  // forward declare only

    // Configuration for recording settings
    struct RecordingSettings {
        int recording_duration_seconds = 30;  // Default 30 seconds
        std::string output_format = "mp4";    // Default output format
        int video_quality = 80;               // Video quality (0-100)
        int frame_rate = 25;                  // FPS for recording
        std::string codec = "h264";           // Video codec
    };
    
    // S3 Storage Interface - can be implemented with different cloud providers
    class IStorageProvider {
    public:
        virtual ~IStorageProvider() = default;
        
        // Upload video clip to storage
        virtual bool uploadVideoClip(const std::string& local_file_path, 
                                   const std::string& camera_id,
                                   const std::string& clip_name,
                                   std::string& remote_url) = 0;
        
        // Delete video clip from storage
        virtual bool deleteVideoClip(const std::string& remote_url) = 0;
        
        // Get storage provider info
        virtual std::string getProviderName() const = 0;
        
        // Check if storage is available
        virtual bool isAvailable() const = 0;
    };
    
    // AWS S3 Implementation
    class AWSS3Provider : public IStorageProvider {
    public:
        AWSS3Provider(const std::string& bucket_name, 
                     const std::string& region,
                     const std::string& access_key = "",
                     const std::string& secret_key = "");
        
        bool uploadVideoClip(const std::string& local_file_path, 
                           const std::string& camera_id,
                           const std::string& clip_name,
                           std::string& remote_url) override;
        
        bool deleteVideoClip(const std::string& remote_url) override;
        
        std::string getProviderName() const override { return "AWS S3"; }
        
        bool isAvailable() const override;
        
    private:
        std::string bucket_name_;
        std::string region_;
        std::string access_key_;
        std::string secret_key_;
        bool configured_;
    };
    
    // Azure Blob Storage Implementation
    class AzureBlobProvider : public IStorageProvider {
    public:
        AzureBlobProvider(const std::string& container_name,
                         const std::string& connection_string);
        
        bool uploadVideoClip(const std::string& local_file_path, 
                           const std::string& camera_id,
                           const std::string& clip_name,
                           std::string& remote_url) override;
        
        bool deleteVideoClip(const std::string& remote_url) override;
        
        std::string getProviderName() const override { return "Azure Blob Storage"; }
        
        bool isAvailable() const override;
        
    private:
        std::string container_name_;
        std::string connection_string_;
        bool configured_;
    };
    
    // Google Cloud Storage Implementation
    class GoogleCloudProvider : public IStorageProvider {
    public:
        GoogleCloudProvider(const std::string& bucket_name,
                           const std::string& project_id,
                           const std::string& credentials_file = "");
        ~GoogleCloudProvider();
        
        bool uploadVideoClip(const std::string& local_file_path, 
                           const std::string& recording_id,
                           const std::string& clip_name,
                           std::string& remote_url) override;
        
        bool deleteVideoClip(const std::string& remote_url) override;
        
        std::string getProviderName() const override { return "Google Cloud Storage"; }
        
        bool isAvailable() const override;
        
    private:
        std::string bucket_name_;
        std::string project_id_;
        std::string credentials_file_;
        bool configured_;
        
        // Forward declaration for GCS client (to avoid including headers in .h)
        void* gcs_client_;  // Will be cast to google::cloud::storage::Client*
        
        // Initialize GCS client
        bool initializeGCSClient();
        
        // Extract object name from remote URL
        std::string extractObjectName(const std::string& remote_url) const;
    };
    
    // Wasabi Cloud Storage Implementation (S3-compatible)

    
    // Local File System Implementation (for testing/development)
    class LocalFileProvider : public IStorageProvider {
    public:
        LocalFileProvider(const std::string& base_path);
        
        bool uploadVideoClip(const std::string& local_file_path, 
                           const std::string& camera_id,
                           const std::string& clip_name,
                           std::string& remote_url) override;
        
        bool deleteVideoClip(const std::string& remote_url) override;
        
        std::string getProviderName() const override { return "Local File System"; }
        
        bool isAvailable() const override;
        
    private:
        std::string base_path_;
    };
    
    // Forward declaration (only if OpenCV available)
#ifdef OPENCV_AVAILABLE
    class FrameRecorder;
#endif
    
    // Recording Manager
    class RecordingManager {
    public:
        RecordingManager();
        ~RecordingManager();
        
        // Set recording configuration
        void setRecordingSettings(const RecordingSettings& settings);
        
        // Set pre-recording buffer size (in seconds)
        void setPreRecordingBufferSeconds(int seconds);
        
        // Set storage provider
        void setStorageProvider(std::shared_ptr<IStorageProvider> provider);
        
        // Start recording for a specific camera
        // stream_type: "video_stream", "ai_receiver", or "both" (default: "both")
        bool startRecording(const std::string& camera_id, 
                          const std::string& theft_notification_id = "",
                          const std::string& stream_type = "both");
        
        // Stop recording for a specific camera
        // stream_type: "video_stream", "ai_receiver", or "all" (default: "all")
        bool stopRecording(const std::string& camera_id, 
                          const std::string& stream_type = "all");
        
        // Check if camera is currently recording
        // stream_type: "video_stream", "ai_receiver", or "any" (default: "any")
        bool isRecording(const std::string& camera_id, 
                        const std::string& stream_type = "any") const;
        
        // Get recording status
        std::string getRecordingStatus(const std::string& camera_id) const;
        
        // Get all active recordings
        std::vector<std::string> getActiveRecordings() const;
        
        // Get recording ID for a camera
        std::string getRecordingId(const std::string& camera_id) const;
        
        // Frame input for recording
        bool addFrameToRecording(const std::string& camera_id, 
                               const std::vector<uint8_t>& frame_data,
                               int width, int height, int64_t timestamp);
        
        // Add frame to pre-recording buffer (always called, even when not recording)
        void addFrameToBuffer(const std::string& camera_id,
                             const std::vector<uint8_t>& frame_data,
                             int width, int height, int64_t timestamp);
        
    private:
        RecordingSettings settings_;
        std::shared_ptr<IStorageProvider> storage_provider_;
        std::map<std::string, bool> active_recordings_;  // Legacy: camera_id -> bool (for backward compatibility)
        std::map<std::string, std::set<std::string>> active_stream_types_;  // camera_id -> {stream_types}
        std::map<std::string, std::string> recording_files_;
        std::map<std::string, int64_t> recording_start_times_;
#ifdef OPENCV_AVAILABLE
        std::map<std::string, std::unique_ptr<FrameRecorder>> frame_recorders_;
#endif
        std::map<std::string, std::string> recording_ids_;  // camera_id -> recordingId
        
        // Pre-recording buffer (stores last 5 seconds of frames)
        struct BufferedFrame {
            std::vector<uint8_t> frame_data;
            int width;
            int height;
            int64_t timestamp;
            std::chrono::system_clock::time_point buffer_time;
        };
        std::map<std::string, std::deque<BufferedFrame>> frame_buffers_;  // camera_id -> deque of frames
        std::mutex buffer_mutex_;  // Protects frame_buffers_
        int pre_recording_buffer_seconds_;  // Configurable pre-recording buffer (default: 5 seconds)
        
        // Helper methods
        std::string generateRecordingId(const std::string& camera_id) const;
        std::string generateClipName(const std::string& recording_id, 
                                   const std::string& format) const;
        std::string getOutputPath(const std::string& recording_id, 
                                const std::string& clip_name) const;
        void cleanupExpiredRecordings();
    };
} 