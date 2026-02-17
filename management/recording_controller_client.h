#pragma once

#include <grpcpp/grpcpp.h>
#include <memory>
#include <string>
#include <functional>

#include "../RecordingControl.grpc.pb.h"

using grpc::Channel;
using grpc::ClientContext;
using grpc::Status;
using RecordingControl::RecordingController;
using RecordingControl::RecordingCommand;
using RecordingControl::RecordingResponse;
using RecordingControl::RecordingStatus;

class RecordingControllerClient {
public:
    using StatusCallback = std::function<void(bool, const std::string&)>;

    RecordingControllerClient();
    ~RecordingControllerClient();

    bool initialize(const std::string& server_address, bool use_ssl = false);
    bool startRecording(const std::string& camera_id, 
                       const std::string& theft_notification_id = "",
                       const std::string& stream_type = "video_stream",
                       int duration_seconds = 30);
    bool stopRecording(const std::string& camera_id, const std::string& stream_type = "all");
    RecordingStatus getRecordingStatus(const std::string& camera_id);
    
    void setStatusCallback(StatusCallback callback);
    bool isConnected() const;

private:
    std::unique_ptr<RecordingController::Stub> stub_;
    std::string server_address_;
    StatusCallback status_callback_;
    bool connected_;
};


