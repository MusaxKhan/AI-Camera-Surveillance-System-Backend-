#include "recording_controller_client.h"
#include <iostream>

RecordingControllerClient::RecordingControllerClient() : connected_(false) {
}

RecordingControllerClient::~RecordingControllerClient() = default;

bool RecordingControllerClient::initialize(const std::string& server_address, bool use_ssl) {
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
    bool use_tls = use_ssl || is_https;
    if (address_with_port.find(':') == std::string::npos) {
        // Default to 50051 for stream service gRPC port
        address_with_port += ":50051";
        use_tls = false; // Default to insecure for internal connections
        std::cout << "[RECORDING_CLIENT] ⚠️  No port in address, defaulting to 50051 (insecure)" << std::endl;
    } else {
        // Check if port is 443 to determine TLS usage
        size_t colon_pos = address_with_port.find(':');
        if (colon_pos != std::string::npos) {
            std::string port_str = address_with_port.substr(colon_pos + 1);
            int port = std::atoi(port_str.c_str());
            if (port == 443) {
                use_tls = true;
            } else if (port == 50051 || port == 8080) {
                // Port 50051/8080 typically means internal/insecure
                use_tls = use_ssl;
            }
        }
    }
    
    // Create gRPC channel with IPv4 preference
    grpc::ChannelArguments channel_args;
    channel_args.SetInt("grpc.ipv6_resolver", 0);  // Prefer IPv4
    channel_args.SetString("grpc.dns_resolver", "native");
    channel_args.SetInt("grpc.keepalive_time_ms", 30000);
    channel_args.SetInt("grpc.keepalive_timeout_ms", 5000);
    channel_args.SetInt("grpc.keepalive_permit_without_calls", 1);
    channel_args.SetString("grpc.primary_user_agent", "huvio-management/1.0");
    
    // Determine credentials
    std::shared_ptr<grpc::ChannelCredentials> credentials;
    if (use_tls) {
        grpc::SslCredentialsOptions ssl_opts;
        credentials = grpc::SslCredentials(ssl_opts);
        std::cout << "[RECORDING_CLIENT] Using TLS/SSL credentials for secure connection" << std::endl;
    } else {
        credentials = grpc::InsecureChannelCredentials();
        std::cout << "[RECORDING_CLIENT] Using Insecure credentials (internal connection)" << std::endl;
    }
    
    std::cout << "[RECORDING_CLIENT] Connecting to: " << address_with_port << std::endl;
    auto channel = grpc::CreateCustomChannel(
        address_with_port, 
        credentials,
        channel_args
    );
    
    if (!channel) {
        std::cerr << "[RECORDING_CLIENT] ✗ Failed to create gRPC channel to " << address_with_port << std::endl;
        return false;
    }
    
    stub_ = RecordingController::NewStub(channel);
    
    if (!stub_) {
        std::cerr << "[RECORDING_CLIENT] ✗ Failed to create gRPC stub" << std::endl;
        return false;
    }
    
    connected_ = true;
    std::cout << "[RECORDING_CLIENT] ✓ Connected to Recording Controller service" << std::endl;
    return true;
}

bool RecordingControllerClient::startRecording(const std::string& camera_id, 
                                               const std::string& theft_notification_id,
                                               const std::string& stream_type,
                                               int duration_seconds) {
    if (!connected_ || !stub_) {
        std::cerr << "[RECORDING_CLIENT] ✗ Not connected to recording controller service" << std::endl;
        if (status_callback_) {
            status_callback_(false, "Not connected to recording controller service");
        }
        return false;
    }
    
    RecordingCommand request;
    request.set_camera_id(camera_id);
    request.set_stream_type(stream_type);
    request.set_theft_notification_id(theft_notification_id);
    request.set_duration_seconds(duration_seconds);
    
    ClientContext context;
    context.set_deadline(std::chrono::system_clock::now() + std::chrono::seconds(10));
    RecordingResponse response;
    
    Status status = stub_->StartRecording(&context, request, &response);
    
    if (status.ok()) {
        if (response.success()) {
            std::cout << "[RECORDING_CLIENT] ✓ Recording started for camera: " << camera_id << std::endl;
            if (status_callback_) {
                status_callback_(true, "Recording started: " + response.message());
            }
            return true;
        } else {
            std::cerr << "[RECORDING_CLIENT] ✗ Failed to start recording: " << response.message() << std::endl;
            if (status_callback_) {
                status_callback_(false, "Failed to start recording: " + response.message());
            }
            return false;
        }
    } else {
        std::cerr << "[RECORDING_CLIENT] ✗ gRPC error: " << status.error_message() << std::endl;
        if (status_callback_) {
            status_callback_(false, "gRPC error: " + status.error_message());
        }
        return false;
    }
}

bool RecordingControllerClient::stopRecording(const std::string& camera_id, const std::string& stream_type) {
    if (!connected_ || !stub_) {
        std::cerr << "[RECORDING_CLIENT] ✗ Not connected to recording controller service" << std::endl;
        if (status_callback_) {
            status_callback_(false, "Not connected to recording controller service");
        }
        return false;
    }
    
    RecordingCommand request;
    request.set_camera_id(camera_id);
    request.set_stream_type(stream_type);
    
    ClientContext context;
    context.set_deadline(std::chrono::system_clock::now() + std::chrono::seconds(10));
    RecordingResponse response;
    
    Status status = stub_->StopRecording(&context, request, &response);
    
    if (status.ok()) {
        if (response.success()) {
            std::cout << "[RECORDING_CLIENT] ✓ Recording stopped for camera: " << camera_id << std::endl;
            if (status_callback_) {
                status_callback_(true, "Recording stopped: " + response.message());
            }
            return true;
        } else {
            std::cerr << "[RECORDING_CLIENT] ✗ Failed to stop recording: " << response.message() << std::endl;
            if (status_callback_) {
                status_callback_(false, "Failed to stop recording: " + response.message());
            }
            return false;
        }
    } else {
        std::cerr << "[RECORDING_CLIENT] ✗ gRPC error: " << status.error_message() << std::endl;
        if (status_callback_) {
            status_callback_(false, "gRPC error: " + status.error_message());
        }
        return false;
    }
}

RecordingStatus RecordingControllerClient::getRecordingStatus(const std::string& camera_id) {
    RecordingStatus status;
    
    if (!connected_ || !stub_) {
        status.set_camera_id(camera_id);
        status.set_is_recording(false);
        status.set_status("not_connected");
        return status;
    }
    
    RecordingCommand request;
    request.set_camera_id(camera_id);
    
    ClientContext context;
    context.set_deadline(std::chrono::system_clock::now() + std::chrono::seconds(10));
    
    Status grpc_status = stub_->GetRecordingStatus(&context, request, &status);
    
    if (!grpc_status.ok()) {
        status.set_camera_id(camera_id);
        status.set_is_recording(false);
        status.set_status("error: " + grpc_status.error_message());
    }
    
    return status;
}

void RecordingControllerClient::setStatusCallback(StatusCallback callback) {
    status_callback_ = callback;
}

bool RecordingControllerClient::isConnected() const {
    return connected_;
}


