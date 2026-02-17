#include "../include/rtsp_video_adapter.h"
#include <iostream>
#include <algorithm>

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

RTSPVideoAdapter::RTSPVideoAdapter() 
    : running_(false), connected_(false), frame_count_(0), current_fps_(0.0), last_frame_count_(0),
      format_ctx_(nullptr), codec_ctx_(nullptr), frame_(nullptr), packet_(nullptr), sws_ctx_(nullptr),
      video_stream_index_(-1), ffmpeg_initialized_(false) {
}

RTSPVideoAdapter::~RTSPVideoAdapter() {
    stop();
    cleanupFFmpeg();
}

bool RTSPVideoAdapter::initialize(const AdapterConfig& config) {
    config_ = config;
    
    if (config_.source_url.empty()) {
        std::cerr << "RTSP source URL is required" << std::endl;
        return false;
    }
    
    std::cout << "RTSP adapter initializing for: " << config_.source_url << std::endl;
    
    // Initialize FFmpeg
    if (!setupFFmpeg()) {
        std::cerr << "Failed to setup FFmpeg for RTSP" << std::endl;
        return false;
    }
    
    return true;
}

bool RTSPVideoAdapter::start() {
    if (running_) {
        std::cout << "RTSP adapter already running" << std::endl;
        return true;
    }
    
    if (!ffmpeg_initialized_) {
        std::cerr << "RTSP adapter not initialized" << std::endl;
        return false;
    }
    
    running_ = true;
    connected_ = true;
    frame_count_ = 0;
    start_time_ = std::chrono::steady_clock::now();
    last_fps_update_ = start_time_;
    
    receive_thread_ = std::thread(&RTSPVideoAdapter::receiveLoop, this);
    
    if (status_callback_) {
        status_callback_(true, "RTSP stream started");
    }
    
    std::cout << "RTSP adapter started" << std::endl;
    return true;
}

void RTSPVideoAdapter::stop() {
    if (!running_) {
        return;
    }
    
    running_ = false;
    connected_ = false;
    
    if (receive_thread_.joinable()) {
        receive_thread_.join();
    }
    
    if (status_callback_) {
        status_callback_(false, "RTSP stream stopped");
    }
    
    std::cout << "RTSP adapter stopped" << std::endl;
}

bool RTSPVideoAdapter::isRunning() const {
    return running_;
}

bool RTSPVideoAdapter::isConnected() const {
    return connected_;
}

void RTSPVideoAdapter::setFrameCallback(FrameCallback callback) {
    frame_callback_ = callback;
}

void RTSPVideoAdapter::setStatusCallback(StatusCallback callback) {
    status_callback_ = callback;
}

VideoAdapter::AdapterConfig RTSPVideoAdapter::getConfig() const {
    return config_;
}

std::string RTSPVideoAdapter::getProtocol() const {
    return "rtsp";
}

int64_t RTSPVideoAdapter::getFrameCount() const {
    return frame_count_;
}

double RTSPVideoAdapter::getFPS() const {
    return current_fps_;
}

std::string RTSPVideoAdapter::getStatus() const {
    if (!running_) {
        return "stopped";
    }
    
    std::string status = "running";
    if (connected_) {
        status += " (connected)";
    } else {
        status += " (disconnected)";
    }
    
    status += " - FPS: " + std::to_string(current_fps_);
    status += ", Frames: " + std::to_string(frame_count_);
    
    return status;
}

bool RTSPVideoAdapter::setupFFmpeg() {
    // Initialize FFmpeg
    av_register_all();
    avformat_network_init();
    
    // Allocate format context
    format_ctx_ = avformat_alloc_context();
    if (!format_ctx_) {
        std::cerr << "Failed to allocate format context" << std::endl;
        return false;
    }
    
    // Open input stream
    if (avformat_open_input(&format_ctx_, config_.source_url.c_str(), nullptr, nullptr) != 0) {
        std::cerr << "Failed to open RTSP stream: " << config_.source_url << std::endl;
        return false;
    }
    
    // Find stream info
    if (avformat_find_stream_info(format_ctx_, nullptr) < 0) {
        std::cerr << "Failed to find stream info" << std::endl;
        return false;
    }
    
    // Find video stream
    for (unsigned int i = 0; i < format_ctx_->nb_streams; i++) {
        if (format_ctx_->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
            video_stream_index_ = i;
            break;
        }
    }
    
    if (video_stream_index_ == -1) {
        std::cerr << "No video stream found" << std::endl;
        return false;
    }
    
    // Get codec parameters
    AVCodecParameters* codec_params = format_ctx_->streams[video_stream_index_]->codecpar;
    
    // Find decoder
    const AVCodec* codec = avcodec_find_decoder(codec_params->codec_id);
    if (!codec) {
        std::cerr << "Unsupported codec" << std::endl;
        return false;
    }
    
    // Allocate codec context
    codec_ctx_ = avcodec_alloc_context3(codec);
    if (!codec_ctx_) {
        std::cerr << "Failed to allocate codec context" << std::endl;
        return false;
    }
    
    // Fill codec context parameters
    if (avcodec_parameters_to_context(codec_ctx_, codec_params) < 0) {
        std::cerr << "Failed to fill codec context" << std::endl;
        return false;
    }
    
    // Open codec
    if (avcodec_open2(codec_ctx_, codec, nullptr) < 0) {
        std::cerr << "Failed to open codec" << std::endl;
        return false;
    }
    
    // Allocate frame and packet
    frame_ = av_frame_alloc();
    packet_ = av_packet_alloc();
    if (!frame_ || !packet_) {
        std::cerr << "Failed to allocate frame or packet" << std::endl;
        return false;
    }
    
    // Setup software scaler for format conversion
    sws_ctx_ = sws_getContext(
        codec_ctx_->width, codec_ctx_->height, codec_ctx_->pix_fmt,
        config_.width, config_.height, AV_PIX_FMT_RGB24,
        SWS_BILINEAR, nullptr, nullptr, nullptr
    );
    
    if (!sws_ctx_) {
        std::cerr << "Failed to create software scaler" << std::endl;
        return false;
    }
    
    ffmpeg_initialized_ = true;
    std::cout << "FFmpeg initialized for RTSP: " << codec_ctx_->width << "x" << codec_ctx_->height 
              << " @ " << av_q2d(format_ctx_->streams[video_stream_index_]->r_frame_rate) << "fps" << std::endl;
    
    return true;
}

void RTSPVideoAdapter::cleanupFFmpeg() {
    if (sws_ctx_) {
        sws_freeContext(sws_ctx_);
        sws_ctx_ = nullptr;
    }
    
    if (packet_) {
        av_packet_free(&packet_);
    }
    
    if (frame_) {
        av_frame_free(&frame_);
    }
    
    if (codec_ctx_) {
        avcodec_free_context(&codec_ctx_);
    }
    
    if (format_ctx_) {
        avformat_close_input(&format_ctx_);
    }
    
    ffmpeg_initialized_ = false;
}

void RTSPVideoAdapter::receiveLoop() {
    int frame_number = 0;
    
    while (running_) {
        // Read packet
        int ret = av_read_frame(format_ctx_, packet_);
        if (ret < 0) {
            if (ret == AVERROR_EOF) {
                std::cout << "End of RTSP stream" << std::endl;
            } else {
                std::cerr << "Error reading RTSP frame" << std::endl;
            }
            connected_ = false;
            if (status_callback_) {
                status_callback_(false, "RTSP stream disconnected");
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }
        
        // Check if it's a video packet
        if (packet_->stream_index == video_stream_index_) {
            // Send packet to decoder
            ret = avcodec_send_packet(codec_ctx_, packet_);
            if (ret < 0) {
                std::cerr << "Error sending packet to decoder" << std::endl;
                av_packet_unref(packet_);
                continue;
            }
            
            // Receive decoded frame
            ret = avcodec_receive_frame(codec_ctx_, frame_);
            if (ret == 0) {
                connected_ = true;
                
                // Convert frame to RGB
                auto frame_data = frameToRGB(frame_);
                auto timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count();
                
                // Create video frame
                VideoFrame video_frame;
                video_frame.data = frame_data;
                video_frame.timestamp = timestamp;
                video_frame.frame_number = frame_number;
                video_frame.is_key_frame = frame_->key_frame;
                video_frame.width = config_.width;
                video_frame.height = config_.height;
                video_frame.codec = config_.codec;
                video_frame.format = "RGB";
                
                // Send frame via callback
                if (frame_callback_) {
                    frame_callback_(video_frame);
                }
                
                frame_count_++;
                frame_number++;
                
                // Update FPS calculation
                updateFPS();
            }
        }
        
        av_packet_unref(packet_);
    }
}

std::vector<uint8_t> RTSPVideoAdapter::frameToRGB(const AVFrame* frame) {
    // Allocate RGB frame
    AVFrame* rgb_frame = av_frame_alloc();
    rgb_frame->format = AV_PIX_FMT_RGB24;
    rgb_frame->width = config_.width;
    rgb_frame->height = config_.height;
    av_frame_get_buffer(rgb_frame, 0);
    
    // Scale and convert format
    sws_scale(sws_ctx_, frame->data, frame->linesize, 0, frame->height,
              rgb_frame->data, rgb_frame->linesize);
    
    // Convert to vector
    std::vector<uint8_t> frame_data;
    frame_data.reserve(config_.width * config_.height * 3);
    
    for (int y = 0; y < config_.height; y++) {
        const uint8_t* row = rgb_frame->data[0] + y * rgb_frame->linesize[0];
        frame_data.insert(frame_data.end(), row, row + config_.width * 3);
    }
    
    av_frame_free(&rgb_frame);
    return frame_data;
}

void RTSPVideoAdapter::updateFPS() {
    auto now = std::chrono::steady_clock::now();
    auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - last_fps_update_).count();
    
    if (elapsed >= 1) { // Update FPS every second
        int64_t frames_in_period = frame_count_ - last_frame_count_;
        current_fps_ = static_cast<double>(frames_in_period) / elapsed;
        
        last_frame_count_ = frame_count_;
        last_fps_update_ = now;
    }
} 