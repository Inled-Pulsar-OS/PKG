#include "animated_image.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

namespace finder {

namespace {
constexpr std::size_t kMemoryBudget = 192u * 1024u * 1024u;
constexpr std::size_t kMaxFrames = 4000;

struct FormatDeleter {
    void operator()(AVFormatContext* f) const { avformat_close_input(&f); }
};
struct CodecDeleter {
    void operator()(AVCodecContext* c) const { avcodec_free_context(&c); }
};
struct FrameDeleter {
    void operator()(AVFrame* f) const { av_frame_free(&f); }
};
struct PacketDeleter {
    void operator()(AVPacket* p) const { av_packet_free(&p); }
};
struct SwsDeleter {
    void operator()(SwsContext* s) const { sws_freeContext(s); }
};
}  // namespace

bool mayBeAnimated(const std::string& path) {
    const auto dot = path.rfind('.');
    if (dot == std::string::npos) return false;
    std::string ext = path.substr(dot + 1);
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return std::tolower(c); });
    return ext == "gif" || ext == "webp" || ext == "apng";
}

std::shared_ptr<AnimatedImage> decodeAnimation(const std::string& path, const std::atomic<bool>& cancel, int maxDimension) {
    AVFormatContext* raw = nullptr;
    if (avformat_open_input(&raw, path.c_str(), nullptr, nullptr) < 0) return nullptr;
    std::unique_ptr<AVFormatContext, FormatDeleter> fmt(raw);
    if (avformat_find_stream_info(fmt.get(), nullptr) < 0) return nullptr;

    const AVCodec* codec = nullptr;
    const int stream = av_find_best_stream(fmt.get(), AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
    if (stream < 0 || !codec) return nullptr;
    std::unique_ptr<AVCodecContext, CodecDeleter> ctx(avcodec_alloc_context3(codec));
    if (!ctx || avcodec_parameters_to_context(ctx.get(), fmt->streams[stream]->codecpar) < 0) return nullptr;
    if (avcodec_open2(ctx.get(), codec, nullptr) < 0) return nullptr;
    const int srcW = ctx->width, srcH = ctx->height;
    if (srcW <= 0 || srcH <= 0) return nullptr;

    const float scale = std::min(1.0f, static_cast<float>(maxDimension) / static_cast<float>(std::max(srcW, srcH)));
    const int outW = std::max(1, static_cast<int>(std::lround(srcW * scale)));
    const int outH = std::max(1, static_cast<int>(std::lround(srcH * scale)));
    const std::size_t frameBytes = static_cast<std::size_t>(outW) * outH * 4;
    const std::size_t maxByBudget = std::max<std::size_t>(2, kMemoryBudget / frameBytes);

    auto result = std::make_shared<AnimatedImage>();
    result->width = outW;
    result->height = outH;
    const AVRational tb = fmt->streams[stream]->time_base;

    std::unique_ptr<AVPacket, PacketDeleter> packet(av_packet_alloc());
    std::unique_ptr<AVFrame, FrameDeleter> frame(av_frame_alloc());
    std::unique_ptr<SwsContext, SwsDeleter> sws;
    std::vector<double> pts;  // for frames without an explicit duration

    auto takeFrame = [&]() -> bool {
        sws.reset(sws_getCachedContext(sws.release(), frame->width, frame->height, static_cast<AVPixelFormat>(frame->format), outW, outH,
                                       AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr, nullptr));
        if (!sws) return false;
        std::vector<std::uint8_t> rgba(frameBytes);
        std::uint8_t* dst[4] = {rgba.data(), nullptr, nullptr, nullptr};
        const int dstStride[4] = {outW * 4, 0, 0, 0};
        sws_scale(sws.get(), frame->data, frame->linesize, 0, frame->height, dst, dstStride);
        double d = 0;
        if (frame->duration > 0) d = static_cast<double>(frame->duration) * av_q2d(tb);
        const double p = frame->pts == AV_NOPTS_VALUE ? -1.0 : static_cast<double>(frame->pts) * av_q2d(tb);
        pts.push_back(p);
        result->delays.push_back(d);
        result->frames.push_back(std::move(rgba));
        return true;
    };

    bool stop = false;
    auto drain = [&]() {
        while (!stop) {
            const int r = avcodec_receive_frame(ctx.get(), frame.get());
            if (r < 0) break;
            if (!takeFrame()) stop = true;
            av_frame_unref(frame.get());
            if (result->frames.size() >= kMaxFrames || result->frames.size() >= maxByBudget) {
                result->truncated = true;
                stop = true;
            }
        }
    };

    while (!stop && av_read_frame(fmt.get(), packet.get()) >= 0) {
        if (cancel.load()) return nullptr;
        if (packet->stream_index == stream && avcodec_send_packet(ctx.get(), packet.get()) >= 0) drain();
        av_packet_unref(packet.get());
    }
    if (!stop) {
        avcodec_send_packet(ctx.get(), nullptr);  // flush
        drain();
    }
    if (cancel.load() || result->frames.size() < 2) return nullptr;

    // Frames with no duration: the gap to the next one; the last one repeats the previous delay. Browsers treat a
    // delay of 0 / 10 ms or less as 100 ms, so GIFs made for old software don't play at 100 fps.
    for (std::size_t i = 0; i < result->delays.size(); ++i) {
        double& d = result->delays[i];
        if (d <= 0 && i + 1 < pts.size() && pts[i] >= 0 && pts[i + 1] > pts[i]) d = pts[i + 1] - pts[i];
        if (d <= 0 && i > 0) d = result->delays[i - 1];
        if (d < 0.02) d = 0.1;
    }
    return result;
}

}  // namespace finder
