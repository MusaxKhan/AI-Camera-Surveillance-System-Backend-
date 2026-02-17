#include "../include/video_adapter.h"
#include <iostream>
#include <algorithm>

// Initialize the static registry
std::map<std::string, std::function<std::unique_ptr<VideoAdapter>()>> VideoAdapterFactory::adapter_registry_;

std::unique_ptr<VideoAdapter> VideoAdapterFactory::createAdapter(const std::string& protocol) {
    auto it = adapter_registry_.find(protocol);
    if (it != adapter_registry_.end()) {
        return it->second();
    }
    
    std::cerr << "Unsupported video protocol: " << protocol << std::endl;
    return nullptr;
}

std::vector<std::string> VideoAdapterFactory::getSupportedProtocols() {
    std::vector<std::string> protocols;
    for (const auto& pair : adapter_registry_) {
        protocols.push_back(pair.first);
    }
    return protocols;
}

void VideoAdapterFactory::registerAdapter(const std::string& protocol, 
                                         std::function<std::unique_ptr<VideoAdapter>()> factory_func) {
    adapter_registry_[protocol] = factory_func;
} 