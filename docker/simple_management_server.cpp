#include <iostream>
#include <thread>
#include <chrono>
#include <signal.h>
#include <unistd.h>

// Simple HTTP server for Cloud Run
#include <sys/socket.h>
#include <netinet/in.h>
#include <string.h>

class SimpleManagementServer {
private:
    int port;
    bool running;
    
public:
    SimpleManagementServer(int p) : port(p), running(false) {}
    
    void start() {
        running = true;
        std::cout << "Starting Video Management Server on port " << port << std::endl;
        
        // Create socket
        int server_fd = socket(AF_INET, SOCK_STREAM, 0);
        if (server_fd == 0) {
            std::cerr << "Failed to create socket" << std::endl;
            return;
        }
        
        // Set socket options
        int opt = 1;
        if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR | SO_REUSEPORT, &opt, sizeof(opt))) {
            std::cerr << "Failed to set socket options" << std::endl;
            return;
        }
        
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
        
        std::cout << "Video Management Server is running on port " << port << std::endl;
        
        // Simple request handler
        while (running) {
            int addrlen = sizeof(address);
            int new_socket = accept(server_fd, (struct sockaddr *)&address, (socklen_t*)&addrlen);
            
            if (new_socket < 0) {
                continue;
            }
            
            // Simple HTTP response
            const char* response = 
                "HTTP/1.1 200 OK\r\n"
                "Content-Type: application/json\r\n"
                "Content-Length: 45\r\n"
                "\r\n"
                "{\"status\":\"running\",\"service\":\"video-management\"}";
            
            send(new_socket, response, strlen(response), 0);
            close(new_socket);
        }
        
        close(server_fd);
    }
    
    void stop() {
        running = false;
        std::cout << "Stopping Video Management Server" << std::endl;
    }
};

// Global server instance for signal handling
SimpleManagementServer* server = nullptr;

void signalHandler(int signum) {
    std::cout << "Received signal " << signum << std::endl;
    if (server) {
        server->stop();
    }
    exit(signum);
}

int main(int argc, char* argv[]) {
    std::cout << "Video Management Server Starting..." << std::endl;
    
    // Get port from environment variable or use default
    int port = 8080;
    if (const char* port_env = getenv("PORT")) {
        port = std::atoi(port_env);
    }
    
    // Set up signal handlers
    signal(SIGINT, signalHandler);
    signal(SIGTERM, signalHandler);
    
    // Create and start server
    server = new SimpleManagementServer(port);
    server->start();
    
    delete server;
    return 0;
}
