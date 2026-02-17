#include "stream_manager.h"
#include "frame_buffer.h"
#include "../management/recording_config.h"
#include "../management/config_loader.h"
#include <iostream>
#include <algorithm>
#include <grpcpp/grpcpp.h>

StreamManager::StreamManager() : running_(true) {
    // Initialize recording manager - stream service handles recording locally
    recording_manager_ = std::make_shared<RecordingConfig::RecordingManager>();
    
    // Set default recording settings
    RecordingConfig::RecordingSettings settings;
    settings.recording_duration_seconds = 30;
    settings.frame_rate = 25;
    settings.output_format = "mp4";
    settings.video_quality = 80;
    settings.codec = "h264";
    recording_manager_->setRecordingSettings(settings);
    
    // Set local file storage provider (will be replaced with GCS provider from config)
    auto storage_provider = std::make_shared<RecordingConfig::LocalFileProvider>("recordings");
    recording_manager_->setStorageProvider(storage_provider);
    
    std::cout << "StreamManager initialized with local recording support" << std::endl;
}

StreamManager::StreamManager(class ConfigLoader* config) : running_(true) {
    // Initialize recording manager - stream service handles recording locally
    recording_manager_ = std::make_shared<RecordingConfig::RecordingManager>();
    
    // Set recording settings from config or defaults
    RecordingConfig::RecordingSettings settings;
    if (config) {
        settings.recording_duration_seconds = config->getNestedInt("recording.duration_seconds", 30);
        settings.output_format = config->getNested("recording.output_format", "mp4");
        settings.video_quality = config->getNestedInt("recording.video_quality", 80);
        settings.frame_rate = config->getNestedInt("recording.frame_rate", 25);
        settings.codec = config->getNested("recording.codec", "h264");
        
        // Set pre-recording buffer size
        int buffer_seconds = config->getNestedInt("recording.pre_recording_buffer_seconds", 5);
        recording_manager_->setPreRecordingBufferSeconds(buffer_seconds);
    } else {
        // Defaults if no config provided
        settings.recording_duration_seconds = 30;
        settings.output_format = "mp4";
        settings.video_quality = 80;
        settings.frame_rate = 25;
        settings.codec = "h264";
        recording_manager_->setPreRecordingBufferSeconds(5);
    }
    recording_manager_->setRecordingSettings(settings);
    
    // Configure storage provider from config
    std::cout << "\n[STREAM] === Storage Configuration ===" << std::endl;
    if (config) {
        std::string bucket_name = config->getNested("storage.google_cloud.bucket_name", "huvio-ai-video-video-streaming-recordings");
        std::string project_id = config->getNested("storage.google_cloud.project_id", "huvio-ai-video");
        
        // Get credentials file from config or environment variable
        std::string credentials_file = config->getNested("storage.google_cloud.credentials_file", "");
        if (credentials_file.empty()) {
            const char* env_creds = std::getenv("STORAGE_GOOGLE_CLOUD_CREDENTIALS_FILE");
            if (env_creds) {
                credentials_file = std::string(env_creds);
            }
        }
        
        std::cout << "[STREAM] Configuration:" << std::endl;
        std::cout << "[STREAM]   Bucket: " << bucket_name << std::endl;
        std::cout << "[STREAM]   Project: " << project_id << std::endl;
        std::cout << "[STREAM]   Credentials: " << (credentials_file.empty() ? "Application Default Credentials (ADC)" : credentials_file) << std::endl;
        
        std::cout << "[STREAM] Initializing Google Cloud Storage provider..." << std::endl;
        auto gcs_provider = std::make_shared<RecordingConfig::GoogleCloudProvider>(
            bucket_name, project_id, credentials_file
        );
        
        // Check if GCS is available
        bool gcs_available = gcs_provider->isAvailable();
        std::cout << "[STREAM] Google Cloud Storage status: " << (gcs_available ? "✓ Available" : "✗ Not Available") << std::endl;
        
        if (gcs_available) {
            std::cout << "[STREAM] ✓ Google Cloud Storage provider initialized successfully" << std::endl;
            std::cout << "[STREAM] ✓ Provider: " << gcs_provider->getProviderName() << std::endl;
            recording_manager_->setStorageProvider(gcs_provider);
        } else {
            std::cerr << "[STREAM] ⚠️  WARNING: Google Cloud Storage provider is not available" << std::endl;
            std::cerr << "[STREAM] ⚠️  Video recordings will not be uploaded to GCS" << std::endl;
            std::cerr << "[STREAM] ⚠️  Check GCS SDK installation and credentials" << std::endl;
            std::cerr << "[STREAM] ⚠️  Falling back to local file storage" << std::endl;
            // Fallback to local file storage
            auto local_provider = std::make_shared<RecordingConfig::LocalFileProvider>("recordings");
            recording_manager_->setStorageProvider(local_provider);
        }
        std::cout << "[STREAM] === Storage Configuration Complete ===" << std::endl;
        std::cout << std::endl;
    } else {
        // Default Google Cloud Storage provider
        std::cout << "[STREAM] Using default Google Cloud Storage configuration..." << std::endl;
        std::cout << "[STREAM]   Bucket: huvio-ai-video-video-streaming-recordings" << std::endl;
        std::cout << "[STREAM]   Project: huvio-ai-video" << std::endl;
        std::cout << "[STREAM]   Credentials: Application Default Credentials (ADC)" << std::endl;
        
        std::cout << "[STREAM] Initializing Google Cloud Storage provider (default)..." << std::endl;
        auto gcs_provider = std::make_shared<RecordingConfig::GoogleCloudProvider>(
            "huvio-ai-video-video-streaming-recordings", 
            "huvio-ai-video",
            ""  // Empty = Use ADC (automatic in GCP, no credentials file needed)
        );
        
        // Check if GCS is available
        bool gcs_available = gcs_provider->isAvailable();
        std::cout << "[STREAM] Google Cloud Storage status: " << (gcs_available ? "✓ Available" : "✗ Not Available") << std::endl;
        
        if (gcs_available) {
            std::cout << "[STREAM] ✓ Google Cloud Storage provider initialized successfully" << std::endl;
            std::cout << "[STREAM] ✓ Provider: " << gcs_provider->getProviderName() << std::endl;
            recording_manager_->setStorageProvider(gcs_provider);
        } else {
            std::cerr << "[STREAM] ⚠️  WARNING: Google Cloud Storage provider is not available" << std::endl;
            std::cerr << "[STREAM] ⚠️  Video recordings will not be uploaded to GCS" << std::endl;
            // Fallback to local file storage
            auto local_provider = std::make_shared<RecordingConfig::LocalFileProvider>("recordings");
            recording_manager_->setStorageProvider(local_provider);
        }
        std::cout << "[STREAM] === Storage Configuration Complete ===" << std::endl;
        std::cout << std::endl;
    }
    
    std::cout << "[STREAM] StreamManager initialized with recording and storage support" << std::endl;
}

StreamManager::~StreamManager() {
    running_ = false;
}

bool StreamManager::addStream(const std::string& stream_id, const std::string& store_id, size_t buffer_size) {
    std::lock_guard<std::mutex> lock(streams_mutex_);
    
    if (streams_.find(stream_id) != streams_.end()) {
        std::cout << "Stream " << stream_id << " already exists" << std::endl;
        return false;
    }
    
    auto buffer = std::make_shared<FrameBuffer>(buffer_size);
    streams_[stream_id] = buffer;
    
    StreamInfo info;
    info.stream_id = stream_id;
    info.store_id = store_id;
    info.last_frame_time = std::chrono::steady_clock::now();
    info.frame_count = 0;
    info.fps = 0.0;
    info.is_active = true;
    
    stream_info_[stream_id] = info;
    
    std::cout << "Added stream: " << stream_id << " for store: " << store_id << std::endl;
    return true;
}

bool StreamManager::removeStream(const std::string& stream_id) {
    std::lock_guard<std::mutex> lock(streams_mutex_);
    
    if (streams_.find(stream_id) == streams_.end()) {
        return false;
    }
    
    streams_.erase(stream_id);
    stream_info_.erase(stream_id);
    
    std::cout << "Removed stream: " << stream_id << std::endl;
    return true;
}

bool StreamManager::hasStream(const std::string& stream_id) const {
    std::lock_guard<std::mutex> lock(streams_mutex_);
    return streams_.find(stream_id) != streams_.end();
}

bool StreamManager::isStreamActive(const std::string& stream_id) {
    std::lock_guard<std::mutex> lock(streams_mutex_);
    auto it = stream_info_.find(stream_id);
    if (it != stream_info_.end()) {
        return it->second.is_active;
    }
    return false;
}

bool StreamManager::addFrame(const std::string& stream_id, const FrameChunk& frame) {
    std::lock_guard<std::mutex> lock(streams_mutex_);
    auto it = streams_.find(stream_id);
    if (it == streams_.end()) {
        // Auto-create stream if it doesn't exist (inline to avoid deadlock)
        auto buffer = std::make_shared<FrameBuffer>(100);
        streams_[stream_id] = buffer;
        
        StreamInfo info;
        info.stream_id = stream_id;
        info.store_id = "unknown_store";
        info.last_frame_time = std::chrono::steady_clock::now();
        info.frame_count = 0;
        info.fps = 0.0;
        info.is_active = true;
        
        stream_info_[stream_id] = info;
        
        it = streams_.find(stream_id);
    }
    
    if (it != streams_.end()) {
        updateStreamStats(stream_id, frame);
        bool success = it->second->addFrame(frame);
        
        // Record frame locally if recording is active
        if (success && recording_manager_) {
            try {
                std::lock_guard<std::mutex> rec_lock(recording_mutex_);
                // Check if recording for video_stream or both
                bool is_recording_video = recording_manager_->isRecording(frame.camera_id(), "video_stream");
                bool is_recording_both = recording_manager_->isRecording(frame.camera_id(), "both");
                
                if (is_recording_video || is_recording_both) {
                    // Convert FrameChunk to vector<uint8_t> for recording
                    std::vector<uint8_t> frame_data(frame.frame_data().begin(), frame.frame_data().end());
                    
                    // Log first frame to confirm recording is active
                    static std::map<std::string, int> frame_counts;
                    static std::map<std::string, bool> first_frame_logged;
                    
                    if (!first_frame_logged[frame.camera_id()]) {
                        std::cout << "[STREAM] 🎥 Recording active for camera: " << frame.camera_id() << std::endl;
                        std::cout << "[STREAM]   Frame size: " << frame_data.size() << " bytes" << std::endl;
                        std::cout << "[STREAM]   Frame dimensions: " << frame.width() << "x" << frame.height() << std::endl;
                        first_frame_logged[frame.camera_id()] = true;
                    }
                    
                    bool frame_added = recording_manager_->addFrameToRecording(
                        frame.camera_id(),
                        frame_data,
                        frame.width(),
                        frame.height(),
                        frame.timestamp()
                    );
                    
                    if (!frame_added) {
                        static int failed_count = 0;
                        if (++failed_count == 1) {
                            std::cerr << "[STREAM] ⚠️  WARNING: Failed to add frame to recording for camera " << frame.camera_id() << std::endl;
                            std::cerr << "[STREAM]   This may indicate OpenCV is not available or frame recorder not initialized" << std::endl;
                        }
                    }
                    
                    // Increment frame count and log periodically
                    frame_counts[frame.camera_id()]++;
                    int count = frame_counts[frame.camera_id()];
                    
                    if (count == 1 || count % 100 == 0) {
                        std::cout << "[STREAM] 📹 Recorded " << count << " frames for camera " << frame.camera_id() << " (video_stream)" << std::endl;
                    }
                }
            } catch (const std::exception& e) {
                // Log error but don't fail frame processing
                std::cerr << "[STREAM] Recording error for camera " << frame.camera_id() << ": " << e.what() << std::endl;
            }
        }
        
        if (success && stream_callback_) {
            stream_callback_(stream_id, frame);
        }
        
        return success;
    }
    
    return false;
}

std::shared_ptr<FrameChunk> StreamManager::getLatestFrame(const std::string& stream_id) {
    std::lock_guard<std::mutex> lock(streams_mutex_);
    
    auto it = streams_.find(stream_id);
    if (it != streams_.end()) {
        return it->second->getLatestFrame();
    }
    
    return nullptr;
}

std::vector<std::shared_ptr<FrameChunk>> StreamManager::getFrameHistory(const std::string& stream_id, size_t count) {
    std::lock_guard<std::mutex> lock(streams_mutex_);
    
    auto it = streams_.find(stream_id);
    if (it != streams_.end()) {
        return it->second->getFrameHistory(count);
    }
    
    return {};
}

StreamStatus StreamManager::getStreamStatus(const std::string& stream_id) {
    std::lock_guard<std::mutex> lock(streams_mutex_);
    
    StreamStatus status;
    status.set_stream_id(stream_id);
    
    auto info_it = stream_info_.find(stream_id);
    if (info_it != stream_info_.end()) {
        const auto& info = info_it->second;
        status.set_store_id(info.store_id);
        status.set_is_active(info.is_active);
        status.set_frame_count(info.frame_count);
        status.set_fps(info.fps);
        status.set_start_time(std::chrono::duration_cast<std::chrono::milliseconds>(
            info.last_frame_time.time_since_epoch()).count());
        
        for (const auto& [key, value] : info.metadata) {
            status.mutable_metadata()->insert({key, value});
        }
    }
    
    return status;
}

std::vector<StreamStatus> StreamManager::getAllStreamStatus() {
    std::lock_guard<std::mutex> lock(streams_mutex_);
    
    std::vector<StreamStatus> statuses;
    statuses.reserve(stream_info_.size());
    
    for (const auto& [stream_id, info] : stream_info_) {
        StreamStatus status;
        status.set_stream_id(stream_id);
        status.set_store_id(info.store_id);
        status.set_is_active(info.is_active);
        status.set_frame_count(info.frame_count);
        status.set_fps(info.fps);
        status.set_start_time(std::chrono::duration_cast<std::chrono::milliseconds>(
            info.last_frame_time.time_since_epoch()).count());
        
        for (const auto& [key, value] : info.metadata) {
            status.mutable_metadata()->insert({key, value});
        }
        
        statuses.push_back(status);
    }
    
    return statuses;
}

void StreamManager::setStreamCallback(StreamCallback callback) {
    stream_callback_ = callback;
}

void StreamManager::cleanupInactiveStreams(std::chrono::seconds timeout) {
    std::lock_guard<std::mutex> lock(streams_mutex_);
    
    auto now = std::chrono::steady_clock::now();
    std::vector<std::string> to_remove;
    
    for (auto& [stream_id, info] : stream_info_) {
        if (now - info.last_frame_time > timeout) {
            info.is_active = false;
            to_remove.push_back(stream_id);
        }
    }
    
    for (const auto& stream_id : to_remove) {
        removeStream(stream_id);
    }
}

void StreamManager::updateStreamStats(const std::string& stream_id, const FrameChunk& frame) {
    auto& info = stream_info_[stream_id];
    auto now = std::chrono::steady_clock::now();
    
    info.last_frame_time = now;
    info.frame_count++;
    info.is_active = true;
    
    // Update FPS calculation
    info.fps = calculateFPS(stream_id);
    
    // Update metadata
    info.metadata["width"] = std::to_string(frame.width());
    info.metadata["height"] = std::to_string(frame.height());
    info.metadata["codec"] = frame.codec();
    info.metadata["sequence_number"] = std::to_string(frame.sequence_number());
    info.metadata["frame_number"] = std::to_string(frame.frame_number());
    info.metadata["camera_id"] = frame.camera_id();
    info.metadata["store_id"] = frame.store_id();
}

double StreamManager::calculateFPS(const std::string& stream_id) {
    auto& info = stream_info_[stream_id];
    
    // Simple FPS calculation based on frame count and time
    auto now = std::chrono::steady_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::seconds>(now - info.last_frame_time).count();
    
    if (duration > 0) {
        return static_cast<double>(info.frame_count) / duration;
    }
    
    return 0.0;
}

// Recording methods - stream service handles recording locally
bool StreamManager::startRecording(const std::string& camera_id, const std::string& theft_notification_id, 
                                  const std::string& stream_type, int duration_seconds) {
    if (!recording_manager_) {
        std::cerr << "[STREAM] Recording manager not initialized" << std::endl;
        return false;
    }
    
    // Update recording duration if specified
    if (duration_seconds > 0) {
        RecordingConfig::RecordingSettings settings;
        settings.recording_duration_seconds = duration_seconds;
        settings.frame_rate = 25;
        settings.output_format = "mp4";
        settings.video_quality = 80;
        settings.codec = "h264";
        recording_manager_->setRecordingSettings(settings);
    }
    
    std::lock_guard<std::mutex> lock(recording_mutex_);
    
    std::cout << "[STREAM] 🎬 Starting recording..." << std::endl;
    std::cout << "[STREAM]   Camera ID: " << camera_id << std::endl;
    std::cout << "[STREAM]   Stream type: " << stream_type << std::endl;
    std::cout << "[STREAM]   Duration: " << duration_seconds << " seconds" << std::endl;
    
    #ifdef OPENCV_AVAILABLE
    std::cout << "[STREAM]   OpenCV: ✓ Available (frames will be recorded)" << std::endl;
    #else
    std::cerr << "[STREAM]   OpenCV: ✗ NOT Available (will create dummy files)" << std::endl;
    #endif
    
    #ifdef GOOGLE_CLOUD_CPP_AVAILABLE
    std::cout << "[STREAM]   GCS: ✓ Available (videos will be uploaded)" << std::endl;
    #else
    std::cerr << "[STREAM]   GCS: ✗ NOT Available (will use local storage)" << std::endl;
    #endif
    
    bool success = recording_manager_->startRecording(camera_id, theft_notification_id, stream_type);
    
    if (success) {
        std::cout << "[STREAM] ✓ Recording started successfully for camera: " << camera_id << std::endl;
        std::cout << "[STREAM]   Waiting for frames to be received and recorded..." << std::endl;
    } else {
        std::cerr << "[STREAM] ✗ Failed to start recording for camera: " << camera_id << std::endl;
        std::cerr << "[STREAM]   Check if frame recorder was initialized properly" << std::endl;
}

    return success;
}

bool StreamManager::stopRecording(const std::string& camera_id, const std::string& stream_type) {
    if (!recording_manager_) {
        return false;
    }
    
    std::lock_guard<std::mutex> lock(recording_mutex_);
    bool success = recording_manager_->stopRecording(camera_id, stream_type);
    
    if (success) {
        std::cout << "[STREAM] ✓ Stopped recording for camera: " << camera_id << " (stream_type: " << stream_type << ")" << std::endl;
    } else {
        std::cerr << "[STREAM] ✗ Failed to stop recording for camera: " << camera_id << std::endl;
    }
    
    return success;
}

bool StreamManager::isRecording(const std::string& camera_id, const std::string& stream_type) const {
    if (!recording_manager_) {
        return false;
    }
    
    std::lock_guard<std::mutex> lock(recording_mutex_);
    return recording_manager_->isRecording(camera_id, stream_type);
}

std::string StreamManager::getRecordingStatus(const std::string& camera_id) const {
    if (!recording_manager_) {
        return "not_recording";
    }
    
    std::lock_guard<std::mutex> lock(recording_mutex_);
    return recording_manager_->getRecordingStatus(camera_id);
}

void StreamManager::setManagementServiceAddress(const std::string& address) {
    // Note: Management client is no longer used - recording is handled locally
    // This method is kept for backward compatibility but does nothing
    (void)address; // Suppress unused parameter warning
}

void StreamManager::initializeManagementClient() {
    // Note: Management client is no longer used - recording is handled locally
    // This method is kept for backward compatibility but does nothing
} 