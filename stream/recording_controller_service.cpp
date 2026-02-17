#include "recording_controller_service.h"
#include "stream_manager.h"
#include <iostream>

RecordingControllerServiceImpl::RecordingControllerServiceImpl(std::shared_ptr<StreamManager> stream_manager)
    : stream_manager_(stream_manager) {
}

Status RecordingControllerServiceImpl::StartRecording(ServerContext* context,
                                                      const RecordingCommand* request,
                                                      RecordingResponse* response) {
    std::string camera_id = request->camera_id();
    if (camera_id.empty()) {
        response->set_success(false);
        response->set_message("camera_id is required");
        return Status::OK;
    }
    
    std::string stream_type = request->stream_type().empty() ? "video_stream" : request->stream_type();
    std::string theft_notification_id = request->theft_notification_id();
    int duration_seconds = request->duration_seconds() > 0 ? request->duration_seconds() : 30;
    
    std::cout << "[RECORDING_CONTROLLER] → StartRecording" << std::endl;
    std::cout << "[RECORDING_CONTROLLER]   Camera ID: " << camera_id << std::endl;
    std::cout << "[RECORDING_CONTROLLER]   Stream Type: " << stream_type << std::endl;
    std::cout << "[RECORDING_CONTROLLER]   Duration: " << duration_seconds << " seconds" << std::endl;
    
    bool success = stream_manager_->startRecording(camera_id, theft_notification_id, stream_type, duration_seconds);
    
    response->set_success(success);
    response->set_camera_id(camera_id);
    response->set_stream_type(stream_type);
    response->set_duration_seconds(duration_seconds);
    
    if (success) {
        // Get recording ID from stream manager (if available)
        std::string status = stream_manager_->getRecordingStatus(camera_id);
        response->set_message("Recording started successfully");
        std::cout << "[RECORDING_CONTROLLER] ✓ Recording started for camera: " << camera_id << std::endl;
    } else {
        response->set_message("Failed to start recording");
        std::cerr << "[RECORDING_CONTROLLER] ✗ Failed to start recording for camera: " << camera_id << std::endl;
    }
    
    return Status::OK;
}

Status RecordingControllerServiceImpl::StopRecording(ServerContext* context,
                                                     const RecordingCommand* request,
                                                     RecordingResponse* response) {
    std::string camera_id = request->camera_id();
    if (camera_id.empty()) {
        response->set_success(false);
        response->set_message("camera_id is required");
        return Status::OK;
    }
    
    std::string stream_type = request->stream_type().empty() ? "all" : request->stream_type();
    
    std::cout << "[RECORDING_CONTROLLER] → StopRecording" << std::endl;
    std::cout << "[RECORDING_CONTROLLER]   Camera ID: " << camera_id << std::endl;
    std::cout << "[RECORDING_CONTROLLER]   Stream Type: " << stream_type << std::endl;
    
    bool success = stream_manager_->stopRecording(camera_id, stream_type);
    
    response->set_success(success);
    response->set_camera_id(camera_id);
    response->set_stream_type(stream_type);
    
    if (success) {
        response->set_message("Recording stopped successfully");
        std::cout << "[RECORDING_CONTROLLER] ✓ Recording stopped for camera: " << camera_id << std::endl;
    } else {
        response->set_message("Failed to stop recording (may not be recording)");
        std::cerr << "[RECORDING_CONTROLLER] ✗ Failed to stop recording for camera: " << camera_id << std::endl;
    }
    
    return Status::OK;
}

Status RecordingControllerServiceImpl::GetRecordingStatus(ServerContext* context,
                                                          const RecordingCommand* request,
                                                          RecordingStatus* response) {
    std::string camera_id = request->camera_id();
    if (camera_id.empty()) {
        response->set_camera_id("");
        response->set_is_recording(false);
        response->set_status("not_recording");
        return Status::OK;
    }
    
    std::string status_str = stream_manager_->getRecordingStatus(camera_id);
    bool is_recording = stream_manager_->isRecording(camera_id);
    
    response->set_camera_id(camera_id);
    response->set_is_recording(is_recording);
    response->set_status(status_str);
    
    // Parse additional info from status string if available
    // Format: "recording (X seconds elapsed)" or "not_recording"
    if (status_str.find("recording") != std::string::npos && status_str.find("(") != std::string::npos) {
        // Extract elapsed seconds if available
        size_t start = status_str.find("(");
        size_t end = status_str.find("s elapsed");
        if (start != std::string::npos && end != std::string::npos) {
            std::string elapsed_str = status_str.substr(start + 1, end - start - 1);
            try {
                int elapsed = std::stoi(elapsed_str);
                response->set_elapsed_seconds(elapsed);
            } catch (...) {
                // Ignore parsing errors
            }
        }
    }
    
    return Status::OK;
}

Status RecordingControllerServiceImpl::ControlRecordingStream(ServerContext* context,
                                                             ServerReaderWriter<RecordingResponse, RecordingCommand>* stream) {
    std::cout << "[RECORDING_CONTROLLER] → ControlRecordingStream: Bidirectional streaming connection opened" << std::endl;
    
    RecordingCommand request;
    RecordingResponse response;
    
    // Read commands from the stream and process them
    while (stream->Read(&request)) {
        std::string camera_id = request.camera_id();
        
        if (camera_id.empty()) {
            response.set_success(false);
            response.set_message("camera_id is required");
            response.set_camera_id("");
        } else {
            std::string stream_type = request.stream_type().empty() ? "video_stream" : request.stream_type();
            std::string theft_notification_id = request.theft_notification_id();
            int duration_seconds = request.duration_seconds() > 0 ? request.duration_seconds() : 30;
            
            // Determine action based on request (we can add an action field later, for now infer from context)
            // For now, we'll use a simple heuristic: if duration is set and not recording, start; otherwise check status
            bool currently_recording = stream_manager_->isRecording(camera_id);
            
            if (!currently_recording) {
                // Start recording
                bool success = stream_manager_->startRecording(camera_id, theft_notification_id, stream_type, duration_seconds);
                response.set_success(success);
                response.set_camera_id(camera_id);
                response.set_stream_type(stream_type);
                response.set_duration_seconds(duration_seconds);
                response.set_message(success ? "Recording started" : "Failed to start recording");
            } else {
                // Stop recording
                bool success = stream_manager_->stopRecording(camera_id, stream_type);
                response.set_success(success);
                response.set_camera_id(camera_id);
                response.set_stream_type(stream_type);
                response.set_message(success ? "Recording stopped" : "Failed to stop recording");
            }
        }
        
        // Send response back through the stream
        if (!stream->Write(response)) {
            std::cerr << "[RECORDING_CONTROLLER] Failed to write response to stream" << std::endl;
            break;
        }
        
        // Clear response for next iteration
        response.Clear();
    }
    
    std::cout << "[RECORDING_CONTROLLER] ControlRecordingStream: Connection closed" << std::endl;
    return Status::OK;
}

Status RecordingControllerServiceImpl::ListActiveRecordings(ServerContext* context,
                                                           const RecordingCommand* request,
                                                           grpc::ServerWriter<RecordingStatus>* writer) {
    std::cout << "[RECORDING_CONTROLLER] → ListActiveRecordings called" << std::endl;
    
    // Note: StreamManager doesn't have a method to list all active recordings yet
    // For now, we'll return an empty list or implement if needed
    // TODO: Add getActiveRecordings() method to StreamManager if needed
    
    std::cout << "[RECORDING_CONTROLLER] ListActiveRecordings: No active recordings to list (feature not yet implemented)" << std::endl;
    
    return Status::OK;
}


