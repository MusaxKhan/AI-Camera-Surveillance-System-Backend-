#pragma once
#define GRPC_DISABLE_EXPERIMENTAL_API 1

#include <grpcpp/server.h>
#include <grpcpp/server_builder.h>
#include <grpcpp/server_context.h>
#include <grpcpp/security/server_credentials.h>
#include "VideoStreamTransfer.grpc.pb.h"
#include "recording_config.h"

class FrameStreamServiceImpl final : public VideoStreamTransfer::FrameStream::Service 
{
public:
    explicit FrameStreamServiceImpl(std::shared_ptr<RecordingConfig::RecordingManager> manager);

    grpc::Status SendFrames(grpc::ServerContext* context,
                            grpc::ServerReader<VideoStreamTransfer::FrameChunk>* reader,
                            VideoStreamTransfer::ControlResponse* response) override;
private:
    std::shared_ptr<RecordingConfig::RecordingManager> recording_manager_;
};