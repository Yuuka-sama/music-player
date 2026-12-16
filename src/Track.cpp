#include "Track.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <algorithm>
#include <cmath>

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswresample/swresample.h>
}

namespace {
bool damaged(const QString& text) {
    // A question mark at the end of a title can be intentional.
    return text.contains(QChar::ReplacementCharacter) || text == "?" || text.contains("??");
}

bool placeholder(const QString& text) {
    return text == "未知标题" || text == "未知艺术家" || text == "未知歌手" ||
           text == "未知专辑" || text.compare("Unknown Artist",Qt::CaseInsensitive)==0 ||
           text.compare("Unknown Album",Qt::CaseInsensitive)==0;
}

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
        // WAV can expose both lossy RIFF INFO and Unicode ID3 under the same key.
        // FFmpeg converts the readable values to UTF-8, retaining duplicate keys.
        QString best;
        for (const auto* tags : {format->metadata, format->streams[index]->metadata}) {
            const AVDictionaryEntry* entry = nullptr;
            while ((entry = av_dict_get(tags,name,entry,0))) {
                const auto value = QString::fromUtf8(entry->value).trimmed();
                if (value.isEmpty() || damaged(value) || placeholder(value)) continue;
                if (best.isEmpty()) best = value;
                if (std::any_of(value.cbegin(),value.cend(),[](QChar c){ return c.unicode() > 127; }))
                    return value;
            }
            if (!best.isEmpty()) break;
        }
        return best;
    }
};
}

QString clockText(double seconds) {
    const int t = int(std::max(0.0, seconds));
    return QString("%1:%2").arg(t / 60, 2, 10, QChar('0')).arg(t % 60, 2, 10, QChar('0'));
}

QStringList Track::authors() const {
    static const QRegularExpression separator(R"([;；、]|\s+/\s+)");
    QStringList names;
    auto append = [&](const QString& credit) {
        for (auto name : credit.split(separator, Qt::SkipEmptyParts)) {
            name = name.trimmed();
            if (!name.isEmpty() && !names.contains(name, Qt::CaseInsensitive))
                names.append(name);
        }
    };
    append(artist);
    for (const auto& credit : credits) append(credit);
    return names;
}

bool Track::needsTagRepair() const {
    return damaged(title) || damaged(artist) || damaged(album) ||
           std::any_of(credits.cbegin(),credits.cend(),damaged);
}

void Track::mergeTags(const Track& file) {
    // Retain good library values, including corrections saved by recognition.
    auto repair = [](QString& saved, const QString& source) {
        if (saved.isEmpty() || damaged(saved) || placeholder(saved)) saved = source;
    };
    repair(title,file.title);
    repair(artist,file.artist);
    repair(album,file.album);
    if (credits.isEmpty() || std::any_of(credits.cbegin(),credits.cend(),damaged))
        credits = file.credits;
    if (!disc) disc = file.disc;
    if (!number) number = file.number;
}

Track readTrack(const QString& path) {
    Input input(path);
    if (input.index < 0) return {};
    Track track{path, input.tag("title"), input.tag("artist")};
    track.album = input.tag("album");
    track.disc = input.tag("disc").section('/',0,0).toInt();
    track.number = input.tag("track").section('/',0,0).toInt();
    for (auto tag : {"author", "composer"}) {
        const auto name = input.tag(tag);
        if (!name.isEmpty()) track.credits.append(name);
    }
    if (track.artist.isEmpty()) track.artist = input.tag("album_artist");
    const QString name = QFileInfo(path).completeBaseName();
    const auto split = name.indexOf(" - ");
    if (track.title.isEmpty())
        track.title = split > 0 ? name.mid(split + 3).trimmed() : name;
    if (track.artist.isEmpty() && split > 0) {
        const auto prefix = name.left(split).trimmed();
        bool trackNumber = false;
        prefix.toInt(&trackNumber);
        if (!trackNumber) track.artist = prefix;
    }
    if (input.format->duration > 0)
        track.duration = double(input.format->duration) / AV_TIME_BASE;
    return track;
}

// Use the same canonical audio path as the library, never a shared folder cover.
static QString trackCoverFile(const QString& path) {
    static const QDir folder = QFileInfo(QSettings(QSettings::IniFormat, QSettings::UserScope,
        "MyPlayer", "library").fileName()).dir();
    const auto key = QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256).toHex();
    return folder.filePath("covers/" + QString::fromLatin1(key) + ".png");
}

bool saveTrackCover(const QString& path, const QImage& image) {
    if (path.isEmpty() || image.isNull()) return false;
    const QString file = trackCoverFile(path);
    if (!QFileInfo(file).dir().mkpath(".")) return false;
    QSaveFile out(file);
    return out.open(QIODevice::WriteOnly) && image.save(&out,"PNG") && out.commit();
}

QImage readCover(const QString& path) {
    if (path.isEmpty()) return {};
    const auto file = trackCoverFile(path);
    if (QFileInfo::exists(file)) {
        QImage image(file);
        if (!image.isNull()) return image;
    }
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

QImage coverThumbnail(const QImage& art) {
    if (art.isNull()) return {};
    const int side = std::min(art.width(),art.height());
    return art.copy((art.width()-side)/2,(art.height()-side)/2,side,side)
              .scaled(76,76,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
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
