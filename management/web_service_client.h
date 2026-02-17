#pragma once

#include <string>
#include <map>
#include <functional>
#include <memory>
#include <curl/curl.h>

class WebServiceClient {
public:
    struct WebServiceConfig {
        std::string base_url;
        std::string api_key;
        int timeout_seconds = 30;
        bool enable_ssl_verify = true;
    };

    struct WebServiceResponse {
        int status_code;
        std::string body;
        std::map<std::string, std::string> headers;
        bool success;
        std::string error_message;
    };

    using ResponseCallback = std::function<void(const WebServiceResponse&)>;

    WebServiceClient();
    ~WebServiceClient();

    bool initialize(const WebServiceConfig& config);
    WebServiceResponse makeRequest(const std::string& endpoint, 
                                 const std::string& method = "GET",
                                 const std::string& data = "",
                                 const std::map<std::string, std::string>& headers = {});
    
    // Convenience methods
    WebServiceResponse get(const std::string& endpoint, 
                          const std::map<std::string, std::string>& headers = {});
    WebServiceResponse post(const std::string& endpoint, 
                           const std::string& data,
                           const std::map<std::string, std::string>& headers = {});
    WebServiceResponse put(const std::string& endpoint, 
                          const std::string& data,
                          const std::map<std::string, std::string>& headers = {});
    WebServiceResponse delete_(const std::string& endpoint,
                              const std::map<std::string, std::string>& headers = {});

    void setResponseCallback(ResponseCallback callback);
    WebServiceConfig getConfig() const;

private:
    static size_t writeCallback(void* contents, size_t size, size_t nmemb, std::string* userp);
    static size_t headerCallback(char* buffer, size_t size, size_t nitems, std::map<std::string, std::string>* headers);
    
    WebServiceResponse executeRequest(const std::string& url, 
                                    const std::string& method,
                                    const std::string& data,
                                    const std::map<std::string, std::string>& headers);

    WebServiceConfig config_;
    ResponseCallback response_callback_;
    bool initialized_;
    CURL* curl_handle_;
}; 