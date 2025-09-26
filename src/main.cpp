#include "ffmpeg_decoder.h"
#include <queue>

std::queue<std::shared_ptr<AVFrame>> videoFrameQueue;
std::mutex mtx;

int main() {
    FfmpegDecoder decoder;
    std::string filePath = "C:\\Projects\\uav\\aviateur\\build\\bin\\Debug\\sdp\\sdp5600.sdp";
    decoder.openInput(filePath, false);

    std::string decoder_name = decoder.hwDecoderName.has_value() ? decoder.hwDecoderName.value() : "N/A";
    std::cout << "Used decoder: " << decoder_name << std::endl;

    // Bitrate callback.
    decoder.bitrateUpdateCallback = [](uint64_t bitrate) { 
        // GuiInterface::Instance().EmitBitrateUpdate(bitrate); 
    };

    while (true) {
        try {
            // Getting frame.
            auto frame = decoder.GetNextFrame();
            if (!frame)  continue;

            // Push frame to the buffer queue.
            std::lock_guard lck(mtx);
            if (videoFrameQueue.size() > 10)  videoFrameQueue.pop();
            videoFrameQueue.push(frame);
        }
        // Decoder error. But continue.
        catch (const SendPacketException &e) {
            Env::PutLog(LogLevel::Error, e.what());
            // GuiInterface::Instance().ShowTip(FTR("invalid input data"));
        }
        // Read frame error, mostly due to a lost signal. But continue.
        catch (const ReadFrameException &e) {
            Env::PutLog(LogLevel::Error, e.what());
            // GuiInterface::Instance().ShowTip(FTR("signal lost"));
        }
        // Break on other unknown errors.
        catch (const std::exception &e) {
            Env::PutLog(LogLevel::Error, e.what());
            break;
        }
    }

    return 0;
}