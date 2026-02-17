#pragma once

#include <string>
#include <map>
#include <memory>

class ConfigLoader {
public:
    ConfigLoader();
    ~ConfigLoader();

    // Load configuration from .env file, then override with GCP secrets if available
    // Priority: GCP Secret Manager (for secrets) > .env file (for all other config) > Environment Variables
    // Parameter: path to .env file (optional, uses ENV_FILE env var or defaults to config/management.env)
    void loadConfig(const std::string& env_file_path = "");

    // Get configuration value
    std::string get(const std::string& key, const std::string& defaultValue = "") const;
    
    // Get MongoDB URI (special handling for Atlas)
    std::string getMongoDBUri() const;
    
    // Get MongoDB Database
    std::string getMongoDBDatabase() const;
    
    // Get MongoDB password
    std::string getMongoDBPassword() const;
    
    // Get MongoDB URI (with password substitution if needed)
    std::string getMongoDBUriWithPassword() const;

    // Check if running in GCP environment
    bool isGCPEnvironment() const;
    
    // Get configuration values with type conversion
    int getInt(const std::string& key, int defaultValue = 0) const;
    bool getBool(const std::string& key, bool defaultValue = false) const;
    
    // Get nested config value using dot notation (e.g., "recording.pre_recording_buffer_seconds")
    // Converts to uppercase with underscores and looks up in .env config (e.g., RECORDING_PRE_RECORDING_BUFFER_SECONDS)
    std::string getNested(const std::string& path, const std::string& defaultValue = "") const;
    int getNestedInt(const std::string& path, int defaultValue = 0) const;
    bool getNestedBool(const std::string& path, bool defaultValue = false) const;

    // Manually set a config value (for testing/overrides)
    void set(const std::string& key, const std::string& value);

private:
    // Try to load from GCP Secret Manager
    std::string loadFromGCPSecret(const std::string& secret_id) const;
    
    // Load configuration from .env file
    void loadFromEnvFile(const std::string& filepath);
    
    // Parse a single line from .env file
    void parseEnvLine(const std::string& line);
    
    // Expand environment variables in value (e.g., ${VAR})
    std::string expandEnvVars(const std::string& value) const;
    
    // Check if GCP metadata server is available (indicates running in GCP)
    bool checkGCPMetadataServer() const;
    
    std::map<std::string, std::string> config_;
    std::string gcp_project_id_;
    bool use_gcp_secrets_;
};

