#pragma once

#include <opencv2/opencv.hpp>
#include <thread>
#include <queue>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <functional>
#include <memory>
#include <string>

class AsyncVideoEncoder {
public:
    struct EncoderConfig {
        std::string output_path;
        int width = 640;
        int height = 480;
        double fps = 25.0;
        std::string codec = "mjpg";
        int bitrate = 4000000;
        int quality = 80;
        size_t max_queue_size = 100;  // Maximum frames in queue
        bool enable_batch_encoding = true;
        size_t batch_size = 10;       // Frames per batch
    };

    struct EncoderStats {
        std::atomic<size_t> frames_queued{0};
        std::atomic<size_t> frames_encoded{0};
        std::atomic<size_t> frames_dropped{0};
        std::atomic<double> avg_encoding_time_ms{0.0};
        std::atomic<double> queue_utilization{0.0};
        std::atomic<bool> is_encoding{false};
        
        // Make move-only
        EncoderStats() = default;
        EncoderStats(const EncoderStats&) = delete;
        EncoderStats& operator=(const EncoderStats&) = delete;
        EncoderStats(EncoderStats&&) = default;
        EncoderStats& operator=(EncoderStats&&) = default;
    };

    AsyncVideoEncoder();
    ~AsyncVideoEncoder();

    // Initialization and control
    bool initialize(const EncoderConfig& config);
    bool start();
    bool stop();
    bool isInitialized() const;
    bool isRunning() const;

    // Frame processing
    bool addFrame(const cv::Mat& frame);
    bool addFrame(const std::vector<uint8_t>& frame_data, int width, int height);
    
    // Finalization
    bool finalize();

    // Statistics and monitoring
    const EncoderStats& getStats() const;
    void resetStats();

    // Configuration
    void setConfig(const EncoderConfig& config);
    EncoderConfig getConfig() const;

    // Callbacks
    using FrameEncodedCallback = std::function<void(const std::string& output_path, size_t frame_count)>;
    void setFrameEncodedCallback(FrameEncodedCallback callback);

private:
    // Configuration
    EncoderConfig config_;
    mutable std::mutex config_mutex_;

    // Threading
    std::thread encoding_thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> initialized_{false};

    // Frame queue
    struct QueuedFrame {
        cv::Mat frame;
        std::chrono::steady_clock::time_point timestamp;
        size_t sequence_number;
    };

    std::queue<QueuedFrame> frame_queue_;
    mutable std::mutex queue_mutex_;
    std::condition_variable queue_cv_;

    // Video writer
    std::unique_ptr<cv::VideoWriter> video_writer_;
    mutable std::mutex writer_mutex_;

    // Statistics
    mutable EncoderStats stats_;
    std::atomic<size_t> sequence_counter_{0};

    // Callbacks
    FrameEncodedCallback frame_encoded_callback_;

    // Internal methods
    void encodingLoop();
    bool processFrameBatch(const std::vector<QueuedFrame>& batch);
    bool initializeVideoWriter();
    void cleanupVideoWriter();
    cv::Mat frameDataToMat(const std::vector<uint8_t>& frame_data, int width, int height);
    int getCodecFromString(const std::string& codec);
    
    // Performance monitoring
    void updateEncodingStats(double encoding_time_ms);
    void updateQueueStats();
}; 