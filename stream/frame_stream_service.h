#pragma once

#include <grpcpp/grpcpp.h>
#include <memory>
#include <string>
#include "VideoStreamTransfer.grpc.pb.h"

using grpc::Server;
using grpc::ServerBuilder;
using grpc::ServerContext;
using grpc::ServerReader;
using grpc::ServerReaderWriter;
using grpc::Status;
using VideoStreamTransfer::FrameStream;
using VideoStreamTransfer::FrameChunk;
using VideoStreamTransfer::ControlResponse;

#include "stream_manager.h"

class FrameStreamServiceImpl final : public FrameStream::Service {
public:
    FrameStreamServiceImpl(std::shared_ptr<StreamManager> stream_manager);
    ~FrameStreamServiceImpl() = default;
    
    // Bidirectional streaming
    Status StreamFrames(ServerContext* context, 
                       ServerReaderWriter<FrameChunk, FrameChunk>* stream) override;
    
    // Unidirectional streaming
    Status SendFrames(ServerContext* context,
                      ServerReader<FrameChunk>* reader,
                      ControlResponse* response) override;

private:
    std::shared_ptr<StreamManager> stream_manager_;
}; 