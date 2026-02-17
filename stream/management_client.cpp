#include "management_client.h"
#include <iostream>

ManagementClient::ManagementClient(const std::shared_ptr<Channel>& channel)
    : stub_(FrameStream::NewStub(channel)), stream_open_(false) {}

bool ManagementClient::openStream() {
    if (stream_open_) return true;

    writer_ = stub_->SendFrames(&context_, &response_);
    if (!writer_) {
        std::cerr << "Failed to open gRPC stream to management." << std::endl;
        return false;
    }
    stream_open_ = true;
    return true;
}

bool ManagementClient::sendFrame(const FrameChunk& frame) {
    if (!stream_open_) {
        std::cerr << "Stream not open. Call openStream() first." << std::endl;
        return false;
    }
    if (!writer_->Write(frame)) {
        std::cerr << "Failed to write frame to management." << std::endl;
        stream_open_ = false;
        return false;
    }
    return true;
}

bool ManagementClient::closeStream() {
    if (!stream_open_) return true;

    writer_->WritesDone();
    Status status = writer_->Finish();
    stream_open_ = false;

    if (status.ok()) {
        std::cout << "SendFrames finished successfully: "
                  << response_.message() << std::endl;
        return true;
    } else {
        std::cerr << "SendFrames RPC failed: " << status.error_message() << std::endl;
        return false;
    }
}
