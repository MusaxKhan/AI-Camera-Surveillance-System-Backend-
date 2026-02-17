#include <iostream>
#include <signal.h>
#include <memory>
#include <chrono>
#include <thread>
#include <atomic>
#include <cstdlib>

#include "adapters/include/video_adapter.h"
#include "frame_sender.h"
#include "adapters/src/adapter_registry.cpp" // Include to register adapters
#include "../management/config_loader.h"

#ifdef _WIN32
#include <stdlib.h>
#else
#include <unistd.h>
#endif

std::atomic<bool> running(true);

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

// Global server address for frame sender callback
static std::string g_server_address = "video.stream.huvio.ai:443";
static std::string g_camera_id = "camera_0";
static std::string g_stream_id = "default";
static std::string g_store_id = "store_0";

void onFrameReceived(const VideoFrame& frame) {
    // This callback will be called by the video adapter when a frame is received
    // The frame will be sent to the stream server via the frame sender
    static auto sender = std::make_unique<FrameSender>();
    static bool sender_initialized = false;
    
    if (!sender_initialized) {
        // Initialize sender with config-loaded address
        FrameSender::SenderConfig config;
        config.server_address = g_server_address;
        config.stream_id = g_stream_id;
        config.camera_id = g_camera_id;
        config.store_id = g_store_id;
        config.max_queue_size = 100;
        
        if (sender->initialize(config)) {
            sender_initialized = true;
            sender->setStatusCallback(onConnectionStatus);
        } else {
            std::cerr << "Failed to initialize frame sender" << std::endl;
            return;
        }
    }
    
    // Send the frame
    sender->sendFrame(frame.data, frame.timestamp, frame.frame_number, frame.is_key_frame);
}

int main(int argc, char* argv[]) {
    // Set up signal handling
    signal(SIGINT, signalHandler);
    signal(SIGTERM, signalHandler);
    
    std::cout << "=== Video Ingest Component (Adapter Pattern) ===" << std::endl;
    
    // Load configuration: .env file -> GCP Secret Manager (if in GCP) -> Environment Variables
    ConfigLoader config;
    // Set component-specific .env file
    #ifdef _WIN32
    _putenv("ENV_FILE=config/ingest.env");
    #else
    setenv("ENV_FILE", "config/ingest.env", 1);
    #endif
    config.loadConfig("config/ingest.env");
    
    // Register all available adapters
    registerAllAdapters();
    
    // Build server address from BASE_URL if available, otherwise use ADDRESS
    std::string server_address;
    std::string base_url = config.get("SERVICES_STREAM_BASE_URL", "");
    if (!base_url.empty()) {
        // Extract hostname from URL (e.g., https://video.stream.huvio.ai -> video.stream.huvio.ai)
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
        // Remove port if present in URL (we'll use the configured port instead)
        size_t port_pos = hostname.find(":");
        if (port_pos != std::string::npos) {
            hostname = hostname.substr(0, port_pos);
        }
        // Get port from config or use default
        int port = config.getInt("SERVICES_STREAM_PORT", 443);
        server_address = hostname + ":" + std::to_string(port);
        std::cout << "Using stream server from BASE_URL: " << server_address << std::endl;
    } else {
        // Fall back to SERVICES_STREAM_ADDRESS
        server_address = config.get("SERVICES_STREAM_ADDRESS", "video.stream.huvio.ai:443");
    }
    
    // Parse command line arguments
    std::string protocol = "mock"; // Default to mock for testing
    std::string source_url = "0"; // Default source
    std::string camera_id = config.get("INGEST_DEFAULT_CAMERA_ID", "test_camera_001");
    std::string stream_id = config.get("INGEST_DEFAULT_STREAM_ID", "test_stream");
    std::string store_id = config.get("INGEST_DEFAULT_STORE_ID", "store_0");
    int width = 640;
    int height = 480;
    int fps = config.getInt("INGEST_DEFAULT_FPS", 10);
    
    // Set global variables for frame sender callback
    g_server_address = server_address;
    g_camera_id = camera_id;
    g_stream_id = stream_id;
    g_store_id = store_id;
    
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        if (arg == "--protocol" && i + 1 < argc) {
            protocol = argv[++i];
            std::cout << "Protocol: " << protocol << std::endl;
        } else if (arg == "--source" && i + 1 < argc) {
            source_url = argv[++i];
            std::cout << "Source URL: " << source_url << std::endl;
        } else if (arg == "--camera-id" && i + 1 < argc) {
            camera_id = argv[++i];
            g_camera_id = camera_id;
            std::cout << "Camera ID: " << camera_id << std::endl;
        } else if (arg == "--stream-id" && i + 1 < argc) {
            stream_id = argv[++i];
            g_stream_id = stream_id;
            std::cout << "Stream ID: " << stream_id << std::endl;
        } else if (arg == "--store-id" && i + 1 < argc) {
            store_id = argv[++i];
            g_store_id = store_id;
            std::cout << "Store ID: " << store_id << std::endl;
        } else if (arg == "--server" && i + 1 < argc) {
            server_address = argv[++i];
            g_server_address = server_address;
            std::cout << "Server address: " << server_address << std::endl;
        } else if (arg == "--width" && i + 1 < argc) {
            width = std::stoi(argv[++i]);
            std::cout << "Width: " << width << std::endl;
        } else if (arg == "--height" && i + 1 < argc) {
            height = std::stoi(argv[++i]);
            std::cout << "Height: " << height << std::endl;
        } else if (arg == "--fps" && i + 1 < argc) {
            fps = std::stoi(argv[++i]);
            std::cout << "FPS: " << fps << std::endl;
        } else if (arg == "--help" || arg == "-h") {
            std::cout << "Usage: " << argv[0] << " [options]" << std::endl;
            std::cout << "Options:" << std::endl;
            std::cout << "  --protocol <protocol>    Video protocol (mock, usb, rtsp, rtmp, file)" << std::endl;
            std::cout << "  --source <url>           Source URL (camera index for USB, URL for RTSP/RTMP, file path for file)" << std::endl;
            std::cout << "  --camera-id <id>         Set camera identifier" << std::endl;
            std::cout << "  --stream-id <id>         Set stream identifier" << std::endl;
            std::cout << "  --store-id <id>          Set store identifier" << std::endl;
            std::cout << "  --server <address>       Set server address (default: video.stream.huvio.ai:443)" << std::endl;
            std::cout << "  --width <width>          Set frame width (default: 640)" << std::endl;
            std::cout << "  --height <height>        Set frame height (default: 480)" << std::endl;
            std::cout << "  --fps <fps>              Set frames per second (default: 10)" << std::endl;
            std::cout << "  --help, -h               Show this help message" << std::endl;
            std::cout << std::endl;
            std::cout << "Examples:" << std::endl;
            std::cout << "  " << argv[0] << " --protocol mock --camera-id test_camera_001 --store-id store_123 --fps 15" << std::endl;
            std::cout << "  " << argv[0] << " --protocol usb --source 0 --camera-id usb_camera_001 --store-id store_123" << std::endl;
            std::cout << "  " << argv[0] << " --protocol rtsp --source rtsp://192.168.1.100:554/stream --camera-id ip_camera_001" << std::endl;
            return 0;
        }
    }
    
    // Create video adapter
    auto adapter = VideoAdapterFactory::createAdapter(protocol);
    if (!adapter) {
        std::cerr << "Failed to create adapter for protocol: " << protocol << std::endl;
        std::cout << "Supported protocols: ";
        auto protocols = VideoAdapterFactory::getSupportedProtocols();
        for (size_t i = 0; i < protocols.size(); ++i) {
            if (i > 0) std::cout << ", ";
            std::cout << protocols[i];
        }
        std::cout << std::endl;
        return 1;
    }
    
    // Configure adapter
    VideoAdapter::AdapterConfig config;
    config.source_url = source_url;
    config.protocol = protocol;
    config.width = width;
    config.height = height;
    config.fps = fps;
    config.codec = "h264";
    config.bitrate = 2000000;
    
    // Initialize adapter
    if (!adapter->initialize(config)) {
        std::cerr << "Failed to initialize video adapter" << std::endl;
        return 1;
    }
    
    // Set callbacks
    adapter->setFrameCallback(onFrameReceived);
    adapter->setStatusCallback(onConnectionStatus);
    
    std::cout << "Video ingest started with " << protocol << " adapter." << std::endl;
    std::cout << "Source: " << source_url << std::endl;
    std::cout << "Camera ID: " << camera_id << ", Store ID: " << store_id << std::endl;
    std::cout << "Press Ctrl+C to stop." << std::endl;
    
    // Start adapter
    if (!adapter->start()) {
        std::cerr << "Failed to start video adapter" << std::endl;
        return 1;
    }
    
    // Main loop - monitor adapter status
    auto start_time = std::chrono::steady_clock::now();
    
    while (running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1000));
        
        // Print statistics every 5 seconds
        auto current_time = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(current_time - start_time).count();
        
        if (elapsed > 0 && elapsed % 5 == 0) {
            std::cout << "Status: " << adapter->getStatus() << std::endl;
        }
    }
    
    // Cleanup
    std::cout << "Stopping video ingest..." << std::endl;
    adapter->stop();
    
    std::cout << "Video ingest stopped." << std::endl;
    return 0;
} 