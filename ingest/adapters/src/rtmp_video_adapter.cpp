#include "../include/rtmp_video_adapter.h"
#include <iostream>
#include <chrono>
#include <thread>

// FFmpeg includes
extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <libavutil/imgutils.h>
}

RTMPVideoAdapter::RTMPVideoAdapter()
    : format_ctx_(nullptr)
    , codec_ctx_(nullptr)
    , frame_(nullptr)
    , packet_(nullptr)
    , sws_ctx_(nullptr)
    , video_stream_index_(-1)
    , ffmpeg_initialized_(false)
    , running_(false)
    , connected_(false)
    , frame_count_(0)
    , current_fps_(0.0)
    , last_frame_count_(0) {
    
    // Initialize FFmpeg
    ffmpeg_initialized_ = setupFFmpeg();
    if (!ffmpeg_initialized_) {
        std::cerr << "Failed to initialize FFmpeg for RTMP adapter" << std::endl;
    }
}

RTMPVideoAdapter::~RTMPVideoAdapter() {
    stop();
    cleanupFFmpeg();
}

bool RTMPVideoAdapter::initialize(const AdapterConfig& config) {
    if (!ffmpeg_initialized_) {
        std::cerr << "FFmpeg not initialized" << std::endl;
        return false;
    }
    
    config_ = config;
    
    // Validate RTMP URL
    if (config_.source_url.empty() || config_.source_url.find("rtmp://") != 0) {
        std::cerr << "Invalid RTMP URL: " << config_.source_url << std::endl;
        return false;
    }
    
    std::cout << "RTMP adapter initialized with URL: " << config_.source_url << std::endl;
    return true;
}

bool RTMPVideoAdapter::start() {
    if (running_.load()) {
        std::cout << "RTMP adapter already running" << std::endl;
        return true;
    }
    
    if (!ffmpeg_initialized_) {
        std::cerr << "FFmpeg not initialized" << std::endl;
        return false;
    }
    
    running_.store(true);
    connected_.store(false);
    frame_count_.store(0);
    start_time_ = std::chrono::steady_clock::now();
    last_fps_update_ = start_time_;
    
    // Start receive thread
    receive_thread_ = std::thread(&RTMPVideoAdapter::receiveLoop, this);
    
    std::cout << "RTMP adapter started" << std::endl;
    return true;
}

void RTMPVideoAdapter::stop() {
    if (!running_.load()) {
        return;
    }
    
    running_.store(false);
    connected_.store(false);
    
    if (receive_thread_.joinable()) {
        receive_thread_.join();
    }
    
    std::cout << "RTMP adapter stopped" << std::endl;
}

bool RTMPVideoAdapter::isRunning() const {
    return running_.load();
}

bool RTMPVideoAdapter::isConnected() const {
    return connected_.load();
}

void RTMPVideoAdapter::setFrameCallback(FrameCallback callback) {
    frame_callback_ = callback;
}

void RTMPVideoAdapter::setStatusCallback(StatusCallback callback) {
    status_callback_ = callback;
}

VideoAdapter::AdapterConfig RTMPVideoAdapter::getConfig() const {
    return config_;
}

std::string RTMPVideoAdapter::getProtocol() const {
    return "rtmp";
}

int64_t RTMPVideoAdapter::getFrameCount() const {
    return frame_count_.load();
}

double RTMPVideoAdapter::getFPS() const {
    return current_fps_;
}

std::string RTMPVideoAdapter::getStatus() const {
    if (!running_.load()) {
        return "stopped";
    }
    if (!connected_.load()) {
        return "connecting";
    }
    return "connected";
}

void RTMPVideoAdapter::receiveLoop() {
    if (!format_ctx_) {
        std::cerr << "Format context not initialized" << std::endl;
        return;
    }
    
    // Open input stream
    if (avformat_open_input(&format_ctx_, config_.source_url.c_str(), nullptr, nullptr) != 0) {
        std::cerr << "Failed to open RTMP stream: " << config_.source_url << std::endl;
        if (status_callback_) {
            status_callback_(false, "Failed to open RTMP stream");
        }
        return;
    }
    
    // Find stream info
    if (avformat_find_stream_info(format_ctx_, nullptr) < 0) {
        std::cerr << "Failed to find stream info" << std::endl;
        if (status_callback_) {
            status_callback_(false, "Failed to find stream info");
        }
        return;
    }
    
    // Find video stream
    video_stream_index_ = -1;
    for (unsigned int i = 0; i < format_ctx_->nb_streams; i++) {
        if (format_ctx_->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
            video_stream_index_ = i;
            break;
        }
    }
    
    if (video_stream_index_ == -1) {
        std::cerr << "No video stream found" << std::endl;
        if (status_callback_) {
            status_callback_(false, "No video stream found");
        }
        return;
    }
    
    // Get codec parameters
    AVCodecParameters* codec_params = format_ctx_->streams[video_stream_index_]->codecpar;
    const AVCodec* codec = avcodec_find_decoder(codec_params->codec_id);
    if (!codec) {
        std::cerr << "Unsupported codec" << std::endl;
        if (status_callback_) {
            status_callback_(false, "Unsupported codec");
        }
        return;
    }
    
    // Allocate codec context
    codec_ctx_ = avcodec_alloc_context3(codec);
    if (!codec_ctx_) {
        std::cerr << "Failed to allocate codec context" << std::endl;
        if (status_callback_) {
            status_callback_(false, "Failed to allocate codec context");
        }
        return;
    }
    
    // Fill codec context parameters
    if (avcodec_parameters_to_context(codec_ctx_, codec_params) < 0) {
        std::cerr << "Failed to fill codec context" << std::endl;
        if (status_callback_) {
            status_callback_(false, "Failed to fill codec context");
        }
        return;
    }
    
    // Open codec
    if (avcodec_open2(codec_ctx_, codec, nullptr) < 0) {
        std::cerr << "Failed to open codec" << std::endl;
        if (status_callback_) {
            status_callback_(false, "Failed to open codec");
        }
        return;
    }
    
    // Allocate frame and packet
    frame_ = av_frame_alloc();
    packet_ = av_packet_alloc();
    if (!frame_ || !packet_) {
        std::cerr << "Failed to allocate frame or packet" << std::endl;
        if (status_callback_) {
            status_callback_(false, "Failed to allocate frame or packet");
        }
        return;
    }
    
    // Initialize software scaler
    sws_ctx_ = sws_getContext(
        codec_ctx_->width, codec_ctx_->height, codec_ctx_->pix_fmt,
        config_.width, config_.height, AV_PIX_FMT_RGB24,
        SWS_BILINEAR, nullptr, nullptr, nullptr
    );
    
    if (!sws_ctx_) {
        std::cerr << "Failed to initialize software scaler" << std::endl;
        if (status_callback_) {
            status_callback_(false, "Failed to initialize software scaler");
        }
        return;
    }
    
    connected_.store(true);
    if (status_callback_) {
        status_callback_(true, "Connected to RTMP stream");
    }
    
    std::cout << "RTMP stream connected. Video: " << codec_ctx_->width << "x" << codec_ctx_->height 
              << " @ " << av_q2d(format_ctx_->streams[video_stream_index_]->r_frame_rate) << " fps" << std::endl;
    
    // Main receive loop
    while (running_.load()) {
        int ret = av_read_frame(format_ctx_, packet_);
        if (ret < 0) {
            if (ret == AVERROR_EOF) {
                std::cout << "End of RTMP stream" << std::endl;
                break;
            }
            std::cerr << "Error reading frame: " << ret << std::endl;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }
        
        if (packet_->stream_index == video_stream_index_) {
            ret = avcodec_send_packet(codec_ctx_, packet_);
            if (ret < 0) {
                std::cerr << "Error sending packet to decoder" << std::endl;
                av_packet_unref(packet_);
                continue;
            }
            
            while (ret >= 0) {
                ret = avcodec_receive_frame(codec_ctx_, frame_);
                if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
                    break;
                } else if (ret < 0) {
                    std::cerr << "Error receiving frame from decoder" << std::endl;
                    break;
                }
                
                // Convert frame to RGB
                std::vector<uint8_t> rgb_data = frameToRGB(frame_);
                
                // Create VideoFrame
                VideoFrame video_frame;
                video_frame.data = std::move(rgb_data);
                video_frame.timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now().time_since_epoch()).count();
                video_frame.frame_number = frame_count_.load();
                // video_frame.is_key_frame = frame_->key_frame;
                video_frame.is_key_frame = frame_->flags & AV_FRAME_FLAG_KEY;
                video_frame.width = config_.width;
                video_frame.height = config_.height;
                video_frame.codec = "h264";  // RTMP typically uses H.264
                video_frame.format = "RGB";
                
                // Call frame callback
                if (frame_callback_) {
                    frame_callback_(video_frame);
                }
                
                frame_count_.fetch_add(1);
                updateFPS();
            }
        }
        
        av_packet_unref(packet_);
    }
    
    connected_.store(false);
    if (status_callback_) {
        status_callback_(false, "Disconnected from RTMP stream");
    }
}

bool RTMPVideoAdapter::setupFFmpeg() {
    // Initialize FFmpeg
    avformat_network_init();
    return true;
}

void RTMPVideoAdapter::cleanupFFmpeg() {
    if (sws_ctx_) {
        sws_freeContext(sws_ctx_);
        sws_ctx_ = nullptr;
    }
    
    if (frame_) {
        av_frame_free(&frame_);
    }
    
    if (packet_) {
        av_packet_free(&packet_);
    }
    
    if (codec_ctx_) {
        avcodec_free_context(&codec_ctx_);
    }
    
    if (format_ctx_) {
        avformat_close_input(&format_ctx_);
    }
}

std::vector<uint8_t> RTMPVideoAdapter::frameToRGB(const AVFrame* frame) {
    if (!frame || !sws_ctx_) {
        return std::vector<uint8_t>();
    }
    
    // Allocate RGB frame
    AVFrame* rgb_frame = av_frame_alloc();
    rgb_frame->format = AV_PIX_FMT_RGB24;
    rgb_frame->width = config_.width;
    rgb_frame->height = config_.height;
    
    if (av_frame_get_buffer(rgb_frame, 0) < 0) {
        av_frame_free(&rgb_frame);
        return std::vector<uint8_t>();
    }
    
    // Scale and convert
    sws_scale(sws_ctx_, frame->data, frame->linesize, 0, frame->height,
              rgb_frame->data, rgb_frame->linesize);
    
    // Copy RGB data
    std::vector<uint8_t> rgb_data;
    rgb_data.reserve(config_.width * config_.height * 3);
    
    for (int y = 0; y < config_.height; y++) {
        const uint8_t* row = rgb_frame->data[0] + y * rgb_frame->linesize[0];
        rgb_data.insert(rgb_data.end(), row, row + config_.width * 3);
    }
    
    av_frame_free(&rgb_frame);
    return rgb_data;
}

void RTMPVideoAdapter::updateFPS() {
    auto now = std::chrono::steady_clock::now();
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_fps_update_).count();
    
    if (elapsed >= 1000) {  // Update FPS every second
        int64_t current_count = frame_count_.load();
        int64_t frame_diff = current_count - last_frame_count_;
        current_fps_ = (frame_diff * 1000.0) / elapsed;
        
        last_frame_count_ = current_count;
        last_fps_update_ = now;
    }
} 