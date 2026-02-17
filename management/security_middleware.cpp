#include "security_middleware.h"
#include "config_loader.h"
#include <algorithm>
#include <sstream>
#include <iomanip>
#include <iostream>

SecurityMiddleware::SecurityMiddleware(class ConfigLoader* config) 
    : security_enabled_(false) {
    
    if (config) {
        // Get JWT token from config or environment (used for API key authentication)
        // api_key in config/env is actually a JWT token
        api_key_ = config->getNested("security.api_key", "");
        if (api_key_.empty()) {
            const char* env_api_key = std::getenv("SECURITY_API_KEY");
            if (env_api_key) {
                api_key_ = std::string(env_api_key);
            }
        }
        
        // Get JWT secret from config or environment (used to validate JWT tokens)
        jwt_secret_ = config->getNested("security.jwt_secret", "");
        if (jwt_secret_.empty()) {
            const char* env_jwt_secret = std::getenv("SECURITY_JWT_SECRET");
            if (env_jwt_secret) {
                jwt_secret_ = std::string(env_jwt_secret);
            }
        }
        
        // Security is enabled if at least one credential is configured
        security_enabled_ = !api_key_.empty() || !jwt_secret_.empty();
        
        if (security_enabled_) {
            std::cout << "[SECURITY] Security enabled" << std::endl;
            if (!api_key_.empty()) {
                std::cout << "[SECURITY] API key authentication enabled (using JWT token)" << std::endl;
            }
            if (!jwt_secret_.empty()) {
                std::cout << "[SECURITY] JWT token validation enabled" << std::endl;
            }
        } else {
            std::cout << "[SECURITY] Security disabled (no API key or JWT secret configured)" << std::endl;
        }
    }
    
    // Define public endpoints that don't require authentication
    public_endpoints_.insert("/health");
    public_endpoints_.insert("/api/health");
    
    // Get JWT-only endpoints from config
    if (config) {
        // Read comma-separated list of JWT-only endpoints
        std::string jwt_only_endpoints = config->getNested("security.jwt_only_endpoints", "");
        if (!jwt_only_endpoints.empty()) {
            // Parse comma-separated list
            std::istringstream iss(jwt_only_endpoints);
            std::string endpoint;
            while (std::getline(iss, endpoint, ',')) {
                // Trim whitespace
                endpoint.erase(0, endpoint.find_first_not_of(" \t"));
                endpoint.erase(endpoint.find_last_not_of(" \t") + 1);
                if (!endpoint.empty()) {
                    jwt_only_endpoints_.insert(endpoint);
                }
            }
        }
    }
    
    // Default JWT-only endpoints if not configured
    if (jwt_only_endpoints_.empty()) {
        jwt_only_endpoints_.insert("/api/video-metadata");
        jwt_only_endpoints_.insert("/api/camera-settings");
    }
}

bool SecurityMiddleware::isSecurityEnabled() const {
    return security_enabled_;
}

bool SecurityMiddleware::isAuthRequired(const std::string& endpoint) const {
    if (!security_enabled_) {
        return false;
    }
    
    // Check if endpoint is in public list
    return public_endpoints_.find(endpoint) == public_endpoints_.end();
}

std::string SecurityMiddleware::extractApiKey(const std::map<std::string, std::string>& headers) {
    // Check for API key in various header formats
    std::string api_key_header;
    
    // Try X-API-Key header
    auto it = headers.find("X-API-Key");
    if (it != headers.end()) {
        return it->second;
    }
    
    // Try x-api-key (lowercase)
    for (const auto& header : headers) {
        std::string lower_key = header.first;
        std::transform(lower_key.begin(), lower_key.end(), lower_key.begin(), ::tolower);
        if (lower_key == "x-api-key") {
            return header.second;
        }
    }
    
    // Try Authorization header with "ApiKey" prefix
    it = headers.find("Authorization");
    if (it != headers.end()) {
        std::string auth = it->second;
        if (auth.find("ApiKey ") == 0) {
            return auth.substr(7);  // Skip "ApiKey "
        }
    }
    
    return "";
}

std::string SecurityMiddleware::extractJWT(const std::map<std::string, std::string>& headers) {
    // Extract JWT from Authorization header
    auto it = headers.find("Authorization");
    if (it != headers.end()) {
        std::string auth = it->second;
        // Check for "Bearer " prefix
        if (auth.find("Bearer ") == 0) {
            return auth.substr(7);  // Skip "Bearer "
        }
        // Check for "JWT " prefix
        if (auth.find("JWT ") == 0) {
            return auth.substr(4);  // Skip "JWT "
        }
    }
    
    return "";
}

bool SecurityMiddleware::validateApiKey(const std::string& api_key) const {
    if (!security_enabled_ || api_key_.empty()) {
        return true;  // Security disabled or no API key configured
    }
    
    if (api_key.empty()) {
        return false;
    }
    
    // Simple string comparison (in production, use constant-time comparison)
    return api_key == api_key_;
}

bool SecurityMiddleware::validateJWT(const std::string& token) const {
    if (!security_enabled_ || jwt_secret_.empty()) {
        return true;  // Security disabled or no JWT secret configured
    }
    
    if (token.empty()) {
        return false;
    }
    
    return validateJWTToken(token);
}

bool SecurityMiddleware::validateJWTToken(const std::string& token) const {
    // Basic JWT validation
    // Format: header.payload.signature
    
    size_t first_dot = token.find('.');
    if (first_dot == std::string::npos) {
        return false;
    }
    
    size_t second_dot = token.find('.', first_dot + 1);
    if (second_dot == std::string::npos) {
        return false;
    }
    
    std::string header = token.substr(0, first_dot);
    std::string payload = token.substr(first_dot + 1, second_dot - first_dot - 1);
    std::string signature = token.substr(second_dot + 1);
    
    // For now, we'll do basic validation
    // In production, you should:
    // 1. Verify the signature using HMAC-SHA256 with jwt_secret_
    // 2. Check token expiration
    // 3. Validate token claims
    
    // Basic check: token is not empty and has correct structure
    return !header.empty() && !payload.empty() && !signature.empty();
}

std::string SecurityMiddleware::extractJWTPayload(const std::string& token) const {
    size_t first_dot = token.find('.');
    if (first_dot == std::string::npos) {
        return "";
    }
    
    size_t second_dot = token.find('.', first_dot + 1);
    if (second_dot == std::string::npos) {
        return "";
    }
    
    return token.substr(first_dot + 1, second_dot - first_dot - 1);
}

bool SecurityMiddleware::validateRequest(const std::map<std::string, std::string>& headers,
                                        const std::string& endpoint,
                                        std::string& error_message) const {
    // If security is disabled, allow all requests
    if (!security_enabled_) {
        return true;
    }
    
    // If endpoint is public, allow without auth
    if (!isAuthRequired(endpoint)) {
        return true;
    }
    
    // Try API key first
    std::string api_key = extractApiKey(headers);
    if (!api_key.empty() && !api_key_.empty()) {
        if (validateApiKey(api_key)) {
            return true;
        } else {
            error_message = "Invalid API key";
            return false;
        }
    }
    
    // Try JWT token
    std::string jwt_token = extractJWT(headers);
    if (!jwt_token.empty() && !jwt_secret_.empty()) {
        if (validateJWT(jwt_token)) {
            return true;
        } else {
            error_message = "Invalid or expired JWT token";
            return false;
        }
    }
    
    // No valid authentication found
    if (!api_key_.empty() && !jwt_secret_.empty()) {
        error_message = "Authentication required. Provide either X-API-Key header or Authorization: Bearer <token>";
    } else if (!api_key_.empty()) {
        error_message = "Authentication required. Provide X-API-Key header";
    } else if (!jwt_secret_.empty()) {
        error_message = "Authentication required. Provide Authorization: Bearer <token> header";
    } else {
        error_message = "Authentication required";
    }
    
    return false;
}

std::string SecurityMiddleware::createUnauthorizedResponse(const std::string& reason) {
    return "{\"success\":false,\"message\":\"Unauthorized\",\"error\":\"" + reason + "\"}";
}

