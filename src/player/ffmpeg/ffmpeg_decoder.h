/*
 *  Include ffmpeg files
 */

#pragma once

#ifndef __STDC_CONSTANT_MACROS
#define __STDC_CONSTANT_MACROS
#endif

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/fifo.h>
#include <libavutil/imgutils.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}
#include <libavutil/opt.h>
#include <libavutil/mathematics.h>
#include <thread>
#include <iostream>
#include <vector>
#include <chrono>
#include <string>
#include <functional>
#include <algorithm>
#include <sstream>
#include "env.h"

class ReadFrameException : public std::runtime_error {
public:
    ReadFrameException(const std::string &msg) : runtime_error(msg.c_str()) {}
};

class SendPacketException : public std::runtime_error {
public:
    SendPacketException(const std::string &msg) : runtime_error(msg.c_str()) {}
};

class FfmpegDecoder {
public:
    FfmpegDecoder() {
        // Constructor implementation
    }

    ~FfmpegDecoder() {
        // Destructor implementation
    }

    bool openInput(std::string &inputFile, bool forceSoftwareDecoding) {
        #ifndef NDEBUG
            av_log_set_level(AV_LOG_ERROR);
        #endif

        Env::PutLog(LogLevel::Info, "{}", __FUNCTION__);

        CloseInput();


        // Check if any hardware decoder exists.
        if (!forceSoftwareDecoding) {
            AVHWDeviceType decoderType = AV_HWDEVICE_TYPE_NONE;
            std::vector<AVHWDeviceType> supportedHwDevices;
            do {
                decoderType = av_hwdevice_iterate_types(decoderType);

                if (decoderType != AV_HWDEVICE_TYPE_NONE) {
                    auto decoderName = std::string(av_hwdevice_get_type_name(decoderType));
                    Env::PutLog(LogLevel::Info, "Found hardware decoder: {}", decoderName);
                    supportedHwDevices.push_back(decoderType);
                }
            } while (decoderType != AV_HWDEVICE_TYPE_NONE);
        }

        AVDictionary *options = nullptr;

        av_dict_set(&options, "preset", "ultrafast", 0);
        av_dict_set(&options, "tune", "zerolatency", 0);
        av_dict_set(&options, "buffer_size", "425984", 0);
        av_dict_set(&options, "rtsp_transport", "tcp", 0);
        av_dict_set(&options, "protocol_whitelist", "file,udp,tcp,rtp,rtmp,rtsp,http", 0);

        // Reduce latency
        av_dict_set(&options, "fflags", "nobuffer", 0);
        av_dict_set(&options, "flags", "low_delay", 0);

        // av_dict_set(&options, "probesize", "10000000", 0); // Increase to 10 MB
        // av_dict_set(&options, "analyzeduration", "5000000", 0); // Increase to 5 seconds

        if (avformat_open_input(&pFormatCtx, inputFile.c_str(), nullptr, &options) != 0) {
            CloseInput();
            return false;
        }

        // Timeout
        static constexpr int timeout = 20;
        startTime = std::chrono::steady_clock::now();

        pFormatCtx->interrupt_callback.callback = [](void *timestamp) -> int {
            const auto now = std::chrono::steady_clock::now();
            const std::chrono::duration<double> duration =
                now - *(std::chrono::time_point<std::chrono::steady_clock> *)timestamp;
            return duration.count() > timeout;
        };
        pFormatCtx->interrupt_callback.opaque = &startTime;

        if (avformat_find_stream_info(pFormatCtx, nullptr) < 0) {
            CloseInput();
            return false;
        }

        // Timeout
        auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - startTime).count();
        if (elapsed > timeout) {
            CloseInput();
            return false;
        }

        pFormatCtx->interrupt_callback.callback = nullptr;
        pFormatCtx->interrupt_callback.opaque = nullptr;

        HasVideo = OpenVideo();

        sourceIsOpened = true;

        // Convert time base
        if (videoStreamIndex != -1) {
            videoFramerate = static_cast<float>(av_q2d(pFormatCtx->streams[videoStreamIndex]->r_frame_rate));
            videoBaseTime = av_q2d(pFormatCtx->streams[videoStreamIndex]->time_base);

            Env::PutLog(LogLevel::Info, "Video framerate: {}", videoFramerate);
        }

        return true;
    }

    bool CloseInput() {
        // std::lock_guard lck(_releaseLock);

        Env::PutLog(LogLevel::Info, "{}", __FUNCTION__);

        sourceIsOpened = false;

        CloseVideo();

        if (pFormatCtx) {
            avformat_close_input(&pFormatCtx);
            pFormatCtx = nullptr;
        }

        return true;
    }

    void startPlayback() {
        // Start playback
    }

    bool OpenVideo() {
        bool res = false;

        if (pFormatCtx) {
            videoStreamIndex = -1;

            for (uint32_t i = 0; i < pFormatCtx->nb_streams; i++) {
                if (pFormatCtx->streams[i]->codecpar->codec_type != AVMEDIA_TYPE_VIDEO) {
                    continue;
                }

                videoStreamIndex = i;

                const AVCodecID codecId = pFormatCtx->streams[i]->codecpar->codec_id;
                Env::PutLog(LogLevel::Info, "Video codec ID: {}", (int)codecId);

                const AVCodec *codec = avcodec_find_decoder(codecId);
                if (!codec) {
                    continue;
                }

                Env::PutLog(LogLevel::Info, "Video codec name: {}", codec->long_name);

                pVideoCodecCtx = avcodec_alloc_context3(codec);
                if (!pVideoCodecCtx) {
                    continue;
                }

                // Initialize hardware decoder settings
                hwDecoderEnabled = false;
                hwDecoderName = {};

                if (!forceSwDecoder) {
                    hwDecoderEnabled = selectHardwareDecoder(codec);
                } else {
                    Env::PutLog(LogLevel::Info, "Software decoding is forced");
                }

                if (avcodec_parameters_to_context(pVideoCodecCtx, pFormatCtx->streams[i]->codecpar) >= 0) {
                    res = avcodec_open2(pVideoCodecCtx, codec, nullptr) >= 0;
                    if (res) {
                        width = pVideoCodecCtx->width;
                        height = pVideoCodecCtx->height;
                    } else {
                        Env::PutLog(LogLevel::Warn, "avcodec_open2 failed");
                        continue;
                    }
                }

                break;
            }
        }

        if (!res)  CloseVideo();

        return res;
    }

    bool DecodeVideo(const AVPacket *av_pkt, std::shared_ptr<AVFrame> &pOutFrame) {
        bool res = false;

        if (pVideoCodecCtx && av_pkt && pOutFrame) {
            int ret = avcodec_send_packet(pVideoCodecCtx, av_pkt);
            if (ret < 0) {
                char errStr[AV_ERROR_MAX_STRING_SIZE];
                av_strerror(ret, errStr, AV_ERROR_MAX_STRING_SIZE);
                throw SendPacketException("avcodec_send_packet failed: " + std::string(errStr));
            }

            if (hwDecoderEnabled) {
                // Initialize the hardware frame.
                if (!hwFrame) {
                    hwFrame = std::shared_ptr<AVFrame>(av_frame_alloc(), [](AVFrame* frame) { av_frame_free(&frame); });
                }

                ret = avcodec_receive_frame(pVideoCodecCtx, hwFrame.get());
            } else {
                ret = avcodec_receive_frame(pVideoCodecCtx, pOutFrame.get());
            }

            if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
                // No output available right now or end of stream
                res = false;
            } else if (ret < 0) {
                char errStr[AV_ERROR_MAX_STRING_SIZE];
                av_strerror(ret, errStr, AV_ERROR_MAX_STRING_SIZE);
                throw std::runtime_error("avcodec_receive_frame failed: " + std::string(errStr));
            } else {
                // Successfully decoded a frame
                res = true;
            }

            if (res && hwDecoderEnabled) {
                if (dropCurrentVideoFrame) {
                    pOutFrame.reset();
                    return false;
                }

                // Copy data from the hw surface to the out frame.
                ret = av_hwframe_transfer_data(pOutFrame.get(), hwFrame.get(), 0);

                if (ret < 0) {
                    char errStr[AV_ERROR_MAX_STRING_SIZE];
                    av_strerror(ret, errStr, AV_ERROR_MAX_STRING_SIZE);
                    throw std::runtime_error("av_hwframe_transfer_data failed: " + std::string(errStr));
                }
            }
        }

        return res;
    }

    std::shared_ptr<AVFrame> GetNextFrame() {
        //std::lock_guard lck(_releaseLock);

        std::shared_ptr<AVFrame> res;

        if (videoStreamIndex == -1)  return res;
        if (!sourceIsOpened) return res;

        while (true) {
            if (!pFormatCtx) throw std::runtime_error("AVFormatContext is null");

            std::shared_ptr<AVPacket> packet(av_packet_alloc(), [](AVPacket* pkt) { av_packet_free(&pkt); });

            int ret = av_read_frame(pFormatCtx, packet.get());
            if (ret < 0) {
                char errStr[AV_ERROR_MAX_STRING_SIZE];
                av_strerror(ret, errStr, AV_ERROR_MAX_STRING_SIZE);

                throw ReadFrameException("av_read_frame failed: " + std::string(errStr));
            }

            // Calculate bitrate
            calcBitrate(packet->size);
            
            // Handle video
            if (packet->stream_index == videoStreamIndex) {
                if (gotPktCallback) gotPktCallback(packet);

                std::shared_ptr<AVFrame> pFrameVideo(av_frame_alloc(), [](AVFrame* frame) { av_frame_free(&frame); });

                if (bool successful = DecodeVideo(packet.get(), pFrameVideo)) {
                    res = pFrameVideo;
                }


                // Trigger callback
                if (gotVideoFrameCallback) {
                    gotVideoFrameCallback(pFrameVideo);
                }

                break;
            }


        }
        return res;
    }

    

    bool createHwCtx(AVCodecContext *ctx, const AVHWDeviceType type) {
        if (av_hwdevice_ctx_create(&hwDeviceCtx, type, nullptr, nullptr, 0) < 0) {
            return false;
        }
        ctx->hw_device_ctx = av_buffer_ref(hwDeviceCtx);

        return true;
    }

    void CloseVideo() {
        if (pVideoCodecCtx) {
            avcodec_free_context(&pVideoCodecCtx);
            pVideoCodecCtx = nullptr;
            videoStreamIndex = -1;
        }
    }
    std::optional<std::string> hwDecoderName;
    bool HasVideo = false;

    
    float videoFramerate = 0.0f;
    double videoBaseTime = 0.0;

    int width{};
    int height{};
    bool hwDecoderEnabled = false;
    bool forceSwDecoder = false;

    volatile uint64_t bytesSecond = 0;
    uint64_t bitrate = 0;

    // NALU callback (video/audio)
    std::function<void(const std::shared_ptr<AVPacket> &packet)> gotPktCallback;
    std::function<void(const std::shared_ptr<AVFrame> &frame)> gotVideoFrameCallback;
    std::function<void(uint64_t bitrate)> bitrateUpdateCallback;
private: 
    // Helper function to select the best available hardware decoder
    bool selectHardwareDecoder(const AVCodec* codec);
    
    AVPixelFormat hwPixFmt;
    AVHWDeviceType hwDecoderType = AV_HWDEVICE_TYPE_NONE;
    AVFormatContext* pFormatCtx = nullptr;
    AVCodecContext *pVideoCodecCtx = nullptr;
    AVBufferRef *hwDeviceCtx = nullptr;
    std::shared_ptr<AVFrame> hwFrame;

    std::chrono::time_point<std::chrono::steady_clock> startTime;
    int videoStreamIndex = -1;

    bool sourceIsOpened = false;
    uint64_t lastCountBitrateTime = 0;
    volatile bool dropCurrentVideoFrame = false;
    void calcBitrate(int packetSize) {
        bytesSecond += packetSize;
        uint64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::system_clock::now().time_since_epoch())
                        .count();
        if (now - lastCountBitrateTime >= 1000) {
            bitrate = bytesSecond * 8 * 1000 / (now - lastCountBitrateTime);
            bytesSecond = 0;

            emitBitrateUpdate(bitrate);

            lastCountBitrateTime = now;
        }
    }   

    void emitBitrateUpdate(uint64_t pBitrate) {
        bitrateUpdateCallback(pBitrate);
    }

    bool selectHardwareDecoder(const AVCodec* codec) {
        // Collect all available hardware decoders first
        std::vector<std::pair<AVHWDeviceType, AVPixelFormat>> availableDecoders;
        
        for (int configIndex = 0;; configIndex++) {
            const AVCodecHWConfig *config = avcodec_get_hw_config(codec, configIndex);
            if (!config) {
                break;
            }

            if (config->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX) {
                availableDecoders.push_back({config->device_type, config->pix_fmt});
                auto decoderName = std::string(av_hwdevice_get_type_name(config->device_type));
                Env::PutLog(LogLevel::Info, "Found hardware decoder: " + decoderName);
            }
        }

        if (availableDecoders.empty()) {
            Env::PutLog(LogLevel::Warn, "No hardware decoders found for this codec");
            return false;
        }

        // Define priority order (higher number = higher priority)
        auto getDecoderPriority = [](AVHWDeviceType type) -> int {
            switch (type) {
                case AV_HWDEVICE_TYPE_D3D12VA: return 30;  // Newest, best performance
                case AV_HWDEVICE_TYPE_D3D11VA: return 20;  // Good performance, widely supported
                case AV_HWDEVICE_TYPE_DXVA2:   return 10;  // Older but compatible
                case AV_HWDEVICE_TYPE_CUDA:    return 25;  // Good for NVIDIA
                case AV_HWDEVICE_TYPE_NVDEC:   return 25;  // NVIDIA dedicated
                case AV_HWDEVICE_TYPE_QSV:     return 15;  // Intel Quick Sync
                default: return 5;  // Unknown/other decoders
            }
        };

        // Sort by priority (highest first)
        std::sort(availableDecoders.begin(), availableDecoders.end(),
            [&getDecoderPriority](const auto& a, const auto& b) {
                return getDecoderPriority(a.first) > getDecoderPriority(b.first);
            });

        // Try to initialize decoders in priority order
        for (const auto& [deviceType, pixFmt] : availableDecoders) {
            auto decoderName = std::string(av_hwdevice_get_type_name(deviceType));
            Env::PutLog(LogLevel::Info, "Trying hardware decoder: " + decoderName);

            hwPixFmt = pixFmt;
            hwDecoderType = deviceType;

            std::ostringstream oss;
            oss << "Hardware acceleration pixel format: " << hwPixFmt;
            Env::PutLog(LogLevel::Info, oss.str());

            bool success = createHwCtx(pVideoCodecCtx, hwDecoderType);

            if (success) {
                hwDecoderName = decoderName;
                Env::PutLog(LogLevel::Info, "Successfully using hardware decoder: " + decoderName);
                return true;
            } else {
                Env::PutLog(LogLevel::Warn, "Failed to create hardware context for: " + decoderName);
            }
        }

        Env::PutLog(LogLevel::Warn, "No valid hardware decoder found, disabling hardware decoding");
        return false;
    }
};
