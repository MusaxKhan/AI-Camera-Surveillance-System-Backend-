#include "frame_stream_service.h"
#include "stream_manager.h"
#include <iostream>
#include <thread>
#include <chrono>

FrameStreamServiceImpl::FrameStreamServiceImpl(std::shared_ptr<StreamManager> stream_manager)
    : stream_manager_(stream_manager) {
}

Status FrameStreamServiceImpl::StreamFrames(ServerContext* context,
                                          ServerReaderWriter<FrameChunk, FrameChunk>* stream) {
    FrameChunk frame;
    std::string stream_id;
    std::string camera_id;
    int frame_count = 0;
    size_t total_bytes = 0;
    
    // Read first frame to get stream_id
    if (stream->Read(&frame)) {
        stream_id = frame.stream_id();
        camera_id = frame.camera_id();
        size_t frame_size = frame.frame_data().size();
        total_bytes += frame_size;
        
        std::cout << "[STREAM] → Bidirectional stream started" << std::endl;
        std::cout << "[STREAM]   Stream ID: " << stream_id << " | Camera: " << camera_id << std::endl;
        std::cout << "[STREAM]   Frame #" << frame.frame_number() << " received (" << frame_size << " bytes)" << std::endl;
        
        stream_manager_->addFrame(stream_id, frame);
        if (!stream->Write(frame)) {
            std::cerr << "[STREAM] ✗ Failed to write frame to stream: " << stream_id << std::endl;
            return Status::CANCELLED;
        }
        frame_count++;
    }
    
    while (stream->Read(&frame)) {
        size_t frame_size = frame.frame_data().size();
        total_bytes += frame_size;
        stream_manager_->addFrame(stream_id, frame);
        if (!stream->Write(frame)) {
            std::cerr << "[STREAM] ✗ Write failed for stream: " << stream_id << std::endl;
            break;
        }
        frame_count++;
        
        // Log progress every 100 frames
        if (frame_count % 100 == 0) {
            double avg_size = total_bytes / (double)frame_count;
            std::cout << "[STREAM]   " << stream_id << " | Frames: " << frame_count 
                     << " | Avg size: " << (int)avg_size << " bytes" << std::endl;
        }
    }
    
    double avg_size = frame_count > 0 ? total_bytes / (double)frame_count : 0;
    std::cout << "[STREAM] ✓ Stream ended: " << stream_id << std::endl;
    std::cout << "[STREAM]   Total: " << frame_count << " frames | " 
             << (total_bytes / 1024) << " KB | Avg: " << (int)avg_size << " bytes/frame" << std::endl;
    return Status::OK;
}

Status FrameStreamServiceImpl::SendFrames(ServerContext* context,
                                        ServerReader<FrameChunk>* reader,
                                        ControlResponse* response) {
    FrameChunk frame;
    int frame_count = 0;
    std::string stream_id;
    std::string camera_id;
    size_t total_bytes = 0;
    auto start_time = std::chrono::steady_clock::now();
    
    // Read first frame to get stream_id
    if (reader->Read(&frame)) {
        stream_id = frame.stream_id();
        camera_id = frame.camera_id();
        size_t frame_size = frame.frame_data().size();
        total_bytes += frame_size;
        
        std::cout << "[STREAM] → Receiving frames" << std::endl;
        std::cout << "[STREAM]   Stream ID: " << stream_id << " | Camera: " << camera_id << std::endl;
        std::cout << "[STREAM]   Frame #" << frame.frame_number() << " received (" << frame_size << " bytes)" << std::endl;
        
        stream_manager_->addFrame(stream_id, frame);
        frame_count++;
    }
    
    while (reader->Read(&frame)) {
        size_t frame_size = frame.frame_data().size();
        total_bytes += frame_size;
        stream_manager_->addFrame(stream_id, frame);
        frame_count++;
        
        // Log progress every 100 frames
        if (frame_count % 100 == 0) {
            double avg_size = total_bytes / (double)frame_count;
            auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::steady_clock::now() - start_time).count();
            double fps = elapsed > 0 ? frame_count / (double)elapsed : 0;
            std::cout << "[STREAM]   " << stream_id << " | Frames: " << frame_count 
                     << " | FPS: " << (int)fps << " | Avg size: " << (int)avg_size << " bytes" << std::endl;
        }
    }
    
    // Set response
    response->set_success(true);
    response->set_message("Successfully received " + std::to_string(frame_count) + " frames");
    response->set_stream_id(stream_id);
    
    auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::steady_clock::now() - start_time).count();
    double fps = elapsed > 0 ? frame_count / (double)elapsed : 0;
    double avg_size = frame_count > 0 ? total_bytes / (double)frame_count : 0;
    
    std::cout << "[STREAM] ✓ Frame reception complete: " << stream_id << std::endl;
    std::cout << "[STREAM]   Total: " << frame_count << " frames | " 
             << (total_bytes / 1024) << " KB | Avg: " << (int)avg_size << " bytes/frame | FPS: " << (int)fps << std::endl;
    return Status::OK;
}


 