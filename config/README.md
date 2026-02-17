# Configuration Files

This directory contains configuration files for the Huvio Video Management System.

## Files

- `config.json.example` - Example configuration file with all available settings

## Usage

1. Copy the example file to create your configuration:
   ```bash
   cp config/config.json.example config/config.json
   ```

2. Edit `config/config.json` with your actual values:
   - Update base URLs for your environment
   - Set storage provider credentials
   - Configure recording settings
   - Set buffer sizes and other parameters

3. The system will automatically load `config/config.json` if it exists.

## Configuration Priority

Configuration is loaded in the following priority order (highest to lowest):

1. **GCP Secret Manager** (when running in GCP cloud environment)
2. **Environment Variables** (e.g., `export RECORDING_DURATION_SECONDS=60`)
3. **JSON Config File** (`config/config.json`)
4. **.env File** (`devops/management.env`)
5. **Default Values** (hardcoded fallbacks)

## Configuration Values

### Recording Settings

- `recording.pre_recording_buffer_seconds` - Buffer size for pre-recording (default: 5 seconds)
- `recording.duration_seconds` - Recording duration (default: 30 seconds)
- `recording.output_format` - Output format: "mp4", "mjpg", "raw" (default: "mp4")
- `recording.video_quality` - Video quality 0-100 (default: 80)
- `recording.frame_rate` - FPS for recording (default: 25)
- `recording.codec` - Video codec: "h264", "mjpg" (default: "h264")

### Service URLs

- `services.management.base_url` - Management service base URL
- `services.stream.base_url` - Stream service base URL
- `services.ai_receiver.base_url` - AI Receiver service base URL
- `services.ai_receiver.grpc_url` - AI Receiver gRPC URL
- `services.web_service.base_url` - Web service base URL

### Storage Provider (Google Cloud Storage Only)

- `storage.google_cloud.bucket_name` - GCS bucket name
- `storage.google_cloud.project_id` - GCP project ID
- `storage.google_cloud.credentials_file` - Path to credentials file (empty = use ADC)
- `storage.google_cloud.region` - GCS region (optional)

### Database

- `database.mongodb.uri` - MongoDB connection URI (can use `<db_password>` placeholder)
- `database.mongodb.database` - MongoDB database name
- `database.mongodb.db_password` - MongoDB password (will replace `<db_password>` in URI)

## Environment Variables

You can also set configuration via environment variables using dot-notation converted to uppercase with underscores:

- `RECORDING_PRE_RECORDING_BUFFER_SECONDS=10`
- `RECORDING_DURATION_SECONDS=60`
- `SERVICES_MANAGEMENT_BASE_URL=https://video.management.huvio.ai`
- `STORAGE_GOOGLE_CLOUD_BUCKET_NAME=my-bucket`
- `STORAGE_GOOGLE_CLOUD_PROJECT_ID=my-project`
- `STORAGE_GOOGLE_CLOUD_CREDENTIALS_FILE=/path/to/credentials.json` (optional, empty = use ADC)

## Security

**Important:** Never commit `config.json` with actual secrets to version control!

- Use `config.json.example` as a template
- Add `config/config.json` to `.gitignore`
- Store secrets in:
  - GCP Secret Manager (for cloud deployments)
  - Environment variables (for local development)
  - CI/CD secret management systems

## Example

```json
{
  "recording": {
    "pre_recording_buffer_seconds": 5,
    "duration_seconds": 30,
    "output_format": "mp4",
    "frame_rate": 25
  },
  "services": {
    "management": {
      "base_url": "https://video.management.huvio.ai",
      "port": 8080
    }
  },
  "storage": {
    "provider": "google_cloud",
    "google_cloud": {
      "bucket_name": "my-bucket",
      "project_id": "my-project"
    }
  }
}
```

