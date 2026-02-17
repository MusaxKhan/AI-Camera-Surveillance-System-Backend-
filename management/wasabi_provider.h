#pragma once

#include "recording_config.h"
#include <aws/core/Aws.h>
#include <aws/s3/S3Client.h>
#include <aws/s3/model/PutObjectRequest.h>
#include <aws/s3/model/DeleteObjectRequest.h>
#include <aws/s3/model/HeadBucketRequest.h>
#include <aws/core/auth/AWSCredentials.h>
#include <aws/core/client/ClientConfiguration.h>
#include <memory>
#include <string>

namespace RecordingConfig {

/**
 * Wasabi Cloud Storage Provider Implementation
 * 
 * Provides S3-compatible storage using Wasabi's cloud storage service.
 * Uses AWS SDK for C++ for actual S3 operations.
 */
class WasabiProvider : public IStorageProvider {
public:
    /**
     * Constructor for Wasabi storage provider
     * 
     * @param bucket_name The Wasabi bucket name
     * @param region The Wasabi region (e.g., "us-east-1", "eu-central-1")
     * @param access_key The Wasabi access key
     * @param secret_key The Wasabi secret key
     * @param endpoint Custom endpoint URL (optional, auto-generated if empty)
     */
    WasabiProvider(const std::string& bucket_name, 
                   const std::string& region,
                   const std::string& access_key = "",
                   const std::string& secret_key = "",
                   const std::string& endpoint = "");

    /**
     * Destructor - cleans up AWS SDK resources
     */
    ~WasabiProvider();

    /**
     * Upload a video clip to Wasabi storage
     * 
     * @param local_file_path Path to the local video file
     * @param camera_id Camera identifier for organization
     * @param clip_name Name of the video clip
     * @param remote_url Output parameter for the uploaded file URL
     * @return true if upload successful, false otherwise
     */
    bool uploadVideoClip(const std::string& local_file_path, 
                        const std::string& camera_id,
                        const std::string& clip_name,
                        std::string& remote_url) override;

    /**
     * Delete a video clip from Wasabi storage
     * 
     * @param remote_url URL of the file to delete
     * @return true if deletion successful, false otherwise
     */
    bool deleteVideoClip(const std::string& remote_url) override;

    /**
     * Get the provider name
     * 
     * @return Provider name string
     */
    std::string getProviderName() const override { return "Wasabi Cloud Storage"; }

    /**
     * Check if Wasabi storage is available and accessible
     * 
     * @return true if available, false otherwise
     */
    bool isAvailable() const override;

    /**
     * Test connection to Wasabi bucket
     * 
     * @return true if connection successful, false otherwise
     */
    bool testConnection() const;

    /**
     * Get bucket information
     * 
     * @return Bucket name
     */
    std::string getBucketName() const { return bucket_name_; }

    /**
     * Get region information
     * 
     * @return Region name
     */
    std::string getRegion() const { return region_; }

    /**
     * Get endpoint URL
     * 
     * @return Endpoint URL
     */
    std::string getEndpoint() const { return endpoint_; }

private:
    std::string bucket_name_;
    std::string region_;
    std::string access_key_;
    std::string secret_key_;
    std::string endpoint_;
    bool configured_;
    
    // AWS SDK components
    std::unique_ptr<Aws::S3::S3Client> s3_client_;
    Aws::SDKOptions aws_options_;
    bool aws_initialized_;

    /**
     * Initialize AWS SDK and S3 client
     * 
     * @return true if initialization successful, false otherwise
     */
    bool initializeAwsSdk();

    /**
     * Create S3 client configuration
     * 
     * @return AWS client configuration
     */
    Aws::Client::ClientConfiguration createClientConfig() const;

    /**
     * Extract object key from remote URL
     * 
     * @param remote_url The remote URL
     * @return Object key for S3 operations
     */
    std::string extractObjectKey(const std::string& remote_url) const;

    /**
     * Generate remote URL for uploaded file
     * 
     * @param camera_id Camera identifier
     * @param clip_name Clip name
     * @return Generated remote URL
     */
    std::string generateRemoteUrl(const std::string& camera_id, 
                                 const std::string& clip_name) const;

    /**
     * Validate file exists and is readable
     * 
     * @param file_path Path to file
     * @return true if file is valid, false otherwise
     */
    bool validateFile(const std::string& file_path) const;
};

} // namespace RecordingConfig 