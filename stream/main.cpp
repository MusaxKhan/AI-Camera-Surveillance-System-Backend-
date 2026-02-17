#include <iostream>
#include <memory>
#include <signal.h>
#include <thread>
#include <chrono>
#include <cstdlib>
#include <fstream>

#include <grpcpp/grpcpp.h>
#include <grpcpp/ext/proto_server_reflection_plugin.h>
#include <grpcpp/health_check_service_interface.h>

#include "frame_stream_service.h"
#include "stream_controller_service.h"
#include "recording_controller_service.h"
#include "stream_manager.h"
#include "../management/config_loader.h"

#ifdef _WIN32
#include <stdlib.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <fcntl.h>
#include <errno.h>
#endif

std::atomic<bool> running(true);

void signalHandler(int signum) {
    std::cout << "\nReceived signal " << signum << ", shutting down..." << std::endl;
    running = false;
}

void runCleanupTask(std::shared_ptr<StreamManager> stream_manager, int cleanup_interval, int inactive_timeout) {
    while (running) {
        std::this_thread::sleep_for(std::chrono::seconds(cleanup_interval));
        stream_manager->cleanupInactiveStreams(std::chrono::seconds(inactive_timeout));
    }
}

int main(int argc, char* argv[]) {
    // Set up signal handling
    signal(SIGINT, signalHandler);
    signal(SIGTERM, signalHandler);
    
    std::cout << "\n╔════════════════════════════════════════════════════════════╗" << std::endl;
    std::cout << "║        Huvio Stream Service - Starting Initialization    ║" << std::endl;
    std::cout << "╚════════════════════════════════════════════════════════════╝\n" << std::endl;
    
    // Load configuration: .env file -> GCP Secret Manager (if in GCP) -> Environment Variables
    ConfigLoader config;
    // Set component-specific .env file
    #ifdef _WIN32
    _putenv("ENV_FILE=config/stream.env");
    #else
    setenv("ENV_FILE", "config/stream.env", 1);
    #endif
    config.loadConfig("config/stream.env");
    
    // Load configuration values from .env file (with defaults)
    // IMPORTANT: Cloud Run sets PORT environment variable - service MUST listen on that port
    // For production, default to 443 with TLS
    std::string host = "0.0.0.0";
    int port = 443; // default to 443 for TLS
    
    // Priority: PORT env var (Cloud Run) > SERVICES_STREAM_PORT > SERVICES_STREAM_ADDRESS > default (443)
    const char* env_port = std::getenv("PORT");
    if (env_port && strlen(env_port) > 0) {
        port = std::atoi(env_port);
        // If Cloud Run sets PORT to 8080, we still use it (TLS termination at load balancer)
    } else {
        // Try SERVICES_STREAM_PORT
        std::string port_str = config.get("SERVICES_STREAM_PORT");
        if (!port_str.empty()) {
            port = std::atoi(port_str.c_str());
        } else {
            // Try to extract from SERVICES_STREAM_ADDRESS
            std::string server_address = config.get("SERVICES_STREAM_ADDRESS", "0.0.0.0:50051");
            size_t colon_pos = server_address.find_last_of(':');
            if (colon_pos != std::string::npos && colon_pos < server_address.length() - 1) {
                host = server_address.substr(0, colon_pos);
                if (host.empty()) host = "0.0.0.0";
                port = std::atoi(server_address.substr(colon_pos + 1).c_str());
            }
        }
    }
    
    // Get host from SERVICES_STREAM_HOST if set
    std::string host_config = config.get("SERVICES_STREAM_HOST");
    if (!host_config.empty()) {
        host = host_config;
    }
    
    // Build server address - MUST bind to 0.0.0.0 for Cloud Run
    std::string server_address = "0.0.0.0:" + std::to_string(port);
    
    int cleanup_interval = config.getInt("STREAM_MANAGER_CLEANUP_INTERVAL_SECONDS", 30);
    int inactive_timeout = config.getInt("STREAM_MANAGER_INACTIVE_TIMEOUT_SECONDS", 60);

    // Parse simple CLI flags (override config)
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--listen" && i + 1 < argc) {
            server_address = argv[++i];
            // Extract host and port from address
            size_t colon_pos = server_address.find_last_of(':');
            if (colon_pos != std::string::npos && colon_pos < server_address.length() - 1) {
                host = server_address.substr(0, colon_pos);
                if (host.empty()) host = "0.0.0.0";
                port = std::atoi(server_address.substr(colon_pos + 1).c_str());
                server_address = "0.0.0.0:" + std::to_string(port); // Always bind to 0.0.0.0 for Cloud Run
            }
        } else if (arg == "--port" && i + 1 < argc) {
            port = std::atoi(argv[++i]);
            server_address = "0.0.0.0:" + std::to_string(port);
        }
    }
    
    std::string port_str = std::to_string(port);
    
    std::cout << "[INIT] ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━" << std::endl;
    std::cout << "[INIT] Configuration:" << std::endl;
    std::cout << "[INIT]   gRPC Server: " << server_address << std::endl;
    std::cout << "[INIT]   Cleanup Interval: " << cleanup_interval << "s" << std::endl;
    std::cout << "[INIT]   Inactive Timeout: " << inactive_timeout << "s" << std::endl;
    std::cout << "[INIT] ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━\n" << std::endl;
    
    // Create stream manager with config for storage setup
    auto stream_manager = std::make_shared<StreamManager>(&config);
    
    // Note: Management service forwarding is no longer needed
    // Recording is now handled locally in the stream service
    
    // Set up stream callback (reduced verbosity - only log errors)
    stream_manager->setStreamCallback([](const std::string& stream_id, const VideoStreamTransfer::FrameChunk& frame) {
        // Frame reception logged at service level if needed
    });
    
    // Create gRPC services
    auto frame_service = std::make_unique<FrameStreamServiceImpl>(stream_manager);
    auto stream_controller_service = std::make_unique<StreamControllerServiceImpl>(stream_manager);
    auto recording_controller_service = std::make_unique<RecordingControllerServiceImpl>(stream_manager);
    
    // Enable gRPC reflection and health check
    grpc::EnableDefaultHealthCheckService(true);
    grpc::reflection::InitProtoReflectionServerBuilderPlugin();
    
    // Build and start gRPC server
    std::cout << "[INIT] → Starting gRPC Server..." << std::endl;
    grpc::ServerBuilder builder;
    
    // Use TLS credentials for port 443, otherwise use insecure
    // Note: In Cloud Run, TLS termination happens at the load balancer, so we use insecure internally
    // For direct TLS connections (port 443), we use secure credentials
    std::shared_ptr<grpc::ServerCredentials> credentials;
    bool use_tls = (port == 443);
    
    // Check if TLS is explicitly disabled via environment variable
    const char* tls_disabled = std::getenv("GRPC_TLS_DISABLED");
    if (tls_disabled && std::string(tls_disabled) == "1") {
        use_tls = false;
    }
    
    if (use_tls) {
        // For TLS, we need certificate and key files
        // Check if certificate files are provided via environment variables
        const char* cert_file = std::getenv("GRPC_TLS_CERT_FILE");
        const char* key_file = std::getenv("GRPC_TLS_KEY_FILE");
        
        if (cert_file && key_file) {
            grpc::SslServerCredentialsOptions::PemKeyCertPair key_cert_pair;
            // Read certificate and key files
            std::ifstream cert_stream(cert_file);
            std::ifstream key_stream(key_file);
            if (cert_stream.is_open() && key_stream.is_open()) {
                std::string cert((std::istreambuf_iterator<char>(cert_stream)), std::istreambuf_iterator<char>());
                std::string key((std::istreambuf_iterator<char>(key_stream)), std::istreambuf_iterator<char>());
                key_cert_pair.cert_chain = cert;
                key_cert_pair.private_key = key;
                
                grpc::SslServerCredentialsOptions ssl_opts;
                ssl_opts.pem_key_cert_pairs.push_back(key_cert_pair);
                credentials = grpc::SslServerCredentials(ssl_opts);
                std::cout << "[INIT] Using TLS/SSL credentials with certificate files" << std::endl;
            } else {
                std::cerr << "[INIT] ⚠️  Certificate files not found, falling back to insecure credentials" << std::endl;
                credentials = grpc::InsecureServerCredentials();
                use_tls = false;
            }
        } else {
            // No certificate files provided, use insecure (Cloud Run scenario)
            // Cloud Run handles TLS termination, so we use insecure internally
            credentials = grpc::InsecureServerCredentials();
            std::cout << "[INIT] Using Insecure credentials (TLS termination at load balancer)" << std::endl;
            use_tls = false;
        }
    } else {
        credentials = grpc::InsecureServerCredentials();
        std::cout << "[INIT] Using Insecure credentials" << std::endl;
    }
    
    builder.AddListeningPort(server_address, credentials);
    builder.RegisterService(frame_service.get());
    builder.RegisterService(stream_controller_service.get());
    builder.RegisterService(recording_controller_service.get());
    
    std::unique_ptr<grpc::Server> server(builder.BuildAndStart());
    if (!server) {
        std::cerr << "[INIT] ✗ Failed to start gRPC server on " << server_address << std::endl;
        std::cerr << "[INIT]   Check if port " << port_str << " is available" << std::endl;
        return 1;
    }
    
    std::cout << "[INIT] ✓ gRPC Server started on " << server_address << std::endl;
    std::cout << "[INIT] ✓ Health check and reflection services enabled" << std::endl;
    
    // Start HTTP health check server on a separate port (8080) for Cloud Run health checks
    // Note: Cloud Run health checks use HTTP, so we need an HTTP endpoint
    // We run this on port 8080 while gRPC runs on port 50051
    #ifndef _WIN32
    std::string grpc_port = port_str; // Capture for lambda
    std::atomic<bool>* running_ptr = &running; // Capture pointer for lambda
    std::thread health_check_thread([running_ptr, grpc_port]() {
        // Use port 8080 for HTTP health checks (separate from gRPC port 50051)
        int health_port = 8080;
        const char* health_port_env = std::getenv("HEALTH_CHECK_PORT");
        if (health_port_env && strlen(health_port_env) > 0) {
            health_port = std::atoi(health_port_env);
        }
        
        // Avoid conflict if gRPC is also running on the health port (e.g. Cloud Run using 8080)
        // Cloud Run standard TCP probe will succeed against gRPC port 8080
        if (health_port == std::stoi(grpc_port)) {
            std::cout << "[INIT] ⚠️  gRPC running on port " << grpc_port << ", moving internal health check to " << (health_port + 1) << std::endl;
            health_port++;
        }
        
                // HTTP health check server started (no verbose logging)
        
        int server_fd = socket(AF_INET, SOCK_STREAM, 0);
        if (server_fd >= 0) {
            int opt = 1;
            setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
            
            struct sockaddr_in address;
            address.sin_family = AF_INET;
            address.sin_addr.s_addr = INADDR_ANY;
            address.sin_port = htons(health_port);
            
            if (bind(server_fd, (struct sockaddr *)&address, sizeof(address)) == 0) {
                listen(server_fd, 3);
                // Health check server ready (no verbose logging)
                
                // Make socket non-blocking
                fcntl(server_fd, F_SETFL, fcntl(server_fd, F_GETFL, 0) | O_NONBLOCK);
                
                while (*running_ptr) {
                    int client_socket = accept(server_fd, nullptr, nullptr);
                    if (client_socket >= 0) {
                        std::string response = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n\r\n"
                                             "{\"status\":\"healthy\",\"service\":\"stream\",\"grpc_port\":" + grpc_port + "}";
                        send(client_socket, response.c_str(), response.length(), 0);
                        close(client_socket);
                    } else if (errno != EAGAIN && errno != EWOULDBLOCK) {
                        break;
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                }
                close(server_fd);
            }
        }
    });
    health_check_thread.detach();
    #endif
    
    // Start cleanup task
    std::thread cleanup_thread(runCleanupTask, stream_manager, cleanup_interval, inactive_timeout);
    
    // Wait for shutdown
    while (running) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        
        // Print statistics every 60 seconds (reduced frequency)
        static int counter = 0;
        if (++counter % 60 == 0) {
            auto statuses = stream_manager->getAllStreamStatus();
            if (statuses.size() > 0) {
                std::cout << "[STATS] Active streams: " << statuses.size() << std::endl;
                for (const auto& status : statuses) {
                    std::cout << "[STATS]   " << status.stream_id() 
                             << " | FPS: " << status.fps() 
                             << " | Frames: " << status.frame_count() << std::endl;
                }
            }
        }
    }
    
    // Shutdown
    std::cout << "\n[SHUTDOWN] → Shutting down Stream Service..." << std::endl;
    
    if (cleanup_thread.joinable()) {
        cleanup_thread.join();
    }
    
    server->Shutdown();
    std::cout << "[SHUTDOWN] ✓ Stream Service stopped" << std::endl;
    return 0;
} 