#pragma once

#include <grpcpp/grpcpp.h>
#include "VideoStreamTransfer.grpc.pb.h"   // generated proto headers

using grpc::Channel;
using grpc::ClientContext;
using grpc::Status;
using grpc::ClientWriter;
using VideoStreamTransfer::FrameChunk;
using VideoStreamTransfer::ControlResponse;
using VideoStreamTransfer::FrameStream;

class ManagementClient {
public:
    explicit ManagementClient(const std::shared_ptr<Channel>& channel);

    // Open stream and send frames
    bool openStream();
    bool sendFrame(const FrameChunk& frame);
    bool closeStream();

private:
    std::unique_ptr<FrameStream::Stub> stub_;
    std::unique_ptr<ClientWriter<FrameChunk>> writer_;
    ClientContext context_;
    ControlResponse response_;
    bool stream_open_;
};
