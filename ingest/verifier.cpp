#include <bsoncxx/json.hpp>
#include <bsoncxx/builder/basic/document.hpp>
#include <bsoncxx/builder/basic/kvp.hpp>
#include <mongocxx/client.hpp>
#include <mongocxx/instance.hpp>
#include <mongocxx/uri.hpp>
#include <iostream>
#include <cstdlib>
#include "../management/config_loader.h"

#ifdef _WIN32
#include <stdlib.h>
#else
#include <unistd.h>
#endif

using bsoncxx::builder::basic::make_document;
using bsoncxx::builder::basic::kvp;

// Verify that a camera with the given ID is linked to an active subscription
// bool verifyCameraAndSubscription(const std::string& camera_id) {
//     try {
//         mongocxx::instance instance{};
//         mongocxx::client client{mongocxx::uri{"mongodb://localhost:27017"}};
//         auto db = client["video_management"];
//         auto subs = db["subscriptions"];

//         auto sub_filter = make_document(kvp("data.data.cameras", camera_id));
//         auto sub_doc = subs.find_one(sub_filter.view());

//         if (!sub_doc) {
//             std::cout << "❌ No subscription found for camera ID: " << camera_id << std::endl;
//             return false;
//         }

//         std::cout << "✅ Subscription verified for camera ID: " << camera_id << std::endl;
//         return true;
//     } catch (const std::exception& e) {
//         std::cerr << "MongoDB error: " << e.what() << std::endl;    
//         return false;
//     }
// }

bool verifyCameraAndSubscription(const std::string& camera_id) {
    std::cout << "\n[VERIFIER] === Camera Verification Starting ===" << std::endl;
    std::cout << "[VERIFIER] Camera ID: " << camera_id << std::endl;
    
    try {
        // Load MongoDB configuration from environment variables or config
        std::cout << "[VERIFIER] Loading configuration..." << std::endl;
        ConfigLoader config;
        #ifdef _WIN32
        _putenv("ENV_FILE=config/ingest.env");
        #else
        setenv("ENV_FILE", "config/ingest.env", 1);
        #endif
        config.loadConfig("config/ingest.env");
        
        // Get MongoDB URI and database from config (prioritizes environment variables)
        // Use getMongoDBUriWithPassword() like management service does
        // This expands environment variables and replaces password placeholders
        std::string mongodb_uri = config.getMongoDBUriWithPassword();
        std::string mongodb_db = config.getMongoDBDatabase();
        
        std::cout << "[VERIFIER] MongoDB URI configured: " << (mongodb_uri.empty() ? "No" : "Yes") << std::endl;
        std::cout << "[VERIFIER] MongoDB Database: " << (mongodb_db.empty() ? "(default)" : mongodb_db) << std::endl;
        
        // Fallback to default if not configured
        if (mongodb_uri.empty()) {
            mongodb_uri = "mongodb://localhost:27017";
            std::cout << "[VERIFIER] Using default MongoDB URI: " << mongodb_uri << std::endl;
        }
        if (mongodb_db.empty()) {
            mongodb_db = "video_management";
            std::cout << "[VERIFIER] Using default database: " << mongodb_db << std::endl;
        }
        
        std::cout << "[VERIFIER] Connecting to MongoDB: " 
                  << (mongodb_uri.find("@") != std::string::npos ? 
                      mongodb_uri.substr(0, mongodb_uri.find("@") + 1) + "***" : 
                      mongodb_uri) << std::endl;
        std::cout << "[VERIFIER] Database: " << mongodb_db << std::endl;
        
        std::cout << "[VERIFIER] Creating MongoDB client..." << std::endl;
        
        // Check if URI contains localhost (won't work in Cloud Run)
        if (mongodb_uri.find("localhost") != std::string::npos || 
            mongodb_uri.find("127.0.0.1") != std::string::npos) {
            std::cerr << "[VERIFIER] ⚠️  WARNING: MongoDB URI contains localhost!" << std::endl;
            std::cerr << "[VERIFIER] ⚠️  This will NOT work in Cloud Run!" << std::endl;
            std::cerr << "[VERIFIER] ⚠️  Please set MONGODB_URI environment variable with MongoDB Atlas connection string" << std::endl;
        }
        
        // Validate URI format
        if (mongodb_uri.find("mongodb://") != 0 && mongodb_uri.find("mongodb+srv://") != 0) {
            std::cerr << "[VERIFIER] ⚠️  WARNING: MongoDB URI doesn't start with mongodb:// or mongodb+srv://" << std::endl;
            std::cerr << "[VERIFIER] ⚠️  URI format: " << mongodb_uri.substr(0, 50) << "..." << std::endl;
        }
        
        mongocxx::client client{mongocxx::uri{mongodb_uri}};
        std::cout << "[VERIFIER] ✓ MongoDB client created" << std::endl;
        
        // Test MongoDB connection by accessing the database
        auto db = client[mongodb_db];
        std::cout << "[VERIFIER] ✓ Accessing database: " << mongodb_db << std::endl;
        
        // Try to list collections to verify connection works
        try {
            std::cout << "[VERIFIER] Attempting to list collections to verify connection..." << std::endl;
            auto collections = db.list_collection_names();
            std::cout << "[VERIFIER] ✓ MongoDB connection verified (can list collections)" << std::endl;
            std::cout << "[VERIFIER]   Found " << collections.size() << " collection(s) in database" << std::endl;
        } catch (const std::exception& e) {
            std::cerr << "[VERIFIER] ⚠️  Could not list collections: " << e.what() << std::endl;
            std::cerr << "[VERIFIER] ⚠️  This may indicate a connection or authentication issue" << std::endl;
        }
        
        auto cameras = db["cameras"];
        std::cout << "[VERIFIER] ✓ Accessing collection: cameras" << std::endl;

        // Query inside nested array using dot notation
        std::cout << "[VERIFIER] Querying for camera ID: " << camera_id << std::endl;
        auto filter = make_document(kvp("data.data.camera_id", camera_id));
        auto camera_doc = cameras.find_one(filter.view());

        if (!camera_doc) {
            std::cout << "[VERIFIER] ⚠️  No camera found for ID: " << camera_id << std::endl;
            std::cout << "[VERIFIER] ⚠️  This is not an error - camera may not be registered yet" << std::endl;
            return false;
        }

        auto root = camera_doc->view();
        if (!root["data"] || !root["data"]["data"]) {
            std::cout << "⚠️ Malformed document — missing nested 'data.data' array." << std::endl;
            return false;
        }

        auto cameras_array = root["data"]["data"].get_array().value;
        for (const auto& element : cameras_array) {
            auto cam = element.get_document().view();
            if (cam["camera_id"].get_string().value == camera_id) {
                if (!cam["subscription_status"]) {
                    std::cout << "⚠️ Camera record found but missing 'subscription_status' field." << std::endl;
                    return false;
                }

                std::string status(cam["subscription_status"].get_string().value);

                if (status == "active") {
                    std::cout << "✅ Camera " << camera_id << " has an active subscription." << std::endl;
                    return true;
                } else {
                    std::cout << "🚫 Camera " << camera_id << " subscription is not active (" << status << ")." << std::endl;
                    return false;
                }
            }
        }

        std::cout << "❌ Camera ID not found in nested data array." << std::endl;
        return false;

    } catch (const std::exception& e) {
        std::string error_msg = e.what();
        std::cerr << "[VERIFIER] ✗ MongoDB error during verification: " << error_msg << std::endl;
        
        // Check if running in Cloud Run
        bool is_cloud_run = (std::getenv("K_SERVICE") != nullptr) || (std::getenv("GOOGLE_CLOUD_PROJECT") != nullptr);
        
        // Provide specific guidance based on error type
        if (error_msg.find("No servers yet eligible") != std::string::npos ||
            error_msg.find("generic server error") != std::string::npos ||
            error_msg.find("connection timeout") != std::string::npos ||
            error_msg.find("serverSelectionTryOnce") != std::string::npos) {
            std::cerr << "[VERIFIER] ⚠️  DIAGNOSIS: Cannot reach MongoDB servers" << std::endl;
            std::cerr << "[VERIFIER] ⚠️  Possible causes:" << std::endl;
            std::cerr << "[VERIFIER]     1. MongoDB URI not set or incorrect in Cloud Run environment variables" << std::endl;
            if (is_cloud_run) {
                std::cerr << "[VERIFIER]     2. ⚠️  CRITICAL: MongoDB Atlas IP whitelist doesn't include Cloud Run IPs!" << std::endl;
                std::cerr << "[VERIFIER]        → Go to MongoDB Atlas → Network Access → Add IP Address" << std::endl;
                std::cerr << "[VERIFIER]        → Add '0.0.0.0/0' to allow all IPs (or specific Cloud Run IP ranges)" << std::endl;
                std::cerr << "[VERIFIER]        → This is the MOST COMMON cause of connection timeouts in Cloud Run!" << std::endl;
            } else {
                std::cerr << "[VERIFIER]     2. MongoDB Atlas IP whitelist doesn't include your IP address" << std::endl;
            }
            std::cerr << "[VERIFIER]     3. Network connectivity issues or firewall blocking" << std::endl;
            std::cerr << "[VERIFIER]     4. MongoDB URI pointing to localhost (won't work in Cloud Run)" << std::endl;
            std::cerr << "[VERIFIER] ⚠️  Check MONGODB_URI environment variable in Cloud Run" << std::endl;
        } else if (error_msg.find("authentication") != std::string::npos ||
                   error_msg.find("auth") != std::string::npos) {
            std::cerr << "[VERIFIER] ⚠️  DIAGNOSIS: Authentication failed" << std::endl;
            std::cerr << "[VERIFIER] ⚠️  Check MongoDB username/password in connection string" << std::endl;
        } else if (error_msg.find("timeout") != std::string::npos && 
                   error_msg.find("connection timeout") == std::string::npos) {
            std::cerr << "[VERIFIER] ⚠️  DIAGNOSIS: Connection timeout" << std::endl;
            if (is_cloud_run) {
                std::cerr << "[VERIFIER] ⚠️  Most likely cause: MongoDB Atlas IP whitelist doesn't include Cloud Run IPs" << std::endl;
                std::cerr << "[VERIFIER] ⚠️  Solution: Add '0.0.0.0/0' to MongoDB Atlas Network Access whitelist" << std::endl;
            } else {
                std::cerr << "[VERIFIER] ⚠️  MongoDB server may be unreachable or firewall blocking" << std::endl;
            }
        }
        
        std::cerr << "[VERIFIER] ⚠️  Verification failed, but this is non-blocking - service will continue" << std::endl;
        return false;
    }
    
    std::cout << "[VERIFIER] === Camera Verification Complete ===" << std::endl;
    std::cout << std::endl;
}



