# Adapters CMakeLists.txt
# This file manages the video adapter library

# Create adapter library
add_library(video_adapters STATIC
    src/video_adapter.cpp
    src/mock_video_adapter.cpp
    src/adapter_registry.cpp
    src/usb_video_adapter.cpp  # Enabled - OpenCV is available
    src/rtmp_video_adapter.cpp # New RTMP adapter
    src/file_video_adapter.cpp # New File adapter
    # src/rtsp_video_adapter.cpp # Disabled for testing - requires FFmpeg
)

# Set include directories for the adapter library
target_include_directories(video_adapters PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# Set C++ standard
set_target_properties(video_adapters PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
)

# Link libraries for adapters
find_package(OpenCV REQUIRED)
target_link_libraries(video_adapters
    ${OpenCV_LIBS}  # OpenCV for USB and File adapters
    # FFmpeg for RTMP and RTSP adapters (will be added when FFmpeg is available)
)

# Export the library for use by parent CMakeLists.txt
set(VIDEO_ADAPTERS_LIB video_adapters PARENT_SCOPE) 