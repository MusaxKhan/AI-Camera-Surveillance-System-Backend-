# Environment Variables for Configuration

This document explains how to use environment variables to populate secret values in `config.json`.

## Setup

1. Copy the example environment file:
   ```bash
   cp config/.env.example config/.env
   ```

2. Edit `config/.env` with your actual secret values:
   ```bash
   DATABASE_MONGODB_DB_PASSWORD=your-actual-password
   SERVICES_WEB_SERVICE_API_KEY=your-api-key
   ```

3. **Important**: Add `config/.env` to `.gitignore` to prevent committing secrets:
   ```
   config/.env
   ```

4. Load the environment variables before running the application:
   ```bash
   # Linux/Mac
   export $(cat config/.env | xargs)
   
   # Windows PowerShell
   Get-Content config/.env | ForEach-Object {
       if ($_ -match '^([^#][^=]+)=(.*)$') {
           [Environment]::SetEnvironmentVariable($matches[1], $matches[2], 'Process')
       }
   }
   ```

## Environment Variables

### MongoDB
- `DATABASE_MONGODB_DB_PASSWORD` - MongoDB Atlas password (replaces `<db_password>` in URI)

### Web Service
- `SERVICES_WEB_SERVICE_API_KEY` - API key for web service authentication

### Google Cloud Storage
- `STORAGE_GOOGLE_CLOUD_CREDENTIALS_FILE` - Path to GCS credentials file (optional, empty = use ADC)

### Security
- `SECURITY_API_KEY` - API key for service authentication
- `SECURITY_JWT_SECRET` - JWT secret for token signing

## How It Works

1. **Priority Order**:
   - Environment variables (highest priority)
   - Config file values
   - Default values (lowest priority)

2. **Password Substitution**:
   - The MongoDB URI in `config.json` can contain `<db_password>` placeholder
   - The system automatically replaces it with `DATABASE_MONGODB_DB_PASSWORD` environment variable
   - Or uses `database.mongodb.db_password` from config if env var is not set

3. **Environment Variable Expansion**:
   - Config values can reference environment variables using `${VAR_NAME}` syntax
   - Example: `"api_key": "${SERVICES_WEB_SERVICE_API_KEY}"`

## Example Usage

### config.json
```json
{
  "database": {
    "mongodb": {
      "uri": "mongodb+srv://user:<db_password>@host...",
      "db_password": "${DATABASE_MONGODB_DB_PASSWORD}"
    }
  },
  "services": {
    "web_service": {
      "api_key": "${SERVICES_WEB_SERVICE_API_KEY}"
    }
  }
}
```

### .env
```bash
DATABASE_MONGODB_DB_PASSWORD=actual-password-123
SERVICES_WEB_SERVICE_API_KEY=your-api-key-here
```

### Result
- `<db_password>` in URI is replaced with `actual-password-123`
- `api_key` in config is replaced with the API key value

## Security Best Practices

1. **Never commit `.env` file** - Add to `.gitignore`
2. **Use `.env.example`** - Template without actual secrets
3. **Use GCP Secret Manager** - For production cloud deployments
4. **Rotate secrets regularly** - Update passwords and API keys periodically
5. **Use different values** - Different secrets for dev/staging/production

## Production Deployment

For production, use one of these methods:

1. **GCP Secret Manager** (recommended for GCP):
   ```bash
   gcloud secrets create database-mongodb-db-password --data-file=-
   ```

2. **Environment Variables** (Cloud Run, GKE, etc.):
   - Set in deployment configuration
   - Use secret management in your platform

3. **Kubernetes Secrets**:
   ```yaml
   apiVersion: v1
   kind: Secret
   metadata:
     name: video-management-secrets
   data:
     DATABASE_MONGODB_DB_PASSWORD: <base64-encoded>
   ```

