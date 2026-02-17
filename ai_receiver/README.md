# AI Model Video Stream Receiver

This component receives video streams from AI models/services via gRPC and integrates with the existing ingest, streaming, and management systems.

## Features

- **Receives AI Model Video Streams**: Accepts gRPC video streams from AI models/services
- **Threshold Value Tracking**: Captures and tracks threshold values from AI models
- **Model Name Identification**: Identifies which AI model/service is sending the stream
- **Frame Retrieval**: Get latest frames via gRPC `GetNextFrame` service
- **Recording Management**: Start/stop recording via HTTP API
- **Full Integration**: Works with existing ingest, streaming, and management components
- **Recording Support**: Automatically records video when recording is active
- **GCS Upload**: Uploads recordings to Google Cloud Storage

## Protocol

Uses `AIModelStreamTransfer.proto` which extends the standard video stream protocol with:
- `threshold_value` (double): Threshold value from the AI model
- `model_name` (string): Name of the AI model/service
- `model_metadata` (map): Additional model-specific metadata

## Building

### 1. Generate Proto Files

```powershell
cd ai_receiver
.\build_proto.bat
```

### 2. Build with CMake

```powershell
cd build
cmake .. -DCMAKE_TOOLCHAIN_FILE=../vcpkg/scripts/buildsystems/vcpkg.cmake -DCMAKE_BUILD_TYPE=Release
cmake --build . --config Release
```

## Running

```powershell
cd ai_receiver\build\Release
.\ai_model_receiver.exe
```

Options:
- `--port <port>`: Server port (default: 50053)
- `--address <address>`: Server address (default: 0.0.0.0:50053)
- `--help, -h`: Show help message

## Default Configuration

- **gRPC Port**: 50053 (different from regular stream server on 50051)
- **HTTP Management Port**: 3001 (different from main management service on 3000)
- **Recording Format**: MP4
- **Storage**: Google Cloud Storage
- **Bucket**: huvio-ai-video-video-streaming-recordings

## Integration Flow

1. **AI Model/Service** → Sends gRPC stream to `ai_model_receiver` (port 50053)
2. **AI Receiver** → Processes frames with threshold and model info
3. **Frame Buffer** → Stores latest frames for retrieval
4. **Recording Manager** → Records video when active (controlled via HTTP API)
5. **Storage Provider** → Uploads to GCS
6. **Management** → Controls recording and monitors status via HTTP API (port 3001)

## API Endpoints

### HTTP Management API (Port 3001)

- `GET /health` - Health check
- `GET /api/ai-model/frame` - Get next frame info
- `POST /api/ai-model/recording/{camera_id}/start` - Start recording
- `POST /api/ai-model/recording/{camera_id}/stop` - Stop recording
- `GET /api/ai-model/recording/{camera_id}/status` - Get recording status

### gRPC Services (Port 50053)

- `AIModelFrameStream::SendFrames` - Receive frames from AI model
- `AIModelVideoStreamService::GetNextFrame` - Retrieve latest frame

## Example Usage

An AI model service would connect like this:

```python
import grpc
from AIModelStreamTransfer_pb2_grpc import AIModelFrameStreamStub
from AIModelStreamTransfer_pb2 import AIModelFrameChunk

channel = grpc.insecure_channel('localhost:50053')
stub = AIModelFrameStreamStub(channel)

# Create frame chunk with AI model info
frame_chunk = AIModelFrameChunk(
    frame_data=frame_bytes,
    camera_id="camera_001",
    store_id="store_001",
    model_name="yolo_v8",
    threshold_value=0.75,
    width=640,
    height=480,
    timestamp=timestamp
)

# Send frames
stub.SendFrames(iter([frame_chunk]))
```

## Differences from Regular Stream Server

- **Port**: 50053 (vs 50051 for regular streams)
- **Protocol**: `AIModelStreamTransfer` (vs `VideoStreamTransfer`)
- **Additional Fields**: `threshold_value`, `model_name`, `model_metadata`
- **Purpose**: Specifically for AI model video streams

