#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <atomic>
#include <csignal>
#include <chrono>
#include <sstream>
#include <map>

// --- CROSS-PLATFORM SOCKET HEADERS ---
#ifdef _WIN32
    #include <winsock2.h>
    #include <ws2tcpip.h>
    #pragma comment(lib, "ws2_32.lib")
#else
    #include <sys/socket.h>
    #include <netinet/in.h>
    #include <arpa/inet.h>
    #include <unistd.h>
    typedef int SOCKET;
    #define INVALID_SOCKET  (SOCKET)(~0)
    #define SOCKET_ERROR    (-1)
    #define closesocket(s)  close(s)
#endif
// -------------------------------------

#define GRPC_DISABLE_EXPERIMENTAL_API 1
#include "recording_config.h"
#include "frame_stream_service.h"
#include <grpcpp/grpcpp.h>
#include <grpcpp/server.h>
#include <grpcpp/server_builder.h>
#include <grpcpp/server_context.h>
#include <curl/curl.h>
#include <bsoncxx/json.hpp>
#include <mongocxx/client.hpp>
#include <mongocxx/instance.hpp>
#include <mongocxx/uri.hpp>
#include "worker.h"

using grpc::Server;
using grpc::ServerBuilder;

class SimpleHTTPServer {
public:
    SimpleHTTPServer() : running_(false) {
        initManager();
#ifdef _WIN32
        WSADATA wsaData;
        WSAStartup(MAKEWORD(2, 2), &wsaData);
#endif
    }
    
    explicit SimpleHTTPServer(std::shared_ptr<RecordingConfig::RecordingManager> manager)
        : running_(false), recording_manager_(std::move(manager)) {
        initManager();
#ifdef _WIN32
        WSADATA wsaData;
        WSAStartup(MAKEWORD(2, 2), &wsaData);
#endif
    }

    ~SimpleHTTPServer() {
#ifdef _WIN32
        WSACleanup();
#endif
    }
    
    void start() {
        running_ = true;
        SOCKET serverSocket = socket(AF_INET, SOCK_STREAM, 0);
        if (serverSocket == INVALID_SOCKET) return;

#ifndef _WIN32
        int opt = 1;
        setsockopt(serverSocket, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
#endif
        
        sockaddr_in addr;
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = INADDR_ANY;
        addr.sin_port = htons(3000);
        
        if (bind(serverSocket, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR) {
            closesocket(serverSocket);
            return;
        }
        
        listen(serverSocket, SOMAXCONN);
        std::cout << "[HTTP] Server listening on port 3000..." << std::endl;
        
        while (running_) {
            SOCKET client = accept(serverSocket, nullptr, nullptr);
            if (client != INVALID_SOCKET) {
                std::thread([this, client]() { handleClient(client); }).detach();
            }
        }
        closesocket(serverSocket);
    }
    
    void stop() { running_ = false; }
    
private:
    void initManager() {
        if (!recording_manager_) recording_manager_ = std::make_shared<RecordingConfig::RecordingManager>();
        RecordingConfig::RecordingSettings settings;
        settings.recording_duration_seconds = 30;
        settings.codec = "h264";
        recording_manager_->setRecordingSettings(settings);
    }

    void handleClient(SOCKET client) {
        char buffer[4096];
        int received = recv(client, buffer, sizeof(buffer) - 1, 0);
        if (received > 0) {
            buffer[received] = '\0';
            std::string response = handleRequest(std::string(buffer));
            send(client, response.c_str(), (int)response.length(), 0);
        }
        closesocket(client);
    }

    std::string handleRequest(const std::string& request) {
        std::istringstream iss(request);
        std::string method, path;
        iss >> method >> path;

        if (path == "/health") {
            return createResponse(200, "application/json", "{\"status\":\"healthy\"}");
        }
        // Simplified for brevity, add your handleRecordingRequest logic here if needed
        return createResponse(404, "application/json", "{\"error\":\"Not found\"}");
    }

    std::string createResponse(int code, const std::string& type, const std::string& body) {
        std::ostringstream oss;
        oss << "HTTP/1.1 " << code << " OK\r\nContent-Type: " << type << "\r\n";
        oss << "Content-Length: " << body.length() << "\r\nConnection: close\r\n\r\n" << body;
        return oss.str();
    }

    std::atomic<bool> running_;
    std::shared_ptr<RecordingConfig::RecordingManager> recording_manager_;
};

// --- GLOBAL APP LOGIC ---
std::atomic<bool> global_running(true);
void signalHandler(int signum) {
    std::cout << "\n[SHUTDOWN] Signal " << signum << " received." << std::endl;
    global_running = false;
}

// THE MISSING ENTRY POINT
int main() {
    signal(SIGINT, signalHandler);
    signal(SIGTERM, signalHandler);

    // 1. Start background monitor
    startDatabaseMonitorThread();

    // 2. Shared recording manager
    auto recording_manager = std::make_shared<RecordingConfig::RecordingManager>();

    // 3. Setup gRPC
    FrameStreamServiceImpl frame_service(recording_manager);
    ServerBuilder builder;
    builder.AddListeningPort("0.0.0.0:50052", grpc::InsecureServerCredentials());
    builder.RegisterService(&frame_service);
    std::unique_ptr<Server> grpc_server(builder.BuildAndStart());
    std::cout << "[GRPC] Server listening on 0.0.0.0:50052" << std::endl;

    // 4. Run HTTP in a thread
    SimpleHTTPServer http_server(recording_manager);
    std::thread http_thread([&http_server]() {
        http_server.start();
    });

    // 5. Keep main thread alive via gRPC
    grpc_server->Wait();

    http_server.stop();
    if (http_thread.joinable()) http_thread.join();

    return 0;
}