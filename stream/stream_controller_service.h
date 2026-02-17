#pragma once

#include <grpcpp/grpcpp.h>
#include <memory>
#include <string>
#include "VideoStreamTransfer.grpc.pb.h"

using grpc::ServerContext;
using grpc::ServerWriter;
using grpc::Status;
using VideoStreamTransfer::StreamController;
using VideoStreamTransfer::StreamControl;
using VideoStreamTransfer::ControlResponse;
using VideoStreamTransfer::StreamStatus;

#include "stream_manager.h"

class StreamControllerServiceImpl final : public StreamController::Service {
public:
    StreamControllerServiceImpl(std::shared_ptr<StreamManager> stream_manager);
    ~StreamControllerServiceImpl() = default;
    
    // Control stream operations
    Status ControlStream(ServerContext* context,
                        const StreamControl* request,
                        ControlResponse* response) override;
    
    // Get stream status
    Status GetStreamStatus(ServerContext* context,
                          const StreamControl* request,
                          StreamStatus* response) override;
    
    // List all active streams
    Status ListStreams(ServerContext* context,
                       const StreamControl* request,
                       grpc::ServerWriter<StreamStatus>* writer) override;

private:
    std::shared_ptr<StreamManager> stream_manager_;
};

