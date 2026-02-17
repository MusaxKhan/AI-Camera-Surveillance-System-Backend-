#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <atomic>
#include <csignal>
#include <chrono>
#include <sstream>
#include <map>

// --- CROSS-PLATFORM NETWORKING HEADERS ---
#ifdef _WIN32
    #include <winsock2.h>
    #include <ws2tcpip.h>
    #pragma comment(lib, "ws2_32.lib")
#else
    #include <sys/socket.h>
    #include <netinet/in.h>
    #include <arpa/inet.h>
    #include <unistd.h>
#endif
// -----------------------------------------

#include "worker.h"
#define GRPC_DISABLE_EXPERIMENTAL_API 1
#include "recording_config.h"
#include "frame_stream_service.h"
#include "config_loader.h"
#include <grpcpp/grpcpp.h>
#include <grpcpp/server.h>
#include <grpcpp/server_builder.h>
#include <grpcpp/server_context.h>
#include <curl/curl.h>

// Using MongoDB C driver (libmongoc)
#include <mongoc/mongoc.h>
#include <bson/bson.h>

using grpc::Server;
using grpc::ServerBuilder;

// Helper for libcurl to write response into string
static size_t WriteCallback(void* contents, size_t size, size_t nmemb, std::string* output) {
    size_t totalSize = size * nmemb;
    output->append((char*)contents, totalSize);
    return totalSize;
}

// Continuously monitors the meta-data and updates into the database
void startDatabaseMonitorThread() {
    std::thread([]() {
        // Initialize MongoDB C driver
        mongoc_init();
        
        // Load configuration: .env file -> GCP Secret Manager (if in GCP) -> Environment Variables
        ConfigLoader config;
        // Set component-specific .env file
        #ifdef _WIN32
        _putenv("ENV_FILE=config/management.env");
        #else
        setenv("ENV_FILE", "config/management.env", 1);
        #endif
        config.loadConfig("config/management.env");
        
        // Get MongoDB connection details
        std::string mongodb_uri = config.getMongoDBUri();
        std::string db_name = config.getMongoDBDatabase();
        
        if (mongodb_uri.empty()) {
            mongodb_uri = "mongodb://localhost:27017";
            std::cout << "[MONITOR] Using default localhost connection" << std::endl;
        } else {
            std::string::size_type at_pos = mongodb_uri.find("@");
            if (at_pos != std::string::npos) {
                std::cout << "[MONITOR] Using MongoDB URI: mongodb://***@" << mongodb_uri.substr(at_pos + 1) << std::endl;
            } else {
                std::cout << "[MONITOR] Using MongoDB URI: " << mongodb_uri << std::endl;
            }
        }
        
        if (db_name.empty()) {
            db_name = "video_management";
        }
        
        std::cout << "[MONITOR] Connecting to MongoDB database: " << db_name << std::endl;
        
        // Connect using MongoDB C driver
        mongoc_client_t* client = mongoc_client_new(mongodb_uri.c_str());
        if (!client) {
            std::cerr << "[MONITOR] ERROR: Failed to create MongoDB client" << std::endl;
            mongoc_cleanup();
            return;
        }
        
        mongoc_database_t* db = mongoc_client_get_database(client, db_name.c_str());
        mongoc_collection_t* cameras = mongoc_database_get_collection(db, "cameras");
        mongoc_collection_t* subs = mongoc_database_get_collection(db, "subscriptions");
        
        std::cout << "[MONITOR] MongoDB connection established" << std::endl;
        bool mongodb_available = true;

        CURL* curl = curl_easy_init();
        if (!curl) {
            std::cerr << "Failed to initialize CURL for monitoring thread\n";
            return;
        }

        std::string lastCameraData, lastSubData;

        // Use a loop condition that can be externally controlled if needed
        while (true) {
            std::string cameraResponse, subResponse;

            // Fetch camera data
            curl_easy_reset(curl); // Reset between calls to clear data from previous loops
            curl_easy_setopt(curl, CURLOPT_URL, "http://localhost:3030/api/camera");
            curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteCallback);
            curl_easy_setopt(curl, CURLOPT_WRITEDATA, &cameraResponse);
            curl_easy_perform(curl);

            // Fetch subscription data
            curl_easy_reset(curl);
            curl_easy_setopt(curl, CURLOPT_URL, "http://localhost:3030/api/subscription");
            curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteCallback);
            curl_easy_setopt(curl, CURLOPT_WRITEDATA, &subResponse);
            curl_easy_perform(curl);

            bool cameraChanged = (!cameraResponse.empty() && cameraResponse != lastCameraData);
            bool subChanged = (!subResponse.empty() && subResponse != lastSubData);

            if (cameraChanged || subChanged) {
                std::cout << "[UPDATE DETECTED] Settings changed. Updating MongoDB..." << std::endl;
                
                if (mongodb_available) {
                    bson_error_t error;
                    bson_t* filter = bson_new(); // Empty filter = all documents

                    if (cameraChanged) {
                        mongoc_collection_delete_many(cameras, filter, NULL, NULL, &error);
                        std::string json_str = "{\"data\": " + cameraResponse + "}";
                        bson_t* doc = bson_new_from_json((const uint8_t*)json_str.c_str(), -1, &error);
                        if (doc) {
                            mongoc_collection_insert_one(cameras, doc, NULL, NULL, &error);
                            bson_destroy(doc);
                        }
                    }

                    if (subChanged) {
                        mongoc_collection_delete_many(subs, filter, NULL, NULL, &error);
                        std::string json_str = "{\"data\": " + subResponse + "}";
                        bson_t* doc = bson_new_from_json((const uint8_t*)json_str.c_str(), -1, &error);
                        if (doc) {
                            mongoc_collection_insert_one(subs, doc, NULL, NULL, &error);
                            bson_destroy(doc);
                        }
                    }
                    bson_destroy(filter);
                }

                lastCameraData = cameraResponse;
                lastSubData = subResponse;
            }

            std::this_thread::sleep_for(std::chrono::seconds(60));
        }

        // Cleanup (Note: in the while(true) loop this is unreachable, 
        // but kept for correct structural practice)
        mongoc_collection_destroy(subs);
        mongoc_collection_destroy(cameras);
        mongoc_database_destroy(db);
        mongoc_client_destroy(client);
        curl_easy_cleanup(curl);
        mongoc_cleanup();
    }).detach();
}