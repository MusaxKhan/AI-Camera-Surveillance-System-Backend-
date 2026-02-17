#include <iostream>
#include <memory>
#include <signal.h>
#include <cstdlib>
#include <thread>
#include <chrono>
#include <atomic>

#include <crow.h>

#include "api_controller.h"
#include "stream_controller.h"
#include "recording_controller_client.h"
#include "mongodb_client.h"
#include "web_service_client.h"
#include "config_loader.h"
#include "frame_stream_service.h"
#include <grpcpp/grpcpp.h>
#include <grpcpp/server_builder.h>
#include <mongocxx/instance.hpp>

// Global MongoDB instance - must be created once per process
// This will be used by all MongoDB clients throughout the application
static mongocxx::instance g_mongo_instance{};

std::atomic<bool> running(true);

void signalHandler(int signum) {
    std::cout << "\nReceived signal " << signum << ", shutting down..." << std::endl;
    running = false;
}

int main(int argc, char* argv[]) {
    try {
        // Set up signal handling
        signal(SIGINT, signalHandler);
        signal(SIGTERM, signalHandler);
        
        std::cout << "\n╔════════════════════════════════════════════════════════════╗" << std::endl;
        std::cout << "║     Huvio Management Service - Starting Initialization     ║" << std::endl;
        std::cout << "╚════════════════════════════════════════════════════════════╝\n" << std::endl;
    
    // Load configuration: .env file -> GCP Secret Manager (if in GCP) -> Environment Variables
    ConfigLoader config;
    // Set component-specific .env file
    #ifdef _WIN32
    _putenv("ENV_FILE=config/management.env");
    #else
    setenv("ENV_FILE", "config/management.env", 1);
    #endif
    config.loadConfig("config/management.env");
    
    // Get configuration values
    std::string frame_api_address = config.get("FRAME_API_ADDRESS", "video.stream.huvio.ai:443");
    
    // Clean up address format (remove https:// or http:// if present, gRPC uses plain host:port)
    if (frame_api_address.find("https://") == 0) {
        frame_api_address = frame_api_address.substr(8);
    } else if (frame_api_address.find("http://") == 0) {
        frame_api_address = frame_api_address.substr(7);
    }
    
    // Ensure address has a port (gRPC requires explicit port, defaults to 443 for TLS)
    if (frame_api_address.find(':') == std::string::npos) {
        // No port specified, add default port 443 for TLS
        frame_api_address += ":443";
        std::cout << "[INIT] ⚠️  No port specified in FRAME_API_ADDRESS, defaulting to 443 (TLS)" << std::endl;
    }
    std::string mongodb_uri = config.getMongoDBUriWithPassword();  // This replaces <db_password> with actual password
    std::string mongodb_host = config.get("MONGODB_HOST", "localhost");
    std::string mongodb_database = config.getMongoDBDatabase();
    int mongodb_port = 27017;
    int web_port = 8080;
    
    // Parse port from config if available
    std::string port_str = config.get("MONGODB_PORT");
    if (!port_str.empty()) {
        mongodb_port = std::stoi(port_str);
    }
    
    // Parse web port from config or environment variable
    // Cloud Run sets PORT environment variable, so check that first
    std::string web_port_str;
    const char* env_port = std::getenv("PORT");
    if (env_port) {
        web_port_str = std::string(env_port);
    } else {
        // Fall back to config values if PORT env var not set
        web_port_str = config.get("MANAGEMENT_SERVICE_PORT");
        if (web_port_str.empty()) {
            web_port_str = config.get("API_PORT");
        }
    }
    
    if (!web_port_str.empty()) {
        try {
            web_port = std::stoi(web_port_str);
        } catch (const std::exception& e) {
            std::cerr << "[INIT] ⚠️  Failed to parse port '" << web_port_str << "': " << e.what() << std::endl;
            std::cerr << "[INIT] Using default port: " << web_port << std::endl;
        }
    }
    
    // Parse command line arguments (override environment variables)
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        if (arg == "--frame-api" && i + 1 < argc) {
            frame_api_address = argv[++i];
        } else if (arg == "--mongodb-uri" && i + 1 < argc) {
            mongodb_uri = argv[++i];
        } else if (arg == "--mongodb-host" && i + 1 < argc) {
            mongodb_host = argv[++i];
        } else if (arg == "--mongodb-port" && i + 1 < argc) {
            mongodb_port = std::stoi(argv[++i]);
        } else if (arg == "--mongodb-db" && i + 1 < argc) {
            mongodb_database = argv[++i];
        } else if (arg == "--port" && i + 1 < argc) {
            web_port = std::stoi(argv[++i]);
        }
    }
    
    // Display configuration summary
    std::cout << "[INIT] ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━" << std::endl;
    std::cout << "[INIT] Configuration Summary:" << std::endl;
    std::cout << "[INIT]   Environment: " << (config.isGCPEnvironment() ? "Cloud (GCP)" : "Local") << std::endl;
    std::cout << "[INIT]   Stream Service: " << frame_api_address << std::endl;
    
    // Display MongoDB connection info (masked)
    if (!mongodb_uri.empty()) {
        std::string::size_type at_pos = mongodb_uri.find("@");
        if (at_pos != std::string::npos) {
            std::string host_part = mongodb_uri.substr(at_pos + 1);
            if (mongodb_uri.find("mongodb+srv://") != std::string::npos) {
                std::cout << "[INIT]   MongoDB: Atlas (mongodb+srv://***@" << host_part << ")" << std::endl;
            } else {
                std::cout << "[INIT]   MongoDB: mongodb://***@" << host_part << std::endl;
            }
        } else {
            std::cout << "[INIT]   MongoDB: " << mongodb_uri << std::endl;
        }
    } else {
        std::cout << "[INIT]   MongoDB: " << mongodb_host << ":" << mongodb_port << std::endl;
    }
    std::cout << "[INIT]   Database: " << mongodb_database << std::endl;
    std::cout << "[INIT]   HTTP Server: 0.0.0.0:" << web_port << std::endl;
    std::cout << "[INIT] ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━\n" << std::endl;
    
    // Create components
    auto stream_client = std::make_shared<StreamControllerClient>();
    auto db_client = std::make_shared<MongoDBClient>();
    auto web_client = std::make_shared<WebServiceClient>();
    
    // Initialize components
    std::cout << "[INIT] → Connecting to Stream Service..." << std::endl;
    std::cout << "[INIT]   Address: " << frame_api_address << std::endl;
    // Use TLS if port is 443 or address contains https://
    bool use_tls = (frame_api_address.find(":443") != std::string::npos) || 
                   (frame_api_address.find("https://") != std::string::npos);
    if (!stream_client->initialize(frame_api_address, use_tls)) {
        std::cerr << "[INIT] ✗ Failed to connect to stream service" << std::endl;
        std::cerr << "[INIT]   Troubleshooting:" << std::endl;
        std::cerr << "[INIT]     1. Verify FRAME_API_ADDRESS: " << frame_api_address << std::endl;
        std::cerr << "[INIT]     2. Ensure stream service is running and accessible" << std::endl;
        std::cerr << "[INIT]     3. Check network connectivity" << std::endl;
        throw std::runtime_error("Failed to connect to Stream Service");
    }
    std::cout << "[INIT] ✓ Connected to Stream Service: " << frame_api_address << (use_tls ? " (TLS)" : "") << std::endl;
    
    // Connect to MongoDB - prefer URI if provided (for Atlas support)
    std::cout << "[INIT] → Connecting to MongoDB..." << std::endl;
    bool mongo_connected = false;
    if (!mongodb_uri.empty()) {
        std::string final_uri = config.getMongoDBUriWithPassword();
        mongo_connected = db_client->connect(final_uri, mongodb_database);
        if (!mongo_connected) {
            std::cerr << "[INIT] ✗ Failed to connect to MongoDB using URI" << std::endl;
            throw std::runtime_error("Failed to connect to MongoDB");
        }
    } else {
        mongo_connected = db_client->connect(mongodb_host, mongodb_port, mongodb_database);
        if (!mongo_connected) {
            std::cerr << "[INIT] ✗ Failed to connect to MongoDB" << std::endl;
            throw std::runtime_error("Failed to connect to MongoDB");
        }
    }
    std::cout << "[INIT] ✓ Connected to MongoDB" << std::endl;
    
    // Initialize web service client from config
    std::cout << "[INIT] → Connecting to Web Service..." << std::endl;
    WebServiceClient::WebServiceConfig web_config;
    web_config.base_url = config.getNested("services.web_service.base_url", "http://localhost:3000");
    
    // Get API key from config or environment variable
    web_config.api_key = config.getNested("services.web_service.api_key", "");
    if (web_config.api_key.empty()) {
        const char* env_api_key = std::getenv("SERVICES_WEB_SERVICE_API_KEY");
        if (env_api_key) {
            web_config.api_key = std::string(env_api_key);
        }
    }
    web_config.timeout_seconds = config.getNestedInt("services.web_service.timeout_seconds", 30);
    
    // Determine SSL verification based on URL (https = true, http = false)
    bool enable_ssl = web_config.base_url.find("https://") == 0;
    web_config.enable_ssl_verify = config.getNestedBool("services.web_service.enable_ssl_verify", enable_ssl);
    
    std::cout << "[INIT]   Base URL: " << web_config.base_url << std::endl;
    std::cout << "[INIT]   Timeout: " << web_config.timeout_seconds << "s, SSL: " << (web_config.enable_ssl_verify ? "enabled" : "disabled") << std::endl;
    
    if (!web_client->initialize(web_config)) {
        std::cerr << "[INIT] ✗ Failed to connect to web service" << std::endl;
        throw std::runtime_error("Failed to connect to Web Service");
    }
    std::cout << "[INIT] ✓ Connected to Web Service: " << web_config.base_url << std::endl;
    
    // Set up status callbacks (reduced verbosity)
    stream_client->setStatusCallback([](bool success, const std::string& message) {
        if (!success) {
            std::cerr << "[STREAM] ✗ " << message << std::endl;
        }
    });
    
    db_client->setQueryCallback([](const MongoDBClient::StreamRecord& record) {
        // Only log on errors or important state changes
    });
    
    db_client->setMetadataCallback([](const MongoDBClient::VideoMetadata& metadata) {
        // Only log on errors or important state changes
    });
    
    db_client->setCameraSettingsCallback([](const MongoDBClient::CameraSettings& settings) {
        // Only log on errors or important state changes
    });
    
    // Create Crow app with CORS middleware
    // Note: CORSMiddleware reads SECURITY_CORS_ORIGINS from environment variable directly
    crow::App<CORSMiddleware> app;
    
    // Note: CORS is now handled automatically by CORSMiddleware
    // - All routes automatically get CORS headers
    // - OPTIONS requests are handled automatically
    
    // Create recording controller client
    auto recording_client = std::make_shared<RecordingControllerClient>();
    std::string recording_service_address = config.get("FRAME_API_ADDRESS", frame_api_address);
    // Use same address as stream service (they're the same service)
    bool recording_use_ssl = (recording_service_address.find(":443") != std::string::npos || 
                            recording_service_address.find("https://") == 0);
    if (!recording_client->initialize(recording_service_address, recording_use_ssl)) {
        std::cerr << "[INIT] ⚠️  Failed to connect to Recording Controller service (recording may not work)" << std::endl;
    } else {
        std::cout << "[INIT] ✓ Connected to Recording Controller service" << std::endl;
    }
    
    // Create API controller (pass config loader and app)
    auto api_controller = std::make_unique<APIController>(stream_client, recording_client, db_client, web_client, &config, &app);
    
    // Set up routes
    api_controller->setupRoutes();
    
    // Note: gRPC server for receiving frames is no longer needed
    // Recording is now handled by the stream service directly
    // Frames are recorded locally in the stream service, not forwarded to management
    
    // Configure Crow app
    std::cout << "[INIT] → Starting HTTP Server..." << std::endl;
    std::cout << "[INIT]   Binding to 0.0.0.0:" << web_port << " (Cloud Run compatible)" << std::endl;
    
    // Start Crow HTTP server in a separate thread
    std::thread server_thread([&app, web_port]() {
        app.port(web_port).multithreaded().run();
    });
    
    // Give the server a moment to start
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    
    std::cout << "[INIT] ✓ HTTP Server started and ready" << std::endl;
    std::cout << "[INIT] ✓ Health check: http://0.0.0.0:" << web_port << "/health" << std::endl;
    std::cout << "\n╔════════════════════════════════════════════════════════════╗" << std::endl;
    std::cout << "║          Management Service - Ready and Running           ║" << std::endl;
    std::cout << "╚════════════════════════════════════════════════════════════╝\n" << std::endl;
    
    std::cout << "[API] Available Endpoints:" << std::endl;
    std::cout << "[API]   Health:     GET  /health" << std::endl;
    std::cout << "[API]   Streams:    GET  /api/streams" << std::endl;
    std::cout << "[API]   Recording:  POST /api/recording/{camera_id}/start|stop" << std::endl;
    std::cout << "[API]   Metadata:   GET  /api/video-metadata" << std::endl;
    std::cout << "[API]   Full API:   See logs above for complete endpoint list" << std::endl;
    std::cout << std::endl;
    
        // Wait for shutdown
        while (running) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }
        
        // Shutdown
        std::cout << "\n[SHUTDOWN] → Shutting down Management Service..." << std::endl;
        app.stop();
        if (server_thread.joinable()) {
            server_thread.join();
        }
        std::cout << "[SHUTDOWN] ✓ Management Service stopped" << std::endl;
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "\n[FATAL] Unhandled exception in main: " << e.what() << std::endl;
        return 1;
    } catch (...) {
        std::cerr << "\n[FATAL] Unknown exception in main" << std::endl;
        return 1;
    }
} 