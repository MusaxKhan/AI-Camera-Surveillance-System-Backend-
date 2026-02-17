#pragma once

#include "recording_config.h"
#include <string>
#include <memory>
#include <map>

namespace StorageFactory {

    /**
     * Create a storage provider based on configuration
     * 
     * @param provider_type Storage provider type: "gcs", "s3", "azure", "wasabi", "local"
     * @param config Configuration map with provider-specific settings
     * @return Shared pointer to storage provider, or nullptr if creation fails
     */
    std::shared_ptr<RecordingConfig::IStorageProvider> createStorageProvider(
        const std::string& provider_type,
        const std::map<std::string, std::string>& config
    );

    /**
     * Get default storage provider configuration from environment variables
     * 
     * @return Configuration map with storage settings
     */
    std::map<std::string, std::string> getStorageConfigFromEnv();

    /**
     * Validate storage provider configuration
     * 
     * @param provider_type Storage provider type
     * @param config Configuration map
     * @return True if configuration is valid, false otherwise
     */
    bool validateStorageConfig(const std::string& provider_type, 
                               const std::map<std::string, std::string>& config);

} // namespace StorageFactory

