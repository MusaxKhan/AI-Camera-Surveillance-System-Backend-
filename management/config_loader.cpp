#include "config_loader.h"
#include <iostream>
#include <fstream>
#include <sstream>
#include <cstdlib>
#include <algorithm>
#include <cctype>
#include <vector>
#include <curl/curl.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

ConfigLoader::ConfigLoader() : use_gcp_secrets_(false) {
    // Check if running in GCP environment
    use_gcp_secrets_ = checkGCPMetadataServer();
    
    // Get GCP project ID
    const char* project_env = std::getenv("GOOGLE_CLOUD_PROJECT");
    if (project_env) {
        gcp_project_id_ = std::string(project_env);
    } else {
        const char* gcp_project = std::getenv("GCP_PROJECT_ID");
        if (gcp_project) {
            gcp_project_id_ = std::string(gcp_project);
        }
    }
}

ConfigLoader::~ConfigLoader() {
}

// Helper function to validate and truncate MongoDB database name to 38 bytes (MongoDB limit)
static std::string validateMongoDBDatabaseName(const std::string& db_name) {
    if (db_name.length() > 38) {
        std::cerr << "[CONFIG] ⚠️  WARNING: MongoDB database name is too long (" << db_name.length() 
                  << " bytes). MongoDB limit is 38 bytes." << std::endl;
        std::cerr << "[CONFIG] ⚠️  Original name: " << db_name << std::endl;
        std::string truncated = db_name.substr(0, 38);
        std::cerr << "[CONFIG] ⚠️  Truncated to: " << truncated << std::endl;
        return truncated;
    }
    return db_name;
}

void ConfigLoader::loadConfig(const std::string& env_file_path) {
    std::string env_path = env_file_path;
    
    // Determine .env file path:
    // 1. Use ENV_FILE environment variable if set (highest priority)
    // 2. Use provided parameter if not empty
    // 3. Default to config/management.env
    const char* env_file_env = std::getenv("ENV_FILE");
    if (env_file_env) {
        env_path = std::string(env_file_env);
    } else if (env_path.empty()) {
        env_path = "config/management.env";
    }
    
    // Priority order:
    // 1. Load .env file first (base configuration) - optional, may not exist in Cloud Run
    // 2. Expand environment variables in .env values (supports ${VAR} syntax)
    // 3. GCP Secret Manager (overrides secrets if in GCP environment)
    // 4. System environment variables (highest priority, overrides everything)
    
    // Load from .env file first (if it exists)
    // Note: In Cloud Run, .env files typically don't exist, so we rely on environment variables
    loadFromEnvFile(env_path);
    
    // Expand environment variables in all loaded values
    for (auto& pair : config_) {
        pair.second = expandEnvVars(pair.second);
    }
    
    // Override with GCP secrets if in GCP environment
    if (use_gcp_secrets_ && !gcp_project_id_.empty()) {
        std::cout << "[CONFIG] Using GCP Secret Manager for secrets (Project: " << gcp_project_id_ << ")" << std::endl;
        
        // Load MongoDB Atlas URI from GCP Secret Manager (overrides .env)
        std::string mongodb_uri = loadFromGCPSecret("video-streaming-mongodb-uri");
        if (mongodb_uri.empty()) {
            mongodb_uri = loadFromGCPSecret("video-streaming-mongodb-atlas-uri");
        }
        if (!mongodb_uri.empty()) {
            config_["MONGODB_URI"] = mongodb_uri;
            config_["DATABASE_MONGODB_URI"] = mongodb_uri;
            std::cout << "[CONFIG] Loaded MONGODB_URI from GCP Secret Manager (overrides .env)" << std::endl;
        }
        
        // Load MongoDB Database from GCP Secret Manager (overrides .env)
        std::string mongodb_db = loadFromGCPSecret("video-streaming-mongodb-database");
        if (!mongodb_db.empty()) {
            mongodb_db = validateMongoDBDatabaseName(mongodb_db);
            config_["MONGODB_DATABASE"] = mongodb_db;
            config_["DATABASE_MONGODB_DATABASE"] = mongodb_db;
            std::cout << "[CONFIG] Loaded MONGODB_DATABASE from GCP Secret Manager (overrides .env)" << std::endl;
        }
        
        // Load Stream Service URLs from GCP Secret Manager (for ingest service)
        std::string stream_base_url = loadFromGCPSecret("video-streaming-services-stream-base-url");
        if (stream_base_url.empty()) {
            stream_base_url = loadFromGCPSecret("services-stream-base-url");
        }
        if (!stream_base_url.empty()) {
            config_["SERVICES_STREAM_BASE_URL"] = stream_base_url;
            std::cout << "[CONFIG] Loaded SERVICES_STREAM_BASE_URL from GCP Secret Manager (overrides .env)" << std::endl;
        }
        
        std::string stream_port = loadFromGCPSecret("video-streaming-services-stream-port");
        if (stream_port.empty()) {
            stream_port = loadFromGCPSecret("services-stream-port");
        }
        if (!stream_port.empty()) {
            config_["SERVICES_STREAM_PORT"] = stream_port;
            std::cout << "[CONFIG] Loaded SERVICES_STREAM_PORT from GCP Secret Manager (overrides .env)" << std::endl;
        }
        
        std::string stream_address = loadFromGCPSecret("video-streaming-services-stream-address");
        if (stream_address.empty()) {
            stream_address = loadFromGCPSecret("services-stream-address");
        }
        if (!stream_address.empty()) {
            config_["SERVICES_STREAM_ADDRESS"] = stream_address;
            std::cout << "[CONFIG] Loaded SERVICES_STREAM_ADDRESS from GCP Secret Manager (overrides .env)" << std::endl;
        }
    }
    
    // System environment variables override everything (highest priority)
    // In Cloud Run, environment variables are the primary configuration source
    // Check multiple possible environment variable names for MongoDB URI
    std::string mongodb_uri_from_env;
    const char* mongodb_uri_env = std::getenv("MONGODB_URI");
    if (mongodb_uri_env && strlen(mongodb_uri_env) > 0) {
        mongodb_uri_from_env = std::string(mongodb_uri_env);
    } else {
        // Try alternative names
        const char* alt_uri = std::getenv("DATABASE_MONGODB_URI");
        if (alt_uri && strlen(alt_uri) > 0) {
            mongodb_uri_from_env = std::string(alt_uri);
        }
    }
    
    if (!mongodb_uri_from_env.empty()) {
        config_["MONGODB_URI"] = mongodb_uri_from_env;
        config_["DATABASE_MONGODB_URI"] = mongodb_uri_from_env;
        std::cout << "[CONFIG] Using MONGODB_URI from system environment variable (overrides .env file if present)" << std::endl;
    } else {
        std::cout << "[CONFIG] MONGODB_URI not found in system environment variables (will use .env file value or default)" << std::endl;
    }
    
    const char* mongodb_db_env = std::getenv("MONGODB_DATABASE");
    if (mongodb_db_env && strlen(mongodb_db_env) > 0) {
        std::string db_name = validateMongoDBDatabaseName(std::string(mongodb_db_env));
        config_["MONGODB_DATABASE"] = db_name;
        config_["DATABASE_MONGODB_DATABASE"] = db_name;
        std::cout << "[CONFIG] Using MONGODB_DATABASE from system environment variable: " << db_name << " (overrides .env)" << std::endl;
    } else {
        // Try alternative name
        const char* alt_db = std::getenv("DATABASE_MONGODB_DATABASE");
        if (alt_db && strlen(alt_db) > 0) {
            std::string db_name = validateMongoDBDatabaseName(std::string(alt_db));
            config_["MONGODB_DATABASE"] = db_name;
            config_["DATABASE_MONGODB_DATABASE"] = db_name;
            std::cout << "[CONFIG] Using MONGODB_DATABASE from DATABASE_MONGODB_DATABASE environment variable: " << db_name << std::endl;
        }
    }
    
    // Auto-detect environment and set MongoDB defaults if not configured
    bool is_cloud = isGCPEnvironment();
    std::cout << "[CONFIG] GCP Environment detected: " << (is_cloud ? "Yes" : "No") << std::endl;
    
    // Check if MongoDB URI is set (non-empty)
    bool mongodb_uri_set = (config_.find("MONGODB_URI") != config_.end() && !config_["MONGODB_URI"].empty());
    std::cout << "[CONFIG] MongoDB URI configured: " << (mongodb_uri_set ? "Yes" : "No") << std::endl;
    
    if (!mongodb_uri_set) {
        if (is_cloud) {
            // In cloud, try to get from GCP Secret Manager if not already loaded
            std::string atlas_uri = loadFromGCPSecret("video-streaming-mongodb-uri");
            if (atlas_uri.empty()) {
                atlas_uri = loadFromGCPSecret("video-streaming-mongodb-atlas-uri");
            }
            if (!atlas_uri.empty()) {
                config_["MONGODB_URI"] = atlas_uri;
                std::cout << "[CONFIG] Using MongoDB Atlas URI from GCP Secret Manager" << std::endl;
            } else {
                std::cout << "[WARNING] Running in cloud but MONGODB_URI not set." << std::endl;
                std::cout << "[WARNING] Please set MONGODB_URI environment variable in Cloud Run or" << std::endl;
                std::cout << "[WARNING] store MongoDB Atlas URI in GCP Secret Manager as: video-streaming-mongodb-uri" << std::endl;
                std::cout << "[WARNING] Checking environment variables: MONGODB_URI=" << (std::getenv("MONGODB_URI") ? "set" : "not set") 
                          << ", DATABASE_MONGODB_URI=" << (std::getenv("DATABASE_MONGODB_URI") ? "set" : "not set") << std::endl;
            }
        } else {
            // Local development - use local MongoDB
            config_["MONGODB_URI"] = "mongodb://localhost:27017";
            std::cout << "[CONFIG] Running locally - using local MongoDB (localhost:27017)" << std::endl;
        }
    } else {
        // MongoDB URI is set, check if it's local or Atlas
        std::string uri = config_["MONGODB_URI"];
        if (uri.find("mongodb://localhost") != std::string::npos || uri.find("mongodb://127.0.0.1") != std::string::npos) {
            std::cout << "[CONFIG] Using local MongoDB instance" << std::endl;
        } else if (uri.find("mongodb+srv://") != std::string::npos || uri.find("@") != std::string::npos) {
            std::cout << "[CONFIG] Using MongoDB Atlas (cloud)" << std::endl;
        }
    }
    
    // Set default database if not configured
    if (config_.find("MONGODB_DATABASE") == config_.end() || config_["MONGODB_DATABASE"].empty()) {
        config_["MONGODB_DATABASE"] = "video_streaming";
        std::cout << "[CONFIG] Using default database: video_streaming" << std::endl;
    }
    
    // Also check for common environment variables
    const char* frame_api = std::getenv("FRAME_API_ADDRESS");
    if (frame_api) {
        config_["FRAME_API_ADDRESS"] = std::string(frame_api);
    }
    
    const char* service_port = std::getenv("MANAGEMENT_SERVICE_PORT");
    if (service_port) {
        config_["MANAGEMENT_SERVICE_PORT"] = std::string(service_port);
    } else {
        const char* api_port = std::getenv("API_PORT");
        if (api_port) {
            config_["MANAGEMENT_SERVICE_PORT"] = std::string(api_port);
        }
    }
}

std::string ConfigLoader::get(const std::string& key, const std::string& defaultValue) const {
    // Priority: Environment variables first (for Cloud Run), then config map (.env file)
    // This ensures Cloud Run environment variables always take precedence
    const char* env_val = std::getenv(key.c_str());
    if (env_val && strlen(env_val) > 0) {
        return std::string(env_val);
    }
    
    // Fallback to config map (loaded from .env file)
    auto it = config_.find(key);
    if (it != config_.end() && !it->second.empty()) {
        return it->second;
    }
    
    return defaultValue;
}

std::string ConfigLoader::getMongoDBUri() const {
    // Check environment variable first
    std::string uri = get("MONGODB_URI", "");
    
    // If not in env, check nested config
    if (uri.empty()) {
        uri = getNested("database.mongodb.uri", "");
    }
    
    return uri;
}

std::string ConfigLoader::getMongoDBDatabase() const {
    std::string db_name = get("MONGODB_DATABASE", getNested("database.mongodb.database", "video_streaming"));
    
    // MongoDB has a 38-byte limit for database names
    // Truncate if necessary and warn
    if (db_name.length() > 38) {
        std::cerr << "[CONFIG] ⚠️  WARNING: MongoDB database name is too long (" << db_name.length() 
                  << " bytes). MongoDB limit is 38 bytes." << std::endl;
        std::cerr << "[CONFIG] ⚠️  Original name: " << db_name << std::endl;
        db_name = db_name.substr(0, 38);
        std::cerr << "[CONFIG] ⚠️  Truncated to: " << db_name << std::endl;
    }
    
    return db_name;
}

std::string ConfigLoader::getMongoDBPassword() const {
    return getNested("database.mongodb.db_password", "");
}

std::string ConfigLoader::getMongoDBUriWithPassword() const {
    std::string uri = getMongoDBUri();
    
    // First, expand environment variables in the URI
    uri = expandEnvVars(uri);
    
    // Get password from config or environment variable
    std::string password = getMongoDBPassword();
    
    // If password is empty, try environment variable
    if (password.empty()) {
        const char* env_password = std::getenv("DATABASE_MONGODB_DB_PASSWORD");
        if (env_password) {
            password = std::string(env_password);
        }
    }
    
    // If URI contains <db_password> placeholder and we have a password, replace it
    if (!password.empty() && uri.find("<db_password>") != std::string::npos) {
        size_t pos = uri.find("<db_password>");
        uri.replace(pos, 13, password);  // 13 is length of "<db_password>"
    }
    
    return uri;
}

bool ConfigLoader::isGCPEnvironment() const {
    return use_gcp_secrets_;
}

void ConfigLoader::set(const std::string& key, const std::string& value) {
    config_[key] = value;
}

std::string ConfigLoader::loadFromGCPSecret(const std::string& secret_id) const {
    if (gcp_project_id_.empty()) {
        return "";
    }
    
    // Try using gcloud CLI first (works in both GCP and local if gcloud is installed)
    std::string command = "gcloud secrets versions access latest --secret=\"" + secret_id + "\" --project=\"" + gcp_project_id_ + "\" 2>&1";
    
#ifdef _WIN32
    FILE* pipe = _popen(command.c_str(), "r");
#else
    FILE* pipe = popen(command.c_str(), "r");
#endif
    
    if (!pipe) {
        return "";
    }
    
    std::string result;
    char buffer[128];
    while (fgets(buffer, sizeof(buffer), pipe) != nullptr) {
        result += buffer;
    }
    
#ifdef _WIN32
        _pclose(pipe);
#else
        pclose(pipe);
#endif
    
    // Remove trailing whitespace
    result.erase(std::find_if(result.rbegin(), result.rend(), [](unsigned char ch) {
        return !std::isspace(ch);
    }).base(), result.end());
    
    // Check if command succeeded (gcloud returns secret on success, error message on failure)
    if (result.find("ERROR") != std::string::npos || result.find("error") != std::string::npos) {
        return "";
    }
    
    return result;
}

void ConfigLoader::loadFromEnvFile(const std::string& filepath) {
    std::ifstream file(filepath);
    if (!file.is_open()) {
        // Try relative to current directory
        std::string alt_path = "./" + filepath;
        file.open(alt_path);
        if (!file.is_open()) {
            std::cout << "[CONFIG] .env file not found: " << filepath << " (will use environment variables only)" << std::endl;
            return; // File doesn't exist, that's okay - will use environment variables
        }
    }
    
    std::cout << "[CONFIG] Loading configuration from: " << filepath << std::endl;
    
    std::string line;
    while (std::getline(file, line)) {
        parseEnvLine(line);
    }
    
    file.close();
}

void ConfigLoader::parseEnvLine(const std::string& line) {
    // Skip comments and empty lines
    std::string trimmed = line;
    trimmed.erase(0, trimmed.find_first_not_of(" \t\r\n"));
    trimmed.erase(trimmed.find_last_not_of(" \t\r\n") + 1);
    
    if (trimmed.empty() || trimmed[0] == '#') {
        return;
    }
    
    // Find the = sign
    size_t eq_pos = trimmed.find('=');
    if (eq_pos == std::string::npos) {
        return;
    }
    
    std::string key = trimmed.substr(0, eq_pos);
    std::string value = trimmed.substr(eq_pos + 1);
    
    // Trim whitespace
    key.erase(0, key.find_first_not_of(" \t"));
    key.erase(key.find_last_not_of(" \t") + 1);
    value.erase(0, value.find_first_not_of(" \t"));
    value.erase(value.find_last_not_of(" \t") + 1);
    
    // Remove quotes if present
    if (!value.empty()) {
        if ((value.front() == '"' && value.back() == '"') ||
            (value.front() == '\'' && value.back() == '\'')) {
            value = value.substr(1, value.length() - 2);
        }
    }
    
    // Expand environment variables in value (e.g., ${VAR})
    value = expandEnvVars(value);
    
    // Only set if not already set (don't override environment variables or GCP secrets)
    if (config_.find(key) == config_.end()) {
        config_[key] = value;
    }
}

std::string ConfigLoader::expandEnvVars(const std::string& value) const {
    std::string result = value;
    size_t start_pos = 0;
    
    while ((start_pos = result.find("${", start_pos)) != std::string::npos) {
        size_t end_pos = result.find("}", start_pos);
        if (end_pos == std::string::npos) {
            break;
        }
        
        std::string var_name = result.substr(start_pos + 2, end_pos - start_pos - 2);
        std::string var_value;
        
        // If in GCP environment, try to load from GCP Secret Manager first
        if (use_gcp_secrets_ && !gcp_project_id_.empty()) {
            // Convert variable name to GCP secret name format
            std::string secret_name = var_name;
            std::transform(secret_name.begin(), secret_name.end(), secret_name.begin(), ::tolower);
            std::replace(secret_name.begin(), secret_name.end(), '_', '-');
            
            // Try with video-streaming- prefix first
            std::string prefixed_secret = "video-streaming-" + secret_name;
            var_value = loadFromGCPSecret(prefixed_secret);
            
            // If not found, try without prefix
            if (var_value.empty()) {
                var_value = loadFromGCPSecret(secret_name);
            }
        }
        
        // Fall back to environment variable if not found in GCP or not in GCP environment
        if (var_value.empty()) {
            const char* env_val = std::getenv(var_name.c_str());
            if (env_val) {
                var_value = std::string(env_val);
            }
        }
        
        if (!var_value.empty()) {
            result.replace(start_pos, end_pos - start_pos + 1, var_value);
            start_pos += var_value.length();
        } else {
            // Variable not found, leave as is
            start_pos = end_pos + 1;
        }
    }
    
    return result;
}

bool ConfigLoader::checkGCPMetadataServer() const {
    // Check if GCP metadata server is accessible
    // In GCP environments (Cloud Run, GCE, GKE), this server is available
    // This is a simple check - in production you might want more robust detection
    
    // First check environment variable that might be set
    const char* gcp_env = std::getenv("GOOGLE_CLOUD_PROJECT");
    if (gcp_env) {
        return true;
    }
    
    const char* cloud_run = std::getenv("K_SERVICE"); // Cloud Run sets this
    if (cloud_run) {
        return true;
    }
    
    // Try to connect to metadata server (simplified check)
    // Note: This is a basic check. In production, use proper GCP client library
    try {
        CURL* curl = curl_easy_init();
        if (!curl) {
            return false;
        }
        
        curl_easy_setopt(curl, CURLOPT_URL, "http://metadata.google.internal");
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 1L);
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 1L);
        curl_easy_setopt(curl, CURLOPT_NOBODY, 1L); // HEAD request only
        
        CURLcode res = curl_easy_perform(curl);
        curl_easy_cleanup(curl);
        
        // If we can reach metadata server, we're in GCP
        if (res == CURLE_OK) {
            return true;
        }
    } catch (...) {
        // If anything fails, assume not in GCP
    }
    
    return false;
}

// JSON loading removed - using .env files only

int ConfigLoader::getInt(const std::string& key, int defaultValue) const {
    std::string value = get(key);
    if (value.empty()) {
        return defaultValue;
    }
    try {
        return std::stoi(value);
    } catch (...) {
        return defaultValue;
    }
}

bool ConfigLoader::getBool(const std::string& key, bool defaultValue) const {
    std::string value = get(key);
    if (value.empty()) {
        return defaultValue;
    }
    std::string lower_value = value;
    std::transform(lower_value.begin(), lower_value.end(), lower_value.begin(), ::tolower);
    return (lower_value == "true" || lower_value == "1" || lower_value == "yes");
}

std::string ConfigLoader::getNested(const std::string& path, const std::string& defaultValue) const {
    // Convert dot notation to underscore and uppercase (e.g., "services.web_service.base_url" -> "SERVICES_WEB_SERVICE_BASE_URL")
    std::string env_key = path;
    std::replace(env_key.begin(), env_key.end(), '.', '_');
    std::transform(env_key.begin(), env_key.end(), env_key.begin(), ::toupper);
    
    // Priority: Environment variables first (for Cloud Run), then config map (.env file)
    // This ensures Cloud Run environment variables always take precedence
    const char* env_val = std::getenv(env_key.c_str());
    if (env_val && strlen(env_val) > 0) {
        return std::string(env_val);
    }
    
    // Fall back to config_ map (loaded from .env file)
    auto it = config_.find(env_key);
    if (it != config_.end() && !it->second.empty()) {
        return it->second;
    }
    
    return defaultValue;
}

int ConfigLoader::getNestedInt(const std::string& path, int defaultValue) const {
    std::string value = getNested(path);
    if (value.empty()) {
        return defaultValue;
    }
    try {
        return std::stoi(value);
    } catch (...) {
        return defaultValue;
    }
}

bool ConfigLoader::getNestedBool(const std::string& path, bool defaultValue) const {
    std::string value = getNested(path);
    if (value.empty()) {
        return defaultValue;
    }
    std::string lower_value = value;
    std::transform(lower_value.begin(), lower_value.end(), lower_value.begin(), ::tolower);
    return (lower_value == "true" || lower_value == "1" || lower_value == "yes");
}
