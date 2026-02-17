#include "frame_stream_service.h"
#include <iostream>

using grpc::ServerContext;
using grpc::Status;
using grpc::ServerReader;
using VideoStreamTransfer::FrameChunk;
using VideoStreamTransfer::ControlResponse;

FrameStreamServiceImpl::FrameStreamServiceImpl(
    std::shared_ptr<RecordingConfig::RecordingManager> manager)
    : recording_manager_(std::move(manager)) {}

Status FrameStreamServiceImpl::SendFrames(ServerContext* context,
                                          ServerReader<FrameChunk>* reader,
                                          ControlResponse* response) {
    FrameChunk frame;
    int count = 0;
    std::string cameraId;

    while (reader->Read(&frame)) {
        cameraId = frame.camera_id();

        // 🎯 Drop frames until recording is active
        if (!recording_manager_->isRecording(cameraId)) {
            // std::cout << "[SendFrames] Dropping frame (recording not started yet) for cameraId="
            //           << cameraId << std::endl;
            continue;
        }

        // ✅ Process only when recording is active
        recording_manager_->addFrameToRecording(
            cameraId,
            std::vector<uint8_t>(frame.frame_data().begin(), frame.frame_data().end()),
            frame.width(),
            frame.height(),
            frame.timestamp()
        );
        count++;
    }

    response->set_success(true);
    response->set_message("Processed " + std::to_string(count) + " frames.");
    return Status::OK;
}

