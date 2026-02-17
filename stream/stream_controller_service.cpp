#include "stream_controller_service.h"
#include "stream_manager.h"
#include <iostream>

StreamControllerServiceImpl::StreamControllerServiceImpl(std::shared_ptr<StreamManager> stream_manager)
    : stream_manager_(stream_manager) {
}

Status StreamControllerServiceImpl::ControlStream(ServerContext* context,
                                                   const StreamControl* request,
                                                   ControlResponse* response) {
    std::string stream_id = request->stream_id();
    std::string action_str;
    
    // Check for recording commands in parameters
    auto params = request->parameters();
    bool is_recording_command = (params.find("recording_action") != params.end());
    
    if (is_recording_command) {
        std::string recording_action = params.at("recording_action");
        std::string camera_id = params.find("camera_id") != params.end() ? params.at("camera_id") : "";
        std::string stream_type = params.find("stream_type") != params.end() ? params.at("stream_type") : "video_stream";
        std::string theft_notification_id = params.find("theft_notification_id") != params.end() ? params.at("theft_notification_id") : "";
        int duration_seconds = 30;
        if (params.find("duration_seconds") != params.end()) {
            try {
                duration_seconds = std::stoi(params.at("duration_seconds"));
            } catch (...) {
                duration_seconds = 30;
            }
        }
        
        if (recording_action == "start") {
            if (camera_id.empty()) {
                response->set_success(false);
                response->set_message("camera_id is required for recording");
                return Status::OK;
            }
            bool success = stream_manager_->startRecording(camera_id, theft_notification_id, stream_type, duration_seconds);
            response->set_success(success);
            response->set_message(success ? "Recording started" : "Failed to start recording");
            response->set_stream_id(stream_id);
            return Status::OK;
        } else if (recording_action == "stop") {
            if (camera_id.empty()) {
                response->set_success(false);
                response->set_message("camera_id is required for recording");
                return Status::OK;
            }
            bool success = stream_manager_->stopRecording(camera_id, stream_type);
            response->set_success(success);
            response->set_message(success ? "Recording stopped" : "Failed to stop recording");
            response->set_stream_id(stream_id);
            return Status::OK;
        }
    }
    
    // Handle regular stream control actions
    switch (request->action()) {
        case StreamControl::START:
            action_str = "START";
            stream_manager_->addStream(stream_id, request->store_id());
            std::cout << "[STREAM_CONTROLLER] → ControlStream: START for stream: " << stream_id << std::endl;
            std::cout << "[STREAM_CONTROLLER] ✓ Stream registered: " << stream_id << std::endl;
            response->set_success(true);
            response->set_message("Stream registered. Ingest service should send frames to stream_id: " + stream_id);
            response->set_stream_id(stream_id);
            break;
            
        case StreamControl::STOP:
            action_str = "STOP";
            stream_manager_->removeStream(stream_id);
            std::cout << "[STREAM_CONTROLLER] → ControlStream: STOP for stream: " << stream_id << std::endl;
            std::cout << "[STREAM_CONTROLLER] ✓ Stream removed: " << stream_id << std::endl;
            response->set_success(true);
            response->set_message("Stream stopped");
            response->set_stream_id(stream_id);
            break;
            
        case StreamControl::PAUSE:
            action_str = "PAUSE";
            std::cout << "[STREAM_CONTROLLER] → ControlStream: PAUSE for stream: " << stream_id << std::endl;
            response->set_success(true);
            response->set_message("Stream paused (not implemented)");
            response->set_stream_id(stream_id);
            break;
            
        case StreamControl::RESUME:
            action_str = "RESUME";
            std::cout << "[STREAM_CONTROLLER] → ControlStream: RESUME for stream: " << stream_id << std::endl;
            response->set_success(true);
            response->set_message("Stream resumed (not implemented)");
            response->set_stream_id(stream_id);
            break;
            
        default:
            action_str = "UNKNOWN";
            std::cout << "[STREAM_CONTROLLER] → ControlStream: UNKNOWN action for stream: " << stream_id << std::endl;
            response->set_success(false);
            response->set_message("Unknown action");
            response->set_stream_id(stream_id);
            break;
    }
    
    return Status::OK;
}

Status StreamControllerServiceImpl::GetStreamStatus(ServerContext* context,
                                                    const StreamControl* request,
                                                    StreamStatus* response) {
    std::string stream_id = request->stream_id();
    
    // Check if stream exists in stream manager
    bool is_active = stream_manager_->isStreamActive(stream_id);
    
    response->set_stream_id(stream_id);
    response->set_store_id(request->store_id());
    response->set_is_active(is_active);
    
    if (is_active) {
        // Get frame count and other stats from stream manager if available
        response->set_frame_count(0); // StreamManager doesn't track frame count yet
        response->set_fps(0.0);
        response->set_start_time(0);
    }
    
    std::cout << "[STREAM_CONTROLLER] GetStreamStatus: " << stream_id << " - " << (is_active ? "active" : "inactive") << std::endl;
    
    return Status::OK;
}

Status StreamControllerServiceImpl::ListStreams(ServerContext* context,
                                                const StreamControl* request,
                                                grpc::ServerWriter<StreamStatus>* writer) {
    // Get list of active streams from stream manager
    // Note: StreamManager doesn't have a method to list streams yet
    // For now, return empty list or implement if needed
    
    std::cout << "[STREAM_CONTROLLER] ListStreams called" << std::endl;
    
    // Return empty list for now
    // TODO: Implement stream listing if StreamManager supports it
    
    return Status::OK;
}

