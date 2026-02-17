#include "frame_sender.h"
#include <iostream>
#include <chrono>

FrameSender::FrameSender() 
    : running_(false), connected_(false), sequence_number_(0),
      sent_frame_count_(0), sent_total_bytes_(0) {
    last_log_time_ = std::chrono::steady_clock::now();
}

FrameSender::~FrameSender() {
    stop();
}

bool FrameSender::initialize(const SenderConfig& config) {
    config_ = config;
    
    // Clean up address format (remove https:// or http:// if present, gRPC uses plain host:port)
    std::string address_with_port = config_.server_address;
    bool is_https = false;
    if (address_with_port.find("https://") == 0) {
        address_with_port = address_with_port.substr(8);
        is_https = true;
    } else if (address_with_port.find("http://") == 0) {
        address_with_port = address_with_port.substr(7);
    }
    
    // Ensure address has explicit port (gRPC may default to 443 if missing)
    // Default to 443 for TLS (production), or detect from address
    bool use_tls = config_.use_ssl || is_https;
    if (address_with_port.find(':') == std::string::npos) {
        // Default to 443 with TLS for production (Cloud Run)
        address_with_port += ":443";
        use_tls = true;
        std::cout << "[FRAME_SENDER] ⚠️  No port in address, defaulting to 443 (TLS)" << std::endl;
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
                use_tls = config_.use_ssl;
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
    
    // Use TLS/SSL credentials for port 443 or when explicitly configured
    std::shared_ptr<grpc::ChannelCredentials> credentials;
    if (use_tls) {
        grpc::SslCredentialsOptions ssl_opts;
        credentials = grpc::SslCredentials(ssl_opts);
        std::cout << "[FRAME_SENDER] Using TLS/SSL credentials for secure connection" << std::endl;
    } else {
        credentials = grpc::InsecureChannelCredentials();
        std::cout << "[FRAME_SENDER] Using Insecure credentials (internal connection)" << std::endl;
    }
    
    std::cout << "[FRAME_SENDER] Connecting to: " << address_with_port << std::endl;
    channel_ = grpc::CreateCustomChannel(
        address_with_port, 
        credentials,
        channel_args
    );
    
    if (!channel_) {
        std::cerr << "[INGEST] ✗ Failed to create gRPC channel to " << address_with_port << std::endl;
        return false;
    }
    
    // Update config with the normalized address
    config_.server_address = address_with_port;
    
    stub_ = FrameStream::NewStub(channel_);
    
    if (!stub_) {
        std::cerr << "[INGEST] ✗ Failed to create gRPC stub" << std::endl;
        return false;
    }
    
    running_ = true;
    
    // Start connection and processing threads (connection happens asynchronously)
    connection_thread_ = std::thread(&FrameSender::connectionLoop, this);
    processing_thread_ = std::thread(&FrameSender::processQueue, this);
    
    return true;
}

bool FrameSender::sendFrame(const std::vector<uint8_t>& frame_data, int64_t timestamp, int32_t frame_number, bool is_key_frame) {
    if (!running_) {
        return false;
    }
    
    FrameChunk chunk;
    chunk.set_frame_data(frame_data.data(), frame_data.size());
    chunk.set_timestamp(timestamp);
    chunk.set_sequence_number(sequence_number_++);
    chunk.set_frame_number(frame_number);
    chunk.set_is_key_frame(is_key_frame);
    chunk.set_stream_id(config_.stream_id);
    chunk.set_camera_id(config_.camera_id);
    chunk.set_store_id(config_.store_id);
    
    // Add to queue
    {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        
        // Drop frames if queue is full
        if (frame_queue_.size() >= config_.max_queue_size) {
            frame_queue_.pop();
        }
        
        frame_queue_.push(chunk);
    }
    
    queue_cv_.notify_one();
    return true;
}

void FrameSender::stop() {
    if (!running_) {
        return;
    }
    
    running_ = false;
    connected_ = false;
    
    queue_cv_.notify_all();
    
    if (connection_thread_.joinable()) {
        connection_thread_.join();
    }
    
    if (processing_thread_.joinable()) {
        processing_thread_.join();
    }
    
    cleanup();
    
    std::cout << "Frame sender stopped" << std::endl;
}

bool FrameSender::isConnected() const {
    return connected_;
}

void FrameSender::setStatusCallback(StatusCallback callback) {
    status_callback_ = callback;
}

FrameSender::SenderConfig FrameSender::getConfig() const {
    return config_;
}

void FrameSender::updateConfig(const SenderConfig& new_config) {
    std::lock_guard<std::mutex> lock(queue_mutex_);
    // Update config (but don't change server_address or connection)
    config_.stream_id = new_config.stream_id;
    config_.camera_id = new_config.camera_id;
    config_.store_id = new_config.store_id;
    if (new_config.max_queue_size > 0) {
        config_.max_queue_size = new_config.max_queue_size;
    }
    std::cout << "[FRAME_SENDER] Config updated: stream_id=" << config_.stream_id 
              << ", camera_id=" << config_.camera_id << ", store_id=" << config_.store_id << std::endl;
}

void FrameSender::connectionLoop() {
    int connection_attempts = 0;
    bool connection_logged = false;
    while (running_) {
        if (!connected_) {
            connection_attempts++;
            if (connection_attempts == 1) {
                // Only log first attempt, subsequent attempts are silent unless they succeed
            }
            if (establishConnection()) {
                connected_ = true;
                connection_attempts = 0;  // Reset counter on successful connection
                if (!connection_logged) {
                    std::cout << "[INGEST] ✓ Connected to Stream Service: " << config_.server_address << std::endl;
                    connection_logged = true;
                } else {
                    std::cout << "[INGEST] ✓ Reconnected to Stream Service: " << config_.server_address << std::endl;
                }
                if (status_callback_) {
                    status_callback_(true, "Connected to server");
                }
            } else {
                // Only log failures on first few attempts, then be silent
                if (connection_attempts <= 3) {
                    std::cerr << "[INGEST] ⚠️  Connection attempt " << connection_attempts << " failed (will retry)" << std::endl;
                }
                if (status_callback_) {
                    status_callback_(false, "Failed to connect to server");
                }
                // Shorter delay for reconnection after stream timeout (1 second instead of 5)
                std::this_thread::sleep_for(std::chrono::seconds(1));
            }
        } else {
            // Check if connection is still valid by checking writer status
            // If writer is null or connection was lost, mark as disconnected
            if (!writer_) {
                connected_ = false;
                cleanup();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
    std::cout << "[FRAME_SENDER] Connection loop exiting" << std::endl;
}

bool FrameSender::establishConnection() {
    try {
        std::cout << "[FRAME_SENDER] Attempting to establish connection to: " << config_.server_address << std::endl;
        
        
        context_ = std::make_unique<ClientContext>();
        
        // Removed deadline to allow infinite streaming
        // auto deadline = std::chrono::system_clock::now() + std::chrono::seconds(10);
        // context_->set_deadline(deadline);
        
        // Create response object for the RPC (will be filled when Finish() is called)
        response_ = std::make_unique<ControlResponse>();
        writer_ = stub_->SendFrames(context_.get(), response_.get());
        
        if (!writer_) {
            return false;
        }
        
        // Connection success logged by connectionLoop()
        return true;
        
    } catch (const std::exception& e) {
        // Connection errors logged by connectionLoop()
        return false;
    }
}

void FrameSender::processQueue() {
    while (running_) {
        FrameChunk chunk;
        bool has_frame = false;
        {
            std::unique_lock<std::mutex> lock(queue_mutex_);
            queue_cv_.wait(lock, [this] { return !running_ || !frame_queue_.empty(); });
            
            if (!running_) {
                break;
            }
            
            if (!frame_queue_.empty()) {
                chunk = frame_queue_.front();
                frame_queue_.pop();
                has_frame = true;
            }
        }
        
        if (has_frame && connected_ && writer_) {
            try {
                size_t frame_size = chunk.frame_data().size();
                sent_total_bytes_ += frame_size;
                int current_count = ++sent_frame_count_;
                
                if (!writer_->Write(chunk)) {
                    // Stream write failed - likely due to timeout or connection issue
                    // This is expected for long-running streams (Cloud Run has stream duration limits)
                    std::cout << "[INGEST] → Stream write failed, will reconnect automatically" << std::endl;
                    connected_ = false;
                    cleanup();
                    // Notify connection loop to reconnect immediately
                    queue_cv_.notify_all();
                    // Connection loop will automatically attempt to reconnect
                } else {
                    // Log frame sending progress every 100 frames or every 5 seconds
                    auto now = std::chrono::steady_clock::now();
                    auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - last_log_time_).count();
                    
                    if (current_count % 100 == 0 || elapsed >= 5) {
                        size_t total_bytes = sent_total_bytes_.load();
                        double avg_size = total_bytes / (double)current_count;
                        double fps = elapsed > 0 ? current_count / (double)elapsed : 0;
                        std::cout << "[INGEST] → Sending frames" << std::endl;
                        std::cout << "[INGEST]   Stream: " << chunk.stream_id() << " | Camera: " << chunk.camera_id() << std::endl;
                        std::cout << "[INGEST]   Sent: " << current_count << " frames | " 
                                 << (total_bytes / 1024) << " KB | Avg: " << (int)avg_size << " bytes | FPS: " << (int)fps << std::endl;
                        last_log_time_ = now;
                    }
                }
            } catch (const std::exception& e) {
                std::cerr << "[INGEST] ✗ Exception during frame write: " << e.what() << std::endl;
                connected_ = false;
                cleanup();
                // Notify connection loop to reconnect immediately
                queue_cv_.notify_all();
            }
        }
    }
}

void FrameSender::cleanup() {
    if (writer_) {
        writer_->WritesDone();
        Status status = writer_->Finish();
        if (!status.ok()) {
            std::string error_msg = status.error_message();
            std::cerr << "Stream finished with error: " << error_msg << std::endl;
            
            // Check if it's a stream duration/timeout error - this is expected for long-running streams
            if (error_msg.find("max stream duration") != std::string::npos ||
                error_msg.find("upstream max stream duration") != std::string::npos ||
                error_msg.find("DEADLINE_EXCEEDED") != std::string::npos) {
                std::cout << "[FRAME_SENDER] → Stream duration limit reached (this is normal for long streams)" << std::endl;
                std::cout << "[FRAME_SENDER] → Will automatically reconnect and continue streaming" << std::endl;
            }
        } else if (response_) {
            std::cout << "[FRAME_SENDER] Server response: success=" << response_->success() 
                      << ", message=" << response_->message() << std::endl;
        }
        writer_.reset();
    }
    
    context_.reset();
    response_.reset();
} 