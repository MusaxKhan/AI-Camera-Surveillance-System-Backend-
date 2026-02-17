#pragma once

#include <string>
#include <vector>
#include <memory>
#include <functional>
#include <atomic>
#include <chrono>
#include <map> // Added missing include for std::map

// Forward declarations
struct VideoFrame;

// Video frame structure
struct VideoFrame {
    std::vector<uint8_t> data;
    int64_t timestamp;
    int32_t frame_number;
    bool is_key_frame;
    int width;
    int height;
    std::string codec;
    std::string format; // "RGB", "BGR", "YUV", etc.
};

// Video adapter interface
class VideoAdapter {
public:
    struct AdapterConfig {
        std::string source_url;
        std::string protocol; // "rtsp", "rtmp", "usb", "file", "mock", etc.
        int width = 1920;
        int height = 1080;
        int fps = 30;
        std::string codec = "h264";
        int bitrate = 2000000;
        std::map<std::string, std::string> protocol_specific; // Protocol-specific parameters
    };

    using FrameCallback = std::function<void(const VideoFrame&)>;
    using StatusCallback = std::function<void(bool connected, const std::string& message)>;

    virtual ~VideoAdapter() = default;

    // Core interface methods
    virtual bool initialize(const AdapterConfig& config) = 0;
    virtual bool start() = 0;
    virtual void stop() = 0;
    virtual bool isRunning() const = 0;
    virtual bool isConnected() const = 0;
    
    // Callback setters
    virtual void setFrameCallback(FrameCallback callback) = 0;
    virtual void setStatusCallback(StatusCallback callback) = 0;
    
    // Configuration
    virtual AdapterConfig getConfig() const = 0;
    virtual std::string getProtocol() const = 0;
    
    // Statistics
    virtual int64_t getFrameCount() const = 0;
    virtual double getFPS() const = 0;
    virtual std::string getStatus() const = 0;
};

// Factory for creating video adapters
class VideoAdapterFactory {
public:
    static std::unique_ptr<VideoAdapter> createAdapter(const std::string& protocol);
    static std::vector<std::string> getSupportedProtocols();
    static void registerAdapter(const std::string& protocol, 
                               std::function<std::unique_ptr<VideoAdapter>()> factory_func);
    
private:
    static std::map<std::string, std::function<std::unique_ptr<VideoAdapter>()>> adapter_registry_;
}; 