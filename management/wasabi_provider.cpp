#include "wasabi_provider.h"
#include <iostream>
#include <fstream>
#include <filesystem>
#include <sstream>
#include <algorithm>
#include <aws/core/utils/logging/LogMacros.h>
#include <aws/core/utils/logging/DefaultLogSystem.h>
#include <aws/core/utils/logging/ConsoleLogSystem.h>

namespace fs = std::filesystem;

namespace RecordingConfig {

// AWS SDK logging configuration
static const char* ALLOCATION_TAG = "WasabiProvider";

WasabiProvider::WasabiProvider(const std::string& bucket_name, 
                               const std::string& region,
                               const std::string& access_key,
                               const std::string& secret_key,
                               const std::string& endpoint)
    : bucket_name_(bucket_name), region_(region), 
      access_key_(access_key), secret_key_(secret_key), endpoint_(endpoint),
      aws_initialized_(false) {
    
    configured_ = !bucket_name_.empty() && !region_.empty() && 
                  !access_key_.empty() && !secret_key_.empty();
    
    // Set default endpoint if not provided
    if (endpoint_.empty()) {
        endpoint_ = "https://s3." + region_ + ".wasabisys.com";
    }
    
    // Initialize AWS SDK if configured
    if (configured_) {
        if (!initializeAwsSdk()) {
            std::cerr << "Failed to initialize AWS SDK for Wasabi" << std::endl;
            configured_ = false;
        }
    }
}

WasabiProvider::~WasabiProvider() {
    // Clean up AWS SDK resources
    if (aws_initialized_) {
        Aws::ShutdownAPI(aws_options_);
    }
}

bool WasabiProvider::initializeAwsSdk() {
    try {
        // Configure AWS SDK options
        aws_options_.loggingOptions.logLevel = Aws::Utils::Logging::LogLevel::Info;
        aws_options_.loggingOptions.logger_create_fn = []() {
            return Aws::MakeShared<Aws::Utils::Logging::ConsoleLogSystem>(
                ALLOCATION_TAG, Aws::Utils::Logging::LogLevel::Info);
        };
        
        // Initialize AWS SDK
        Aws::InitAPI(aws_options_);
        aws_initialized_ = true;
        
        // Create S3 client
        Aws::Client::ClientConfiguration config;
        config.region = region_;
        config.endpointOverride = endpoint_;  // Wasabi custom endpoint
        config.scheme = Aws::Http::Scheme::HTTPS;
        config.verifySSL = true;
        config.requestTimeoutMs = 30000;
        config.connectTimeoutMs = 10000;
        config.maxConnections = 25;

        // Provide explicit credentials
        Aws::Auth::AWSCredentials credentials(access_key_, secret_key_);

        // Construct the S3 client
        s3_client_ = std::make_unique<Aws::S3::S3Client>(
        credentials,
        config,
        Aws::Client::AWSAuthV4Signer::PayloadSigningPolicy::Never,
        false // use virtual-hosted addressing? false = path-style
        );
        
        std::cout << "Wasabi: AWS SDK initialized successfully" << std::endl;
        std::cout << "Wasabi: Endpoint: " << endpoint_ << std::endl;
        std::cout << "Wasabi: Bucket: " << bucket_name_ << std::endl;
        std::cout << "Wasabi: Region: " << region_ << std::endl;
        
        return true;
    } catch (const std::exception& e) {
        std::cerr << "Wasabi: Failed to initialize AWS SDK: " << e.what() << std::endl;
        return false;
    }
}

bool WasabiProvider::uploadVideoClip(const std::string& local_file_path, 
                                    const std::string& camera_id,
                                    const std::string& clip_name,
                                    std::string& remote_url) {
    if (!configured_ || !isAvailable()) {
        std::cerr << "Wasabi: Not properly configured or unavailable" << std::endl;
        return false;
    }
    
    if (!validateFile(local_file_path)) {
        std::cerr << "Wasabi: Invalid file: " << local_file_path << std::endl;
        return false;
    }
    
    try {
        // Create object key for S3
        std::string object_key = camera_id + "/" + clip_name;
        
        // Open file for upload
        std::ifstream file(local_file_path, std::ios::binary);
        if (!file.is_open()) {
            std::cerr << "Wasabi: Failed to open file: " << local_file_path << std::endl;
            return false;
        }
        
        // Create S3 put object request
        Aws::S3::Model::PutObjectRequest request;
        request.SetBucket(bucket_name_);
        request.SetKey(object_key);
        
        // Set file content
        std::stringstream buffer;
        buffer << file.rdbuf();
        request.SetBody(std::make_shared<Aws::StringStream>(buffer.str()));
        
        // Set content type based on file extension
        std::string extension = fs::path(local_file_path).extension().string();
        if (extension == ".avi") {
            request.SetContentType("video/x-msvideo");
        } else if (extension == ".mp4") {
            request.SetContentType("video/mp4");
        } else if (extension == ".mjpg") {
            request.SetContentType("video/x-motion-jpeg");
        } else {
            request.SetContentType("application/octet-stream");
        }
        
        // Set metadata
        Aws::Map<Aws::String, Aws::String> metadata;
        metadata["camera-id"] = camera_id;
        metadata["upload-timestamp"] = std::to_string(
            std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count());
        request.SetMetadata(metadata);
        
        // Execute upload
        std::cout << "Wasabi: Uploading " << local_file_path << " to bucket " << bucket_name_ << std::endl;
        std::cout << "Wasabi: Object key: " << object_key << std::endl;
        
        auto outcome = s3_client_->PutObject(request);
        
        if (outcome.IsSuccess()) {
            remote_url = generateRemoteUrl(camera_id, clip_name);
            std::cout << "Wasabi: Upload successful! URL: " << remote_url << std::endl;
            return true;
        } else {
            std::cerr << "Wasabi: Upload failed: " << outcome.GetError().GetMessage() << std::endl;
            return false;
        }
        
    } catch (const std::exception& e) {
        std::cerr << "Wasabi: Upload exception: " << e.what() << std::endl;
        return false;
    }
}

bool WasabiProvider::deleteVideoClip(const std::string& remote_url) {
    if (!configured_) {
        std::cerr << "Wasabi: Not configured" << std::endl;
        return false;
    }
    
    try {
        std::string object_key = extractObjectKey(remote_url);
        if (object_key.empty()) {
            std::cerr << "Wasabi: Invalid remote URL: " << remote_url << std::endl;
            return false;
        }
        
        // Create S3 delete object request
        Aws::S3::Model::DeleteObjectRequest request;
        request.SetBucket(bucket_name_);
        request.SetKey(object_key);
        
        std::cout << "Wasabi: Deleting object: " << object_key << std::endl;
        
        auto outcome = s3_client_->DeleteObject(request);
        
        if (outcome.IsSuccess()) {
            std::cout << "Wasabi: Delete successful!" << std::endl;
            return true;
        } else {
            std::cerr << "Wasabi: Delete failed: " << outcome.GetError().GetMessage() << std::endl;
            return false;
        }
        
    } catch (const std::exception& e) {
        std::cerr << "Wasabi: Delete exception: " << e.what() << std::endl;
        return false;
    }
}

bool WasabiProvider::isAvailable() const {
    if (!configured_ || !aws_initialized_) {
        return false;
    }
    
    return testConnection();
}

bool WasabiProvider::testConnection() const {
    if (!configured_ || !s3_client_) {
        return false;
    }
    
    try {
        // Test bucket access with HeadBucket operation
        Aws::S3::Model::HeadBucketRequest request;
        request.SetBucket(bucket_name_);
        
        auto outcome = s3_client_->HeadBucket(request);
        
        if (outcome.IsSuccess()) {
            std::cout << "Wasabi: Connection test successful" << std::endl;
            return true;
        } else {
            std::cerr << "Wasabi: Connection test failed: " << outcome.GetError().GetMessage() << std::endl;
            return false;
        }
        
    } catch (const std::exception& e) {
        std::cerr << "Wasabi: Connection test exception: " << e.what() << std::endl;
        return false;
    }
}

std::string WasabiProvider::extractObjectKey(const std::string& remote_url) const {
    // Extract object key from Wasabi URL
    // Format: https://s3.region.wasabisys.com/bucket/camera-id/clip-name
    size_t bucket_pos = remote_url.find(bucket_name_);
    if (bucket_pos == std::string::npos) {
        return "";
    }
    
    size_t key_start = bucket_pos + bucket_name_.length() + 1; // +1 for '/'
    if (key_start >= remote_url.length()) {
        return "";
    }
    
    return remote_url.substr(key_start);
}

std::string WasabiProvider::generateRemoteUrl(const std::string& camera_id, 
                                             const std::string& clip_name) const {
    return endpoint_ + "/" + bucket_name_ + "/" + camera_id + "/" + clip_name;
}

bool WasabiProvider::validateFile(const std::string& file_path) const {
    if (file_path.empty()) {
        return false;
    }
    
    fs::path path(file_path);
    
    // Check if file exists
    if (!fs::exists(path)) {
        std::cerr << "Wasabi: File does not exist: " << file_path << std::endl;
        return false;
    }
    
    // Check if it's a regular file
    if (!fs::is_regular_file(path)) {
        std::cerr << "Wasabi: Not a regular file: " << file_path << std::endl;
        return false;
    }
    
    // Check if file is readable
    std::ifstream file(file_path);
    if (!file.good()) {
        std::cerr << "Wasabi: File not readable: " << file_path << std::endl;
        return false;
    }
    
    // Check file size (should be > 0)
    auto file_size = fs::file_size(path);
    if (file_size == 0) {
        std::cerr << "Wasabi: File is empty: " << file_path << std::endl;
        return false;
    }
    
    std::cout << "Wasabi: File validated: " << file_path << " (size: " << file_size << " bytes)" << std::endl;
    return true;
}

} // namespace RecordingConfig 