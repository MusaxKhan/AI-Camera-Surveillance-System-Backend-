#pragma once

#include <grpcpp/grpcpp.h>
#include <memory>
#include <string>
#include <vector>
#include <functional>

#include "../VideoStreamTransfer.grpc.pb.h"

using grpc::Channel;
using grpc::ClientContext;
using grpc::Status;
using VideoStreamTransfer::StreamController;
using VideoStreamTransfer::StreamControl;
using VideoStreamTransfer::ControlResponse;
using VideoStreamTransfer::StreamStatus;

class StreamControllerClient {
public:
    struct StreamConfig {
        std::string stream_id;
        std::string store_id;
        std::string action;
        std::map<std::string, std::string> parameters;
    };

    using StatusCallback = std::function<void(bool, const std::string&)>;

    StreamControllerClient();
    ~StreamControllerClient();

    bool initialize(const std::string& server_address, bool use_ssl = false);
    bool controlStream(const StreamConfig& config);
    StreamStatus getStreamStatus(const std::string& stream_id, const std::string& store_id = "");
    std::vector<StreamStatus> listStreams();
    
    void setStatusCallback(StatusCallback callback);
    bool isConnected() const;

private:
    std::unique_ptr<StreamController::Stub> stub_;
    std::string server_address_;
    StatusCallback status_callback_;
    bool connected_;
}; 