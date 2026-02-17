# Video Streaming System

A comprehensive video streaming system with three main components: Video Ingest/Transcoder, Frame API, and Control Interface.


## Architecture

```
┌─────────────────┐    ┌─────────────────┐    ┌─────────────────┐
│     Ingest      │    │     Stream      │    │   Management    │
│   / Transcoder  │    │   (gRPC Server) │    │   (Crow Web)    │
│                 │    │                 │    │                 │
│ • Video Capture │───▶│ • Frame Storage │◀───│ • HTTP API      │
│ • FFmpeg Encode │    │ • Stream Mgmt   │    │ • MongoDB       │
│ • gRPC Client   │    │ • gRPC Services │    │ • Web UI        │
└─────────────────┘    └─────────────────┘    └─────────────────┘
```

## Components

### 1. Ingest (`ingest/`)
- **Technology**: C++ + FFmpeg + OpenCV
- **Purpose**: Captures video from webcam or file, encodes using FFmpeg, and streams via gRPC
- **Features**:
  - Multi-source video capture (webcam, file)
  - Hardware-accelerated encoding (H.264, H.265, VP9)
  - Configurable quality and bitrate
  - Real-time streaming to Stream API

### 2. Stream (`stream/`)
- **Technology**: gRPC with streaming FrameChunk
- **Purpose**: Receives, stores, and distributes video frames
- **Features**:
  - Bidirectional streaming support
  - Frame buffering with circular buffer
  - Stream management and statistics
  - Multiple concurrent streams
  - VideoStreamService for frame retrieval

### 3. Management (`management/`)
- **Technology**: Crow web framework
- **Purpose**: HTTP API for stream management and MongoDB integration
- **Features**:
  - RESTful API endpoints
  - Stream control (start/stop/pause/resume)
  - Database operations
  - Real-time status monitoring

### 4. Tools (`tools/`)
- **Technology**: Python
- **Purpose**: Configuration and utility scripts
- **Features**:
  - External service configuration (Wasabi storage)
  - System setup and validation
  - Integration testing
  - Utility functions

## Prerequisites

### System Requirements
- Linux/Windows with C++17 support
- CMake 3.16+
- OpenCV 4.x
- FFmpeg development libraries
- gRPC and Protobuf
- MongoDB (optional, for database features)
- Crow web framework
- libcurl (for web service integration)

### Dependencies Installation

#### **Python Dependencies**
```bash
# Automated installation (recommended)
python tools/install_dependencies.py

# Manual installation
pip install -r tools/requirements.txt

# Or install individually
pip install requests grpcio grpcio-tools Flask Flask-CORS protobuf
```

**Note**: The current MongoDB client is a mock implementation for development. For production use, install the MongoDB C++ driver.

#### Ubuntu/Debian
```bash
# System packages
sudo apt update
sudo apt install build-essential cmake pkg-config
sudo apt install libopencv-dev libavcodec-dev libavformat-dev libavutil-dev libswscale-dev libswresample-dev
sudo apt install libgrpc++-dev libprotobuf-dev protobuf-compiler-grpc
sudo apt install libssl-dev libcurl4-openssl-dev

# Crow (header-only)
git clone https://github.com/CrowCpp/Crow.git
sudo cp -r Crow/include/crow /usr/local/include/
```

#### Windows (with vcpkg)
```bash
vcpkg install opencv4[core,imgproc,highgui]
vcpkg install ffmpeg
vcpkg install grpc
vcpkg install crow
vcpkg install curl
```

## Building

### 1. Generate Protocol Buffers
```bash
# Generate gRPC and protobuf files
protoc --cpp_out=. --grpc_out=. --plugin=protoc-gen-grpc=`which grpc_cpp_plugin` VideoStreamTransfer.proto
```

### 2. Build Components

#### Ingest
```bash
cd ingest
mkdir build && cd build
cmake ..
make -j$(nproc)
```

#### Stream
```bash
cd stream
mkdir build && cd build
cmake ..
make -j$(nproc)
```

#### Management
```bash
cd management
mkdir build && cd build
cmake ..
make -j$(nproc)
```

## Running

### 1. Start Stream Server
```bash
cd stream/build
./stream [port]
# Default: localhost:50051
```

### 2. Start Management
```bash
cd management/build
./management --frame-api localhost:50051 --port 8080
```

### 3. Start Ingest
```bash
cd ingest/build
./ingest
```

## API Endpoints

### Stream Management
- `GET /api/streams` - List all streams
- `GET /api/streams/{id}/status` - Get stream status
- `POST /api/streams/{id}/start` - Start stream
- `POST /api/streams/{id}/stop` - Stop stream
- `POST /api/streams/{id}/pause` - Pause stream
- `POST /api/streams/{id}/resume` - Resume stream

### Video Metadata Management
- `POST /api/video-metadata` - Create new video metadata
- `GET /api/video-metadata` - List all video metadata
- `GET /api/video-metadata/{id}` - Get video metadata by ID
- `GET /api/video-metadata/camera/{camera_id}` - Get metadata by camera ID
- `PUT /api/video-metadata/{id}` - Update video metadata
- `DELETE /api/video-metadata/{id}` - Delete video metadata

### Web Service Integration
- `GET /api/web-service/info` - Get web service configuration info
- `GET /api/web-service/{endpoint}` - Call external web service (GET)
- `POST /api/web-service/{endpoint}` - Call external web service (POST)
- `PUT /api/web-service/{endpoint}` - Call external web service (PUT)
- `DELETE /api/web-service/{endpoint}` - Call external web service (DELETE)

### Camera Settings Management
- `GET /api/camera-settings` - List all camera settings (from web service)
- `GET /api/camera-settings/enabled` - List enabled cameras only (from web service)
- `GET /api/camera-settings/{id}` - Get camera settings by ID (from web service)
- `POST /api/camera-settings/sync` - Sync camera settings from web service
- `POST /api/camera-settings/{id}/test` - Test camera connection

### Database Operations
- `GET /api/db/streams` - List all database records
- `GET /api/db/streams/{id}` - Get database record
- `PUT /api/db/streams/{id}` - Update database record
- `DELETE /api/db/streams/{id}` - Delete database record

### Health Check
- `GET /health` - Service health status

### gRPC Services
- `FrameStream` - Video frame streaming (bidirectional and unidirectional)
- `StreamController` - Stream management and control
- `VideoStreamService` - Simple frame retrieval service
  - `GetNextFrame(Empty) returns (FrameResponse)` - Get next available frame

### Video Metadata Management
The control interface now supports video metadata management with the following features:
- **Camera ID tracking** - Associate metadata with specific cameras
- **Subscription status** - Track active/inactive subscriptions
- **UUID-based metadata IDs** - Unique identifiers for each metadata record
- **MongoDB storage** - Persistent storage in `video_metadata` collection
- **CRUD operations** - Create, read, update, delete metadata records

### Web Service Integration
The control interface can call external web services:
- **HTTP client** - Built with libcurl for robust HTTP requests
- **Configurable endpoints** - Support for custom base URLs and API keys
- **Multiple HTTP methods** - GET, POST, PUT, DELETE support
- **SSL/TLS support** - Secure communication with external services
- **Timeout handling** - Configurable request timeouts
- **Error handling** - Comprehensive error reporting

### Camera Settings Management
The control interface supports surveillance camera settings management:
- **Web service integration** - Camera settings retrieved from external API service
- **Metadata caching** - Camera settings stored in MongoDB metadata collection for fast access
- **Camera configuration** - IP address, port, protocol, credentials stored in `setting` field
- **Stream parameters** - Resolution, FPS, codec, stream path from web service
- **Connection testing** - Test camera connectivity and response time
- **Multiple protocols** - RTSP, HTTP, RTMP support
- **Camera status** - Enable/disable cameras, track connection status
- **Real-time streaming** - Live video stream management with OpenCV
- **Settings synchronization** - Sync camera settings from external web service to metadata collection
- **Fallback mechanism** - Uses cached metadata first, falls back to web service if needed
- **Clean data structure** - Uses `setting` field instead of `additional_data` for camera configuration

### Recording Management
The control interface supports automated video recording triggered by theft notifications:
- **Configurable recording duration** - Default 30 seconds, adjustable via API
- **Theft notification integration** - Start recording based on theft alerts
- **Multiple storage providers** - AWS S3, Azure Blob, Google Cloud, Wasabi Cloud Storage, Local File System
- **Automatic upload** - Recordings automatically uploaded to configured storage
- **Recording status tracking** - Monitor active recordings and elapsed time
- **Flexible configuration** - Video quality, format, codec, frame rate settings
- **Storage provider interface** - Easy to switch between cloud providers
- **Local file management** - Automatic cleanup after successful upload

## Configuration

### Video Ingest Configuration
```cpp
VideoCapturer::CaptureConfig capture_config;
capture_config.width = 1920;
capture_config.height = 1080;
capture_config.fps = 30;
capture_config.input_source = "0"; // 0 for webcam, or file path

VideoTranscoder::TranscodeConfig transcode_config;
transcode_config.codec = "h264";
transcode_config.bitrate = 2000000; // 2Mbps
transcode_config.quality = 23;
```

### Frame API Configuration
```cpp
// Server address and buffer sizes
std::string server_address = "0.0.0.0:50051";
size_t buffer_size = 100; // frames per stream
```

### Control Interface Configuration
```cpp
std::string frame_api_address = "localhost:50051";
std::string mongodb_host = "localhost";
int mongodb_port = 27017;
std::string mongodb_database = "video_streams";
int web_port = 8080;
```

## Usage Examples

### Start a Video Stream
```bash
# Start webcam stream
curl -X POST "http://localhost:8080/api/streams/webcam1/start"

# Start with parameters
curl -X POST "http://localhost:8080/api/streams/webcam1/start?width=1280&height=720&fps=30"
```

### Get Stream Status
```bash
curl "http://localhost:8080/api/streams/webcam1/status"
```

### List All Streams
```bash
curl "http://localhost:8080/api/streams"
```

### Video Metadata Management (use port 3000 for getting data from management componenet, and 3000 for getting directly from mock_api_server.py)

```bash
# 1️⃣ Health check
curl.exe --% "http://localhost:3030/health"

# 2️⃣ Get all cameras
curl.exe --% "http://localhost:3030/api/camera"

# 3️⃣ Get a specific camera
curl.exe --% "http://localhost:3030/api/camera/camera_001"

# 4️⃣ Add a new camera
curl.exe --% -X POST "http://localhost:3030/api/camera" -H "Content-Type: application/json" -d "{\"camera_id\":\"camera_003\",\"name\":\"Garage Camera\",\"ip_address\":\"192.168.1.12\",\"port\":8080,\"protocol\":\"rtsp\"}"

# 5️⃣ Update an existing camera
curl.exe --% -X PUT "http://localhost:3030/api/camera/camera_001" -H "Content-Type: application/json" -d "{\"ip_address\": \"192.168.1.20\", \"fps\": 30, \"threshold\": 90}"

# 6️⃣ Test camera connection
curl.exe --% -X POST "http://localhost:3030/api/camera/camera_001/test"

# 7️⃣ Add new subscription
curl.exe --% -X POST "http://localhost:3030/api/subscription" -H "Content-Type: application/json" -d "{\"customer_id\": \"cust_003\", \"plan\": \"standard\", \"status\": \"active\", \"cameras\": [\"camera_003\"]}"

# 8️⃣ Add video metadata (the new part)
curl.exe --% -X POST "http://localhost:3030/api/video-metadata" -H "Content-Type: application/json" -d "{\"camera_id\": \"camera_001\", \"subscription_active\": true, \"settings\": {\"location\": \"Main Building\", \"recording\": true}}"

# 9️⃣ Trigger threshold event
curl.exe --% -X POST "http://localhost:3030/api/threshold_met/camera_001"

# 🔟 Trigger alert
curl.exe --% -X POST "http://localhost:3030/api/alert/camera_001"

# 1️⃣1️⃣ Check all endpoints
curl.exe --% "http://localhost:3030/api/status" **************

# Add subscription
curl.exe --% -X POST "http://localhost:3030/api/subscription" -H "Content-Type: application/json" -d "{\"subscription_id\": \"sub_001\", \"customer_id\": \"cust_001\", \"plan\": \"premium\", \"status\": \"active\", \"start_date\": \"2025-10-10\", \"end_date\": \"2026-10-10\", \"cameras\": [\"camera_001\", \"camera_002\"], \"features\": [\"motion_detection\", \"recording\"]}"

# Delete a camera
curl.exe --% -X DELETE "http://localhost:3030/api/camera/camera_003"

# Delete a subscription
curl.exe --% -X DELETE "http://localhost:3030/api/subscription/10926fb1-ff29-493a-ab9e-a26833fe02da"


# Create video metadata
curl -X POST http://localhost:8080/api/video-metadata \
  -H "Content-Type: application/json" \
  -d '{
    "camera_id": "camera_001",
    "subscription_active": true,
    "stream_id": "stream_001",
    "setting": {
      "location": "Building A",
      "resolution": "1920x1080"
    }
  }'

# Get all video metadata
curl http://localhost:8080/api/video-metadata

# Update metadata
curl -X PUT http://localhost:8080/api/video-metadata/uuid-1234567890 \
  -H "Content-Type: application/json" \
  -d '{
    "subscription_active": false,
    "setting": {
      "location": "Building B",
      "updated": true
    }
  }'

### Web Service Integration
```bash
# Get web service configuration
curl http://localhost:8080/api/web-service/info

# Call external web service
curl -X POST http://localhost:8080/api/web-service/users \
  -H "Content-Type: application/json" \
  -d '{"name": "John Doe", "email": "john@example.com"}'

# Call external API with GET
curl http://localhost:8080/api/web-service/status
```

### Camera Settings Management
```bash
# Sync camera settings from web service to metadata collection
curl -X POST http://localhost:8080/api/camera-settings/sync

# Get all camera settings (from metadata collection, fallback to web service)
curl http://localhost:8080/api/camera-settings

# Get enabled cameras only (from metadata collection, filtered by subscription_active)
curl http://localhost:8080/api/camera-settings/enabled

# Get specific camera settings (from metadata collection, fallback to web service)
curl http://localhost:8080/api/camera-settings/camera_001

# Test camera connection (uses metadata collection for connection details)
curl -X POST http://localhost:8080/api/camera-settings/camera_001/test

### Recording Management
```bash
# Configure recording settings
curl -X POST http://localhost:3000/api/recording/configure \
  -H "Content-Type: application/json" \
  -d '{
    "recording_duration_seconds": 45,
    "output_format": "mp4",
    "video_quality": 85,
    "frame_rate": 30,
    "codec": "h264"
  }'

# Configure storage provider (Wasabi example)
curl -X POST http://localhost:3000/api/recording/storage/configure \
  -H "Content-Type: application/json" \
  -d '{
    "provider": "wasabi",
    "bucket_name": "security-recordings",
    "region": "us-east-1",
    "access_key": "your-wasabi-access-key",
    "secret_key": "your-wasabi-secret-key",
    "endpoint": "https://s3.us-east-1.wasabisys.com"
  }'

# Start recording with theft notification
curl -X POST http://localhost:3000/api/recording/camera_001/start \
  -H "Content-Type: application/json" \
  -d '{
    "theft_notification_id": "theft_alert_001"
  }'

# Get recording status
curl http://localhost:3000/api/recording/camera_001/status

# Get all recording status
curl http://localhost:3000/api/recording/status

# Stop recording
curl -X POST http://localhost:3000/api/recording/camera_001/stop
```

### Storage Provider Configuration Examples

#### Wasabi Cloud Storage
```json
{
  "provider": "wasabi",
  "bucket_name": "security-recordings",
  "region": "us-east-1",
  "access_key": "your-wasabi-access-key",
  "secret_key": "your-wasabi-secret-key",
  "endpoint": "https://s3.us-east-1.wasabisys.com"
}
```

#### AWS S3
```json
{
  "provider": "aws_s3",
  "bucket_name": "security-recordings",
  "region": "us-east-1",
  "access_key": "your-access-key",
  "secret_key": "your-secret-key"
}
```

#### Azure Blob Storage
```json
{
  "provider": "azure_blob",
  "container_name": "security-recordings",
  "connection_string": "your-connection-string"
}
```

#### Google Cloud Storage
```json
{
  "provider": "google_cloud",
  "bucket_name": "security-recordings",
  "project_id": "your-project-id",
  "credentials_file": "/path/to/credentials.json"
}
```

#### Local File System
```json
{
  "provider": "local_file",
  "base_path": "/path/to/recordings"
}
```

## Testing

### Full System Test (Recommended)
Run the complete video streaming system with all components:

```bash
# Automated full system test
./run_system_test.sh      # Linux/Mac
run_system_test.bat       # Windows
python run_system_test.py # Direct Python execution

# Manual step-by-step testing
# See test_run/FULL_SYSTEM_TEST_GUIDE.md for detailed instructions
```

### Test Videos
The system includes comprehensive test video support for testing the video manager:

```bash
# Generate test videos using FFmpeg
cd test_videos
./generate_test_videos.sh  # Linux/Mac
./generate_test_videos.bat # Windows

# Download sample videos
python download_sample_video.py

# Run comprehensive tests with video
python test_video_manager.py --video-source generate
python test_video_manager.py --video-source test_videos/color_bars.mp4
```

### Individual Component Tests
```bash
# Test all endpoints
python test/test_management.py

# Test recording functionality
python test/test_recording.py

# Test specific functionality
python test/test_mock_api.py
```

### Recording Tests
The recording test suite covers:
- Recording configuration (duration, quality, format)
- Storage provider configuration (AWS S3, Azure, Google Cloud, Wasabi, Local)
- Start/stop recording workflows
- Recording status monitoring
- Complete recording workflow with theft notifications

### Wasabi Configuration
```bash
# Set environment variables
export WASABI_BUCKET_NAME=security-recordings
export WASABI_REGION=us-east-1
export WASABI_ACCESS_KEY=your-access-key
export WASABI_SECRET_KEY=your-secret-key
export WASABI_ENDPOINT=https://s3.us-east-1.wasabisys.com

# Configure Wasabi storage
python tools/configure_wasabi.py

# Test Wasabi integration
cd test/management
build_wasabi_test.bat
Release\test_wasabi_provider.exe
```

**📖 For detailed Wasabi integration documentation, see [docs/WASABI_INTEGRATION.md](docs/WASABI_INTEGRATION.md)**

## Development

### Adding New Codecs
1. Update `VideoStreamTransfer.proto` with new codec options
2. Modify `video_transcoder.cpp` to support new codec
3. Update configuration handling

### Adding New API Endpoints
1. Add route in `api_controller.cpp`
2. Implement handler method
3. Update documentation

### Extending Stream Management
1. Add new actions to `StreamControl` enum in proto
2. Implement in `stream_controller.cpp`
3. Add corresponding API endpoints

## Troubleshooting

### Common Issues

1. **gRPC Connection Failed**
   - Check if Frame API server is running
   - Verify port configuration
   - Check firewall settings

2. **FFmpeg Encoding Errors**
   - Verify FFmpeg installation
   - Check codec support
   - Adjust quality/bitrate settings

3. **OpenCV Camera Access**
   - Check camera permissions
   - Verify camera index
   - Test with `v4l2-ctl --list-devices`

4. **MongoDB Connection**
   - Verify MongoDB service is running
   - Check connection string
   - Verify database permissions

### Debug Mode
Compile with debug flags:
```bash
cmake -DCMAKE_BUILD_TYPE=Debug ..
```

## License

This project is licensed under the Apache License 2.0.

## Contributing

1. Fork the repository
2. Create a feature branch
3. Make your changes
4. Add tests if applicable
5. Submit a pull request

## Support

For issues and questions:
- Check the troubleshooting section
- Review the API documentation
- Open an issue on GitHub


## Basic implementations: (Sum-up)

First run stream
```bash
cd stream
.\build\Release\simple_stream_server.exe
```

Then run management in a seperate terminal
```bash
cd management
.\build\Release\video_management.exe
```

Then run ingest in a different terminal
```bash
cd ingest
```
-> For capturing frames from webcam
```bash
.\build\Release\video_ingest.exe --source-type webcam --source 0 # webcam settings is also set by default
```

-> For capturing frames from .mp4 file
```bash
.\build\Release\video_ingest.exe --source-type file --source video.mp4
```

-> For capturing frames from ip camera
```bash
.\build\Release\video_ingest.exe --source-type ip --source rtsp://192.168.1.100:554/stream
```
