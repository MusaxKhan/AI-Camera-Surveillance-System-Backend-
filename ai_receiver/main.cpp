#include <iostream>
#include <memory>
#include <signal.h>
#include <cstdlib>
#include <string>
#include <thread>
#include <sstream>

#include <grpcpp/grpcpp.h>
#include <grpcpp/server.h>
#include <grpcpp/server_builder.h>
#include <grpcpp/ext/proto_server_reflection_plugin.h>
#include <grpcpp/health_check_service_interface.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>
#endif

#include "ai_model_stream_service.h"
#include "../management/recording_config.h"
#include "../management/config_loader.h"

std::atomic<bool> running(true);

#ifdef _WIN32
// Windows socket initialization
void initWinsock() {
    WSADATA wsaData;
    WSAStartup(MAKEWORD(2, 2), &wsaData);
}
#endif

void signalHandler(int signum) {
    std::cout << "\nReceived signal " << signum << ", shutting down AI Model Receiver..." << std::endl;
    running = false;
}

int main(int argc, char* argv[]) {
    // Set up signal handling
    signal(SIGINT, signalHandler);
    signal(SIGTERM, signalHandler);
    
    std::cout << "\n╔════════════════════════════════════════════════════════════╗" << std::endl;
    std::cout << "║      AI Receiver Service - Starting Initialization        ║" << std::endl;
    std::cout << "╚════════════════════════════════════════════════════════════╝\n" << std::endl;
    
    // Load configuration: .env file -> GCP Secret Manager (if in GCP) -> Environment Variables
    ConfigLoader config;
    // Set component-specific .env file
    #ifdef _WIN32
    _putenv("ENV_FILE=config/ai_receiver.env");
    #else
    setenv("ENV_FILE", "config/ai_receiver.env", 1);
    #endif
    config.loadConfig("config/ai_receiver.env");
    
    // Get server address from config (priority: PORT env var > SERVICES_AI_RECEIVER_ADDRESS > HOST+PORT > defaults)
    // IMPORTANT: Cloud Run sets PORT environment variable - service MUST listen on that port
    std::string server_address;
    
    // Priority 1: Check PORT environment variable (Cloud Run sets this)
    const char* env_port = std::getenv("PORT");
    if (env_port && strlen(env_port) > 0) {
        int port = std::atoi(env_port);
        server_address = "0.0.0.0:" + std::to_string(port);
    } else {
        // Priority 2: Check for SERVICES_AI_RECEIVER_ADDRESS
        const char* address_env = std::getenv("SERVICES_AI_RECEIVER_ADDRESS");
        if (address_env && strlen(address_env) > 0) {
            server_address = std::string(address_env);
        } else {
            // Priority 3: Try building from HOST and PORT config
            std::string host = config.get("SERVICES_AI_RECEIVER_HOST", "0.0.0.0");
            int port = config.getInt("SERVICES_AI_RECEIVER_PORT", 50053);
            server_address = host + ":" + std::to_string(port);
        }
    }
    
    // Parse command line arguments (override config)
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        if (arg == "--port" && i + 1 < argc) {
            // Always bind to 0.0.0.0 for Cloud Run compatibility
            server_address = "0.0.0.0:" + std::string(argv[++i]);
        } else if (arg == "--address" && i + 1 < argc) {
            // Extract port from address and ensure binding to 0.0.0.0 for Cloud Run
            std::string addr = argv[++i];
            size_t colon_pos = addr.find_last_of(':');
            if (colon_pos != std::string::npos && colon_pos < addr.length() - 1) {
                std::string port = addr.substr(colon_pos + 1);
                server_address = "0.0.0.0:" + port; // Always bind to 0.0.0.0 for Cloud Run
            } else {
                server_address = addr;
            }
        } else if (arg == "--help" || arg == "-h") {
            std::cout << "Usage: " << argv[0] << " [options]" << std::endl;
            std::cout << "Options:" << std::endl;
            std::cout << "  --port <port>        Server port (default: 50053)" << std::endl;
            std::cout << "  --address <address>  Server address (default: 0.0.0.0:50053)" << std::endl;
            std::cout << "  --help, -h           Show this help message" << std::endl;
            return 0;
        }
    }
    
    // Ensure server_address binds to 0.0.0.0 for Cloud Run (extract port if needed)
    size_t colon_pos = server_address.find_last_of(':');
    if (colon_pos != std::string::npos && colon_pos < server_address.length() - 1) {
        std::string port = server_address.substr(colon_pos + 1);
        std::string host = server_address.substr(0, colon_pos);
        // If host is not 0.0.0.0, replace it (Cloud Run requires binding to 0.0.0.0)
        if (host != "0.0.0.0" && host != "[::]") {
            server_address = "0.0.0.0:" + port;
        }
    }
    
    std::cout << "[INIT] ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━" << std::endl;
    std::cout << "[INIT] Configuration:" << std::endl;
    std::cout << "[INIT]   gRPC Server: " << server_address << std::endl;
    std::cout << "[INIT]   HTTP Health: port 3001" << std::endl;
    std::cout << "[INIT] ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━\n" << std::endl;
    
    // Create recording manager (recording is controlled by management component)
    // Note: Storage provider is not set here - recordings are handled by management component
    auto recording_manager = std::make_shared<RecordingConfig::RecordingManager>();
    
    // Set default recording settings
    RecordingConfig::RecordingSettings settings;
    settings.recording_duration_seconds = 30;
    settings.output_format = "mp4";
    settings.video_quality = 80;
    settings.frame_rate = 25;
    settings.codec = "h264";
    recording_manager->setRecordingSettings(settings);
    
    // Create AI Model Stream Service
    AIModelStreamServiceImpl service(recording_manager);
    
    // Enable gRPC reflection and health check service
    grpc::EnableDefaultHealthCheckService(true);
    grpc::reflection::InitProtoReflectionServerBuilderPlugin();
    
    // Build and start gRPC server
    grpc::ServerBuilder builder;
    builder.AddListeningPort(server_address, grpc::InsecureServerCredentials());
    // Register service for both interfaces it implements
    builder.RegisterService(static_cast<AIModelStreamTransfer::AIModelFrameStream::Service*>(&service));
    builder.RegisterService(static_cast<AIModelStreamTransfer::AIModelVideoStreamService::Service*>(&service));
    
    std::cout << "[INIT] → Starting gRPC Server..." << std::endl;
    std::unique_ptr<grpc::Server> server(builder.BuildAndStart());
    if (!server) {
        std::cerr << "[INIT] ✗ Failed to start gRPC server on " << server_address << std::endl;
        return 1;
    }
    
    std::cout << "[INIT] ✓ gRPC Server started on " << server_address << std::endl;
    std::cout << "[INIT] ✓ Services: AIModelFrameStream, AIModelVideoStreamService" << std::endl;
    
    // Start HTTP server for health check only
    // Note: Recording control is handled by the management component via /api/recording/{camera_id}/start
    // with stream_type="ai_receiver"
    int http_port = 3001; // Different port from main management service (3000)
    
#ifdef _WIN32
    initWinsock();
#endif
    
    // Simple HTTP server for health check only
    std::thread http_server_thread([http_port]() {
#ifdef _WIN32
        // Initialize Winsock
        WSADATA wsaData;
        int result = WSAStartup(MAKEWORD(2, 2), &wsaData);
        if (result != 0) {
            std::cerr << "WSAStartup failed: " << result << std::endl;
            return;
        }
#endif
        
#ifdef _WIN32
        SOCKET serverSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (serverSocket == INVALID_SOCKET) {
            std::cerr << "Socket creation failed" << std::endl;
            WSACleanup();
            return;
        }
        
        sockaddr_in serverAddr;
        serverAddr.sin_family = AF_INET;
        serverAddr.sin_addr.s_addr = INADDR_ANY;
        serverAddr.sin_port = htons(http_port);
        
        if (bind(serverSocket, (sockaddr*)&serverAddr, sizeof(serverAddr)) == SOCKET_ERROR) {
            std::cerr << "Bind failed on port " << http_port << std::endl;
            closesocket(serverSocket);
            WSACleanup();
            return;
        }
        
        if (listen(serverSocket, SOMAXCONN) == SOCKET_ERROR) {
            std::cerr << "Listen failed" << std::endl;
            closesocket(serverSocket);
            WSACleanup();
            return;
        }
#else
        int serverSocket = socket(AF_INET, SOCK_STREAM, 0);
        if (serverSocket < 0) {
            std::cerr << "Socket creation failed" << std::endl;
            return;
        }
        
        sockaddr_in serverAddr;
        serverAddr.sin_family = AF_INET;
        serverAddr.sin_addr.s_addr = INADDR_ANY;
        serverAddr.sin_port = htons(http_port);
        
        if (bind(serverSocket, (sockaddr*)&serverAddr, sizeof(serverAddr)) < 0) {
            std::cerr << "Bind failed on port " << http_port << std::endl;
            close(serverSocket);
            return;
        }
        
        if (listen(serverSocket, 5) < 0) {
            std::cerr << "Listen failed" << std::endl;
            close(serverSocket);
            return;
        }
#endif
        
        // HTTP server started (no verbose logging needed)
        
        while (running) {
#ifdef _WIN32
            SOCKET clientSocket = accept(serverSocket, nullptr, nullptr);
            if (clientSocket != INVALID_SOCKET) {
                std::thread([clientSocket, &service]() {
                    char buffer[4096];
                    int bytesReceived = recv(clientSocket, buffer, sizeof(buffer) - 1, 0);
                    if (bytesReceived > 0) {
                        buffer[bytesReceived] = '\0';
                        std::string request(buffer);
                        
                        // Parse request
                        std::istringstream requestStream(request);
                        std::string method, path, version;
                        requestStream >> method >> path >> version;
                        
                        std::string response;
                        
                        // Health check only
                        // Recording control is handled by management component at /api/recording/{camera_id}/start
                        // with stream_type="ai_receiver"
                        if (path == "/health") {
                            response = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n\r\n"
                                     "{\"status\":\"healthy\",\"service\":\"ai_model_receiver\"}";
                        } else {
                            response = "HTTP/1.1 404 Not Found\r\nContent-Type: application/json\r\n\r\n"
                                     "{\"error\":\"Not found\",\"message\":\"Use management component API for recording control: /api/recording/{camera_id}/start with stream_type=\\\"ai_receiver\\\"\"}";
                        }
                        
                        send(clientSocket, response.c_str(), response.length(), 0);
                    }
                    closesocket(clientSocket);
                }).detach();
            }
#else
            int clientSocket = accept(serverSocket, nullptr, nullptr);
            if (clientSocket >= 0) {
                std::thread([clientSocket]() {
                    char buffer[4096];
                    int bytesReceived = recv(clientSocket, buffer, sizeof(buffer) - 1, 0);
                    if (bytesReceived > 0) {
                        buffer[bytesReceived] = '\0';
                        std::string request(buffer);
                        
                        // Parse request
                        std::istringstream requestStream(request);
                        std::string method, path, version;
                        requestStream >> method >> path >> version;
                        
                        std::string response;
                        
                        // Health check only
                        // Recording control is handled by management component at /api/recording/{camera_id}/start
                        // with stream_type="ai_receiver"
                        if (path == "/health") {
                            response = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n\r\n"
                                     "{\"status\":\"healthy\",\"service\":\"ai_model_receiver\"}";
                        } else {
                            response = "HTTP/1.1 404 Not Found\r\nContent-Type: application/json\r\n\r\n"
                                     "{\"error\":\"Not found\",\"message\":\"Use management component API for recording control: /api/recording/{camera_id}/start with stream_type=\\\"ai_receiver\\\"\"}";
                        }
                        
                        send(clientSocket, response.c_str(), response.length(), 0);
                    }
                    close(clientSocket);
                }).detach();
            }
#endif
        }
        
#ifdef _WIN32
        closesocket(serverSocket);
        WSACleanup();
#else
        close(serverSocket);
#endif
    });
    
    std::cout << "\n╔════════════════════════════════════════════════════════════╗" << std::endl;
    std::cout << "║         AI Receiver Service - Ready and Running          ║" << std::endl;
    std::cout << "╚════════════════════════════════════════════════════════════╝\n" << std::endl;
    
    // Wait for shutdown
    while (running) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    
    // Shutdown
    std::cout << "\n[SHUTDOWN] → Shutting down AI Receiver Service..." << std::endl;
    running = false;
    server->Shutdown();
    
    if (http_server_thread.joinable()) {
        http_server_thread.join();
    }
    
    std::cout << "[SHUTDOWN] ✓ AI Receiver Service stopped" << std::endl;
    return 0;
}

