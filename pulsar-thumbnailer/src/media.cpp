// Video / audio / still-image probing and frame extraction via libav*.
#include "loaders.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/display.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}

namespace pt {

namespace {
struct MemIo { const uint8_t* p; size_t n; size_t pos; };

int memRead(void* o, uint8_t* buf, int sz) {
    MemIo* m = (MemIo*)o;
    if (m->pos >= m->n) return AVERROR_EOF;
    size_t k = std::min<size_t>(sz, m->n - m->pos);
    memcpy(buf, m->p + m->pos, k); m->pos += k;
    return (int)k;
}
int64_t memSeek(void* o, int64_t off, int whence) {
    MemIo* m = (MemIo*)o;
    if (whence & AVSEEK_SIZE) return (int64_t)m->n;
    whence &= ~AVSEEK_FORCE;
    int64_t np = whence == SEEK_SET ? off : whence == SEEK_CUR ? (int64_t)m->pos + off : (int64_t)m->n + off;
    if (np < 0 || np > (int64_t)m->n) return -1;
    m->pos = np;
    return np;
}
int interrupt(void*) { return expired() ? 1 : 0; }

struct Fmt {
    AVFormatContext* fc = nullptr;
    AVIOContext* io = nullptr;
    MemIo mem{};
    ~Fmt() {
        if (fc) avformat_close_input(&fc);
        if (io) { av_freep(&io->buffer); avio_context_free(&io); }
    }
};

std::string tag(AVDictionary* d, const char* k) {
    if (!d) return "";
    AVDictionaryEntry* e = av_dict_get(d, k, nullptr, 0);
    return e && e->value ? e->value : "";
}

void collectTags(AVDictionary* d, MediaTags& t) {
    if (!d) return;
    if (t.title.empty()) t.title = tag(d, "title");
    if (t.artist.empty()) t.artist = tag(d, "artist");
    if (t.artist.empty()) t.artist = tag(d, "author");
    if (t.album.empty()) t.album = tag(d, "album");
    if (t.albumArtist.empty()) t.albumArtist = tag(d, "album_artist");
    if (t.artist.empty()) t.artist = t.albumArtist;
}

double num_(const std::string& s) { return atof(s.c_str()); }
int rotationOf(AVStream* st, AVFrame* fr) {
    const int32_t* m = nullptr;
    if (fr) { AVFrameSideData* sd = av_frame_get_side_data(fr, AV_FRAME_DATA_DISPLAYMATRIX); if (sd && sd->size >= 36) m = (const int32_t*)sd->data; }
    if (!m) {
        const AVPacketSideData* sd = av_packet_side_data_get(st->codecpar->coded_side_data, st->codecpar->nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX);
        if (sd && sd->size >= 36) m = (const int32_t*)sd->data;
    }
    if (!m) {
        std::string r = tag(st->metadata, "rotate");
        if (r.empty()) return 0;
        int d = (int)std::lround(num_(r) / 90.0) * 90;
        return ((d % 360) + 360) % 360;   // legacy tag: clockwise degrees
    }
    double th = av_display_rotation_get(m);
    if (std::isnan(th)) return 0;
    int d = (int)std::lround(th / 90.0) * 90;   // counter-clockwise angle -> clockwise correction
    return ((-d % 360) + 360) % 360;
}

Surf frameToSurf(AVFrame* fr, AVStream* st, int maxdim) {
    bool hdrLinear = st->codecpar->codec_id == AV_CODEC_ID_RADIANCE_HDR;
    int w = fr->width, h = fr->height;
    if (w <= 0 || h <= 0 || (int64_t)w * h > 300'000'000) throw Fail("frame too large");
    AVRational sar = fr->sample_aspect_ratio;
    if (sar.num <= 0 || sar.den <= 0) sar = st->codecpar->sample_aspect_ratio;
    double dw = w, dh = h;
    if (sar.num > 0 && sar.den > 0) dw = w * (double)sar.num / sar.den;
    int rot = rotationOf(st, fr);
    double sw = (rot == 90 || rot == 270) ? dh : dw, sh = (rot == 90 || rot == 270) ? dw : dh;
    double f = std::min(1.0, (double)maxdim / std::max(sw, sh));
    int ow = std::max(1, (int)std::lround(dw * f)), oh = std::max(1, (int)std::lround(dh * f));
    AVPixelFormat pf = (AVPixelFormat)fr->format;
    if (!sws_isSupportedInput(pf)) throw Fail("unsupported pixel format");
    int flags = (ow < w || oh < h) ? SWS_AREA : SWS_BICUBIC;
    SwsContext* sc = sws_getContext(w, h, pf, ow, oh, AV_PIX_FMT_BGRA, flags, nullptr, nullptr, nullptr);
    if (!sc) throw Fail("sws failed");
    // colour matrix for YUV sources
    const AVPixFmtDescriptor* d = av_pix_fmt_desc_get(pf);
    if (d && !(d->flags & AV_PIX_FMT_FLAG_RGB)) {
        int cs = SWS_CS_DEFAULT;
        switch (fr->colorspace) {
            case AVCOL_SPC_BT709: cs = SWS_CS_ITU709; break;
            case AVCOL_SPC_BT470BG: case AVCOL_SPC_SMPTE170M: cs = SWS_CS_ITU601; break;
            case AVCOL_SPC_BT2020_NCL: case AVCOL_SPC_BT2020_CL: cs = SWS_CS_BT2020; break;
            default: cs = h >= 720 ? SWS_CS_ITU709 : SWS_CS_ITU601;
        }
        const int* inv; const int* tbl; int sr, dr, br, con, sat;
        if (sws_getColorspaceDetails(sc, (int**)&inv, &sr, (int**)&tbl, &dr, &br, &con, &sat) >= 0) {
            sr = fr->color_range == AVCOL_RANGE_JPEG ? 1 : 0;
            sws_setColorspaceDetails(sc, sws_getCoefficients(cs), sr, tbl, 1, br, con, sat);
        }
    }
    std::vector<uint8_t> buf((size_t)ow * oh * 4);
    uint8_t* dst[4] = {buf.data(), nullptr, nullptr, nullptr};
    int dls[4] = {ow * 4, 0, 0, 0};
    sws_scale(sc, fr->data, fr->linesize, 0, h, dst, dls);
    sws_freeContext(sc);
    if (hdrLinear) {
        uint8_t lut[256];
        for (int i = 0; i < 256; ++i) lut[i] = (uint8_t)std::lround(255.0 * std::pow(i / 255.0, 1 / 2.2));
        for (size_t i = 0; i < buf.size(); i += 4) { buf[i] = lut[buf[i]]; buf[i + 1] = lut[buf[i + 1]]; buf[i + 2] = lut[buf[i + 2]]; }
    }
    Surf s = fromBGRAStraight(buf.data(), ow, oh, ow * 4);
    return rotateDegrees(std::move(s), rot);
}

}  // namespace

MediaResult probeMedia(const std::string& path, const Blob* blob, int maxdim) {
    MediaResult res;
    Fmt F;
    F.fc = avformat_alloc_context();
    if (!F.fc) throw Fail("out of memory");
    F.fc->interrupt_callback.callback = interrupt;
    AVDictionary* opts = nullptr;
    av_dict_set(&opts, "protocol_whitelist", "file,pipe", 0);
    av_dict_set(&opts, "probesize", "8000000", 0);
    av_dict_set(&opts, "analyzeduration", "3000000", 0);
    std::string fname;
    if (blob) {
        F.mem = MemIo{blob->p, blob->n, 0};
        uint8_t* iobuf = (uint8_t*)av_malloc(32768);
        F.io = avio_alloc_context(iobuf, 32768, 0, &F.mem, memRead, nullptr, memSeek);
        if (!F.io) throw Fail("out of memory");
        F.fc->pb = F.io;
        F.fc->flags |= AVFMT_FLAG_CUSTOM_IO;
    } else {
        fname = "file:" + path;
    }
    int rc = avformat_open_input(&F.fc, blob ? "" : fname.c_str(), nullptr, &opts);
    av_dict_free(&opts);
    if (rc < 0) { F.fc = nullptr; throw Fail("not a media file"); }   // avformat frees fc on failure
    if (avformat_find_stream_info(F.fc, nullptr) < 0 && F.fc->nb_streams == 0) throw Fail("no streams");
    AVFormatContext* fc = F.fc;
    if (fc->duration > 0) res.duration = fc->duration / (double)AV_TIME_BASE;
    collectTags(fc->metadata, res.tags);

    int vi = -1, ai = -1;
    AVStream* pic = nullptr;
    AVStream* attach = nullptr;
    for (unsigned i = 0; i < fc->nb_streams; ++i) {
        AVStream* st = fc->streams[i];
        AVCodecParameters* cp = st->codecpar;
        collectTags(st->metadata, res.tags);
        if (cp->codec_type == AVMEDIA_TYPE_VIDEO) {
            if (st->disposition & AV_DISPOSITION_ATTACHED_PIC) { if (!pic) pic = st; }
            else if (vi < 0) vi = i;
        } else if (cp->codec_type == AVMEDIA_TYPE_AUDIO) { if (ai < 0) ai = i; }
        else if (cp->codec_type == AVMEDIA_TYPE_ATTACHMENT && cp->extradata_size > 64) {
            std::string mt = lower(tag(st->metadata, "mimetype")), fn = lower(tag(st->metadata, "filename"));
            if (mt.rfind("image/", 0) == 0 && (!attach || fn.find("cover") != std::string::npos)) attach = st;
        }
    }
    res.hasAudio = ai >= 0;
    res.hasVideo = vi >= 0;
    if (res.hasAudio && vi < 0 && !pic && !attach) {}   // plain audio
    // 1. embedded cover wins
    auto tryCover = [&](const uint8_t* d, size_t n) -> bool {
        Blob cb; cb.p = d; cb.n = n;
        try { res.img = loadImageBlob(cb, "", maxdim); res.hasCover = true; return true; } catch (const Fail&) { return false; }
    };
    if (pic && pic->attached_pic.size > 0 && tryCover(pic->attached_pic.data, pic->attached_pic.size)) return res;
    if (attach && tryCover(attach->codecpar->extradata, attach->codecpar->extradata_size)) return res;
    if (vi < 0) {
        if (!res.hasAudio) throw Fail("no audio or video stream");
        return res;
    }

    // 2. video: choose frame
    AVStream* st = fc->streams[vi];
    const AVCodec* codec = avcodec_find_decoder(st->codecpar->codec_id);
    if (!codec) throw Fail("no decoder");
    AVCodecContext* cc = avcodec_alloc_context3(codec);
    struct CG { AVCodecContext* c; ~CG() { avcodec_free_context(&c); } } cg{cc};
    avcodec_parameters_to_context(cc, st->codecpar);
    cc->thread_count = 4;
    cc->pkt_timebase = st->time_base;
    if (avcodec_open2(cc, codec, nullptr) < 0) throw Fail("cannot open decoder");
    AVPacket* pk = av_packet_alloc();
    AVFrame* fr = av_frame_alloc();
    struct PG { AVPacket* p; AVFrame* f; ~PG() { av_packet_free(&p); av_frame_free(&f); } } pg{pk, fr};

    std::string fmtName = fc->iformat && fc->iformat->name ? fc->iformat->name : "";
    bool still = res.duration <= 0 || fmtName.find("_pipe") != std::string::npos || fmtName == "image2" || fmtName == "gif" || fmtName == "apng" ||
                 fmtName == "webp_pipe" || (st->nb_frames == 1) || (st->avg_frame_rate.num == 0 && fc->nb_streams == 1 && res.duration < 0.5);
    res.isStill = still && !res.hasAudio;
    res.duration = std::max(res.duration, 0.0);

    auto grab = [&](double t, bool keyOnly, int seq) -> Surf {
        int64_t start = st->start_time != AV_NOPTS_VALUE ? st->start_time : 0;
        int64_t ts = start + (int64_t)(t / av_q2d(st->time_base));
        if (t > 0) {
            if (av_seek_frame(fc, vi, ts, AVSEEK_FLAG_BACKWARD) < 0) av_seek_frame(fc, -1, (int64_t)(t * AV_TIME_BASE), AVSEEK_FLAG_BACKWARD);
        } else {
            // back to the very beginning: timestamp seeks may skip the first key frame in index-less formats
            if (av_seek_frame(fc, vi, 0, AVSEEK_FLAG_BYTE) < 0) av_seek_frame(fc, vi, start, AVSEEK_FLAG_BACKWARD);
        }
        avcodec_flush_buffers(cc);
        cc->skip_frame = (keyOnly && t > 0) ? AVDISCARD_NONKEY : AVDISCARD_DEFAULT;
        int packets = 0, decoded = 0;
        AVFrame* last = av_frame_alloc();
        struct LG { AVFrame* f; ~LG() { av_frame_free(&f); } } lg{last};
        bool eof = false;
        while (!expired()) {
            int r = eof ? AVERROR_EOF : av_read_frame(fc, pk);
            if (r < 0) {
                if (!eof) { eof = true; avcodec_send_packet(cc, nullptr); }
            } else {
                if (pk->stream_index != vi) { av_packet_unref(pk); continue; }
                ++packets;
                avcodec_send_packet(cc, pk);
                av_packet_unref(pk);
            }
            for (;;) {
                int e = avcodec_receive_frame(cc, fr);
                if (e < 0) break;
                ++decoded;
                int64_t pts = fr->best_effort_timestamp;
                bool accept = t > 0 ? (keyOnly || pts == AV_NOPTS_VALUE || pts + (int64_t)(0.2 / av_q2d(st->time_base)) >= ts || decoded >= 120)
                                    : decoded >= std::max(1, seq);
                if (accept) { Surf s = frameToSurf(fr, st, maxdim); av_frame_unref(fr); return s; }
                av_frame_unref(last);
                av_frame_ref(last, fr);
                av_frame_unref(fr);
            }
            if (eof) break;
            if (packets > 4000) break;
        }
        if (last->data[0] && seq > 0) return frameToSurf(last, st, maxdim);   // short stream: use the last decoded frame
        return Surf();
    };

    std::vector<double> pos;
    double d = res.duration;
    if (still || d <= 0) pos = {0};
    else {
        double t0 = d < 10 ? std::min(1.0, d * 0.5) : d * 0.10;
        pos = {t0, d * 0.30, d * 0.55, d * 0.80, 0.0, -1.0};
    }
    Surf best; double bestLuma = -1;
    for (size_t i = 0; i < pos.size() && !expired(); ++i) {
        Surf s;
        try { if (pos[i] < 0) s = grab(0, false, 75); else { s = grab(pos[i], true, 1); if (!s && pos[i] > 0) s = grab(pos[i], false, 1); } } catch (const Fail&) { if (!best && i + 1 == pos.size()) throw; }
        if (!s) continue;
        double l = still ? 255 : meanLuma(s);
        if (l > bestLuma) { bestLuma = l; best = std::move(s); }
        if (bestLuma >= 14) break;
        if (i + 2 == pos.size() && best) break;   // skip the sequential fallback when anything was found
    }
    if (!best) throw Fail("could not decode a frame");
    res.img = std::move(best);
    return res;
}

}  // namespace pt
