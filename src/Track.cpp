#include "Track.h"

#include <QFileInfo>
#include <algorithm>
#include <cmath>

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswresample/swresample.h>
}

namespace {
struct Input {
    AVFormatContext* format = nullptr;
    int index = -1;

    explicit Input(const QString& path) {
        if (!QFileInfo(path).isFile()) return;
        AVDictionary* options = nullptr;
        av_dict_set(&options, "protocol_whitelist", "file", 0);
        if (avformat_open_input(&format, path.toUtf8().constData(), nullptr, &options) >= 0
            && avformat_find_stream_info(format, nullptr) >= 0)
            index = av_find_best_stream(format, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
        av_dict_free(&options);
    }
    ~Input() { avformat_close_input(&format); }

    QString tag(const char* name) const {
        auto* entry = av_dict_get(format->metadata, name, nullptr, 0);
        if (!entry) entry = av_dict_get(format->streams[index]->metadata, name, nullptr, 0);
        return entry ? QString::fromUtf8(entry->value).trimmed() : QString();
    }
};
}

QString clockText(double seconds) {
    const int t = int(std::max(0.0, seconds));
    return QString("%1:%2").arg(t / 60, 2, 10, QChar('0')).arg(t % 60, 2, 10, QChar('0'));
}

Track readTrack(const QString& path) {
    Input input(path);
    if (input.index < 0) return {};
    Track track{path, input.tag("title"), input.tag("artist")};
    if (track.artist.isEmpty()) track.artist = input.tag("album_artist");
    const QString name = QFileInfo(path).completeBaseName();
    const auto split = name.indexOf(" - ");
    if (track.title.isEmpty())
        track.title = split > 0 ? name.mid(split + 3).trimmed() : name;
    if (track.artist.isEmpty() && split > 0) track.artist = name.left(split).trimmed();
    if (input.format->duration > 0)
        track.duration = double(input.format->duration) / AV_TIME_BASE;
    return track;
}

QImage readCover(const QString& path) {
    Input input(path);
    if (input.index < 0) return {};
    for (unsigned i = 0; i < input.format->nb_streams; ++i) {
        const auto& pic = input.format->streams[i]->attached_pic;
        if (pic.size > 0) {
            auto image = QImage::fromData(pic.data, pic.size);
            if (!image.isNull()) return image;
        }
    }
    const QString dir = QFileInfo(path).absolutePath();
    for (auto name : {"/cover.jpg", "/cover.png", "/folder.jpg"}) {
        QImage image(dir + name);
        if (!image.isNull()) return image;
    }
    return {};
}

// Decode only a short mono excerpt. No source filename, tags or artwork leave the player.
QByteArray readSongSample(const QString& path, double position) {
    Input input(path);
    if (input.index < 0) return {};
    auto* stream = input.format->streams[input.index];
    auto* codec = avcodec_find_decoder(stream->codecpar->codec_id);
    if (!codec) return {};
    auto* ctx = avcodec_alloc_context3(codec);
    SwrContext* swr = nullptr;
    AVChannelLayout mono = AV_CHANNEL_LAYOUT_MONO;
    QByteArray pcm;
    if (ctx && avcodec_parameters_to_context(ctx, stream->codecpar) >= 0
        && avcodec_open2(ctx, codec, nullptr) >= 0
        && swr_alloc_set_opts2(&swr, &mono, AV_SAMPLE_FMT_S16, 16000,
                               &ctx->ch_layout, ctx->sample_fmt, ctx->sample_rate, 0, nullptr) >= 0
        && swr_init(swr) >= 0) {
        if (position > 0)
            av_seek_frame(input.format, input.index, int64_t(position / av_q2d(stream->time_base)), AVSEEK_FLAG_BACKWARD);
        auto* packet = av_packet_alloc();
        auto* frame = av_frame_alloc();
        constexpr int samples = 16000 * 10;
        pcm.resize(samples * 2);
        int count = 0;
        while (packet && frame && count < samples && av_read_frame(input.format, packet) >= 0) {
            if (packet->stream_index == input.index && avcodec_send_packet(ctx, packet) >= 0) {
                while (count < samples && avcodec_receive_frame(ctx, frame) >= 0) {
                    auto* dest = reinterpret_cast<uint8_t*>(pcm.data()) + 2 * count;
                    int n = swr_convert(swr, &dest, samples - count, frame->extended_data, frame->nb_samples);
                    if (n < 0) break;
                    count += n;
                }
            }
            av_packet_unref(packet);
        }
        pcm.resize(count * 2);
        av_frame_free(&frame);
        av_packet_free(&packet);
    }
    swr_free(&swr);
    avcodec_free_context(&ctx);
    return pcm;
}
