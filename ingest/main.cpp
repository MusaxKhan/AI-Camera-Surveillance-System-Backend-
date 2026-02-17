#include <iostream>
#include <signal.h>
#include <memory>
#include <chrono>
#include <thread>
#include <vector>
#include <atomic>
#include <cstdlib>
#include <string>
#include <sstream>
#include <mutex>
#include <map>
#include <algorithm>
#include <fstream>
#include <filesystem>

#include <opencv2/opencv.hpp>
#include "frame_sender.h"
#include "verifier.h"
#include "camera_poller.h"
#include <bsoncxx/json.hpp>
#include <bsoncxx/builder/basic/document.hpp>
#include <bsoncxx/builder/basic/kvp.hpp>
#include <mongocxx/client.hpp>
#include <mongocxx/instance.hpp>
#include <mongocxx/uri.hpp>
#include "../management/config_loader.h"
#include <nlohmann/json.hpp>

#ifdef _WIN32
#include <stdlib.h>
#else
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <fcntl.h>
#include <errno.h>
#include <cstring>
#endif

std::atomic<bool> running(true);

// Shared configuration structure for HTTP server and main loop
struct IngestConfig {
    std::mutex mutex;
    cv::VideoCapture* cap = nullptr;
    std::unique_ptr<FrameSender>* sender = nullptr;
    std::string source_type = "file";
    std::string source_value = "";
    std::string stream_id = "test_stream";
    std::string camera_id = "test_camera_001";
    std::string store_id = "store_0";
    int fps = 10;
    bool use_mock_source = false;
    bool needs_reconfigure = false;
};

IngestConfig g_ingest_config;

// Structure to manage multiple camera ingestions
struct CameraIngestion {
    std::string camera_id;
    std::unique_ptr<cv::VideoCapture> cap;
    std::unique_ptr<FrameSender> sender;
    std::string source_url;
    std::string stream_id;
    std::string store_id;
    int fps;
    bool active;
    std::thread capture_thread;
    std::atomic<bool> running;
    
    CameraIngestion() : fps(10), active(false), running(false) {}
};

std::map<std::string, std::unique_ptr<CameraIngestion>> g_camera_ingestions;
std::mutex g_ingestions_mutex;

void signalHandler(int signum) {
    std::cout << "\nReceived signal " << signum << ", shutting down..." << std::endl;
    running = false;
}

void onConnectionStatus(bool connected, const std::string& message) {
    if (connected) {
        std::cout << "✓ " << message << std::endl;
    } else {
        std::cout << "✗ " << message << std::endl;
    }
}

// Helper function to add CORS headers to HTTP response
std::string addCorsHeaders(const std::string& response) {
    std::string cors_headers = 
        "Access-Control-Allow-Origin: *\r\n"
        "Access-Control-Allow-Methods: GET, POST, PUT, DELETE, OPTIONS\r\n"
        "Access-Control-Allow-Headers: Content-Type, Authorization, X-API-Key, API-Key\r\n"
        "Access-Control-Max-Age: 3600\r\n"
        "Connection: close\r\n";
    
    // Find the end of the status line and headers section
    size_t header_end = response.find("\r\n\r\n");
    if (header_end != std::string::npos) {
        // Get the body (everything after \r\n\r\n)
        std::string body = response.substr(header_end + 4);
        
        // Calculate Content-Length if not already present
        std::string headers_section = response.substr(0, header_end);
        bool has_content_length = (headers_section.find("Content-Length:") != std::string::npos);
        
        // Insert CORS headers before the final \r\n\r\n
        std::string result = headers_section + "\r\n" + cors_headers;
        
        // Add Content-Length if missing and we have a body
        if (!has_content_length && !body.empty()) {
            result += "Content-Length: " + std::to_string(body.length()) + "\r\n";
        }
        
        result += "\r\n" + body;
        return result;
    }
    return response;
}

// Simple HTTP request parser
std::string handleHttpRequest(const std::string& request) {
    if (request.empty()) {
        std::cerr << "[HTTP] ✗ Empty request received" << std::endl;
        return addCorsHeaders("HTTP/1.1 400 Bad Request\r\nContent-Type: application/json\r\n\r\n{\"error\":\"Empty request\"}");
    }
    
    std::istringstream iss(request);
    std::string method, path, line;
    std::map<std::string, std::string> headers;
    std::string body;
    
    // Quick check for OPTIONS requests (handle before full parsing to ensure CORS works)
    // Look for "OPTIONS" in the request - check multiple patterns
    std::string request_upper = request;
    std::transform(request_upper.begin(), request_upper.end(), request_upper.begin(), ::toupper);
    if (request_upper.find("OPTIONS") != std::string::npos) {
        std::cout << "[HTTP] ✓ OPTIONS preflight request detected (early check)" << std::endl;
        std::cout << "[HTTP] Request preview: " << request.substr(0, 100) << std::endl;
        
        // Extract path if possible
        size_t options_pos = request_upper.find("OPTIONS ");
        size_t http_pos = request_upper.find(" HTTP/");
        std::string opt_path = "/";
        if (options_pos != std::string::npos && http_pos != std::string::npos) {
            opt_path = request.substr(options_pos + 8, http_pos - options_pos - 8);
            // Remove query string
            size_t q_pos = opt_path.find('?');
            if (q_pos != std::string::npos) {
                opt_path = opt_path.substr(0, q_pos);
            }
        }
        std::cout << "[HTTP] OPTIONS request for path: " << opt_path << std::endl;
        
        // Create properly formatted OPTIONS response with all required headers
        std::string options_response = "HTTP/1.1 200 OK\r\n"
                                      "Content-Type: text/plain\r\n"
                                      "Content-Length: 0\r\n"
                                      "Access-Control-Allow-Origin: *\r\n"
                                      "Access-Control-Allow-Methods: GET, POST, PUT, DELETE, OPTIONS\r\n"
                                      "Access-Control-Allow-Headers: Content-Type, Authorization, X-API-Key, API-Key\r\n"
                                      "Access-Control-Max-Age: 3600\r\n"
                                      "Connection: close\r\n"
                                      "\r\n";
        std::cout << "[HTTP] OPTIONS response length: " << options_response.length() << std::endl;
        std::cout << "[HTTP] OPTIONS response preview: " << options_response.substr(0, 200) << std::endl;
        return options_response;
    }
    
    // Parse request line
    if (iss >> method >> path) {
        // Remove query string from path if present
        size_t query_pos = path.find('?');
        if (query_pos != std::string::npos) {
            path = path.substr(0, query_pos);
        }
        
        // Skip to headers
        std::getline(iss, line); // Skip HTTP version
        bool in_body = false;
        int content_length = -1;
        
        while (std::getline(iss, line)) {
            // Remove trailing \r if present
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            
            if (line.empty()) {
                in_body = true;
                continue;
            }
            if (in_body) {
                body += line;
                // If we have Content-Length, stop when we've read that many bytes
                if (content_length >= 0 && static_cast<int>(body.length()) >= content_length) {
                    body = body.substr(0, content_length);
                    break;
                }
                if (iss.peek() != EOF) {
                    body += "\n";
                }
            } else {
                size_t colon = line.find(':');
                if (colon != std::string::npos) {
                    std::string key = line.substr(0, colon);
                    std::string value = line.substr(colon + 1);
                    // Trim whitespace
                    value.erase(0, value.find_first_not_of(" \t"));
                    value.erase(value.find_last_not_of(" \t") + 1);
                    // Convert header key to lowercase for case-insensitive matching
                    std::transform(key.begin(), key.end(), key.begin(), ::tolower);
                    headers[key] = value;
                    
                    // Extract Content-Length if present
                    if (key == "content-length") {
                        try {
                            content_length = std::stoi(value);
                        } catch (...) {
                            content_length = -1;
                        }
                    }
                }
            }
        }
        
        // Trim body if we read more than Content-Length
        if (content_length >= 0 && static_cast<int>(body.length()) > content_length) {
            body = body.substr(0, content_length);
        }
    }
    
    // Handle OPTIONS requests (CORS preflight) - handle for all paths (fallback)
    if (method == "OPTIONS") {
        std::cout << "[HTTP] OPTIONS request received for path: " << path << std::endl;
        return addCorsHeaders("HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: 0\r\n\r\n");
    }
    
    // /api/configure endpoint removed - ingest now reads camera settings from MongoDB automatically
    
    // Handle /api/status endpoint
    if (method == "GET" && path == "/api/status") {
        std::lock_guard<std::mutex> lock(g_ingest_config.mutex);
        nlohmann::json status_json;
        status_json["service"] = "ingest";
        status_json["stream_id"] = g_ingest_config.stream_id;
        status_json["camera_id"] = g_ingest_config.camera_id;
        status_json["store_id"] = g_ingest_config.store_id;
        status_json["source_type"] = g_ingest_config.source_type;
        status_json["source_value"] = g_ingest_config.source_value;
        status_json["fps"] = g_ingest_config.fps;
        status_json["use_mock_source"] = g_ingest_config.use_mock_source;
        status_json["needs_reconfigure"] = g_ingest_config.needs_reconfigure;
        if (g_ingest_config.cap) {
            status_json["video_capture_open"] = g_ingest_config.cap->isOpened();
        }
        if (g_ingest_config.sender && *g_ingest_config.sender) {
            status_json["frame_sender_connected"] = (*g_ingest_config.sender)->isConnected();
        }
        return addCorsHeaders("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n\r\n" + status_json.dump(2));
    }
    
    // Handle health check
    if (method == "GET" && (path == "/health" || path == "/")) {
        return addCorsHeaders("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n\r\n"
               "{\"status\":\"healthy\",\"service\":\"ingest\"}");
    }
    
    // If we got here but method/path weren't parsed, return bad request
    if (method.empty() || path.empty()) {
        std::cerr << "[HTTP] ✗ Failed to parse request line" << std::endl;
        return addCorsHeaders("HTTP/1.1 400 Bad Request\r\nContent-Type: application/json\r\n\r\n"
               "{\"error\":\"Invalid request format\"}");
    }
    
    // 404 for unknown paths
    std::cout << "[HTTP] 404 - Unknown path: " << method << " " << path << std::endl;
    return addCorsHeaders("HTTP/1.1 404 Not Found\r\nContent-Type: application/json\r\n\r\n"
           "{\"error\":\"Not found\",\"path\":\"" + path + "\"}");
}

// === Old Mock Frame Generator (kept for testing fallback) ===
std::vector<uint8_t> generateMockFrame(int width, int height, int frame_number) {
    std::vector<uint8_t> frame_data;
    frame_data.reserve(width * height * 3); // RGB data
    
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            uint8_t r = (x + frame_number) % 256;
            uint8_t g = (y + frame_number) % 256;
            uint8_t b = (x + y + frame_number) % 256;
            
            frame_data.push_back(r);
            frame_data.push_back(g);
            frame_data.push_back(b);
        }
    }
    
    return frame_data;
}

// Function to start ingestion for a camera
void startCameraIngestion(const CameraInfo& camera, const std::string& server_address, 
                         const std::string& default_store_id, int default_fps) {
    std::lock_guard<std::mutex> lock(g_ingestions_mutex);
    
    // Check if already ingesting
    if (g_camera_ingestions.find(camera.camera_id) != g_camera_ingestions.end()) {
        std::cout << "[INGEST] Camera " << camera.camera_id << " is already being ingested" << std::endl;
        return;
    }
    
    std::cout << "[INGEST] → Starting ingestion for camera: " << camera.camera_id << " (" << camera.name << ")" << std::endl;
    
    auto ingestion = std::make_unique<CameraIngestion>();
    ingestion->camera_id = camera.camera_id;
    ingestion->stream_id = "stream_" + camera.camera_id;
    ingestion->store_id = default_store_id;
    ingestion->fps = default_fps;
    ingestion->active = false;
    ingestion->running = true;
    
    // Build source URL based on protocol
    if (camera.protocol == "file") {
        // For file sources, ip_address contains the file path (e.g., "test_video_files/video.mp4")
        std::cout << "[INGEST] 📁 File protocol detected for camera: " << camera.camera_id << std::endl;
        std::cout << "[INGEST]   Original path from database: " << camera.ip_address << std::endl;
        
        // Convert relative paths to absolute paths
        std::string file_path = camera.ip_address;
        
        // Check if path is already absolute (Unix: starts with /, Windows: has drive letter)
        bool is_absolute = false;
        #ifdef _WIN32
        // Windows: absolute if starts with drive letter (C:, D:, etc.) or UNC path (\\)
        is_absolute = (file_path.length() >= 2 && file_path[1] == ':') || 
                      (file_path.length() >= 2 && file_path[0] == '\\' && file_path[1] == '\\');
        #else
        // Unix: absolute if starts with /
        is_absolute = !file_path.empty() && file_path[0] == '/';
        #endif
        
        std::cout << "[INGEST]   Path is " << (is_absolute ? "absolute" : "relative") << std::endl;
        
        if (!is_absolute) {
            // Try to resolve relative path using filesystem
            try {
                std::filesystem::path current_path = std::filesystem::current_path();
                std::cout << "[INGEST]   Current working directory: " << current_path.string() << std::endl;
                
                // First, try current working directory
                std::filesystem::path absolute_path = current_path / file_path;
                std::cout << "[INGEST]   Checking path 1: " << absolute_path.string() << std::endl;
                if (std::filesystem::exists(absolute_path) && std::filesystem::is_regular_file(absolute_path)) {
                    auto file_size = std::filesystem::file_size(absolute_path);
                    file_path = absolute_path.string();
                    std::cout << "[INGEST]   ✓ File found at path 1: " << file_path << " (size: " << file_size << " bytes)" << std::endl;
                } else {
                    std::cout << "[INGEST]   ✗ File not found at path 1" << std::endl;
                    // Try relative to ingest directory
                    std::filesystem::path ingest_path = current_path / "ingest" / file_path;
                    std::cout << "[INGEST]   Checking path 2: " << ingest_path.string() << std::endl;
                    if (std::filesystem::exists(ingest_path) && std::filesystem::is_regular_file(ingest_path)) {
                        auto file_size = std::filesystem::file_size(ingest_path);
                        file_path = ingest_path.string();
                        std::cout << "[INGEST]   ✓ File found at path 2: " << file_path << " (size: " << file_size << " bytes)" << std::endl;
                    } else {
                        std::cout << "[INGEST]   ✗ File not found at path 2" << std::endl;
                        // Try as-is (might work if OpenCV can resolve it)
                        std::cout << "[INGEST]   ⚠️  File not found at resolved paths, will try as-is: " << file_path << std::endl;
                    }
                }
            } catch (const std::exception& e) {
                std::cerr << "[INGEST]   ⚠️  Error resolving file path: " << e.what() << std::endl;
                std::cerr << "[INGEST]   Using path as-is: " << file_path << std::endl;
            }
        } else {
            // For absolute paths, verify file exists
            try {
                if (std::filesystem::exists(file_path) && std::filesystem::is_regular_file(file_path)) {
                    auto file_size = std::filesystem::file_size(file_path);
                    std::cout << "[INGEST]   ✓ Absolute path verified: " << file_path << " (size: " << file_size << " bytes)" << std::endl;
                } else {
                    std::cerr << "[INGEST]   ✗ Absolute path does not exist or is not a file: " << file_path << std::endl;
                }
            } catch (const std::exception& e) {
                std::cerr << "[INGEST]   ⚠️  Error checking absolute path: " << e.what() << std::endl;
            }
        }
        
        std::cout << "[INGEST]   Final resolved path: " << file_path << std::endl;
        ingestion->source_url = file_path;
    } else if (camera.protocol == "rtsp") {
        if (camera.username.empty() || camera.password.empty()) {
            ingestion->source_url = "rtsp://" + camera.ip_address + ":" + std::to_string(camera.port) + camera.stream_path;
        } else {
            ingestion->source_url = "rtsp://" + camera.username + ":" + camera.password + "@" + 
                                   camera.ip_address + ":" + std::to_string(camera.port) + camera.stream_path;
        }
    } else {
        ingestion->source_url = camera.ip_address + ":" + std::to_string(camera.port) + camera.stream_path;
    }
    
    // Initialize video capture
    std::cout << "[INGEST]   Attempting to open video source: " << ingestion->source_url << std::endl;
    ingestion->cap = std::make_unique<cv::VideoCapture>();
    ingestion->cap->open(ingestion->source_url);
    
    if (!ingestion->cap->isOpened()) {
        std::cerr << "[INGEST] ✗ Failed to open video source for camera " << camera.camera_id << std::endl;
        std::cerr << "[INGEST]   Source URL: " << ingestion->source_url << std::endl;
        if (camera.protocol == "file") {
            std::cerr << "[INGEST]   File protocol - checking if file exists..." << std::endl;
            try {
                if (std::filesystem::exists(ingestion->source_url)) {
                    if (std::filesystem::is_regular_file(ingestion->source_url)) {
                        auto file_size = std::filesystem::file_size(ingestion->source_url);
                        std::cerr << "[INGEST]   File exists (size: " << file_size << " bytes) but OpenCV cannot open it" << std::endl;
                        std::cerr << "[INGEST]   Possible reasons: file format not supported, file corrupted, or permissions issue" << std::endl;
                    } else {
                        std::cerr << "[INGEST]   Path exists but is not a regular file" << std::endl;
                    }
                } else {
                    std::cerr << "[INGEST]   File does not exist at the specified path" << std::endl;
                }
            } catch (const std::exception& e) {
                std::cerr << "[INGEST]   Error checking file: " << e.what() << std::endl;
            }
        }
        return;
    }
    
    // Get video properties for verification
    double fps = ingestion->cap->get(cv::CAP_PROP_FPS);
    int width = static_cast<int>(ingestion->cap->get(cv::CAP_PROP_FRAME_WIDTH));
    int height = static_cast<int>(ingestion->cap->get(cv::CAP_PROP_FRAME_HEIGHT));
    double frame_count = ingestion->cap->get(cv::CAP_PROP_FRAME_COUNT);
    
    std::cout << "[INGEST] ✓ Video source opened successfully: " << ingestion->source_url << std::endl;
    std::cout << "[INGEST]   Video properties: " << width << "x" << height 
              << " @ " << fps << " fps, " << frame_count << " frames" << std::endl;
    
    // Initialize frame sender
    FrameSender::SenderConfig sender_config;
    sender_config.server_address = server_address;
    sender_config.stream_id = ingestion->stream_id;
    sender_config.camera_id = camera.camera_id;
    sender_config.store_id = ingestion->store_id;
    sender_config.max_queue_size = 50;
    
    // Auto-detect SSL requirement
    if (server_address.find("huvio.ai") != std::string::npos || 
        server_address.find(":443") != std::string::npos) {
        sender_config.use_ssl = true;
    }
    
    ingestion->sender = std::make_unique<FrameSender>();
    if (!ingestion->sender->initialize(sender_config)) {
        std::cerr << "[INGEST] ✗ Failed to initialize frame sender for camera " << camera.camera_id << std::endl;
        ingestion->cap->release();
        return;
    }
    
    ingestion->sender->setStatusCallback(onConnectionStatus);
    
    // Start capture thread
    ingestion->capture_thread = std::thread([ingestion_ptr = ingestion.get(), default_fps]() {
        int frame_number = 0;
        while (ingestion_ptr->running) {
            cv::Mat frame;
            *(ingestion_ptr->cap) >> frame;
            
            if (frame.empty()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                continue;
            }
            
            std::vector<uchar> buf;
            cv::imencode(".jpg", frame, buf);
            
            auto timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            
            ingestion_ptr->sender->sendFrame(buf, timestamp, frame_number, (frame_number % 30 == 0));
            frame_number++;
            
            // Maintain target FPS
            std::this_thread::sleep_for(std::chrono::milliseconds(1000 / default_fps));
        }
        
        ingestion_ptr->sender->stop();
        ingestion_ptr->cap->release();
    });
    
    ingestion->active = true;
    g_camera_ingestions[camera.camera_id] = std::move(ingestion);
    
    std::cout << "[INGEST] ✓ Started ingestion for camera " << camera.camera_id << std::endl;
}

int main(int argc, char* argv[]) {
    // Flush output immediately for Cloud Run logs
    std::cout.setf(std::ios::unitbuf);
    std::cerr.setf(std::ios::unitbuf);
    
    // Set up signal handling
    signal(SIGINT, signalHandler);
    signal(SIGTERM, signalHandler);

    mongocxx::instance instance{};

    std::cout << "\n╔════════════════════════════════════════════════════════════╗" << std::endl;
    std::cout << "║        Huvio Ingest Service - Starting Initialization    ║" << std::endl;
    std::cout << "╚════════════════════════════════════════════════════════════╝\n" << std::endl;
    
    // Load configuration: .env file -> GCP Secret Manager (if in GCP) -> Environment Variables
    ConfigLoader config;
    // Set component-specific .env file
    #ifdef _WIN32
    _putenv("ENV_FILE=config/ingest.env");
    #else
    setenv("ENV_FILE", "config/ingest.env", 1);
    #endif
    config.loadConfig("config/ingest.env");
    
    // Load configuration values from .env file (with defaults)
    std::string camera_id = config.get("INGEST_DEFAULT_CAMERA_ID", "test_camera_001");
    std::string stream_id = config.get("INGEST_DEFAULT_STREAM_ID", "test_stream");
    std::string store_id = config.get("INGEST_DEFAULT_STORE_ID", "store_0");
    
    // Don't auto-start streaming if using default test_stream
    bool auto_start_streaming = (stream_id != "test_stream");
    
    // Declare frame tracking variables at function scope so they're accessible throughout
    auto start_time = std::chrono::steady_clock::now();
    int frame_count = 0;
    int frame_number = 0;
    auto last_check = std::chrono::steady_clock::now();
    auto last_camera_check = std::chrono::steady_clock::now();
    
    // Build server address from BASE_URL if available, otherwise use ADDRESS
    // Priority: Environment variables > .env file > defaults
    std::string server_address;
    
    // Check all relevant environment variables
    const char* base_url_env = std::getenv("SERVICES_STREAM_BASE_URL");
    const char* port_env = std::getenv("SERVICES_STREAM_PORT");
    const char* address_env = std::getenv("SERVICES_STREAM_ADDRESS");
    
    // Check environment variable first (for Cloud Run), then config
    std::string base_url;
    if (base_url_env && strlen(base_url_env) > 0) {
        base_url = std::string(base_url_env);
    } else {
        base_url = config.get("SERVICES_STREAM_BASE_URL", "");
    }
    
    if (!base_url.empty()) {
        // Extract hostname from URL
        std::string hostname = base_url;
        
        // Remove protocol (http:// or https://)
        size_t protocol_pos = hostname.find("://");
        if (protocol_pos != std::string::npos) {
            hostname = hostname.substr(protocol_pos + 3);
        }
        
        // Remove path if present
        size_t path_pos = hostname.find("/");
        if (path_pos != std::string::npos) {
            hostname = hostname.substr(0, path_pos);
        }
        
        // Remove port if present in URL
        size_t port_pos = hostname.find(":");
        if (port_pos != std::string::npos) {
            hostname = hostname.substr(0, port_pos);
        }
        
        // Get port from environment variable or config (default to 443 for TLS)
        int port = 443;
        if (port_env && strlen(port_env) > 0) {
            port = std::atoi(port_env);
        } else {
            port = config.getInt("SERVICES_STREAM_PORT", 443);
        }
        
        server_address = hostname + ":" + std::to_string(port);
    } else {
        // Fall back to SERVICES_STREAM_ADDRESS
        if (address_env && strlen(address_env) > 0) {
            server_address = std::string(address_env);
        } else {
            server_address = config.get("SERVICES_STREAM_ADDRESS", "localhost:443");
        }
    }
    
    // Ensure address has explicit port (gRPC requires explicit port, defaults to 443 for TLS)
    if (server_address.find(':') == std::string::npos) {
        server_address += ":443";
        std::cout << "[INIT] ⚠️  No port in server address, defaulting to 443 (TLS)" << std::endl;
    }
    
    // Clean up address format (remove https:// or http:// if present, gRPC uses plain host:port)
    if (server_address.find("https://") == 0) {
        server_address = server_address.substr(8);
    } else if (server_address.find("http://") == 0) {
        server_address = server_address.substr(7);
    }
    
    std::cout << "[INIT] ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━" << std::endl;
    std::cout << "[INIT] Configuration:" << std::endl;
    std::cout << "[INIT]   Stream Service: " << server_address << std::endl;
    if (auto_start_streaming) {
        std::cout << "[INIT]   Camera ID: " << camera_id << std::endl;
        std::cout << "[INIT]   Stream ID: " << stream_id << std::endl;
    } else {
        std::cout << "[INIT]   Auto-start streaming: DISABLED (using default test_stream)" << std::endl;
        std::cout << "[INIT]   Streams will be started via camera poller or API configuration" << std::endl;
    }
    std::cout << "[INIT] ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━\n" << std::endl;
    
    // Warn if using localhost (won't work in Cloud Run)
    bool is_cloud_run = (std::getenv("K_SERVICE") != nullptr) || (std::getenv("GOOGLE_CLOUD_PROJECT") != nullptr);
    if ((server_address.find("localhost") != std::string::npos || 
         server_address.find("127.0.0.1") != std::string::npos) && is_cloud_run) {
        std::cerr << "[INIT] ⚠️  WARNING: Using localhost address in Cloud Run!" << std::endl;
        std::cerr << "[INIT]   Set SERVICES_STREAM_BASE_URL environment variable" << std::endl;
    }
    
    // Test MongoDB connection
    std::cout << "[INIT] → Testing MongoDB Connection..." << std::endl;
    std::string mongodb_uri;
    std::string mongodb_db;
    try {
        // Use getMongoDBUriWithPassword() like management service does
        // This expands environment variables and replaces password placeholders
        mongodb_uri = config.getMongoDBUriWithPassword();
        mongodb_db = config.getMongoDBDatabase();
        
        if (mongodb_uri.empty()) {
            mongodb_uri = "mongodb://localhost:27017";
        }
        if (mongodb_db.empty()) {
            mongodb_db = "video_management";
        }
        
        mongocxx::client test_client{mongocxx::uri{mongodb_uri}};
        auto test_db = test_client[mongodb_db];
        auto collections = test_db.list_collection_names();
        std::cout << "[INIT] ✓ MongoDB connection successful (" << collections.size() << " collections)" << std::endl;
    } catch (const std::exception& e) {
        std::string error_msg = e.what();
        std::cerr << "[INIT] ⚠️  MongoDB connection failed (verification may be unavailable)" << std::endl;
        if (error_msg.find("No servers yet eligible") != std::string::npos ||
            error_msg.find("generic server error") != std::string::npos) {
            std::cerr << "[INIT]   Check MONGODB_URI and network connectivity" << std::endl;
        }
    }
    
    // Initialize camera poller for MongoDB access (and API polling if configured)
    std::unique_ptr<CameraPoller> camera_poller;
    std::string api_url = config.get("INGEST_CAMERA_API_URL", "");
    std::string api_key = config.get("INGEST_CAMERA_API_KEY", "");
    int poll_interval = config.getInt("INGEST_CAMERA_POLL_INTERVAL_SECONDS", 3600);
    
    std::cout << "[INIT] → Initializing Camera Poller for MongoDB access..." << std::endl;
        camera_poller = std::make_unique<CameraPoller>();
        if (camera_poller->initialize(api_url, api_key, mongodb_uri, mongodb_db, poll_interval)) {
        std::cout << "[INIT] ✓ Camera Poller initialized (MongoDB access enabled)" << std::endl;
        
        // Only start API polling thread if API URL is configured
        if (!api_url.empty()) {
            camera_poller->start();
            std::cout << "[INIT] ✓ Camera Poller API polling started (polling every " << poll_interval << " seconds)" << std::endl;
        } else {
            std::cout << "[INIT] → Camera Poller API polling disabled (INGEST_CAMERA_API_URL not set)" << std::endl;
            std::cout << "[INIT]   Will read cameras directly from MongoDB every 15 seconds" << std::endl;
        }
        } else {
            std::cerr << "[INIT] ⚠️  Failed to initialize Camera Poller (continuing without auto-discovery)" << std::endl;
            camera_poller.reset();
    }
    
    int fps = config.getInt("INGEST_DEFAULT_FPS", 10);
    std::string source_type = config.get("INGEST_SOURCE_TYPE", "webcam");
    std::string source_value = config.get("INGEST_SOURCE_VALUE", "0");
    
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        if (arg == "--camera-id" && i + 1 < argc) {
            camera_id = argv[++i];
            std::cout << "Camera ID: " << camera_id << std::endl;
        } else if (arg == "--stream-id" && i + 1 < argc) {
            stream_id = argv[++i];
            std::cout << "Stream ID: " << stream_id << std::endl;
        } else if (arg == "--store-id" && i + 1 < argc) {
            store_id = argv[++i];
            std::cout << "Store ID: " << store_id << std::endl;
        } else if (arg == "--server" && i + 1 < argc) {
            server_address = argv[++i];
            std::cout << "Server address: " << server_address << std::endl;
        } else if (arg == "--fps" && i + 1 < argc) {
            fps = std::stoi(argv[++i]);
            std::cout << "FPS: " << fps << std::endl;
        } else if (arg == "--source-type" && i + 1 < argc) {
            source_type = argv[++i];
            std::cout << "Source type: " << source_type << std::endl;
        } else if (arg == "--source" && i + 1 < argc) {
            source_value = argv[++i];
            std::cout << "Source: " << source_value << std::endl;
        } else if (arg == "--help" || arg == "-h") {
            std::cout << "Usage: " << argv[0] << " [options]" << std::endl;
            std::cout << "Options:" << std::endl;
            std::cout << "  --camera-id <id>        Set camera identifier" << std::endl;
            std::cout << "  --stream-id <id>        Set stream identifier" << std::endl;
            std::cout << "  --store-id <id>         Set store identifier" << std::endl;
            std::cout << "  --server <address>      Set server address (default: video.stream.huvio.ai:443)" << std::endl;
            std::cout << "  --fps <fps>             Set frames per second (default: 10)" << std::endl;
            std::cout << "  --source-type <type>    webcam | file | ip" << std::endl;
            std::cout << "  --source <value>        device index, file path, or RTSP/HTTP URL" << std::endl;
            std::cout << "  --help, -h              Show this help message" << std::endl;
            return 0;
        }
    }
    
    // Initialize frame sender and video capture only if auto-start is enabled
    std::unique_ptr<FrameSender> sender;
    cv::VideoCapture cap;
    bool use_mock_source = false;
    
    if (auto_start_streaming) {
        // Configure frame sender
        std::cout << "[INIT] → Connecting to Stream Service..." << std::endl;
        std::cout << "[INIT]   Address: " << server_address << std::endl;
        FrameSender::SenderConfig sender_config;
        sender_config.server_address = server_address;
        sender_config.stream_id = stream_id;
        sender_config.camera_id = camera_id;
        sender_config.store_id = store_id;
        sender_config.max_queue_size = 50;
        
        // Auto-detect SSL requirement
        // If connecting to a remote domain (huvio.ai) or port 443, use SSL
        if (server_address.find("huvio.ai") != std::string::npos || 
            server_address.find(":443") != std::string::npos) {
            sender_config.use_ssl = true;
            std::cout << "[INIT] Enabling SSL/TLS for remote connection" << std::endl;
            
            // Correct port 8080 to 443 for remote SSL connections
            // Cloud Run external services listen on 443 but the env var might pass 8080
            size_t port_8080 = sender_config.server_address.find(":8080");
            if (port_8080 != std::string::npos) {
                sender_config.server_address.replace(port_8080, 5, ":443");
                std::cout << "[INIT] Corrected server port from 8080 to 443 for SSL connection: " 
                          << sender_config.server_address << std::endl;
            }
        }
        
        // Allow explicit override via env var
        const char* use_ssl_env = std::getenv("SERVICES_STREAM_USE_SSL");
        if (use_ssl_env && std::string(use_ssl_env) == "true") {
            sender_config.use_ssl = true;
        } else if (use_ssl_env && std::string(use_ssl_env) == "false") {
            sender_config.use_ssl = false;
        }
        
        // Verify camera and subscription (non-blocking)
        bool verification_passed = verifyCameraAndSubscription(camera_id);
        if (!verification_passed) {
            std::cout << "[INIT] ⚠️  Camera verification unavailable (continuing anyway)" << std::endl;
        } else {
            std::cout << "[INIT] ✓ Camera verified" << std::endl;
        }
        
        // Initialize frame sender
        sender = std::make_unique<FrameSender>();
        if (!sender->initialize(sender_config)) {
            std::cerr << "[INIT] ⚠️  Frame sender initialization failed (will retry in background)" << std::endl;
            std::cerr << "[INIT]   Connection will be established automatically when stream service is available" << std::endl;
        } else {
            // Connection will be established asynchronously, logged by frame_sender
        }
        sender->setStatusCallback(onConnectionStatus);

        // Open video source
        std::cout << "[INIT] → Opening Video Source..." << std::endl;
        
        if (source_type == "webcam") {
            int cam_index = std::stoi(source_value);
            cap.open(cam_index);
        } else {
            cap.open(source_value);
        }

        if (!cap.isOpened()) {
            std::cout << "[INIT] ⚠️  Video source unavailable (using mock frames)" << std::endl;
            use_mock_source = true;
        } else {
            std::cout << "[INIT] ✓ Video source opened: " << source_type << " (" << source_value << ")" << std::endl;
            if (source_type == "webcam") {
                cap.set(cv::CAP_PROP_FRAME_WIDTH, 640);
                cap.set(cv::CAP_PROP_FRAME_HEIGHT, 480);
                cap.set(cv::CAP_PROP_FPS, fps);
            }
        }
    } else {
        std::cout << "[INIT] → Skipping automatic stream startup (test_stream default detected)" << std::endl;
        std::cout << "[INIT]   Streams will be started automatically when cameras are detected from MongoDB" << std::endl;
    }
    
    std::cout << "\n╔════════════════════════════════════════════════════════════╗" << std::endl;
    std::cout << "║          Ingest Service - Ready and Running              ║" << std::endl;
    std::cout << "╚════════════════════════════════════════════════════════════╝\n" << std::endl;
    // HTTP server port (default 8080, or from PORT env var)
    int http_port = 8080;
    const char* http_port_env = std::getenv("PORT");
    if (http_port_env && strlen(http_port_env) > 0) {
        http_port = std::atoi(http_port_env);
    }
    std::cout << "[INGEST] Control: http://0.0.0.0:" << http_port << " | Stream: " << server_address << std::endl;
    std::cout << "[INGEST] Waiting for cameras to be discovered from MongoDB..." << std::endl;
    std::cout << std::endl;
    
    // Initialize shared config (only if auto-start is enabled)
    {
        std::lock_guard<std::mutex> lock(g_ingest_config.mutex);
        if (auto_start_streaming && sender) {
            g_ingest_config.cap = &cap;
            g_ingest_config.sender = &sender;
            g_ingest_config.source_type = source_type;
            g_ingest_config.source_value = source_value;
            g_ingest_config.stream_id = stream_id;
            g_ingest_config.camera_id = camera_id;
            g_ingest_config.store_id = store_id;
            g_ingest_config.fps = fps;
            g_ingest_config.use_mock_source = use_mock_source;
        } else {
            // Keep IngestConfig but don't populate with streaming values
            g_ingest_config.cap = nullptr;
            g_ingest_config.sender = nullptr;
            g_ingest_config.stream_id = "";
            g_ingest_config.camera_id = "";
        }
    }
    
    // Start HTTP server in background thread (for health checks and configuration)
    std::thread http_server_thread([]() {
        #ifndef _WIN32
        try {
            // Set up signal handling for this thread
            signal(SIGPIPE, SIG_IGN);  // Ignore broken pipe errors
            int port = 8080;
            if (const char* port_env = getenv("PORT")) {
                port = std::atoi(port_env);
            }
            
            std::cout << "[HTTP] → Starting HTTP server on port " << port << std::endl;
            
            int server_fd = socket(AF_INET, SOCK_STREAM, 0);
            if (server_fd < 0) {
                std::cerr << "[HTTP] ✗ Failed to create socket: " << strerror(errno) << std::endl;
                return;
            }
            
            int opt = 1;
            if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
                std::cerr << "[HTTP] ✗ Failed to set socket options: " << strerror(errno) << std::endl;
                close(server_fd);
                return;
            }
            
            struct sockaddr_in address;
            address.sin_family = AF_INET;
            address.sin_addr.s_addr = INADDR_ANY;
            address.sin_port = htons(port);
            
            if (bind(server_fd, (struct sockaddr *)&address, sizeof(address)) < 0) {
                std::cerr << "[HTTP] ✗ Failed to bind to port " << port << ": " << strerror(errno) << std::endl;
                close(server_fd);
                return;
            }
            
            if (listen(server_fd, 10) < 0) {
                std::cerr << "[HTTP] ✗ Failed to listen on port " << port << ": " << strerror(errno) << std::endl;
                close(server_fd);
                return;
            }
            
            std::cout << "[HTTP] ✓ Server listening on port " << port << std::endl;
            std::cout << "[HTTP] ✓ Ready to accept connections" << std::endl;
            std::cout << "[HTTP] ✓ Health check: http://0.0.0.0:" << port << "/health" << std::endl;
                
                while (running) {
                    try {
                    int client_socket = accept(server_fd, nullptr, nullptr);
                    if (client_socket >= 0) {
                        std::string response;
                        try {
                            // Read request
                            char buffer[8192] = {0};
                            ssize_t bytes_read = recv(client_socket, buffer, sizeof(buffer) - 1, 0);
                            
                            if (bytes_read > 0) {
                                std::string request(buffer, bytes_read);
                                std::cout << "[HTTP] Received request (" << bytes_read << " bytes)" << std::endl;
                                
                                try {
                                    response = handleHttpRequest(request);
                                } catch (const nlohmann::json::exception& e) {
                                    std::cerr << "[HTTP] ✗ JSON error handling request: " << e.what() << std::endl;
                                    nlohmann::json error_response;
                                    error_response["success"] = false;
                                    error_response["message"] = "JSON parsing error: " + std::string(e.what());
                                    response = addCorsHeaders("HTTP/1.1 400 Bad Request\r\nContent-Type: application/json\r\n\r\n" + error_response.dump());
                                } catch (const std::exception& e) {
                                    std::cerr << "[HTTP] ✗ Error handling request: " << e.what() << std::endl;
                                    std::cerr << "[HTTP]   Exception type: " << typeid(e).name() << std::endl;
                                    nlohmann::json error_response;
                                    error_response["success"] = false;
                                    error_response["message"] = "Internal server error: " + std::string(e.what());
                                    response = addCorsHeaders("HTTP/1.1 500 Internal Server Error\r\nContent-Type: application/json\r\n\r\n" + error_response.dump());
                                } catch (...) {
                                    std::cerr << "[HTTP] ✗ Unknown exception handling request" << std::endl;
                                    nlohmann::json error_response;
                                    error_response["success"] = false;
                                    error_response["message"] = "Unknown internal server error";
                                    response = addCorsHeaders("HTTP/1.1 500 Internal Server Error\r\nContent-Type: application/json\r\n\r\n" + error_response.dump());
                                }
                            } else if (bytes_read == 0) {
                                // Client closed connection
                                std::cout << "[HTTP] Client closed connection" << std::endl;
                                response = addCorsHeaders("HTTP/1.1 400 Bad Request\r\nContent-Type: application/json\r\n\r\n{\"error\":\"Empty request\"}");
                            } else {
                                // Error reading
                                std::cerr << "[HTTP] ✗ Error reading request: " << strerror(errno) << std::endl;
                                response = addCorsHeaders("HTTP/1.1 500 Internal Server Error\r\nContent-Type: application/json\r\n\r\n{\"error\":\"Failed to read request\"}");
                            }
                            
                            // Always send a response if we have one
                            if (!response.empty()) {
                                // Send response (ensure all bytes are sent)
                                size_t total_sent = 0;
                                size_t response_len = response.length();
                                
                                // Send response (ensure all bytes are sent)
                                while (total_sent < response_len) {
                                    ssize_t sent = send(client_socket, response.c_str() + total_sent, response_len - total_sent, 0);
                                    if (sent < 0) {
                                        std::cerr << "[HTTP] ✗ Error sending response: " << strerror(errno) << std::endl;
                                        break;
                                    }
                                    if (sent == 0) {
                                        std::cerr << "[HTTP] ✗ Connection closed by peer while sending" << std::endl;
                                        break;
                                    }
                                    total_sent += sent;
                                }
                                
                                std::cout << "[HTTP] ✓ Response sent (" << total_sent << "/" << response_len << " bytes)" << std::endl;
                                if (total_sent != response_len) {
                                    std::cerr << "[HTTP] ⚠️  Warning: Incomplete response sent! (" << total_sent << "/" << response_len << ")" << std::endl;
                                }
                            }
                        } catch (const std::exception& e) {
                            std::cerr << "[HTTP] ✗ Exception handling client: " << e.what() << std::endl;
                            // Try to send error response
                            try {
                                nlohmann::json error_response;
                                error_response["success"] = false;
                                error_response["message"] = "Server error: " + std::string(e.what());
                                std::string error_resp = addCorsHeaders("HTTP/1.1 500 Internal Server Error\r\nContent-Type: application/json\r\n\r\n" + error_response.dump());
                                send(client_socket, error_resp.c_str(), error_resp.length(), 0);
                            } catch (...) {
                                // Ignore errors sending error response
                            }
                        }
                        close(client_socket);
                    } else if (errno != EAGAIN && errno != EWOULDBLOCK) {
                        std::cerr << "[HTTP] ✗ Accept error: " << strerror(errno) << std::endl;
                            // Don't break - continue serving other clients
                            std::this_thread::sleep_for(std::chrono::milliseconds(100));
                        }
                    } catch (const std::exception& e) {
                        std::cerr << "[HTTP] ✗ Exception in accept loop: " << e.what() << std::endl;
                        // Continue serving - don't crash the server
                        std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    } catch (...) {
                        std::cerr << "[HTTP] ✗ Unknown exception in accept loop" << std::endl;
                        // Continue serving - don't crash the server
                        std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
                close(server_fd);
                std::cout << "[HTTP] Server socket closed" << std::endl;
        } catch (const std::exception& e) {
            std::cerr << "[HTTP] ✗ Exception in HTTP server thread: " << e.what() << std::endl;
        } catch (...) {
            std::cerr << "[HTTP] ✗ Unknown exception in HTTP server thread" << std::endl;
        }
        #else
        std::cerr << "[HTTP] ⚠️  HTTP server not available on Windows" << std::endl;
        #endif
    });
    http_server_thread.detach();
    std::cout << "[HTTP] HTTP server thread started (detached)" << std::endl;
    
    // Give HTTP server a moment to start
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    std::cout << "[HTTP] HTTP server should be ready now" << std::endl;
    
    // Main loop - only monitor for new cameras from MongoDB
    // No automatic frame capture/sending - cameras are started via startCameraIngestion()
    while (running) {
        // Check for new cameras from MongoDB (every 15 seconds)
        if (camera_poller) {
            auto now = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::seconds>(now - last_camera_check).count() >= 15) {
                last_camera_check = now;
                
                // Read cameras directly from MongoDB
                auto cameras_to_ingest = camera_poller->getCamerasFromMongoDB();
                for (const auto& camera : cameras_to_ingest) {
                    std::cout << "[INGEST] → New camera detected from MongoDB, starting ingestion: " << camera.camera_id << std::endl;
                    camera_poller->markCameraIngesting(camera.camera_id, true);
                    startCameraIngestion(camera, server_address, store_id, fps);
                }
            }
        }
        
        // Check for reconfiguration (only if auto-start streaming is enabled)
        if (auto_start_streaming) {
            std::lock_guard<std::mutex> lock(g_ingest_config.mutex);
            if (g_ingest_config.needs_reconfigure) {
                std::cout << "[INGEST] → Reconfiguring video source..." << std::endl;
                
                // Close existing capture
                if (cap.isOpened()) {
                    cap.release();
                }
                
                // Update local variables
                source_type = g_ingest_config.source_type;
                source_value = g_ingest_config.source_value;
                stream_id = g_ingest_config.stream_id;
                camera_id = g_ingest_config.camera_id;
                store_id = g_ingest_config.store_id;
                fps = g_ingest_config.fps;
                
                // Reopen video source
                if (source_type == "webcam") {
                    int cam_index = std::stoi(source_value);
                    cap.open(cam_index);
                } else {
                    cap.open(source_value);
                }
                
                if (!cap.isOpened()) {
                    std::cerr << "[INGEST] ✗ Failed to open video source: " << source_type << " (" << source_value << ")" << std::endl;
                    std::cerr << "[INGEST] ⚠️  Video source unavailable (using mock frames)" << std::endl;
                    use_mock_source = true;
                    g_ingest_config.use_mock_source = true;
                } else {
                    std::cout << "[INGEST] ✓ Video source opened successfully: " << source_type << " (" << source_value << ")" << std::endl;
                    use_mock_source = false;
                    g_ingest_config.use_mock_source = false;
                    if (source_type == "webcam") {
                        cap.set(cv::CAP_PROP_FRAME_WIDTH, 640);
                        cap.set(cv::CAP_PROP_FRAME_HEIGHT, 480);
                        cap.set(cv::CAP_PROP_FPS, fps);
                    }
                    // Log video properties
                    double width = cap.get(cv::CAP_PROP_FRAME_WIDTH);
                    double height = cap.get(cv::CAP_PROP_FRAME_HEIGHT);
                    double fps_prop = cap.get(cv::CAP_PROP_FPS);
                    std::cout << "[INGEST]   Video properties: " << (int)width << "x" << (int)height << " @ " << fps_prop << " fps" << std::endl;
                }
                
                // Update frame sender configuration
                if (sender) {
                    FrameSender::SenderConfig new_config = sender->getConfig();
                    new_config.stream_id = stream_id;
                    new_config.camera_id = camera_id;
                    new_config.store_id = store_id;
                    sender->updateConfig(new_config);
                }
                
                // Reset frame counter
                frame_number = 0;
                frame_count = 0;
                
                g_ingest_config.needs_reconfigure = false;
                std::cout << "[INGEST] ✓ Reconfiguration complete" << std::endl;
            }
        }
        
        // Capture and send frames (only if auto-start streaming is enabled)
        if (auto_start_streaming && sender && cap.isOpened()) {
            auto frame_start = std::chrono::steady_clock::now();
            
            std::vector<uchar> buf;
            
            if (use_mock_source) {
                // Generate mock frame
                auto mock_frame_data = generateMockFrame(640, 480, frame_number);
                // Convert to JPEG-like format (simplified - just use raw data)
                buf = std::vector<uchar>(mock_frame_data.begin(), mock_frame_data.end());
            } else {
                cv::Mat frame;
                cap >> frame;
                if (frame.empty()) {
                    std::cerr << "[INGEST] ⚠️ Empty frame captured, skipping..." << std::endl;
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    continue;
                }
                cv::imencode(".jpg", frame, buf);
            }
            
            auto timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            
            sender->sendFrame(buf, timestamp, frame_number, (frame_number % 30 == 0));
            
            frame_count++;
            frame_number++;
            
            // Periodically recheck subscription (every 60 seconds) - non-blocking
            auto now = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::seconds>(now - last_check).count() >= 60) {
                last_check = now;
                // Silent verification check (only log on errors if needed)
            }

            // Maintain target FPS
            auto frame_end = std::chrono::steady_clock::now();
            auto frame_duration = std::chrono::duration_cast<std::chrono::milliseconds>(frame_end - frame_start);
            auto target_duration = std::chrono::milliseconds(1000 / fps);
            
            if (frame_duration < target_duration) {
                std::this_thread::sleep_for(target_duration - frame_duration);
            }
            
            // Print stats every 30 seconds (reduced frequency)
            auto current_time = std::chrono::steady_clock::now();
            auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(current_time - start_time).count();
            
            if (elapsed > 0 && elapsed % 30 == 0) {
                auto actual_fps = frame_count / elapsed;
                std::cout << "[STATS] FPS: " << actual_fps
                          << " | Connected: " << (sender->isConnected() ? "Yes" : "No")
                          << " | Frames: " << frame_count << std::endl;
            }
        }
    }
    
    // Cleanup
    std::cout << "\n[SHUTDOWN] → Shutting down Ingest Service..." << std::endl;
    
    // Stop camera poller
    if (camera_poller) {
        camera_poller->stop();
    }
    
    // Stop all camera ingestions
    {
        std::lock_guard<std::mutex> lock(g_ingestions_mutex);
        for (auto& [camera_id, ingestion] : g_camera_ingestions) {
            if (ingestion) {
                ingestion->running = false;
                if (ingestion->capture_thread.joinable()) {
                    ingestion->capture_thread.join();
                }
                if (ingestion->sender) {
                    ingestion->sender->stop();
                }
                if (ingestion->cap) {
                    ingestion->cap->release();
                }
            }
        }
        g_camera_ingestions.clear();
    }
    
    std::cout << "[SHUTDOWN] ✓ Ingest Service stopped" << std::endl;
    return 0;
}
