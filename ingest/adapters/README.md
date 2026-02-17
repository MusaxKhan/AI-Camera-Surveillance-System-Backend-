# Video Adapters

This folder contains the adapter pattern implementation for the video ingest component.

## Structure

```
adapters/
├── include/           # Header files
│   ├── video_adapter.h           # Base adapter interface
│   ├── mock_video_adapter.h      # Mock adapter for testing
│   ├── usb_video_adapter.h       # USB camera adapter
│   └── rtsp_video_adapter.h      # RTSP stream adapter
├── src/               # Source files
│   ├── video_adapter.cpp         # Base adapter implementation
│   ├── mock_video_adapter.cpp    # Mock adapter implementation
│   ├── usb_video_adapter.cpp     # USB adapter implementation
│   ├── rtsp_video_adapter.cpp    # RTSP adapter implementation
│   └── adapter_registry.cpp      # Adapter factory and registry
├── CMakeLists.txt     # Build configuration
└── README.md          # This file
```

## Available Adapters

### 1. Mock Video Adapter
- **Protocol**: `mock`
- **Purpose**: Generates synthetic video frames for testing
- **Dependencies**: None
- **Status**: ✅ Active

### 2. USB Video Adapter
- **Protocol**: `usb`
- **Purpose**: Captures video from USB cameras
- **Dependencies**: OpenCV
- **Status**: 🔧 Ready for implementation

### 3. RTSP Video Adapter
- **Protocol**: `rtsp`
- **Purpose**: Receives video streams over RTSP protocol
- **Dependencies**: FFmpeg
- **Status**: 🔧 Ready for implementation

## Adding New Adapters

To add a new video adapter:

1. **Create Header File** (`include/new_protocol_adapter.h`):
   ```cpp
   #pragma once
   #include "video_adapter.h"
   
   class NewProtocolAdapter : public VideoAdapter {
   public:
       // Implement all virtual methods
   };
   ```

2. **Create Source File** (`src/new_protocol_adapter.cpp`):
   ```cpp
   #include "../include/new_protocol_adapter.h"
   
   // Implement all methods
   ```

3. **Register in Registry** (`src/adapter_registry.cpp`):
   ```cpp
   VideoAdapterFactory::registerAdapter("newprotocol", []() -> std::unique_ptr<VideoAdapter> {
       return std::make_unique<NewProtocolAdapter>();
   });
   ```

4. **Update Build System** (`CMakeLists.txt`):
   ```cmake
   add_library(video_adapters STATIC
       src/video_adapter.cpp
       src/mock_video_adapter.cpp
       src/new_protocol_adapter.cpp  # Add your adapter
       src/adapter_registry.cpp
   )
   ```

## Building

The adapters are built as a static library and linked with the main ingest component:

```bash
cd ingest/build
cmake ..
cmake --build . --config Release
```

## Usage

```bash
# Use mock adapter
./video_ingest_adapter.exe --protocol mock --camera-id test_camera_001

# Use USB adapter (when implemented)
./video_ingest_adapter.exe --protocol usb --source 0 --camera-id usb_camera_001

# Use RTSP adapter (when implemented)
./video_ingest_adapter.exe --protocol rtsp --source rtsp://192.168.1.100:554/stream
```

## Benefits of This Structure

1. **Modularity**: Each adapter is self-contained
2. **Extensibility**: Easy to add new protocols
3. **Maintainability**: Clear separation of concerns
4. **Testability**: Mock adapter for testing without hardware
5. **Reusability**: Adapters can be used in other components 