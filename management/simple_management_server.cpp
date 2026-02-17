#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <atomic>
#include <csignal>
#include <grpcpp/grpcpp.h>
#include <grpcpp/client_context.h>
#include <grpcpp/create_channel.h>

#include "VideoStreamTransfer.grpc.pb.h"

using grpc::Channel;
using grpc::ClientContext;
using grpc::Status;
using VideoStreamTransfer::StreamController;
using VideoStreamTransfer::StreamControl;
using VideoStreamTransfer::StreamStatus;
using VideoStreamTransfer::ControlResponse;

class SimpleManagementServer {
public:
    SimpleManagementServer() : running_(false) {}
    
    void start() {
        running_ = true;
        std::cout << "=== Simple Management Server Starting ===" << std::endl;
        std::cout << "Management API available at: http://localhost:8080" << std::endl;
        std::cout << "Press Ctrl+C to stop" << std::endl;
        
        // Start HTTP server in a separate thread
        http_thread_ = std::thread(&SimpleManagementServer::runHttpServer, this);
        
        // Main loop
        while (running_) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }
        
        if (http_thread_.joinable()) {
            http_thread_.join();
        }
    }
    
    void stop() {
        running_ = false;
        std::cout << "=== Simple Management Server Stopping ===" << std::endl;
    }
    
private:
    void runHttpServer() {
        // Simple HTTP server simulation
        std::cout << "HTTP server thread started" << std::endl;
        
        while (running_) {
            // Simulate HTTP server running
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
    
    std::atomic<bool> running_;
    std::thread http_thread_;
};

class StreamControllerClient {
public:
    StreamControllerClient(std::shared_ptr<Channel> channel)
        : stub_(StreamController::NewStub(channel)) {}
    
    bool controlStream(const std::string& stream_id, const std::string& store_id, 
                      StreamControl::Action action) {
        StreamControl request;
        request.set_stream_id(stream_id);
        request.set_store_id(store_id);
        request.set_action(action);
        
        ControlResponse response;
        ClientContext context;
        
        Status status = stub_->ControlStream(&context, request, &response);
        
        if (status.ok()) {
            std::cout << "Stream control successful: " << response.message() << std::endl;
            return response.success();
        } else {
            std::cout << "Stream control failed: " << status.error_message() << std::endl;
            return false;
        }
    }
    
    StreamStatus getStreamStatus(const std::string& stream_id, const std::string& store_id) {
        StreamControl request;
        request.set_stream_id(stream_id);
        request.set_store_id(store_id);
        
        StreamStatus response;
        ClientContext context;
        
        Status status = stub_->GetStreamStatus(&context, request, &response);
        
        if (status.ok()) {
            std::cout << "Stream status retrieved successfully" << std::endl;
            std::cout << "  Stream ID: " << response.stream_id() << std::endl;
            std::cout << "  Store ID: " << response.store_id() << std::endl;
            std::cout << "  Active: " << (response.is_active() ? "Yes" : "No") << std::endl;
            std::cout << "  FPS: " << response.fps() << std::endl;
            std::cout << "  Frame Count: " << response.frame_count() << std::endl;
        } else {
            std::cout << "Failed to get stream status: " << status.error_message() << std::endl;
        }
        
        return response;
    }
    
private:
    std::unique_ptr<StreamController::Stub> stub_;
};

// Global flag for shutdown
std::atomic<bool> shutdown_requested(false);

// Signal handler
void signal_handler(int signal) {
    std::cout << "\nReceived interrupt signal, shutting down..." << std::endl;
    shutdown_requested = true;
}

int main(int argc, char** argv) {
    std::cout << "=== Video Management Component ===" << std::endl;
    
    // Set up signal handler
    signal(SIGINT, signal_handler);
    
    // Create gRPC channel to stream server
    std::string stream_server_address = "localhost:50051";
    auto channel = grpc::CreateChannel(stream_server_address, grpc::InsecureChannelCredentials());
    StreamControllerClient client(channel);
    
    // Test stream control
    std::cout << "\n[1] Testing stream control..." << std::endl;
    bool control_result = client.controlStream("test_stream", "store_123", StreamControl::START);
    
    // Test stream status
    std::cout << "\n[2] Testing stream status..." << std::endl;
    StreamStatus status = client.getStreamStatus("test_stream", "store_123");
    
    // Start management server
    std::cout << "\n[3] Starting management server..." << std::endl;
    SimpleManagementServer server;
    
    // Main loop with signal handling
    while (!shutdown_requested) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    
    server.stop();
    std::cout << "Management component shutdown complete." << std::endl;
    
    return 0;
} 