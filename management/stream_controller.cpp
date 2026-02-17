#include "stream_controller.h"
#include <iostream>

StreamControllerClient::StreamControllerClient() : connected_(false) {
}

StreamControllerClient::~StreamControllerClient() = default;

bool StreamControllerClient::initialize(const std::string& server_address, bool use_ssl) {
    server_address_ = server_address;
    
    // Clean up address format (remove https:// or http:// if present, gRPC uses plain host:port)
    std::string address_with_port = server_address;
    bool is_https = false;
    if (address_with_port.find("https://") == 0) {
        address_with_port = address_with_port.substr(8);
        is_https = true;
    } else if (address_with_port.find("http://") == 0) {
        address_with_port = address_with_port.substr(7);
    }
    
    // Ensure address has explicit port (gRPC may default to 443 if missing)
    // Default to 443 for TLS (production), or detect from address
    bool use_tls = use_ssl || is_https;
    if (address_with_port.find(':') == std::string::npos) {
        // Default to 443 with TLS for production (Cloud Run)
        address_with_port += ":443";
        use_tls = true;
        std::cout << "[STREAM_CLIENT] ⚠️  No port in address, defaulting to 443 (TLS)" << std::endl;
    } else {
        // Check if port is 443 to determine TLS usage
        size_t colon_pos = address_with_port.find(':');
        if (colon_pos != std::string::npos) {
            std::string port_str = address_with_port.substr(colon_pos + 1);
            int port = std::atoi(port_str.c_str());
            if (port == 443) {
                use_tls = true;
            } else if (port == 8080) {
                // Port 8080 typically means internal/insecure (but can be overridden by use_ssl flag)
                use_tls = use_ssl;
            }
        }
    }
    
    // Create gRPC channel with IPv4 preference and explicit port handling
    grpc::ChannelArguments channel_args;
    channel_args.SetInt("grpc.ipv6_resolver", 0);  // Prefer IPv4
    channel_args.SetString("grpc.dns_resolver", "native");
    channel_args.SetInt("grpc.keepalive_time_ms", 30000);
    channel_args.SetInt("grpc.keepalive_timeout_ms", 5000);
    channel_args.SetInt("grpc.keepalive_permit_without_calls", 1);
    // Force explicit port usage
    channel_args.SetString("grpc.primary_user_agent", "huvio-management/1.0");
    
    // Determine credentials - use TLS for port 443 or when explicitly configured
    std::shared_ptr<grpc::ChannelCredentials> credentials;
    if (use_tls) {
        grpc::SslCredentialsOptions ssl_opts;
        credentials = grpc::SslCredentials(ssl_opts);
        std::cout << "[STREAM_CLIENT] Using TLS/SSL credentials for secure connection" << std::endl;
    } else {
        credentials = grpc::InsecureChannelCredentials();
        std::cout << "[STREAM_CLIENT] Using Insecure credentials (internal connection)" << std::endl;
    }
    
    std::cout << "[STREAM_CLIENT] Connecting to: " << address_with_port << std::endl;
    auto channel = grpc::CreateCustomChannel(
        address_with_port, 
        credentials,
        channel_args
    );
    
    if (!channel) {
        std::cerr << "[STREAM_CLIENT] ✗ Failed to create gRPC channel to " << address_with_port << std::endl;
        return false;
    }
    
    stub_ = StreamController::NewStub(channel);
    
    if (!stub_) {
        std::cerr << "[STREAM_CLIENT] ✗ Failed to create gRPC stub" << std::endl;
        return false;
    }
    
    connected_ = true;
    // Connection logged by management service
    return true;
}

bool StreamControllerClient::controlStream(const StreamConfig& config) {
    if (!connected_ || !stub_) {
        std::cerr << "[STREAM_CLIENT] ✗ Not connected to stream service" << std::endl;
        return false;
    }
    
    StreamControl request;
    request.set_stream_id(config.stream_id);
    request.set_store_id(config.store_id);
    
    // Set action
    if (config.action == "start") {
        request.set_action(VideoStreamTransfer::StreamControl_Action_START);
    } else if (config.action == "stop") {
        request.set_action(VideoStreamTransfer::StreamControl_Action_STOP);
    } else if (config.action == "pause") {
        request.set_action(VideoStreamTransfer::StreamControl_Action_PAUSE);
    } else if (config.action == "resume") {
        request.set_action(VideoStreamTransfer::StreamControl_Action_RESUME);
    } else {
        std::cerr << "[STREAM_CLIENT] ✗ Invalid action: " << config.action << std::endl;
        return false;
    }
    
    // Add parameters
    for (const auto& [key, value] : config.parameters) {
        request.mutable_parameters()->insert({key, value});
    }
    
    // Make gRPC call with timeout
    ClientContext context;
    context.set_deadline(std::chrono::system_clock::now() + std::chrono::seconds(10));
    ControlResponse response;
    
    Status status = stub_->ControlStream(&context, request, &response);
    
    if (status.ok()) {
        if (response.success()) {
            if (status_callback_) {
                status_callback_(true, response.message());
            }
            return true;
        } else {
            if (status_callback_) {
                status_callback_(false, response.message());
            }
            std::cerr << "[STREAM_CLIENT] ✗ Stream control failed: " << response.message() << std::endl;
            return false;
        }
    } else {
        std::cerr << "[STREAM_CLIENT] ✗ gRPC call failed: " << status.error_message() << std::endl;
        std::cerr << "[STREAM_CLIENT]   Server address: " << server_address_ << std::endl;
        std::cerr << "[STREAM_CLIENT]   Error code: " << status.error_code() << std::endl;
        std::cerr << "[STREAM_CLIENT]   Error details: " << status.error_details() << std::endl;
        return false;
    }
}

StreamStatus StreamControllerClient::getStreamStatus(const std::string& stream_id, const std::string& store_id) {
    StreamStatus status;
    
    if (!connected_ || !stub_) {
        return status;
    }
    
    StreamControl request;
    request.set_stream_id(stream_id);
    request.set_store_id(store_id);
    request.set_action(VideoStreamTransfer::StreamControl_Action_START); // Dummy action
    
    ClientContext context;
    context.set_deadline(std::chrono::system_clock::now() + std::chrono::seconds(10));
    Status grpc_status = stub_->GetStreamStatus(&context, request, &status);
    
    if (!grpc_status.ok()) {
        std::cerr << "[STREAM_CLIENT] ✗ Failed to get stream status: " << grpc_status.error_message() << std::endl;
    }
    
    return status;
}

std::vector<StreamStatus> StreamControllerClient::listStreams() {
    std::vector<StreamStatus> streams;
    
    if (!connected_ || !stub_) {
        return streams;
    }
    
    StreamControl request;
    request.set_stream_id(""); // Empty for listing all streams
    request.set_action(VideoStreamTransfer::StreamControl_Action_START); // Dummy action
    
    ClientContext context;
    context.set_deadline(std::chrono::system_clock::now() + std::chrono::seconds(10));
    auto reader = stub_->ListStreams(&context, request);
    
    StreamStatus stream;
    while (reader->Read(&stream)) {
        streams.push_back(stream);
    }
    
    Status status = reader->Finish();
    if (!status.ok()) {
        std::cerr << "[STREAM_CLIENT] ✗ Failed to list streams: " << status.error_message() << std::endl;
    }
    
    return streams;
}

void StreamControllerClient::setStatusCallback(StatusCallback callback) {
    status_callback_ = callback;
}

bool StreamControllerClient::isConnected() const {
    return connected_;
} 