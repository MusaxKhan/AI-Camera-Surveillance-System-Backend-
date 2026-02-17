#pragma once
#define GRPC_DISABLE_EXPERIMENTAL_API 1

#include <grpcpp/server.h>
#include <grpcpp/server_builder.h>
#include <grpcpp/server_context.h>
#include <grpcpp/security/server_credentials.h>
#include <mutex>
#include <queue>
#include <map>
#include "AIModelStreamTransfer.grpc.pb.h"
#include "../management/recording_config.h"

// Frame buffer for storing AI model frames
struct AIModelFrame {
    std::vector<uint8_t> frame_data;
    int64_t timestamp;
    int32_t frame_number;
    std::string camera_id;
    std::string model_name;
    double threshold_value;
    int32_t width;
    int32_t height;
};

class AIModelStreamServiceImpl final : public AIModelStreamTransfer::AIModelFrameStream::Service,
                                       public AIModelStreamTransfer::AIModelVideoStreamService::Service
{
public:
    explicit AIModelStreamServiceImpl(std::shared_ptr<RecordingConfig::RecordingManager> manager);

    // Frame streaming service
    grpc::Status SendFrames(grpc::ServerContext* context,
                            grpc::ServerReader<AIModelStreamTransfer::AIModelFrameChunk>* reader,
                            AIModelStreamTransfer::AIModelControlResponse* response) override;
    
    // Frame retrieval service
    grpc::Status GetNextFrame(grpc::ServerContext* context,
                             const AIModelStreamTransfer::Empty* request,
                             AIModelStreamTransfer::AIModelFrameResponse* response) override;
    
    // Recording management
    bool startRecording(const std::string& camera_id, const std::string& model_name = "", double threshold = 0.0);
    bool stopRecording(const std::string& camera_id);
    bool isRecording(const std::string& camera_id) const;
    std::string getRecordingStatus(const std::string& camera_id) const;
    
private:
    std::shared_ptr<RecordingConfig::RecordingManager> recording_manager_;
    
    // Frame buffer for retrieval (stores last frame per camera)
    std::map<std::string, AIModelFrame> latest_frames_;
    std::mutex frames_mutex_;
    
    // Track active streams
    std::map<std::string, std::string> active_streams_; // camera_id -> model_name
    std::mutex streams_mutex_;
};

