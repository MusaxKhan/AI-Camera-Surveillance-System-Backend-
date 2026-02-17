#pragma once

#include <opencv2/opencv.hpp>
#include <string>
#include <memory>
#include <functional>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

class VideoTranscoder {
public:
    struct TranscodeConfig {
        std::string codec = "h264";
        int width = 1920;
        int height = 1080;
        int fps = 30;
        int bitrate = 2000000; // 2Mbps
        int gop_size = 30;
        std::string preset = "fast";
        int quality = 23; // For H.264, lower is better
    };

    using EncodedFrameCallback = std::function<void(const std::vector<uint8_t>&, int64_t, int32_t, bool)>;

    VideoTranscoder();
    ~VideoTranscoder();

    bool initialize(const TranscodeConfig& config);
    bool encodeFrame(const cv::Mat& frame, int64_t timestamp);
    void flush();
    
    void setEncodedFrameCallback(EncodedFrameCallback callback);
    TranscodeConfig getConfig() const;

private:
    bool setupCodec();
    bool setupFrame();
    void cleanup();

    TranscodeConfig config_;
    EncodedFrameCallback frame_callback_;
    
    // FFmpeg structures
    AVCodecContext* codec_ctx_;
    AVFrame* frame_;
    AVPacket* packet_;
    struct SwsContext* sws_ctx_;
    
    int frame_count_;
    bool initialized_;
}; 