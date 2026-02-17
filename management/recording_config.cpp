#include "recording_config.h"
#ifdef AWS_SDK_AVAILABLE
#include "wasabi_provider.h"
#endif
#ifdef OPENCV_AVAILABLE
#include "frame_recorder.h"
#endif
#ifdef GOOGLE_CLOUD_CPP_AVAILABLE
#include <google/cloud/storage/client.h>
#include <fstream>
#include <iostream>
#ifdef _WIN32
#include <stdlib.h>  // for _putenv_s
#include <windows.h>  // for GetTempPathA
#else
#include <cstdlib>    // for setenv
#include <sys/stat.h>  // for chmod
#include <unistd.h>
#endif
namespace gcs = google::cloud::storage;
#endif
#include <iostream>
#include <fstream>
#include <filesystem>
#include <chrono>
#include <thread>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <random>

namespace fs = std::filesystem;

namespace RecordingConfig {

// AWS S3 Provider Implementation
AWSS3Provider::AWSS3Provider(const std::string& bucket_name, 
                             const std::string& region,
                             const std::string& access_key,
                             const std::string& secret_key)
    : bucket_name_(bucket_name), region_(region), 
      access_key_(access_key), secret_key_(secret_key) {
    configured_ = !bucket_name_.empty() && !region_.empty();
}

bool AWSS3Provider::uploadVideoClip(const std::string& local_file_path, 
                                   const std::string& camera_id,
                                   const std::string& clip_name,
                                   std::string& remote_url) {
    if (!configured_ || !isAvailable()) {
        std::cerr << "AWS S3 not properly configured" << std::endl;
        return false;
    }
    
    // TODO: Implement actual AWS S3 upload using AWS SDK
    // For now, simulate successful upload
    std::cout << "AWS S3: Uploading " << local_file_path << " to bucket " << bucket_name_ << std::endl;
    
    remote_url = "https://" + bucket_name_ + ".s3." + region_ + ".amazonaws.com/" + 
                 camera_id + "/" + clip_name;
    
    return true;
}

bool AWSS3Provider::deleteVideoClip(const std::string& remote_url) {
    if (!configured_) {
        return false;
    }
    
    // TODO: Implement actual AWS S3 deletion
    std::cout << "AWS S3: Deleting " << remote_url << std::endl;
    return true;
}

bool AWSS3Provider::isAvailable() const {
    // TODO: Implement actual AWS S3 connectivity check
    return configured_;
}

// Azure Blob Provider Implementation
AzureBlobProvider::AzureBlobProvider(const std::string& container_name,
                                     const std::string& connection_string)
    : container_name_(container_name), connection_string_(connection_string) {
    configured_ = !container_name_.empty() && !connection_string_.empty();
}

bool AzureBlobProvider::uploadVideoClip(const std::string& local_file_path, 
                                       const std::string& camera_id,
                                       const std::string& clip_name,
                                       std::string& remote_url) {
    if (!configured_ || !isAvailable()) {
        std::cerr << "Azure Blob Storage not properly configured" << std::endl;
        return false;
    }
    
    // TODO: Implement actual Azure Blob upload using Azure SDK
    std::cout << "Azure Blob: Uploading " << local_file_path << " to container " << container_name_ << std::endl;
    
    remote_url = "https://" + container_name_ + ".blob.core.windows.net/" + 
                 camera_id + "/" + clip_name;
    
    return true;
}

bool AzureBlobProvider::deleteVideoClip(const std::string& remote_url) {
    if (!configured_) {
        return false;
    }
    
    // TODO: Implement actual Azure Blob deletion
    std::cout << "Azure Blob: Deleting " << remote_url << std::endl;
    return true;
}

bool AzureBlobProvider::isAvailable() const {
    // TODO: Implement actual Azure Blob connectivity check
    return configured_;
}

// Google Cloud Provider Implementation
#ifdef GOOGLE_CLOUD_CPP_AVAILABLE
// Include GCS headers outside namespace to avoid namespace pollution
#endif

GoogleCloudProvider::GoogleCloudProvider(const std::string& bucket_name,
                                         const std::string& project_id,
                                         const std::string& credentials_file)
    : bucket_name_(bucket_name), project_id_(project_id), credentials_file_(credentials_file),
      configured_(false), gcs_client_(nullptr) {
    configured_ = !bucket_name_.empty() && !project_id_.empty();
    if (configured_) {
        initializeGCSClient();
    }
}

GoogleCloudProvider::~GoogleCloudProvider() {
#ifdef GOOGLE_CLOUD_CPP_AVAILABLE
    if (gcs_client_) {
        delete static_cast<gcs::Client*>(gcs_client_);
        gcs_client_ = nullptr;
    }
#endif
}

bool GoogleCloudProvider::initializeGCSClient() {
#ifdef GOOGLE_CLOUD_CPP_AVAILABLE
    try {
        google::cloud::Options options;
        
        // Set project ID
        options.set<gcs::ProjectIdOption>(project_id_);
        
        // Credentials handling:
        // - If credentials_file is provided: Use explicit service account key file
        // - If credentials_file contains JSON (starts with '{'): Write to temp file first
        // - If credentials_file is empty: Use Application Default Credentials (ADC)
        //   ADC automatically works in GCP environments (Cloud Run, GCE, GKE) via:
        //   1. Service account attached to the GCP resource (metadata server)
        //   2. GOOGLE_APPLICATION_CREDENTIALS environment variable (if set)
        //   3. gcloud CLI credentials (for local development)
        std::string actual_credentials_path = credentials_file_;
        
        if (!credentials_file_.empty()) {
            // Check if credentials_file is actually a JSON string (starts with '{')
            if (credentials_file_[0] == '{') {
                // It's a JSON string, write it to a temporary file
                std::cout << "GCS: Credentials provided as JSON string, writing to temporary file..." << std::endl;
                
                // Create temp file path
                std::string temp_dir = "/tmp";
            #ifdef _WIN32
                char temp_path[MAX_PATH];
                if (GetTempPathA(MAX_PATH, temp_path) != 0) {
                    temp_dir = std::string(temp_path);
                    // Remove trailing backslash if present
                    if (!temp_dir.empty() && temp_dir.back() == '\\') {
                        temp_dir.pop_back();
                    }
                }
            #else
                const char* env_tmp = std::getenv("TMPDIR");
                if (env_tmp) {
                    temp_dir = std::string(env_tmp);
                }
            #endif
                
                // Generate unique temp file name
                std::string separator = "/";
                #ifdef _WIN32
                separator = "\\";
                #endif
                std::string temp_file = temp_dir + separator + "gcs_credentials_" + 
                    std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::system_clock::now().time_since_epoch()).count()) + ".json";
                
                // Write JSON to temp file
                try {
                    std::ofstream cred_file(temp_file, std::ios::out | std::ios::trunc);
                    if (!cred_file.is_open()) {
                        std::cerr << "GCS: ERROR - Failed to create temporary credentials file: " << temp_file << std::endl;
                        return false;
                    }
                    cred_file << credentials_file_;
                    cred_file.close();
                    
                    // Set permissions (read-only for owner on Unix)
                    #ifndef _WIN32
                    chmod(temp_file.c_str(), 0600);
                    #endif
                    
                    actual_credentials_path = temp_file;
                    std::cout << "GCS: ✓ Credentials written to temporary file: " << temp_file << std::endl;
                } catch (const std::exception& e) {
                    std::cerr << "GCS: ERROR - Failed to write credentials to temp file: " << e.what() << std::endl;
                    return false;
                }
            } else {
                // It's a file path, check if file exists
                if (!fs::exists(credentials_file_)) {
                    std::cerr << "GCS: ERROR - Credentials file not found: " << credentials_file_ << std::endl;
                    return false;
                }
                std::cout << "GCS: Using credentials file: " << credentials_file_ << std::endl;
            }
            
            // Set GOOGLE_APPLICATION_CREDENTIALS environment variable
            #ifdef _WIN32
            _putenv_s("GOOGLE_APPLICATION_CREDENTIALS", actual_credentials_path.c_str());
            #else
            setenv("GOOGLE_APPLICATION_CREDENTIALS", actual_credentials_path.c_str(), 1);
            #endif
            std::cout << "GCS: Set GOOGLE_APPLICATION_CREDENTIALS=" << actual_credentials_path << std::endl;
        } else {
            // No credentials file provided - will use Application Default Credentials
            // This works automatically in GCP cloud environments (Cloud Run, GCE, GKE)
            // The SDK will automatically detect and use the service account attached to the resource
            std::cout << "GCS: Using Application Default Credentials (automatic in GCP cloud environments)" << std::endl;
        }
        
        // Create GCS client
        // The SDK will automatically use ADC if GOOGLE_APPLICATION_CREDENTIALS is not set
        std::cout << "GCS: Creating client for project: " << project_id_ << std::endl;
        auto client = std::make_unique<gcs::Client>(options);
        
        // Test connection by checking if bucket exists
        // Note: This might fail due to permissions, but we'll still try to use the client
        std::cout << "GCS: Testing bucket access: " << bucket_name_ << std::endl;
        std::cout << "GCS: Attempting to get bucket metadata..." << std::endl;
        auto bucket_metadata = client->GetBucketMetadata(bucket_name_);
        if (!bucket_metadata) {
            std::cerr << "GCS: ✗ Failed to access bucket " << bucket_name_ << std::endl;
            std::cerr << "GCS: ✗ Error: " << bucket_metadata.status().message() << std::endl;
            std::cerr << "GCS: ⚠️  This might be a permissions issue. Client will still be created, but uploads may fail." << std::endl;
            std::cerr << "GCS: ⚠️  Check:" << std::endl;
            std::cerr << "GCS:     1. Bucket name is correct: " << bucket_name_ << std::endl;
            std::cerr << "GCS:     2. Service account has Storage Object Admin or Storage Admin role" << std::endl;
            std::cerr << "GCS:     3. Bucket exists in project: " << project_id_ << std::endl;
            // Continue anyway - we'll fail on actual upload if permissions are wrong
        } else {
            std::cout << "GCS: ✓ Successfully connected to bucket: " << bucket_name_ << std::endl;
            std::cout << "GCS: ✓ Bucket location: " << bucket_metadata->location() << std::endl;
            std::cout << "GCS: ✓ Bucket storage class: " << bucket_metadata->storage_class() << std::endl;
            std::cout << "GCS: ✓ Google Cloud Storage connection verified!" << std::endl;
        }
        
        // Store client pointer (even if bucket check failed - we'll try upload anyway)
        gcs_client_ = client.release();
        std::cout << "GCS: Client initialized successfully" << std::endl;
        
        // Print connection summary
        std::cout << "\n[GCS] === Google Cloud Storage Connection Summary ===" << std::endl;
        std::cout << "[GCS] Project ID: " << project_id_ << std::endl;
        std::cout << "[GCS] Bucket: " << bucket_name_ << std::endl;
        std::cout << "[GCS] Credentials: " << (credentials_file_.empty() ? "Application Default Credentials (ADC)" : credentials_file_) << std::endl;
        if (bucket_metadata) {
            std::cout << "[GCS] Connection Status: ✓ Connected and verified" << std::endl;
            std::cout << "[GCS] Bucket Location: " << bucket_metadata->location() << std::endl;
            std::cout << "[GCS] Bucket Storage Class: " << bucket_metadata->storage_class() << std::endl;
        } else {
            std::cout << "[GCS] Connection Status: ⚠️  Client created but bucket access failed" << std::endl;
            std::cout << "[GCS] Uploads may fail - check permissions and bucket name" << std::endl;
        }
        std::cout << "[GCS] ===============================================\n" << std::endl;
        
        return true;
    } catch (const std::exception& e) {
        std::cerr << "GCS: ERROR - Failed to initialize client: " << e.what() << std::endl;
        std::cerr << "GCS: Check that:" << std::endl;
        std::cerr << "  1. GCS SDK is properly installed" << std::endl;
        std::cerr << "  2. Application Default Credentials are configured (gcloud auth application-default login)" << std::endl;
        std::cerr << "  3. Project ID and bucket name are correct" << std::endl;
        return false;
    }
#else
    std::cerr << "GCS: ERROR - Google Cloud Storage C++ SDK not available." << std::endl;
    #ifdef _WIN32
    std::cerr << "GCS: Install google-cloud-cpp package via vcpkg: vcpkg install google-cloud-cpp[storage]" << std::endl;
    #else
    std::cerr << "GCS: Install google-cloud-cpp package via your package manager (e.g., apk add google-cloud-cpp-storage on Alpine)" << std::endl;
    #endif
    return false;
#endif
}

bool GoogleCloudProvider::uploadVideoClip(const std::string& local_file_path, 
                                         const std::string& recording_id,
                                         const std::string& clip_name,
                                         std::string& remote_url) {
    std::cout << "[GCS UPLOAD] Starting upload..." << std::endl;
    std::cout << "[GCS UPLOAD] File: " << local_file_path << std::endl;
    std::cout << "[GCS UPLOAD] Recording ID: " << recording_id << std::endl;
    std::cout << "[GCS UPLOAD] Clip name: " << clip_name << std::endl;
    
    if (!configured_) {
        std::cerr << "[GCS UPLOAD] ERROR: Not configured (bucket or project missing)" << std::endl;
        return false;
    }
    
    // Don't check isAvailable() here - attempt upload anyway and let it fail with specific error
    std::cout << "[GCS UPLOAD] isAvailable()=" << (isAvailable() ? "true" : "false") << std::endl;
    std::cout << "[GCS UPLOAD] gcs_client_=" << (gcs_client_ ? "set" : "null") << std::endl;
    
#ifdef GOOGLE_CLOUD_CPP_AVAILABLE
    try {
        if (!gcs_client_) {
            std::cerr << "[GCS UPLOAD] ERROR: Client not initialized (gcs_client_ is null)" << std::endl;
            std::cerr << "[GCS UPLOAD] This usually means GCS client initialization failed during startup" << std::endl;
            std::cerr << "[GCS UPLOAD] Check service console for 'GCS: ERROR - Failed to initialize client' messages" << std::endl;
            return false;
        }
        
        auto* client = static_cast<gcs::Client*>(gcs_client_);
        
        // Create object name: recordingId/<recordingId>.<format>
        // Note: recording_id is already the full recording ID, clip_name is <recordingId>.<format>
        std::string object_name = recording_id + "/" + clip_name;
        
        // Check if file exists
        if (!fs::exists(local_file_path)) {
            std::cerr << "[GCS UPLOAD] ERROR: File does not exist: " << local_file_path << std::endl;
            return false;
        }
        
        // Read file into memory
        std::cout << "[GCS UPLOAD] Opening file: " << local_file_path << std::endl;
        
        // Determine content type based on file extension
        std::string content_type = "video/mp4";  // default
        fs::path file_path_obj(local_file_path);
        std::string extension = file_path_obj.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(), ::tolower);
        if (extension == ".mp4") {
            content_type = "video/mp4";
        } else if (extension == ".avi") {
            content_type = "video/x-msvideo";
        } else if (extension == ".mov") {
            content_type = "video/quicktime";
        } else if (extension == ".mkv") {
            content_type = "video/x-matroska";
        }
        
        std::ifstream file(local_file_path, std::ios::binary);
        if (!file.is_open()) {
            std::cerr << "[GCS UPLOAD] ERROR: Failed to open file: " << local_file_path << std::endl;
            return false;
        }
        
        // Get file size
        file.seekg(0, std::ios::end);
        size_t file_size = file.tellg();
        file.seekg(0, std::ios::beg);
        
        std::cout << "[GCS UPLOAD] File size: " << file_size << " bytes" << std::endl;
        std::cout << "[GCS UPLOAD] Content type: " << content_type << std::endl;
        
        // Verify file is not empty
        if (file_size == 0) {
            std::cerr << "[GCS UPLOAD] ERROR: File is empty (0 bytes)" << std::endl;
            file.close();
            return false;
        }
        
        // Read file content
        std::vector<char> buffer(file_size);
        file.read(buffer.data(), file_size);
        file.close();
        
        // Verify we read the entire file
        if (file.gcount() != static_cast<std::streamsize>(file_size)) {
            std::cerr << "[GCS UPLOAD] ERROR: Failed to read entire file. Expected: " << file_size 
                      << " bytes, Read: " << file.gcount() << " bytes" << std::endl;
            return false;
        }
        
        std::cout << "[GCS UPLOAD] Uploading to bucket: " << bucket_name_ << ", object: " << object_name << std::endl;
        
        // Upload to GCS
        auto writer = client->WriteObject(bucket_name_, object_name);
        writer.write(buffer.data(), file_size);
        writer.Close();
        
        auto metadata = writer.metadata();
        if (!metadata) {
            std::cerr << "[GCS UPLOAD] ERROR: Upload failed: " << metadata.status().message() << std::endl;
            std::cerr << "[GCS UPLOAD] Check:" << std::endl;
            std::cerr << "  1. Bucket name is correct: " << bucket_name_ << std::endl;
            std::cerr << "  2. Authentication is working (gcloud auth application-default login)" << std::endl;
            std::cerr << "  3. Service account has Storage Object Admin or Writer role" << std::endl;
            return false;
        }
        
        // Generate remote URL
        remote_url = "gs://" + bucket_name_ + "/" + object_name;
        
        std::cout << "[GCS UPLOAD] SUCCESS: Uploaded to " << remote_url 
                  << " (size: " << file_size << " bytes)" << std::endl;
        
        return true;
    } catch (const std::exception& e) {
        std::cerr << "[GCS UPLOAD] ERROR: Upload exception: " << e.what() << std::endl;
        std::cerr << "[GCS UPLOAD] Exception type: " << typeid(e).name() << std::endl;
        return false;
    }
#else
    // Fallback: return URL without actual upload
    std::cerr << "GCS: SDK not available, cannot upload. Install google-cloud-cpp package." << std::endl;
    remote_url = "gs://" + bucket_name_ + "/" + recording_id + "/" + clip_name;
    return false;
#endif
}

bool GoogleCloudProvider::deleteVideoClip(const std::string& remote_url) {
    if (!configured_) {
        return false;
    }
    
#ifdef GOOGLE_CLOUD_CPP_AVAILABLE
    try {
        if (!gcs_client_) {
            std::cerr << "GCS: Client not initialized" << std::endl;
            return false;
        }
        
        auto* client = static_cast<gcs::Client*>(gcs_client_);
        
        // Extract object name from URL (gs://bucket/object or https://storage.googleapis.com/bucket/object)
        std::string object_name = extractObjectName(remote_url);
        if (object_name.empty()) {
            std::cerr << "GCS: Invalid remote URL: " << remote_url << std::endl;
            return false;
        }
        
        std::cout << "GCS: Deleting object: " << object_name << " from bucket: " << bucket_name_ << std::endl;
        
        auto status = client->DeleteObject(bucket_name_, object_name);
        if (!status.ok()) {
            std::cerr << "GCS: Delete failed: " << status.message() << std::endl;
            return false;
        }
        
        std::cout << "GCS: Successfully deleted: " << remote_url << std::endl;
        return true;
    } catch (const std::exception& e) {
        std::cerr << "GCS: Delete exception: " << e.what() << std::endl;
        return false;
    }
#else
    std::cerr << "GCS: SDK not available, cannot delete. Install google-cloud-cpp package." << std::endl;
    return false;
#endif
}

std::string GoogleCloudProvider::extractObjectName(const std::string& remote_url) const {
    // Handle gs://bucket/object format
    if (remote_url.find("gs://") == 0) {
        size_t bucket_start = 5; // Skip "gs://"
        size_t object_start = remote_url.find('/', bucket_start);
        if (object_start != std::string::npos) {
            std::string bucket = remote_url.substr(bucket_start, object_start - bucket_start);
            if (bucket == bucket_name_) {
                return remote_url.substr(object_start + 1);
            }
        }
    }
    
    // Handle https://storage.googleapis.com/bucket/object format
    if (remote_url.find("https://storage.googleapis.com/") == 0) {
        size_t bucket_start = 33; // Skip "https://storage.googleapis.com/"
        size_t object_start = remote_url.find('/', bucket_start);
        if (object_start != std::string::npos) {
            std::string bucket = remote_url.substr(bucket_start, object_start - bucket_start);
            if (bucket == bucket_name_) {
                return remote_url.substr(object_start + 1);
            }
        }
    }
    
    return "";
}

bool GoogleCloudProvider::isAvailable() const {
    if (!configured_) {
        return false;
    }
    
#ifdef GOOGLE_CLOUD_CPP_AVAILABLE
    return gcs_client_ != nullptr;
#else
    return false;
#endif
}

// Wasabi Provider Implementation

// Local File Provider Implementation
LocalFileProvider::LocalFileProvider(const std::string& base_path)
    : base_path_(base_path) {
    if (!base_path_.empty()) {
        fs::create_directories(base_path_);
    }
}

// bool LocalFileProvider::uploadVideoClip(const std::string& local_file_path, 
//                                        const std::string& camera_id,
//                                        const std::string& clip_name,
//                                        std::string& remote_url) {
//     if (base_path_.empty()) {
//         std::cerr << "Local file provider not configured" << std::endl;
//         return false;
//     }
    
//     try {
//         fs::path camera_dir = fs::path(base_path_) / camera_id;
//         fs::create_directories(camera_dir);

//         // Use the actual file extension from the source file
//         fs::path source_path(local_file_path);
//         fs::path dest_path = camera_dir / (source_path.stem().string() + source_path.extension().string());
//         fs::copy_file(local_file_path, dest_path, fs::copy_options::overwrite_existing);
        
//         remote_url = dest_path.string();
//         std::cout << "Local File: Copied " << local_file_path << " to " << remote_url << std::endl;
        
//         return true;
//     } catch (const std::exception& e) {
//         std::cerr << "Local File: Error copying file: " << e.what() << std::endl;
//         return false;
//     }
// }

bool LocalFileProvider::uploadVideoClip(const std::string& local_file_path,
                                       const std::string& camera_id,
                                       const std::string& clip_name,
                                       std::string& remote_url) {
    if (base_path_.empty()) {
        std::cerr << "[ERROR] Local file provider not configured" << std::endl;
        return false;
    }

    // Resolve absolute paths
    fs::path src = fs::absolute(local_file_path);
    fs::path base = fs::path(base_path_);
    fs::path dest_dir = base / "uploaded" / camera_id;

    try {
        fs::create_directories(dest_dir);
    } catch (const std::exception& e) {
        std::cerr << "[ERROR] create_directories failed: " << e.what() << std::endl;
        return false;
    }

    fs::path dest = dest_dir / src.filename();

    // Debug prints
    try {
        std::cout << "[DEBUG] Current working dir: " << fs::current_path() << std::endl;
    } catch (...) {}
    std::cout << "[DEBUG] Source (absolute): " << src.string() << std::endl;
    std::cout << "[DEBUG] Destination (absolute): " << dest.string() << std::endl;

    // Existence checks
    if (!fs::exists(src)) {
        std::cerr << "[ERROR] Source file does not exist: " << src.string() << std::endl;
        return false;
    }

    // If destination exists, check if it's the same file (only call equivalent if dest exists)
    try {
        if (fs::exists(dest) && fs::equivalent(src, dest)) {
            std::cout << "[DEBUG] Source and destination are the same file -> nothing to do" << std::endl;
            remote_url = dest.string();
            return true;
        }
    } catch (const fs::filesystem_error& e) {
        std::cerr << "[WARN] fs::equivalent threw: " << e.what() << std::endl;
        // continue — we'll attempt to copy anyway
    }

    // More useful file info for debugging
    try {
        auto sz = fs::file_size(src);
        auto lm = fs::last_write_time(src);
        // convert file_time_type to system_clock time_t
        auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
            lm - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
        std::time_t cftime = std::chrono::system_clock::to_time_t(sctp);
        std::cout << "[DEBUG] Source size: " << sz << " bytes, last_write: "
                  << std::put_time(std::localtime(&cftime), "%F %T") << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "[WARN] could not get file size/time: " << e.what() << std::endl;
    }

    // Try std::filesystem copy first
    try {
        fs::copy_file(src, dest, fs::copy_options::overwrite_existing);
        remote_url = dest.string();
        std::cout << "[DEBUG] fs::copy_file succeeded -> " << remote_url << std::endl;
        return true;
    } catch (const fs::filesystem_error& e) {
        std::cerr << "[ERROR] fs::copy_file failed: " << e.what() << std::endl;
        std::cerr << "[ERROR] code.value(): " << e.code().value()
                  << ", category: " << e.code().category().name() << std::endl;
        // fall through to manual copy attempt
    } catch (const std::exception& e) {
        std::cerr << "[ERROR] fs::copy_file unexpected exception: " << e.what() << std::endl;
    }

    // Fallback: manual stream copy (gives us clearer open/read/write errors)
    std::cout << "[DEBUG] Attempting manual stream copy fallback..." << std::endl;
    try {
        std::ifstream in(src, std::ios::binary);
        if (!in.is_open()) {
            std::cerr << "[ERROR] fallback: cannot open source for reading (may be locked)" << std::endl;
            return false;
        }

        std::ofstream out(dest, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            std::cerr << "[ERROR] fallback: cannot open destination for writing (may be locked or permissions issue)" << std::endl;
            return false;
        }

        constexpr std::size_t BUFSIZE = 1 << 20;
        std::vector<char> buffer(BUFSIZE);
        while (in) {
            in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
            std::streamsize got = in.gcount();
            if (got > 0) out.write(buffer.data(), got);
        }
        out.close();
        in.close();

        remote_url = dest.string();
        std::cout << "[DEBUG] manual copy succeeded -> " << remote_url << std::endl;
        return true;
    } catch (const std::exception& e) {
        std::cerr << "[ERROR] manual copy failed: " << e.what() << std::endl;
        return false;
    }
}


bool LocalFileProvider::deleteVideoClip(const std::string& remote_url) {
    try {
        if (fs::exists(remote_url)) {
            fs::remove(remote_url);
            std::cout << "Local File: Deleted " << remote_url << std::endl;
            return true;
        }
        return false;
    } catch (const std::exception& e) {
        std::cerr << "Local File: Error deleting file: " << e.what() << std::endl;
        return false;
    }
}

bool LocalFileProvider::isAvailable() const {
    return !base_path_.empty() && fs::exists(base_path_);
}

// Recording Manager Implementation
RecordingManager::RecordingManager() : pre_recording_buffer_seconds_(5) {
    // Create recordings directory
    fs::create_directories("recordings");
}

RecordingManager::~RecordingManager() {
    // Stop all active recordings
    for (const auto& recording : active_recordings_) {
        if (recording.second) {
            stopRecording(recording.first);
        }
    }
}

void RecordingManager::setRecordingSettings(const RecordingSettings& settings) {
    settings_ = settings;
}

void RecordingManager::setPreRecordingBufferSeconds(int seconds) {
    pre_recording_buffer_seconds_ = seconds;
    std::cout << "[CONFIG] Pre-recording buffer set to " << seconds << " seconds" << std::endl;
}

void RecordingManager::setStorageProvider(std::shared_ptr<IStorageProvider> provider) {
    // Log stack trace to see where this is being called from
    std::cout << "[STORAGE] setStorageProvider() called" << std::endl;
    #ifdef _WIN32
    // On Windows, we can't easily get stack trace, but we can log
    std::cout << "[STORAGE] Setting provider from: " << __FUNCTION__ << std::endl;
    #endif
    
    storage_provider_ = provider;
    if (provider) {
        std::cout << "[STORAGE] Storage provider set to: " << provider->getProviderName() << std::endl;
        std::cout << "[STORAGE] Provider available: " << (provider->isAvailable() ? "true" : "false") << std::endl;
    } else {
        std::cerr << "[STORAGE] WARNING: Storage provider set to null!" << std::endl;
    }
}

bool RecordingManager::startRecording(const std::string& camera_id, 
                                     const std::string& theft_notification_id,
                                     const std::string& stream_type) {
    // Normalize stream_type
    std::string normalized_type = stream_type;
    if (normalized_type.empty() || normalized_type == "both") {
        normalized_type = "both";
    } else if (normalized_type != "video_stream" && normalized_type != "ai_receiver") {
        std::cerr << "Invalid stream_type: " << stream_type << ". Using 'both' as default." << std::endl;
        normalized_type = "both";
    }
    
    // Check if already recording for this stream type
    auto it = active_stream_types_.find(camera_id);
    if (it != active_stream_types_.end()) {
        if (normalized_type == "both") {
            if (it->second.count("video_stream") > 0 || it->second.count("ai_receiver") > 0) {
                std::cout << "Camera " << camera_id << " is already recording" << std::endl;
                return false;
            }
        } else {
            if (it->second.count(normalized_type) > 0) {
                std::cout << "Camera " << camera_id << " is already recording for stream type: " << normalized_type << std::endl;
                return false;
            }
        }
    }
    
    // Legacy check for backward compatibility
    if (active_recordings_[camera_id] && normalized_type == "both") {
        std::cout << "Camera " << camera_id << " is already recording" << std::endl;
        return false;
    }
    
    // Generate recording ID (includes camera_id)
    std::string recording_id = generateRecordingId(camera_id);
    recording_ids_[camera_id] = recording_id;
    
    // Generate clip name using recording ID (format: <recordingId>.<format>)
    std::string clip_name = generateClipName(recording_id, settings_.output_format);
    std::string output_path = getOutputPath(recording_id, clip_name);
    
    std::cout << "Starting recording for camera " << camera_id << " for " 
              << settings_.recording_duration_seconds << " seconds" << std::endl;
    std::cout << "Recording ID: " << recording_id << std::endl;
    std::cout << "Output path: " << output_path << std::endl;
    
    // Create frame recorder (only if OpenCV is available)
#ifdef OPENCV_AVAILABLE
    std::cout << "[RECORDING] 🎥 Initializing OpenCV frame recorder..." << std::endl;
    std::cout << "[RECORDING]   Camera: " << camera_id << std::endl;
    std::cout << "[RECORDING]   Output path: " << output_path << std::endl;
    std::cout << "[RECORDING]   Frame rate: " << settings_.frame_rate << " fps" << std::endl;
    std::cout << "[RECORDING]   Format: " << settings_.output_format << std::endl;
    
    auto recorder = std::make_unique<FrameRecorder>();
    if (!recorder->initialize(output_path, 640, 480, settings_.frame_rate, settings_.output_format)) {
        std::cerr << "[RECORDING] ✗ Failed to initialize frame recorder for camera " << camera_id << std::endl;
        return false;
    }
    
    if (!recorder->startRecording()) {
        std::cerr << "[RECORDING] ✗ Failed to start frame recording for camera " << camera_id << std::endl;
        return false;
    }
    
    std::cout << "[RECORDING] ✓ Frame recorder started successfully" << std::endl;
    // Store the recorder
    frame_recorders_[camera_id] = std::move(recorder);
    std::cout << "[RECORDING] ✓ Frame recorder stored for camera " << camera_id << std::endl;
    
    // Write buffered frames (last 5 seconds) before starting new recording
    {
        std::lock_guard<std::mutex> buffer_lock(buffer_mutex_);
        auto buffer_it = frame_buffers_.find(camera_id);
        if (buffer_it != frame_buffers_.end() && !buffer_it->second.empty()) {
            std::cout << "Writing " << buffer_it->second.size() << " buffered frames (pre-recording) for camera " << camera_id << std::endl;
            
            // Write all buffered frames to the recorder
            for (const auto& buffered_frame : buffer_it->second) {
                VideoFrame frame;
                frame.data = buffered_frame.frame_data;
                frame.width = buffered_frame.width;
                frame.height = buffered_frame.height;
                frame.timestamp = buffered_frame.timestamp;
                frame.camera_id = camera_id;
                
                frame_recorders_[camera_id]->addFrame(frame);
            }
            
            // Clear the buffer after writing
            buffer_it->second.clear();
        }
    }
#else
    std::cerr << "[RECORDING] ⚠️  WARNING: Frame recording requires OpenCV, which is not available" << std::endl;
    std::cerr << "[RECORDING]   OPENCV_AVAILABLE preprocessor macro is NOT defined" << std::endl;
    std::cerr << "[RECORDING]   The stream service must be rebuilt with OpenCV support enabled" << std::endl;
    std::cerr << "[RECORDING]   Creating dummy file for GCS testing at: " << output_path << std::endl;
    
    // Ensure directory exists
    fs::path file_path(output_path);
    fs::create_directories(file_path.parent_path());
    
    // For GCS testing, we'll create a dummy file
    std::ofstream dummy_file(output_path, std::ios::binary);
    if (!dummy_file.is_open()) {
        std::cerr << "ERROR: Failed to create dummy file at: " << output_path << std::endl;
        return false;
    }
    
    // Write some dummy data
    std::string dummy_content = "Dummy recording file for GCS testing\n";
    dummy_content += "Recording ID: " + recording_id + "\n";
    dummy_content += "Camera ID: " + camera_id + "\n";
    dummy_content += "Created at: " + std::to_string(std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count()) + "\n";
    
    dummy_file << dummy_content;
    dummy_file.close();
    
    // Verify file was created
    if (fs::exists(output_path)) {
        std::cout << "✅ Dummy file created successfully: " << output_path << std::endl;
        std::cout << "   File size: " << fs::file_size(output_path) << " bytes" << std::endl;
    } else {
        std::cerr << "ERROR: Dummy file was not created at: " << output_path << std::endl;
        return false;
    }
#endif
    
    // Mark as recording - track stream types
    if (normalized_type == "both") {
        active_stream_types_[camera_id].insert("video_stream");
        active_stream_types_[camera_id].insert("ai_receiver");
    } else {
        active_stream_types_[camera_id].insert(normalized_type);
    }
    
    // Legacy: mark as recording for backward compatibility
    active_recordings_[camera_id] = true;
    recording_files_[camera_id] = output_path;
    recording_start_times_[camera_id] = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    
    std::cout << "Recording started for camera " << camera_id << " with stream type: " << normalized_type << std::endl;
    
    // Start timer to stop recording after duration
    std::thread([this, camera_id, recording_id, output_path, clip_name]() {
        std::this_thread::sleep_for(std::chrono::seconds(settings_.recording_duration_seconds));
        
        if (active_recordings_[camera_id]) {
            // Get the actual output path from the frame recorder before stopping (may have changed due to format)
            std::string actual_output_path = output_path;
#ifdef OPENCV_AVAILABLE
            auto it = frame_recorders_.find(camera_id);
            if (it != frame_recorders_.end()) {
                actual_output_path = it->second->getOutputPath();
            }
#endif
            
            stopRecording(camera_id);
            
            // Wait a moment for file system to sync and video encoder to fully finalize
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            
            // Verify file exists before attempting upload
            std::cout << "[DEBUG] Recording stopped. Checking file..." << std::endl;
            std::cout << "[DEBUG] Expected file path: " << actual_output_path << std::endl;
            if (!fs::exists(actual_output_path)) {
                std::cerr << "[DEBUG] ERROR: File does not exist at: " << actual_output_path << std::endl;
                std::cerr << "[DEBUG] Cannot upload - file missing" << std::endl;
                return;  // Exit thread if file doesn't exist
            }
            
            // Wait for file size to stabilize (ensure all writes are complete)
            size_t previous_size = 0;
            size_t current_size = fs::file_size(actual_output_path);
            int stability_checks = 0;
            while (stability_checks < 3) {
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
                previous_size = current_size;
                current_size = fs::file_size(actual_output_path);
                if (current_size == previous_size) {
                    stability_checks++;
                } else {
                    stability_checks = 0;  // Reset if size changed
                }
            }
            
            std::cout << "[DEBUG] File exists: " << actual_output_path << std::endl;
            std::cout << "[DEBUG] File size: " << current_size << " bytes" << std::endl;
            
            // Verify file is not empty
            if (current_size == 0) {
                std::cerr << "[DEBUG] ERROR: File is empty (0 bytes)" << std::endl;
                std::cerr << "[DEBUG] Cannot upload - file appears corrupted" << std::endl;
                return;
            }
            
            // Upload to storage - ALWAYS attempt upload if provider exists
            // Use recordingId for storage path: recordingId/<recordingId>.<format>
            std::cout << "[DEBUG] Checking storage provider..." << std::endl;
            std::cout << "[DEBUG] storage_provider_ is " << (storage_provider_ ? "set" : "null") << std::endl;
            
            if (!storage_provider_) {
                std::cerr << "[DEBUG] ERROR: storage_provider_ is null! Check APIController initialization." << std::endl;
                std::cout << "No storage provider available, keeping local file: " << actual_output_path << std::endl;
                return;  // Exit thread if no provider
            }
            
            std::cout << "[DEBUG] Storage provider name: " << storage_provider_->getProviderName() << std::endl;
            std::cout << "[DEBUG] Storage provider available: " << (storage_provider_->isAvailable() ? "true" : "false") << std::endl;
            
            // ALWAYS attempt upload regardless of isAvailable() - let upload function handle errors
            std::cout << "[DEBUG] Attempting upload..." << std::endl;
            std::string remote_url;
            if (storage_provider_->uploadVideoClip(actual_output_path, recording_id, clip_name, remote_url)) {
                std::cout << "✅ Successfully uploaded recording to " << remote_url << std::endl;
                std::cout << "Recording ID: " << recording_id << std::endl;
                
                // Clean up local file after successful upload
                try {
                    fs::remove(actual_output_path);
                    std::cout << "Cleaned up local recording file: " << actual_output_path << std::endl;
                } catch (const std::exception& e) {
                    std::cerr << "Error cleaning up local file: " << e.what() << std::endl;
                }
            } else {
                std::cerr << "❌ Failed to upload recording to storage" << std::endl;
                std::cerr << "[DEBUG] Upload failed for file: " << actual_output_path << std::endl;
                std::cerr << "[DEBUG] File will remain on disk at: " << actual_output_path << std::endl;
            }
        }
    }).detach();
    
    return true;
}

bool RecordingManager::stopRecording(const std::string& camera_id, const std::string& stream_type) {
    // Normalize stream_type
    std::string normalized_type = stream_type;
    if (normalized_type.empty() || normalized_type == "all") {
        normalized_type = "all";
    } else if (normalized_type != "video_stream" && normalized_type != "ai_receiver") {
        std::cerr << "Invalid stream_type: " << stream_type << ". Using 'all' as default." << std::endl;
        normalized_type = "all";
    }
    
    auto it = active_stream_types_.find(camera_id);
    if (it == active_stream_types_.end() || it->second.empty()) {
        // Legacy check
        if (!active_recordings_[camera_id]) {
            std::cout << "Camera " << camera_id << " is not recording" << std::endl;
            return false;
        }
    }
    
    std::cout << "Stopping recording for camera " << camera_id;
    if (normalized_type != "all") {
        std::cout << " (stream type: " << normalized_type << ")";
    }
    std::cout << std::endl;
    
    // Remove stream types
    if (normalized_type == "all") {
        // Stop all stream types
        active_stream_types_.erase(camera_id);
        
        // Stop the frame recorder
#ifdef OPENCV_AVAILABLE
        auto recorder_it = frame_recorders_.find(camera_id);
        if (recorder_it != frame_recorders_.end()) {
            recorder_it->second->stopRecording();
            frame_recorders_.erase(recorder_it);
        }
#endif
        
        // Legacy cleanup
        active_recordings_[camera_id] = false;
        recording_files_.erase(camera_id);
        recording_start_times_.erase(camera_id);
    } else {
        // Stop specific stream type
        if (it != active_stream_types_.end()) {
            it->second.erase(normalized_type);
            
            // If no stream types left, stop recording completely
            if (it->second.empty()) {
                active_stream_types_.erase(camera_id);
                
                // Stop the frame recorder
#ifdef OPENCV_AVAILABLE
                auto recorder_it = frame_recorders_.find(camera_id);
                if (recorder_it != frame_recorders_.end()) {
                    recorder_it->second->stopRecording();
                    frame_recorders_.erase(recorder_it);
                }
#endif
                
                // Legacy cleanup
                active_recordings_[camera_id] = false;
                recording_files_.erase(camera_id);
                recording_start_times_.erase(camera_id);
            }
        }
    }
    
    // Note: Keep recording_ids_ mapping for retrieval after recording stops
    return true;
}

bool RecordingManager::isRecording(const std::string& camera_id, const std::string& stream_type) const {
    // Normalize stream_type
    std::string normalized_type = stream_type;
    if (normalized_type.empty() || normalized_type == "any") {
        normalized_type = "any";
    }
    
    // Check stream types first
    auto it = active_stream_types_.find(camera_id);
    if (it != active_stream_types_.end() && !it->second.empty()) {
        if (normalized_type == "any") {
            return true;  // Any stream type is recording
        } else if (normalized_type == "video_stream") {
            return it->second.count("video_stream") > 0 || it->second.count("both") > 0;
        } else if (normalized_type == "ai_receiver") {
            return it->second.count("ai_receiver") > 0 || it->second.count("both") > 0;
        } else if (normalized_type == "both") {
            return (it->second.count("video_stream") > 0 || it->second.count("both") > 0) &&
                   (it->second.count("ai_receiver") > 0 || it->second.count("both") > 0);
        }
    }
    
    // Legacy check for backward compatibility
    if (normalized_type == "any") {
        return active_recordings_.find(camera_id) != active_recordings_.end() && 
               active_recordings_.at(camera_id);
    }
    
    return false;
}

std::string RecordingManager::getRecordingStatus(const std::string& camera_id) const {
    auto it = active_recordings_.find(camera_id);
    if (it == active_recordings_.end()) {
        return "not_recording";
    }
    
    if (it->second) {
        auto start_time_it = recording_start_times_.find(camera_id);
        if (start_time_it != recording_start_times_.end()) {
            int64_t elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count() - start_time_it->second;
            return "recording (" + std::to_string(elapsed) + "s elapsed)";
        }
        return "recording";
    }
    
    return "stopped";
}

std::vector<std::string> RecordingManager::getActiveRecordings() const {
    std::vector<std::string> active;
    for (const auto& recording : active_recordings_) {
        if (recording.second) {
            active.push_back(recording.first);
        }
    }
    return active;
}

bool RecordingManager::addFrameToRecording(const std::string& camera_id, 
                                          const std::vector<uint8_t>& frame_data,
                                          int width, int height, int64_t timestamp) {
    // Always add to buffer (even when not recording)
    addFrameToBuffer(camera_id, frame_data, width, height, timestamp);
    
#ifdef OPENCV_AVAILABLE
    auto it = frame_recorders_.find(camera_id);
    if (it == frame_recorders_.end()) {
        static std::map<std::string, int> missing_recorder_warnings;
        if (missing_recorder_warnings[camera_id]++ < 3) {
            std::cerr << "[RECORDING] ⚠️  Frame recorder not found for camera " << camera_id << std::endl;
            std::cerr << "[RECORDING]   Recording may not have been started properly" << std::endl;
        }
        return false;
    }
    
    VideoFrame frame;
    frame.data = frame_data;
    frame.width = width;
    frame.height = height;
    frame.timestamp = timestamp;
    frame.camera_id = camera_id;
    
    bool success = it->second->addFrame(frame);
    if (!success) {
        static std::map<std::string, int> add_frame_failures;
        if (add_frame_failures[camera_id]++ < 3) {
            std::cerr << "[RECORDING] ⚠️  Failed to add frame to recorder for camera " << camera_id << std::endl;
        }
    }
    return success;
#else
    // OpenCV not available - frame recording disabled
    static int opencv_warning_count = 0;
    if (opencv_warning_count++ < 3) {
        std::cerr << "[RECORDING] ⚠️  OpenCV not available - frame recording disabled" << std::endl;
        std::cerr << "[RECORDING]   OPENCV_AVAILABLE preprocessor macro is not defined" << std::endl;
    }
    return false;
#endif
}

void RecordingManager::addFrameToBuffer(const std::string& camera_id,
                                       const std::vector<uint8_t>& frame_data,
                                       int width, int height, int64_t timestamp) {
    std::lock_guard<std::mutex> lock(buffer_mutex_);
    
    auto now = std::chrono::system_clock::now();
    auto cutoff_time = now - std::chrono::seconds(pre_recording_buffer_seconds_);
    
    // Get or create buffer for this camera
    auto& buffer = frame_buffers_[camera_id];
    
    // Add new frame
    BufferedFrame buffered_frame;
    buffered_frame.frame_data = frame_data;
    buffered_frame.width = width;
    buffered_frame.height = height;
    buffered_frame.timestamp = timestamp;
    buffered_frame.buffer_time = now;
    buffer.push_back(buffered_frame);
    
    // Remove frames older than pre_recording_buffer_seconds_
    while (!buffer.empty() && buffer.front().buffer_time < cutoff_time) {
        buffer.pop_front();
    }
}

std::string RecordingManager::generateRecordingId(const std::string& camera_id) const {
    // Generate a unique recording ID including camera_id, timestamp and random component
    auto now = std::chrono::system_clock::now();
    auto time_t = std::chrono::system_clock::to_time_t(now);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        now.time_since_epoch()) % 1000;
    
    // Add random component for uniqueness
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> dis(1000, 9999);
    
    std::stringstream ss;
    ss << "rec_" << camera_id << "_"
       << std::put_time(std::gmtime(&time_t), "%Y%m%d_%H%M%S") 
       << "_" << std::setfill('0') << std::setw(3) << ms.count()
       << "_" << dis(gen);
    
    return ss.str();
}

std::string RecordingManager::generateClipName(const std::string& recording_id, 
                                              const std::string& format) const {
    // Clip name is just the recording ID with the format extension
    // Format: <recordingId>.<format>
    std::string extension = format;
    if (extension == "mjpg") {
        extension = "avi";  // MJPG format uses .avi extension
    }
    
    return recording_id + "." + extension;
}

std::string RecordingManager::getOutputPath(const std::string& recording_id, 
                                           const std::string& clip_name) const {
    // Path structure: recordings/recordingId/<recordingId>.<format>
    fs::path recordings_dir = "recordings";
    fs::path recording_dir = recordings_dir / recording_id;
    fs::create_directories(recording_dir);
    
    return (recording_dir / clip_name).string();
}

std::string RecordingManager::getRecordingId(const std::string& camera_id) const {
    auto it = recording_ids_.find(camera_id);
    if (it != recording_ids_.end()) {
        return it->second;
    }
    return "";
}

void RecordingManager::cleanupExpiredRecordings() {
    // TODO: Implement cleanup of old recordings
    // This could be based on age, storage limits, etc.
}

} // namespace RecordingConfig 