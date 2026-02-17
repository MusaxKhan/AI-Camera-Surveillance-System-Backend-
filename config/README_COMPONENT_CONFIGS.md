# Component-Specific Configuration Files

Each component in the Huvio Video Management System now has its own dedicated configuration file.

## Configuration Files

### 1. `management.json`
**Used by:** Management Component (`management/main.cpp`)

**Contains:**
- Full application configuration
- Database (MongoDB) settings
- Web service configuration
- Recording settings
- Storage (Google Cloud Storage) settings
- Security settings (API keys, JWT secrets)
- All service endpoints (management, stream, ai_receiver, web_service)

**Purpose:** Main control interface that manages all other components

---

### 2. `ai_receiver.json`
**Used by:** AI Receiver Component (`ai_receiver/main.cpp`)

**Contains:**
- AI receiver service configuration (gRPC port 50053, HTTP port 3001)
- Recording settings
- Storage (Google Cloud Storage) settings
- Logging configuration

**Purpose:** Receives video streams from AI models/services

---

### 3. `ingest.json`
**Used by:** Ingest Component (`ingest/main.cpp`)

**Contains:**
- Stream service configuration (gRPC port 50051)
- Default ingest settings (camera ID, stream ID, FPS)
- Source configuration (webcam, file, IP)

**Purpose:** Captures video from sources and sends to stream component

---

### 4. `stream.json`
**Used by:** Stream Component (`stream/main.cpp`)

**Contains:**
- Stream service configuration (gRPC port 50051)
- Recording sink configuration (port 50052)
- Stream manager settings (cleanup intervals, timeouts)
- Active cameras list

**Purpose:** Manages video streams and forwards to recording sink

---

## How It Works

1. **Component Detection:** Each component sets the `CONFIG_FILE` environment variable to its specific config file before loading configuration.

2. **Config Loading Priority:**
   - First: Loads component-specific JSON config file
   - Then: Overrides with GCP Secret Manager secrets (if in GCP environment)
   - Finally: Falls back to environment variables for runtime overrides

3. **GCP Secrets:** All `${VAR_NAME}` variables in config files are automatically loaded from GCP Secret Manager when running in GCP environment.

## Environment Variable Override

You can override the config file location by setting the `CONFIG_FILE` environment variable:

```bash
# Linux/Mac
export CONFIG_FILE=config/custom_management.json
./management/video_management

# Windows PowerShell
$env:CONFIG_FILE="config/custom_management.json"
.\management\video_management.exe
```

## Shared Configuration

All components share the same GCP Secret Manager secrets:
- `video-streaming-mongodb-uri`
- `video-streaming-mongodb-database`
- `video-streaming-services-web-service-api-key`
- `video-streaming-storage-google-cloud-credentials-file`
- `video-streaming-database-mongodb-db-password`
- `video-streaming-security-api-key`
- `video-streaming-security-jwt-secret`

## Migration from Single Config

The original `config.json` file is still available for backward compatibility. Components now use their specific config files by default:

- **Management:** `config/management.json`
- **AI Receiver:** `config/ai_receiver.json`
- **Ingest:** `config/ingest.json` (not yet implemented)
- **Stream:** `config/stream.json` (not yet implemented)

## Benefits

1. **Isolation:** Each component only loads what it needs
2. **Clarity:** Easier to understand what each component requires
3. **Maintainability:** Changes to one component don't affect others
4. **Flexibility:** Easy to customize per-component settings
5. **Security:** Secrets are still centralized in GCP Secret Manager

