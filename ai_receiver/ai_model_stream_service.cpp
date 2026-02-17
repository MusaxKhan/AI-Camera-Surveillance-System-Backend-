#include "ai_model_stream_service.h"
#include <iostream>
#include <map>
#include <string>
#include <chrono>

using grpc::ServerContext;
using grpc::Status;
using grpc::ServerReader;
using AIModelStreamTransfer::AIModelFrameChunk;
using AIModelStreamTransfer::AIModelControlResponse;
using AIModelStreamTransfer::AIModelFrameResponse;
using AIModelStreamTransfer::Empty;

AIModelStreamServiceImpl::AIModelStreamServiceImpl(
    std::shared_ptr<RecordingConfig::RecordingManager> manager)
    : recording_manager_(std::move(manager)) {}

Status AIModelStreamServiceImpl::SendFrames(ServerContext* context,
                                                  ServerReader<AIModelFrameChunk>* reader,
                                                  AIModelControlResponse* response) {
    AIModelFrameChunk frame;
    int count = 0;
    int dropped_count = 0;
    std::string cameraId;
    std::string modelName;
    double thresholdValue = 0.0;
    size_t total_bytes = 0;
    auto start_time = std::chrono::steady_clock::now();

    while (reader->Read(&frame)) {
        cameraId = frame.camera_id();
        modelName = frame.model_name();
        thresholdValue = frame.threshold_value();
        size_t frame_size = frame.frame_data().size();
        total_bytes += frame_size;

        // Log AI model information on first frame
        if (count == 0 && dropped_count == 0) {
            std::cout << "[AI_RECEIVER] → Receiving AI model frames" << std::endl;
            std::cout << "[AI_RECEIVER]   Camera: " << cameraId << " | Model: " << modelName << std::endl;
            std::cout << "[AI_RECEIVER]   Threshold: " << thresholdValue << " | Resolution: " 
                     << frame.width() << "x" << frame.height() << std::endl;
            std::cout << "[AI_RECEIVER]   Frame #" << frame.frame_number() << " received (" << frame_size << " bytes)" << std::endl;
            
            // Track active stream
            {
                std::lock_guard<std::mutex> lock(streams_mutex_);
                active_streams_[cameraId] = modelName;
            }
        }

        // Store latest frame for retrieval
        {
            std::lock_guard<std::mutex> lock(frames_mutex_);
            AIModelFrame stored_frame;
            stored_frame.frame_data.assign(frame.frame_data().begin(), frame.frame_data().end());
            stored_frame.timestamp = frame.timestamp();
            stored_frame.frame_number = frame.frame_number();
            stored_frame.camera_id = cameraId;
            stored_frame.model_name = modelName;
            stored_frame.threshold_value = thresholdValue;
            stored_frame.width = frame.width();
            stored_frame.height = frame.height();
            latest_frames_[cameraId] = stored_frame;
        }

        // Drop frames until recording is active for ai_receiver
        if (!recording_manager_->isRecording(cameraId, "ai_receiver") && 
            !recording_manager_->isRecording(cameraId, "both")) {
            dropped_count++;
            continue;
        }

        // Process only when recording is active for ai_receiver
        recording_manager_->addFrameToRecording(
            cameraId,
            std::vector<uint8_t>(frame.frame_data().begin(), frame.frame_data().end()),
            frame.width(),
            frame.height(),
            frame.timestamp()
        );
        count++;
        
        // Log progress every 100 processed frames
        if (count % 100 == 0) {
            double avg_size = total_bytes / (double)(count + dropped_count);
            auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::steady_clock::now() - start_time).count();
            double fps = elapsed > 0 ? count / (double)elapsed : 0;
            std::cout << "[AI_RECEIVER]   " << cameraId << " | Processed: " << count << " frames";
            if (dropped_count > 0) {
                std::cout << " | Dropped: " << dropped_count;
            }
            std::cout << " | FPS: " << (int)fps << " | Avg size: " << (int)avg_size << " bytes" << std::endl;
        }
    }

    response->set_success(true);
    response->set_message("Processed " + std::to_string(count) + " frames from AI model: " + modelName);
    response->set_stream_id(frame.stream_id());
    response->set_model_name(modelName);
    
    // Remove from active streams
    {
        std::lock_guard<std::mutex> lock(streams_mutex_);
        active_streams_.erase(cameraId);
    }
    
    auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::steady_clock::now() - start_time).count();
    double fps = elapsed > 0 ? count / (double)elapsed : 0;
    double avg_size = (count + dropped_count) > 0 ? total_bytes / (double)(count + dropped_count) : 0;
    
    std::cout << "[AI_RECEIVER] ✓ Frame reception complete: " << cameraId << std::endl;
    std::cout << "[AI_RECEIVER]   Model: " << modelName << " | Processed: " << count << " frames";
    if (dropped_count > 0) {
        std::cout << " | Dropped: " << dropped_count;
    }
    std::cout << " | " << (total_bytes / 1024) << " KB | Avg: " << (int)avg_size << " bytes/frame | FPS: " << (int)fps << std::endl;
    
    return Status::OK;
}

Status AIModelStreamServiceImpl::GetNextFrame(ServerContext* context,
                                                    const Empty* request,
                                                    AIModelFrameResponse* response) {
    // Get the latest frame from any active camera
    // In a real implementation, you might want to specify which camera
    std::lock_guard<std::mutex> lock(frames_mutex_);
    
    if (latest_frames_.empty()) {
        return Status(grpc::StatusCode::NOT_FOUND, "No frames available");
    }
    
    // Get the most recent frame (simple implementation - gets first available)
    // You could enhance this to get by camera_id or model_name
    auto it = latest_frames_.begin();
    const AIModelFrame& frame = it->second;
    
    response->set_frame_bytes(frame.frame_data.data(), frame.frame_data.size());
    response->set_frame_number(frame.frame_number);
    response->set_camera_id(frame.camera_id);
    response->set_model_name(frame.model_name);
    response->set_threshold_value(frame.threshold_value);
    
    return Status::OK;
}

Status AIModelStreamServiceImpl::GetNextFrame(ServerContext* context,
                                                    const Empty* request,
                                                    AIModelFrameResponse* response, string camera_id) {

    std::lock_guard<std::mutex> lock(frames_mutex_[camera_id]);
    
    if (latest_frames_) 
    {
        return Status(grpc::StatusCode::NOT_FOUND, "No frames available");
    }
    
    // Get the most recent frame (simple implementation - gets first available)
    // You could enhance this to get by camera_id or model_name
    auto it = latest_frames_.begin();
    const AIModelFrame& frame = it->second;
    
    response->set_frame_bytes(frame.frame_data.data(), frame.frame_data.size());
    response->set_frame_number(frame.frame_number);
    response->set_camera_id(frame.camera_id);
    response->set_model_name(frame.model_name);
    response->set_threshold_value(frame.threshold_value);
    
    return Status::OK;
}


bool AIModelStreamServiceImpl::startRecording(const std::string& camera_id, 
                                                    const std::string& model_name, 
                                                    double threshold) {
    if (camera_id.empty()) {
        std::cerr << "[AI MODEL] Cannot start recording: camera_id is empty" << std::endl;
        return false;
    }
    
    std::cout << "[AI MODEL] Starting recording for camera: " << camera_id;
    if (!model_name.empty()) {
        std::cout << " (model: " << model_name << ", threshold: " << threshold << ")";
    }
    std::cout << std::endl;
    
    return recording_manager_->startRecording(camera_id);
}

bool AIModelStreamServiceImpl::stopRecording(const std::string& camera_id) {
    if (camera_id.empty()) {
        std::cerr << "[AI MODEL] Cannot stop recording: camera_id is empty" << std::endl;
        return false;
    }
    
    std::cout << "[AI MODEL] Stopping recording for camera: " << camera_id << std::endl;
    return recording_manager_->stopRecording(camera_id);
}

bool AIModelStreamServiceImpl::isRecording(const std::string& camera_id) const {
    return recording_manager_->isRecording(camera_id);
}

std::string AIModelStreamServiceImpl::getRecordingStatus(const std::string& camera_id) const {
    return recording_manager_->getRecordingStatus(camera_id);
}

