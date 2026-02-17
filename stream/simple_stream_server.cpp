// #include <iostream>
// #include <memory>
// #include <string>
// #include <grpcpp/grpcpp.h>
// #include <grpcpp/server.h>
// #include <grpcpp/server_builder.h>
// #include <grpcpp/server_context.h>
// #include <grpcpp/security/server_credentials.h>

// #include "VideoStreamTransfer.grpc.pb.h"
// using grpc::Server;
// using grpc::ServerBuilder;
// using grpc::ServerContext;
// using grpc::ServerReaderWriter;
// using grpc::Status;
// using VideoStreamTransfer::FrameStream;
// using VideoStreamTransfer::FrameChunk;
// using VideoStreamTransfer::ControlResponse;
// using VideoStreamTransfer::StreamController;
// using VideoStreamTransfer::VideoStreamService;

// class SimpleFrameStreamServiceImpl final : public FrameStream::Service {
// public:
//     Status StreamFrames(ServerContext* context, 
//                        ServerReaderWriter<FrameChunk, FrameChunk>* stream) override {
//         std::cout << "=== Stream Server: New client connected ===" << std::endl;
        
//         FrameChunk frame;
//         int frame_count = 0;
        
//         while (stream->Read(&frame)) {
//             frame_count++;
//             std::cout << "Received frame #" << frame_count 
//                       << " from camera: " << frame.camera_id()
//                       << " store: " << frame.store_id()
//                       << " timestamp: " << frame.timestamp()
//                       << " size: " << frame.frame_data().size() << " bytes" << std::endl;
            
//             // Send acknowledgment frame back
//             FrameChunk response;
//             response.set_camera_id(frame.camera_id());
//             response.set_store_id(frame.store_id());
//             response.set_timestamp(frame.timestamp());
//             response.set_frame_number(frame.frame_number());
//             response.set_frame_data("ack");
//             stream->Write(response);
//         }
        
//         std::cout << "=== Stream Server: Client disconnected. Total frames: " << frame_count << " ===" << std::endl;
//         return Status::OK;
//     }
    
//     Status SendFrames(ServerContext* context, 
//                      grpc::ServerReader<FrameChunk>* reader,
//                      ControlResponse* response) override {
//         std::cout << "=== Stream Server: SendFrames called ===" << std::endl;
        
//         FrameChunk frame;
//         int frame_count = 0;
        
//         while (reader->Read(&frame)) {
//             frame_count++;
//             std::cout << "Received frame #" << frame_count 
//                       << " from camera: " << frame.camera_id()
//                       << " store: " << frame.store_id()
//                       << " timestamp: " << frame.timestamp()
//                       << " size: " << frame.frame_data().size() << " bytes" << std::endl;
//             // if (stream_manager) 
//             // {
//             //     if (!stream_manager->isStreamActive(frame.stream_id())) 
//             //     {
//             //         std::cout << "Creating new stream in StreamManager for " << frame.stream_id() << " / " << frame.store_id() << std::endl;
//             //         stream_manager->addStream(frame.stream_id(), frame.store_id(), 100);
//             //     }
            
//             //     bool ok = stream_manager->addFrame(frame.stream_id(), frame);
//             //     if (!ok) 
//             //     {
//             //         std::cerr << "⚠️ Failed to add frame to stream: " << frame.stream_id() << std::endl;
//             //     }
//             // }
//         }
        
//         response->set_success(true);
//         response->set_message("Frames received successfully");
//         response->set_stream_id("test_stream");
        
//         std::cout << "=== Stream Server: SendFrames completed. Total frames: " << frame_count << " ===" << std::endl;
//         return Status::OK;
//     }
// };

// class SimpleStreamControllerServiceImpl final : public StreamController::Service {
// public:
//     Status ControlStream(ServerContext* context, 
//                         const VideoStreamTransfer::StreamControl* request, 
//                         ControlResponse* response) override {
//         std::cout << "=== Stream Controller: ControlStream called ===" << std::endl;
//         response->set_success(true);
//         response->set_message("Stream control received");
//         response->set_stream_id(request->stream_id());
//         return Status::OK;
//     }
    
//     Status GetStreamStatus(ServerContext* context, 
//                           const VideoStreamTransfer::StreamControl* request, 
//                           VideoStreamTransfer::StreamStatus* response) override {
//         std::cout << "=== Stream Controller: GetStreamStatus called ===" << std::endl;
//         response->set_stream_id(request->stream_id());
//         response->set_store_id(request->store_id());
//         response->set_is_active(true);
//         response->set_fps(30.0);
//         response->set_frame_count(100);
//         return Status::OK;
//     }
// };

// class SimpleVideoStreamServiceImpl final : public VideoStreamService::Service {
// public:
//     Status GetNextFrame(ServerContext* context, 
//                        const VideoStreamTransfer::Empty* request, 
//                        VideoStreamTransfer::FrameResponse* response) override {
//         std::cout << "=== Video Stream Service: GetNextFrame called ===" << std::endl;
//         response->set_camera_id("test_camera");
//         response->set_store_id("test_store");
//         response->set_frame_bytes("");
//         response->set_frame_number(1);
//         return Status::OK;
//     }
// };

// void RunServer() {
//     std::string server_address("0.0.0.0:50051");
//     SimpleFrameStreamServiceImpl frame_service;
//     SimpleStreamControllerServiceImpl controller_service;
//     SimpleVideoStreamServiceImpl video_service;

//     ServerBuilder builder;
//     builder.AddListeningPort(server_address, grpc::InsecureServerCredentials());
//     builder.RegisterService(&frame_service);
//     builder.RegisterService(&controller_service);
//     builder.RegisterService(&video_service);

//     std::cout << "=== Simple Stream Server Starting ===" << std::endl;
//     std::cout << "Listening on: " << server_address << std::endl;
//     std::cout << "Press Ctrl+C to stop" << std::endl;
    
//     std::unique_ptr<Server> server(builder.BuildAndStart());
//     server->Wait();
// }

// int main(int argc, char** argv) {
//     RunServer();
//     return 0;
// } 

#include <iostream>
#include <memory>
#include <string>
#include <grpcpp/grpcpp.h>
#include <grpcpp/server.h>
#include <grpcpp/server_builder.h>
#include <grpcpp/server_context.h>
#include <grpcpp/security/server_credentials.h>

#include "VideoStreamTransfer.grpc.pb.h"
#include "management_client.h"
using grpc::Server;
using grpc::ServerBuilder;
using grpc::ServerContext;
using grpc::ServerReaderWriter;
using grpc::Status;
using VideoStreamTransfer::FrameStream;
using VideoStreamTransfer::FrameChunk;
using VideoStreamTransfer::ControlResponse;
using VideoStreamTransfer::StreamController;
using VideoStreamTransfer::VideoStreamService;

class SimpleFrameStreamServiceImpl final : public FrameStream::Service {
public:
    Status StreamFrames(ServerContext* context, 
                       ServerReaderWriter<FrameChunk, FrameChunk>* stream) override {
        std::cout << "=== Stream Server: New client connected ===" << std::endl;
        
        FrameChunk frame;
        int frame_count = 0;
        
        while (stream->Read(&frame)) {
            frame_count++;
            std::cout << "Received frame #" << frame_count 
                      << " from camera: " << frame.camera_id()
                      << " store: " << frame.store_id()
                      << " timestamp: " << frame.timestamp()
                      << " size: " << frame.frame_data().size() << " bytes" << std::endl;
            
            // Send acknowledgment frame back
            FrameChunk response;
            response.set_camera_id(frame.camera_id());
            response.set_store_id(frame.store_id());
            response.set_timestamp(frame.timestamp());
            response.set_frame_number(frame.frame_number());
            response.set_frame_data("ack");
            stream->Write(response);
        }
        
        std::cout << "=== Stream Server: Client disconnected. Total frames: " << frame_count << " ===" << std::endl;
        return Status::OK;
    }
    
    Status SendFrames(ServerContext* context, 
                 grpc::ServerReader<FrameChunk>* reader,
                 ControlResponse* response) override 
                 {
        std::cout << "=== Stream Server: SendFrames called ===" << std::endl;
        
        auto channel = grpc::CreateChannel("localhost:50052", grpc::InsecureChannelCredentials());
        ManagementClient mgmt_client(channel);
        mgmt_client.openStream();

        FrameChunk frame;
        int frame_count = 0;
        
        while (reader->Read(&frame)) {
            frame_count++;
            std::cout << "Received frame #" << frame_count 
                    << " from camera: " << frame.camera_id()
                    << " store: " << frame.store_id()
                    << " timestamp: " << frame.timestamp()
                    << " size: " << frame.frame_data().size() << " bytes" << std::endl;

            if(!mgmt_client.sendFrame(frame)) {
                std::cout << "Stopped sending frames to management." << std::endl;
                break;
            }
        }
        
        mgmt_client.closeStream();

        response->set_success(true);
        response->set_message("Frames received successfully");
        response->set_stream_id("test_stream");
        std::cout << "=== Stream Server: SendFrames completed. Total frames: " << frame_count << " ===" << std::endl;
        return Status::OK;
    }
};

class SimpleStreamControllerServiceImpl final : public StreamController::Service {
public:
    Status ControlStream(ServerContext* context, 
                        const VideoStreamTransfer::StreamControl* request, 
                        ControlResponse* response) override {
        std::cout << "=== Stream Controller: ControlStream called ===" << std::endl;
        response->set_success(true);
        response->set_message("Stream control received");
        response->set_stream_id(request->stream_id());
        return Status::OK;
    }
    
    Status GetStreamStatus(ServerContext* context, 
                          const VideoStreamTransfer::StreamControl* request, 
                          VideoStreamTransfer::StreamStatus* response) override {
        std::cout << "=== Stream Controller: GetStreamStatus called ===" << std::endl;
        response->set_stream_id(request->stream_id());
        response->set_store_id(request->store_id());
        response->set_is_active(true);
        response->set_fps(30.0);
        response->set_frame_count(100);
        return Status::OK;
    }
};

class SimpleVideoStreamServiceImpl final : public VideoStreamService::Service {
public:
    Status GetNextFrame(ServerContext* context, 
                       const VideoStreamTransfer::Empty* request, 
                       VideoStreamTransfer::FrameResponse* response) override {
        std::cout << "=== Video Stream Service: GetNextFrame called ===" << std::endl;
        response->set_camera_id("test_camera");
        response->set_store_id("test_store");
        response->set_frame_bytes("");
        response->set_frame_number(1);
        return Status::OK;
    }
};

void RunServer() {
    std::string server_address("0.0.0.0:50051");
    SimpleFrameStreamServiceImpl frame_service;
    SimpleStreamControllerServiceImpl controller_service;
    SimpleVideoStreamServiceImpl video_service;

    ServerBuilder builder;
    builder.AddListeningPort(server_address, grpc::InsecureServerCredentials());
    builder.RegisterService(&frame_service);
    builder.RegisterService(&controller_service);
    builder.RegisterService(&video_service);

    std::cout << "=== Simple Stream Server Starting ===" << std::endl;
    std::cout << "Listening on: " << server_address << std::endl;
    std::cout << "Press Ctrl+C to stop" << std::endl;
    
    std::unique_ptr<Server> server(builder.BuildAndStart());
    server->Wait();
}

int main(int argc, char** argv) {
    RunServer();
    return 0;
} 