#include <iostream>
#include <thread>
#include <chrono>
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>

// Simple HTTP server for Cloud Run
#include <sys/socket.h>
#include <netinet/in.h>
#include <string.h>

class SimpleIngestServer {
private:
    int port;
    bool running;
    
public:
    SimpleIngestServer(int p) : port(p), running(false) {}
    
    void start() {
        running = true;
        std::cout << "Starting Video Ingest Server on port " << port << std::endl;
        
        // Create socket
        int server_fd = socket(AF_INET, SOCK_STREAM, 0);
        if (server_fd == 0) {
            std::cerr << "Failed to create socket" << std::endl;
            return;
        }
        
        // Set socket options
        int opt = 1;
        if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
            std::cerr << "Failed to set socket options" << std::endl;
            return;
        }
        #ifdef SO_REUSEPORT
        if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEPORT, &opt, sizeof(opt)) < 0) {
            // SO_REUSEPORT may not be available on all systems, continue anyway
        }
        #endif
        
        // Bind socket
        struct sockaddr_in address;
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = INADDR_ANY;
        address.sin_port = htons(port);
        
        if (bind(server_fd, (struct sockaddr *)&address, sizeof(address)) < 0) {
            std::cerr << "Failed to bind socket" << std::endl;
            return;
        }
        
        // Listen for connections
        if (listen(server_fd, 3) < 0) {
            std::cerr << "Failed to listen" << std::endl;
            return;
        }
        
        std::cout << "Video Ingest Server is running on port " << port << std::endl;
        
        // Make socket non-blocking to allow signal handling
        int flags = fcntl(server_fd, F_GETFL, 0);
        fcntl(server_fd, F_SETFL, flags | O_NONBLOCK);
        
        // Simple request handler
        while (running) {
            int addrlen = sizeof(address);
            int new_socket = accept(server_fd, (struct sockaddr *)&address, (socklen_t*)&addrlen);
            
            if (new_socket < 0) {
                // Check if it's just no connection available (non-blocking)
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    // Sleep briefly to avoid busy-waiting, then check running flag
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    continue;
                }
                // Other error, continue
                continue;
            }
            
            // Simple HTTP response
            const char* response = 
                "HTTP/1.1 200 OK\r\n"
                "Content-Type: application/json\r\n"
                "Content-Length: 42\r\n"
                "\r\n"
                "{\"status\":\"running\",\"service\":\"video-ingest\"}";
            
            send(new_socket, response, strlen(response), 0);
            close(new_socket);
        }
        
        close(server_fd);
    }
    
    void stop() {
        running = false;
        std::cout << "Stopping Video Ingest Server" << std::endl;
    }
    
    bool isRunning() const {
        return running;
    }
};

// Global server instance for signal handling
SimpleIngestServer* server = nullptr;

void signalHandler(int signum) {
    std::cout << "Received signal " << signum << std::endl;
    if (server) {
        server->stop();
    }
    // Give a moment for cleanup, then exit
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    exit(0);  // Exit with 0 on SIGTERM for graceful shutdown
}

int main(int argc, char* argv[]) {
    std::cout << "Video Ingest Server Starting..." << std::endl;
    
    // Get port from environment variable or use default (Cloud Run uses 8080)
    int port = 8080;
    if (const char* port_env = getenv("PORT")) {
        port = std::atoi(port_env);
    }
    
    // Set up signal handlers
    signal(SIGINT, signalHandler);
    signal(SIGTERM, signalHandler);
    
    // Create and start server
    server = new SimpleIngestServer(port);
    server->start();
    
    delete server;
    return 0;
}
