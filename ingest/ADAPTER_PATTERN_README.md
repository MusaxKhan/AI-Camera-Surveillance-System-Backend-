# Video Ingest Adapter Pattern

This document describes the adapter pattern implementation for the video ingest component, which allows easy integration of different video sources and protocols.

## Overview

The adapter pattern provides a unified interface for different video sources while allowing each source to implement its own specific logic. This makes it easy to add support for new video protocols without modifying the core ingest logic.

## Architecture

### Core Components

1. **VideoAdapter Interface** (`video_adapter.h`)
   - Defines the common interface for all video adapters
   - Provides methods for initialization, start/stop, frame callbacks, and status monitoring

2. **VideoAdapterFactory** (`video_adapter.h/cpp`)
   - Factory pattern for creating adapters based on protocol
   - Registry system for registering new adapters

3. **VideoFrame Structure** (`video_adapter.h`)
   - Standardized frame format used across all adapters
   - Includes metadata like timestamp, frame number, dimensions, codec, etc.

### Available Adapters

#### 1. Mock Video Adapter (`mock_video_adapter.h/cpp`)
- **Protocol**: `mock`
- **Purpose**: Generates synthetic video frames for testing
- **Features**: 
  - Configurable resolution and FPS
  - Animated patterns with noise
  - No external dependencies
- **Usage**: `--protocol mock --width 640 --height 480 --fps 10`

#### 2. USB Camera Adapter (`usb_video_adapter.h/cpp`)
- **Protocol**: `usb`
- **Purpose**: Captures video from USB cameras
- **Features**:
  - OpenCV-based capture
  - Automatic format conversion (BGR to RGB)
  - Configurable resolution and FPS
- **Dependencies**: OpenCV
- **Usage**: `--protocol usb --source 0 --width 1920 --height 1080`

#### 3. RTSP Video Adapter (`rtsp_video_adapter.h/cpp`)
- **Protocol**: `rtsp`
- **Purpose**: Receives video streams over RTSP protocol
- **Features**:
  - FFmpeg-based streaming
  - Automatic codec detection and decoding
  - Format conversion and scaling
  - Network reconnection handling
- **Dependencies**: FFmpeg (libavformat, libavcodec, libswscale)
- **Usage**: `--protocol rtsp --source rtsp://192.168.1.100:554/stream`

## Usage

### Command Line Interface

The new adapter-based ingest component provides a unified command line interface:

```bash
# Mock adapter (for testing)
./video_ingest_adapter --protocol mock --camera-id test_camera_001 --store-id store_123 --fps 15

# USB camera
./video_ingest_adapter --protocol usb --source 0 --camera-id usb_camera_001 --store-id store_123

# RTSP stream
./video_ingest_adapter --protocol rtsp --source rtsp://192.168.1.100:554/stream --camera-id ip_camera_001

# Help
./video_ingest_adapter --help
```

### Command Line Options

- `--protocol <protocol>`: Video protocol (mock, usb, rtsp, rtmp, file)
- `--source <url>`: Source URL (camera index for USB, URL for RTSP/RTMP, file path for file)
- `--camera-id <id>`: Camera identifier
- `--stream-id <id>`: Stream identifier
- `--store-id <id>`: Store identifier
- `--server <address>`: Stream server address (default: localhost:50051)
- `--width <width>`: Frame width (default: 640)
- `--height <height>`: Frame height (default: 480)
- `--fps <fps>`: Frames per second (default: 10)

## Adding New Adapters

To add support for a new video protocol:

### 1. Create Adapter Class

Create a new adapter class that inherits from `VideoAdapter`:

```cpp
class NewProtocolAdapter : public VideoAdapter {
public:
    NewProtocolAdapter();
    ~NewProtocolAdapter();

    // Implement all virtual methods
    bool initialize(const AdapterConfig& config) override;
    bool start() override;
    void stop() override;
    bool isRunning() const override;
    bool isConnected() const override;
    
    void setFrameCallback(FrameCallback callback) override;
    void setStatusCallback(StatusCallback callback) override;
    
    AdapterConfig getConfig() const override;
    std::string getProtocol() const override;
    
    int64_t getFrameCount() const override;
    double getFPS() const override;
    std::string getStatus() const override;

private:
    // Implementation-specific members
    void processFrames();
    // ... other private methods
};
```

### 2. Implement the Adapter

Implement all the required methods in your `.cpp` file:

```cpp
bool NewProtocolAdapter::initialize(const AdapterConfig& config) {
    config_ = config;
    // Initialize your protocol-specific resources
    return true;
}

bool NewProtocolAdapter::start() {
    if (running_) return true;
    
    running_ = true;
    connected_ = true;
    // Start your frame processing thread
    process_thread_ = std::thread(&NewProtocolAdapter::processFrames, this);
    
    return true;
}

void NewProtocolAdapter::processFrames() {
    while (running_) {
        // Get frame from your protocol
        // Convert to VideoFrame format
        VideoFrame frame;
        frame.data = /* your frame data */;
        frame.timestamp = /* timestamp */;
        frame.frame_number = frame_count_++;
        frame.is_key_frame = /* is key frame */;
        frame.width = config_.width;
        frame.height = config_.height;
        frame.codec = config_.codec;
        frame.format = "RGB";
        
        // Send via callback
        if (frame_callback_) {
            frame_callback_(frame);
        }
    }
}
```

### 3. Register the Adapter

Add your adapter to the registry in `adapter_registry.cpp`:

```cpp
// Register New Protocol Adapter
VideoAdapterFactory::registerAdapter("newprotocol", []() -> std::unique_ptr<VideoAdapter> {
    return std::make_unique<NewProtocolAdapter>();
});
```

### 4. Update Build System

Add your adapter files to `CMakeLists.txt`:

```cmake
add_executable(video_ingest_adapter
    main_adapter.cpp
    frame_sender.cpp
    video_adapter.cpp
    mock_video_adapter.cpp
    usb_video_adapter.cpp
    rtsp_video_adapter.cpp
    new_protocol_adapter.cpp  # Add your new adapter
    ${PROTO_SRCS}
    ${PROTO_HDRS}
)
```

## Benefits

1. **Extensibility**: Easy to add new video protocols without modifying core code
2. **Unified Interface**: All adapters use the same interface and frame format
3. **Testability**: Mock adapter allows testing without real hardware
4. **Maintainability**: Each protocol is isolated in its own adapter
5. **Flexibility**: Can easily switch between different video sources

## Future Adapters

Potential adapters that could be implemented:

- **RTMP Adapter**: For RTMP streams
- **File Adapter**: For reading video files
- **HTTP-FLV Adapter**: For HTTP Live Streaming
- **WebRTC Adapter**: For WebRTC streams
- **NDI Adapter**: For NDI (Network Device Interface) streams
- **SDI Adapter**: For SDI (Serial Digital Interface) capture cards

## Dependencies

- **Core**: C++17, gRPC, Protobuf
- **Mock Adapter**: None (synthetic data)
- **USB Adapter**: OpenCV
- **RTSP Adapter**: FFmpeg (libavformat, libavcodec, libswscale)

## Building

The adapter pattern is built alongside the original ingest component:

```bash
cd ingest/build
cmake ..
cmake --build . --config Release
```

This creates two executables:
- `video_ingest`: Original implementation
- `video_ingest_adapter`: New adapter-based implementation 