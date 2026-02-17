#include "video_transcoder.h"
#include <iostream>
#include <stdexcept>

VideoTranscoder::VideoTranscoder() 
    : codec_ctx_(nullptr), frame_(nullptr), packet_(nullptr), sws_ctx_(nullptr),
      frame_count_(0), initialized_(false) {
}

VideoTranscoder::~VideoTranscoder() {
    cleanup();
}

bool VideoTranscoder::initialize(const TranscodeConfig& config) {
    config_ = config;
    
    if (!setupCodec()) {
        std::cerr << "Failed to setup codec" << std::endl;
        return false;
    }
    
    if (!setupFrame()) {
        std::cerr << "Failed to setup frame" << std::endl;
        return false;
    }
    
    initialized_ = true;
    frame_count_ = 0;
    
    std::cout << "Video transcoder initialized with codec: " << config_.codec << std::endl;
    return true;
}

bool VideoTranscoder::setupCodec() {
    // Find the encoder
    const AVCodec* codec = nullptr;
    if (config_.codec == "h264") {
        codec = avcodec_find_encoder(AV_CODEC_ID_H264);
    } else if (config_.codec == "h265" || config_.codec == "hevc") {
        codec = avcodec_find_encoder(AV_CODEC_ID_HEVC);
    } else if (config_.codec == "vp9") {
        codec = avcodec_find_encoder(AV_CODEC_ID_VP9);
    } else {
        codec = avcodec_find_encoder_by_name(config_.codec.c_str());
    }
    
    if (!codec) {
        std::cerr << "Codec not found: " << config_.codec << std::endl;
        return false;
    }
    
    // Allocate codec context
    codec_ctx_ = avcodec_alloc_context3(codec);
    if (!codec_ctx_) {
        std::cerr << "Could not allocate codec context" << std::endl;
        return false;
    }
    
    // Set codec parameters
    codec_ctx_->bit_rate = config_.bitrate;
    codec_ctx_->width = config_.width;
    codec_ctx_->height = config_.height;
    codec_ctx_->time_base = {1, config_.fps};
    codec_ctx_->framerate = {config_.fps, 1};
    codec_ctx_->gop_size = config_.gop_size;
    codec_ctx_->pix_fmt = AV_PIX_FMT_YUV420P;
    
    // For H.264, set additional parameters
    if (codec->id == AV_CODEC_ID_H264) {
        // Use AVDictionary for codec options (compatible with older FFmpeg versions)
        AVDictionary* codec_options = nullptr;
        av_dict_set(&codec_options, "preset", config_.preset.c_str(), 0);
        av_dict_set(&codec_options, "crf", std::to_string(config_.quality).c_str(), 0);
        
        // Open codec with options
        if (avcodec_open2(codec_ctx_, codec, &codec_options) < 0) {
            std::cerr << "Could not open codec" << std::endl;
            av_dict_free(&codec_options);
            return false;
        }
        av_dict_free(&codec_options);
    } else {
        // Open codec without options for other codecs
        if (avcodec_open2(codec_ctx_, codec, nullptr) < 0) {
            std::cerr << "Could not open codec" << std::endl;
            return false;
        }
    }
    
    return true;
}

bool VideoTranscoder::setupFrame() {
    // Allocate frame
    frame_ = av_frame_alloc();
    if (!frame_) {
        std::cerr << "Could not allocate video frame" << std::endl;
        return false;
    }
    
    frame_->format = AV_PIX_FMT_YUV420P;
    frame_->width = config_.width;
    frame_->height = config_.height;
    
    if (av_frame_get_buffer(frame_, 0) < 0) {
        std::cerr << "Could not allocate frame buffer" << std::endl;
        return false;
    }
    
    // Allocate packet
    packet_ = av_packet_alloc();
    if (!packet_) {
        std::cerr << "Could not allocate packet" << std::endl;
        return false;
    }
    
    return true;
}

bool VideoTranscoder::encodeFrame(const cv::Mat& frame, int64_t timestamp) {
    if (!initialized_) {
        std::cerr << "Transcoder not initialized" << std::endl;
        return false;
    }
    
    // Convert OpenCV Mat to FFmpeg frame
    cv::Mat resized_frame;
    if (frame.size() != cv::Size(config_.width, config_.height)) {
        cv::resize(frame, resized_frame, cv::Size(config_.width, config_.height));
    } else {
        resized_frame = frame;
    }
    
    // Convert BGR to YUV420P
    cv::Mat yuv_frame;
    cv::cvtColor(resized_frame, yuv_frame, cv::COLOR_BGR2YUV_I420);
    
    // Copy data to FFmpeg frame
    if (av_frame_make_writable(frame_) < 0) {
        std::cerr << "Could not make frame writable" << std::endl;
        return false;
    }
    
    // Copy Y, U, V planes
    int y_size = config_.width * config_.height;
    int uv_size = y_size / 4;
    
    memcpy(frame_->data[0], yuv_frame.data, y_size);
    memcpy(frame_->data[1], yuv_frame.data + y_size, uv_size);
    memcpy(frame_->data[2], yuv_frame.data + y_size + uv_size, uv_size);
    
    frame_->pts = frame_count_++;
    
    // Send frame to encoder
    if (avcodec_send_frame(codec_ctx_, frame_) < 0) {
        std::cerr << "Error sending frame to encoder" << std::endl;
        return false;
    }
    
    // Receive encoded packets
    while (true) {
        int ret = avcodec_receive_packet(codec_ctx_, packet_);
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
            break;
        } else if (ret < 0) {
            std::cerr << "Error receiving packet from encoder" << std::endl;
            return false;
        }
        
        // Copy packet data
        std::vector<uint8_t> encoded_data(packet_->data, packet_->data + packet_->size);
        bool is_key_frame = packet_->flags & AV_PKT_FLAG_KEY;
        
        if (frame_callback_) {
            frame_callback_(encoded_data, timestamp, frame_count_ - 1, is_key_frame);
        }
        
        av_packet_unref(packet_);
    }
    
    return true;
}

void VideoTranscoder::flush() {
    if (!initialized_) {
        return;
    }
    
    // Send NULL frame to flush encoder
    avcodec_send_frame(codec_ctx_, nullptr);
    
    // Receive remaining packets
    while (true) {
        int ret = avcodec_receive_packet(codec_ctx_, packet_);
        if (ret == AVERROR_EOF) {
            break;
        } else if (ret < 0) {
            std::cerr << "Error receiving packet during flush" << std::endl;
            break;
        }
        
        std::vector<uint8_t> encoded_data(packet_->data, packet_->data + packet_->size);
        bool is_key_frame = packet_->flags & AV_PKT_FLAG_KEY;
        
        if (frame_callback_) {
            frame_callback_(encoded_data, 0, frame_count_ - 1, is_key_frame);
        }
        
        av_packet_unref(packet_);
    }
}

void VideoTranscoder::setEncodedFrameCallback(EncodedFrameCallback callback) {
    frame_callback_ = callback;
}

VideoTranscoder::TranscodeConfig VideoTranscoder::getConfig() const {
    return config_;
}

void VideoTranscoder::cleanup() {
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
    
    initialized_ = false;
} 