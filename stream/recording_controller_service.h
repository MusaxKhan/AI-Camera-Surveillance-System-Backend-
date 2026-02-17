#pragma once

#include <grpcpp/grpcpp.h>
#include <memory>
#include <string>
#include "RecordingControl.grpc.pb.h"

using grpc::ServerContext;
using grpc::ServerReaderWriter;
using grpc::Status;
using RecordingControl::RecordingController;
using RecordingControl::RecordingCommand;
using RecordingControl::RecordingResponse;
using RecordingControl::RecordingStatus;

#include "stream_manager.h"

class RecordingControllerServiceImpl final : public RecordingController::Service {
public:
    RecordingControllerServiceImpl(std::shared_ptr<StreamManager> stream_manager);
    ~RecordingControllerServiceImpl() = default;
    
    // Start recording (unary)
    Status StartRecording(ServerContext* context,
                         const RecordingCommand* request,
                         RecordingResponse* response) override;
    
    // Stop recording (unary)
    Status StopRecording(ServerContext* context,
                        const RecordingCommand* request,
                        RecordingResponse* response) override;
    
    // Get recording status (unary)
    Status GetRecordingStatus(ServerContext* context,
                             const RecordingCommand* request,
                             RecordingStatus* response) override;
    
    // Streaming control - bidirectional streaming for multiple commands
    Status ControlRecordingStream(ServerContext* context,
                                  ServerReaderWriter<RecordingResponse, RecordingCommand>* stream) override;
    
    // List all active recordings (server-side streaming)
    Status ListActiveRecordings(ServerContext* context,
                               const RecordingCommand* request,
                               grpc::ServerWriter<RecordingStatus>* writer) override;

private:
    std::shared_ptr<StreamManager> stream_manager_;
};


