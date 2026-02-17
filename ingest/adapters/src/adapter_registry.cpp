#include "../include/video_adapter.h"
#include "../include/mock_video_adapter.h"
#include "../include/usb_video_adapter.h"  // Enabled - OpenCV is available
// #include "rtsp_video_adapter.h" // Disabled for testing - requires FFmpeg
#include "../include/rtmp_video_adapter.h"  // New RTMP adapter
#include "../include/file_video_adapter.h"  // New File adapter
#include <iostream>

// Register all available adapters
class AdapterRegistry {
public:
    static void registerAllAdapters() {
        // Register Mock Adapter
        VideoAdapterFactory::registerAdapter("mock", []() -> std::unique_ptr<VideoAdapter> {
            return std::make_unique<MockVideoAdapter>();
        });
        
        // Register USB Adapter (enabled - OpenCV is available)
        VideoAdapterFactory::registerAdapter("usb", []() -> std::unique_ptr<VideoAdapter> {
            return std::make_unique<USBVideoAdapter>();
        });
        
        // Register RTMP Adapter (enabled - uses FFmpeg)
        VideoAdapterFactory::registerAdapter("rtmp", []() -> std::unique_ptr<VideoAdapter> {
            return std::make_unique<RTMPVideoAdapter>();
        });
        
        // Register File Adapter (enabled - uses OpenCV)
        VideoAdapterFactory::registerAdapter("file", []() -> std::unique_ptr<VideoAdapter> {
            return std::make_unique<FileVideoAdapter>();
        });
        
        // TODO: Enable RTSP adapter when FFmpeg is available
        // VideoAdapterFactory::registerAdapter("rtsp", []() -> std::unique_ptr<VideoAdapter> {
        //     return std::make_unique<RTSPVideoAdapter>();
        // });
        
        std::cout << "Registered video adapters: ";
        auto protocols = VideoAdapterFactory::getSupportedProtocols();
        for (size_t i = 0; i < protocols.size(); ++i) {
            if (i > 0) std::cout << ", ";
            std::cout << protocols[i];
        }
        std::cout << std::endl;
    }
};

// Auto-register adapters when this file is linked
static bool adapters_registered = false;

void registerAllAdapters() {
    if (adapters_registered) {
        return;
    }
    
    // Register Mock Adapter
    VideoAdapterFactory::registerAdapter("mock", []() -> std::unique_ptr<VideoAdapter> {
        return std::make_unique<MockVideoAdapter>();
    });
    
            // Register USB Adapter (enabled - OpenCV is available)
        VideoAdapterFactory::registerAdapter("usb", []() -> std::unique_ptr<VideoAdapter> {
            return std::make_unique<USBVideoAdapter>();
        });
    
    // Register RTSP Adapter (disabled for testing - requires FFmpeg)
    // VideoAdapterFactory::registerAdapter("rtsp", []() -> std::unique_ptr<VideoAdapter> {
    //     return std::make_unique<RTSPVideoAdapter>();
    // });
    
    // Register RTMP Adapter (enabled - uses FFmpeg)
    VideoAdapterFactory::registerAdapter("rtmp", []() -> std::unique_ptr<VideoAdapter> {
        return std::make_unique<RTMPVideoAdapter>();
    });
    
    // Register File Adapter (enabled - uses OpenCV)
    VideoAdapterFactory::registerAdapter("file", []() -> std::unique_ptr<VideoAdapter> {
        return std::make_unique<FileVideoAdapter>();
    });
    
    std::cout << "Registered video adapters: ";
    auto protocols = VideoAdapterFactory::getSupportedProtocols();
    for (size_t i = 0; i < protocols.size(); ++i) {
        if (i > 0) std::cout << ", ";
        std::cout << protocols[i];
    }
    std::cout << std::endl;
    
    adapters_registered = true;
} 