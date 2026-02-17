# AI Model Receiver API Reference

## HTTP Management API (Port 3001)

### Health Check
```http
GET /health
```

**Response:**
```json
{
  "status": "healthy",
  "service": "ai_model_receiver"
}
```

### Start Recording
```http
POST /api/ai-model/recording/{camera_id}/start
```

**Example:**
```bash
curl -X POST http://localhost:3001/api/ai-model/recording/camera_001/start
```

**Response:**
```json
{
  "success": true,
  "message": "Recording started",
  "camera_id": "camera_001"
}
```

### Stop Recording
```http
POST /api/ai-model/recording/{camera_id}/stop
```

**Example:**
```bash
curl -X POST http://localhost:3001/api/ai-model/recording/camera_001/stop
```

**Response:**
```json
{
  "success": true,
  "message": "Recording stopped",
  "camera_id": "camera_001"
}
```

### Get Recording Status
```http
GET /api/ai-model/recording/{camera_id}/status
```

**Example:**
```bash
curl http://localhost:3001/api/ai-model/recording/camera_001/status
```

**Response:**
```json
{
  "success": true,
  "camera_id": "camera_001",
  "status": "recording",
  "is_recording": true
}
```

## gRPC Services (Port 50053)

### SendFrames - Receive AI Model Video Stream

**Service:** `AIModelFrameStream::SendFrames`

**Request:** Stream of `AIModelFrameChunk`

**Response:** `AIModelControlResponse`

**AIModelFrameChunk Fields:**
- `frame_data` (bytes): Video frame data
- `timestamp` (int64): Frame timestamp
- `camera_id` (string): Camera identifier
- `model_name` (string): AI model name
- `threshold_value` (double): Threshold value from AI model
- `width`, `height` (int32): Frame dimensions
- Additional standard fields

### GetNextFrame - Retrieve Latest Frame

**Service:** `AIModelVideoStreamService::GetNextFrame`

**Request:** `Empty`

**Response:** `AIModelFrameResponse`

**AIModelFrameResponse Fields:**
- `frame_bytes` (bytes): JPEG encoded frame
- `frame_number` (int32): Frame number
- `camera_id` (string): Camera identifier
- `model_name` (string): AI model name
- `threshold_value` (double): Threshold value

## Example Usage

### Python Client Example

```python
import grpc
from AIModelStreamTransfer_pb2_grpc import AIModelFrameStreamStub, AIModelVideoStreamServiceStub
from AIModelStreamTransfer_pb2 import AIModelFrameChunk, Empty

# Connect to AI receiver
channel = grpc.insecure_channel('localhost:50053')

# Send frames from AI model
frame_stub = AIModelFrameStreamStub(channel)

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

response = frame_stub.SendFrames(iter([frame_chunk]))

# Get latest frame
video_stub = AIModelVideoStreamServiceStub(channel)
frame_response = video_stub.GetNextFrame(Empty())
print(f"Frame from model: {frame_response.model_name}, threshold: {frame_response.threshold_value}")
```

### HTTP API Example

```bash
# Start recording
curl -X POST http://localhost:3001/api/ai-model/recording/camera_001/start

# Check status
curl http://localhost:3001/api/ai-model/recording/camera_001/status

# Stop recording
curl -X POST http://localhost:3001/api/ai-model/recording/camera_001/stop
```


