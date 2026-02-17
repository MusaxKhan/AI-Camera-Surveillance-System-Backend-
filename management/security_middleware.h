#pragma once

#include <string>
#include <map>
#include <set>

class SecurityMiddleware {
public:
    SecurityMiddleware(class ConfigLoader* config);
    
    // Validate API key from request
    bool validateApiKey(const std::string& api_key) const;
    
    // Validate JWT token from Authorization header
    bool validateJWT(const std::string& token) const;
    
    // Extract API key from request headers
    static std::string extractApiKey(const std::map<std::string, std::string>& headers);
    
    // Extract JWT token from Authorization header
    static std::string extractJWT(const std::map<std::string, std::string>& headers);
    
    // Check if authentication is required for an endpoint
    bool isAuthRequired(const std::string& endpoint) const;
    
    // Check if endpoint requires JWT-only authentication (not API key)
    bool requiresJWTOnly(const std::string& endpoint) const;
    
    // Validate request (checks both API key and JWT)
    // Returns true if valid, false otherwise
    // error_message is populated if validation fails
    bool validateRequest(const std::map<std::string, std::string>& headers, 
                        const std::string& endpoint,
                        std::string& error_message) const;
    
    // Generate error response JSON
    static std::string createUnauthorizedResponse(const std::string& reason);
    
    // Check if security is enabled
    bool isSecurityEnabled() const;

private:
    std::string api_key_;
    std::string jwt_secret_;
    bool security_enabled_;
    
    // Endpoints that don't require authentication
    std::set<std::string> public_endpoints_;
    
    // Endpoints that require JWT-only authentication (not API key)
    std::set<std::string> jwt_only_endpoints_;
    
    // Simple JWT validation (basic implementation)
    bool validateJWTToken(const std::string& token) const;
    
    // Extract payload from JWT (basic parsing)
    std::string extractJWTPayload(const std::string& token) const;
};

