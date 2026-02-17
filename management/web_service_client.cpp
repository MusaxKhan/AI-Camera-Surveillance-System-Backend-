#include "web_service_client.h"
#include <iostream>
#include <sstream>
#include <algorithm>

WebServiceClient::WebServiceClient() : initialized_(false), curl_handle_(nullptr) {
}

WebServiceClient::~WebServiceClient() {
    if (curl_handle_) {
        curl_easy_cleanup(curl_handle_);
    }
}

bool WebServiceClient::initialize(const WebServiceConfig& config) {
    config_ = config;
    
    // Initialize libcurl
    curl_global_init(CURL_GLOBAL_ALL);
    curl_handle_ = curl_easy_init();
    
    if (!curl_handle_) {
        std::cerr << "Failed to initialize libcurl" << std::endl;
        return false;
    }
    
    initialized_ = true;
    // Connection status logged by management service
    return true;
}

WebServiceClient::WebServiceResponse WebServiceClient::makeRequest(const std::string& endpoint, 
                                                                 const std::string& method,
                                                                 const std::string& data,
                                                                 const std::map<std::string, std::string>& headers) {
    if (!initialized_) {
        WebServiceResponse response;
        response.success = false;
        response.error_message = "Web service client not initialized";
        return response;
    }
    
    std::string url = config_.base_url + endpoint;
    return executeRequest(url, method, data, headers);
}

WebServiceClient::WebServiceResponse WebServiceClient::get(const std::string& endpoint, 
                                                          const std::map<std::string, std::string>& headers) {
    return makeRequest(endpoint, "GET", "", headers);
}

WebServiceClient::WebServiceResponse WebServiceClient::post(const std::string& endpoint, 
                                                           const std::string& data,
                                                           const std::map<std::string, std::string>& headers) {
    return makeRequest(endpoint, "POST", data, headers);
}

WebServiceClient::WebServiceResponse WebServiceClient::put(const std::string& endpoint, 
                                                          const std::string& data,
                                                          const std::map<std::string, std::string>& headers) {
    return makeRequest(endpoint, "PUT", data, headers);
}

WebServiceClient::WebServiceResponse WebServiceClient::delete_(const std::string& endpoint,
                                                              const std::map<std::string, std::string>& headers) {
    return makeRequest(endpoint, "DELETE", "", headers);
}

void WebServiceClient::setResponseCallback(ResponseCallback callback) {
    response_callback_ = callback;
}

WebServiceClient::WebServiceConfig WebServiceClient::getConfig() const {
    return config_;
}

size_t WebServiceClient::writeCallback(void* contents, size_t size, size_t nmemb, std::string* userp) {
    userp->append((char*)contents, size * nmemb);
    return size * nmemb;
}

size_t WebServiceClient::headerCallback(char* buffer, size_t size, size_t nitems, std::map<std::string, std::string>* headers) {
    std::string header_line(buffer, size * nitems);
    size_t colon_pos = header_line.find(':');
    if (colon_pos != std::string::npos) {
        std::string key = header_line.substr(0, colon_pos);
        std::string value = header_line.substr(colon_pos + 1);
        
        // Remove leading/trailing whitespace
        value.erase(0, value.find_first_not_of(" \t\r\n"));
        value.erase(value.find_last_not_of(" \t\r\n") + 1);
        
        (*headers)[key] = value;
    }
    return size * nitems;
}

WebServiceClient::WebServiceResponse WebServiceClient::executeRequest(const std::string& url, 
                                                                     const std::string& method,
                                                                     const std::string& data,
                                                                     const std::map<std::string, std::string>& headers) {
    WebServiceResponse response;
    response.success = false;
    
    if (!curl_handle_) {
        response.error_message = "CURL handle not available";
        return response;
    }
    
    // Reset CURL handle
    curl_easy_reset(curl_handle_);
    
    // Set URL
    curl_easy_setopt(curl_handle_, CURLOPT_URL, url.c_str());
    
    // Set method
    if (method == "POST") {
        curl_easy_setopt(curl_handle_, CURLOPT_POST, 1L);
        if (!data.empty()) {
            curl_easy_setopt(curl_handle_, CURLOPT_POSTFIELDS, data.c_str());
        }
    } else if (method == "PUT") {
        curl_easy_setopt(curl_handle_, CURLOPT_CUSTOMREQUEST, "PUT");
        if (!data.empty()) {
            curl_easy_setopt(curl_handle_, CURLOPT_POSTFIELDS, data.c_str());
        }
    } else if (method == "DELETE") {
        curl_easy_setopt(curl_handle_, CURLOPT_CUSTOMREQUEST, "DELETE");
    }
    
    // Set timeout
    curl_easy_setopt(curl_handle_, CURLOPT_TIMEOUT, config_.timeout_seconds);
    
    // Set SSL verification
    if (!config_.enable_ssl_verify) {
        curl_easy_setopt(curl_handle_, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(curl_handle_, CURLOPT_SSL_VERIFYHOST, 0L);
    }
    
    // Set up response handling
    std::string response_body;
    curl_easy_setopt(curl_handle_, CURLOPT_WRITEFUNCTION, writeCallback);
    curl_easy_setopt(curl_handle_, CURLOPT_WRITEDATA, &response_body);
    
    // Set up header handling
    curl_easy_setopt(curl_handle_, CURLOPT_HEADERFUNCTION, headerCallback);
    curl_easy_setopt(curl_handle_, CURLOPT_HEADERDATA, &response.headers);
    
    // Add custom headers
    struct curl_slist* header_list = nullptr;
    for (const auto& [key, value] : headers) {
        std::string header = key + ": " + value;
        header_list = curl_slist_append(header_list, header.c_str());
    }
    
    // Add API key if provided
    if (!config_.api_key.empty()) {
        std::string auth_header = "Authorization: Bearer " + config_.api_key;
        header_list = curl_slist_append(header_list, auth_header.c_str());
    }
    
    if (header_list) {
        curl_easy_setopt(curl_handle_, CURLOPT_HTTPHEADER, header_list);
    }
    
    // Execute request
    CURLcode res = curl_easy_perform(curl_handle_);
    
    if (res == CURLE_OK) {
        long response_code;
        curl_easy_getinfo(curl_handle_, CURLINFO_RESPONSE_CODE, &response_code);
        
        response.status_code = static_cast<int>(response_code);
        response.body = response_body;
        response.success = (response_code >= 200 && response_code < 300);
        
        if (!response.success) {
            response.error_message = "HTTP " + std::to_string(response_code);
        }
    } else {
        response.error_message = curl_easy_strerror(res);
    }
    
    // Clean up headers
    if (header_list) {
        curl_slist_free_all(header_list);
    }
    
    // Call callback if set
    if (response_callback_) {
        response_callback_(response);
    }
    
    return response;
} 