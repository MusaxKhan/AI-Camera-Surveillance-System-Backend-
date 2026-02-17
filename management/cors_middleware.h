#pragma once

#include <crow.h>
#include <string>
#include <sstream>
#include <cstdlib>

struct CORSMiddleware {
    struct context {
        std::string origin;
    };
    
    // Default constructor - required by Crow
    CORSMiddleware() {
        // Read CORS origins from environment variable directly
        const char* env_cors = std::getenv("SECURITY_CORS_ORIGINS");
        if (env_cors && strlen(env_cors) > 0) {
            cors_origins_ = std::string(env_cors);
        } else {
            cors_origins_ = "*"; // Default to wildcard
        }
    }
    
    void before_handle(crow::request& req, crow::response& res, context& ctx) {
        // Store origin in context for after_handle to use
        auto origin_it = req.headers.find("Origin");
        if (origin_it != req.headers.end()) {
            ctx.origin = origin_it->second;
        }
    }
    
    void after_handle(crow::request& req, crow::response& res, context& ctx) {
        // Add CORS headers to every response in after_handle
        // This ensures headers are added after route processing
        
        std::string origin = ctx.origin;
        
        // Add CORS headers
        if (cors_origins_ == "*") {
            // For wildcard, echo back the origin or use * if no origin
            if (!origin.empty()) {
                res.add_header("Access-Control-Allow-Origin", origin);
            } else {
                res.add_header("Access-Control-Allow-Origin", "*");
            }
        } else if (!origin.empty() && isAllowedOrigin(origin)) {
            res.add_header("Access-Control-Allow-Origin", origin);
            res.add_header("Access-Control-Allow-Credentials", "true");
        }
        
        res.add_header("Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS, PATCH");
        res.add_header("Access-Control-Allow-Headers", "Content-Type, Authorization, X-API-Key, api-key, Accept, Origin");
        res.add_header("Access-Control-Max-Age", "86400");
    }
    
private:
    std::string cors_origins_;
    
    bool isAllowedOrigin(const std::string& origin) const {
        if (cors_origins_ == "*") return true;
        
        // Parse comma-separated list
        std::stringstream ss(cors_origins_);
        std::string allowed_origin;
        
        while (std::getline(ss, allowed_origin, ',')) {
            // Trim whitespace
            allowed_origin.erase(0, allowed_origin.find_first_not_of(" \t"));
            allowed_origin.erase(allowed_origin.find_last_not_of(" \t") + 1);
            
            if (origin == allowed_origin) {
                return true;
            }
        }
        return false;
    }
};
