#include "Recognition.h"
#include "Track.h"

#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <QDataStream>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QHttpMultiPart>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkReply>
#include <QPushButton>
#include <QTimer>
#include <QtConcurrentRun>

Recognition::Recognition(const QString& path, double position, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle("听歌识曲");
    setFixedWidth(430);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(26, 24, 26, 24);
    layout->setSpacing(16);
    auto* info = new QLabel("选择后，将截取当前歌曲或录制麦克风声音，向 AudD 在线发送最长 10 秒的音频用于识别。", this);
    info->setWordWrap(true);
    layout->addWidget(info);
    token_ = new QLineEdit(qEnvironmentVariable("AUDD_API_TOKEN"), this);
    token_->setEchoMode(QLineEdit::Password);
    token_->setPlaceholderText("AudD API Token（留空使用限额试用）");
    layout->addWidget(token_);
    auto* row = new QHBoxLayout;
    song_ = new QPushButton("识别当前歌曲", this);
    hasSong_ = !path.isEmpty();
    song_->setEnabled(hasSong_);
    mic_ = new QPushButton("录音识曲", this);
    row->addWidget(song_);
    row->addWidget(mic_);
    layout->addLayout(row);
    status_ = new QLabel(this);
    status_->setTextFormat(Qt::PlainText);
    status_->setWordWrap(true);
    status_->setMinimumHeight(48);
    status_->setText("识别结果将在这里显示");
    layout->addWidget(status_);
    apply_ = new QPushButton("将结果保存到曲库", this);
    apply_->hide();
    layout->addWidget(apply_);
    auto* cancel = new QPushButton("关闭", this);
    cancel->setDefault(true);
    mic_->setAutoDefault(false);
    song_->setAutoDefault(false);
    layout->addWidget(cancel);
    timer_ = new QTimer(this);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(apply_, &QPushButton::clicked, this, &QDialog::accept);
    connect(mic_, &QPushButton::clicked, this, &Recognition::listen);
    connect(song_, &QPushButton::clicked, this, [this, path, position] {
        fromSong_ = true;
        busy("正在截取音频…");
        auto* job = new QFutureWatcher<QByteArray>(this);
        connect(job, &QFutureWatcher<QByteArray>::finished, this, [this, job] {
            upload(job->result());
            job->deleteLater();
        });
        job->setFuture(QtConcurrent::run(readSongSample, path, position));
    });
    connect(timer_, &QTimer::timeout, this, [this] {
        constexpr int bytes = 16000 * 2 * 10;
        int n = int(SDL_GetQueuedAudioSize(device_));
        if (n >= bytes) {
            QByteArray pcm(bytes, Qt::Uninitialized);
            pcm.resize(SDL_DequeueAudio(device_, pcm.data(), bytes));
            stopListening();
            upload(pcm);
        } else if (SDL_GetAudioDeviceStatus(device_) != SDL_AUDIO_PLAYING) {
            stopListening();
            busy("录音已中断，请检查麦克风。", false);
        } else {
            status_->setText(QString("正在聆听…  %1 秒").arg(10 - n / 32000));
        }
    });
}

Recognition::~Recognition() { stopListening(); }

void Recognition::busy(const QString& text, bool active) {
    apply_->hide();
    status_->setText(text);
    token_->setEnabled(!active);
    mic_->setEnabled(!active);
    song_->setEnabled(!active && hasSong_);
}

void Recognition::listen() {
    fromSong_ = false;
    busy("正在开启麦克风…");
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
        SDL_AudioSpec spec{};
        spec.freq = 16000;
        spec.format = AUDIO_S16LSB;
        spec.channels = 1;
        spec.samples = 1024;
        device_ = SDL_OpenAudioDevice(nullptr, 1, &spec, nullptr, 0);
        if (device_) {
            SDL_PauseAudioDevice(device_, 0);
            timer_->start(100);
            return;
        }
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
    busy("无法开启麦克风，请检查设备和录音权限。", false);
}

void Recognition::stopListening() {
    timer_->stop();
    if (device_) {
        SDL_CloseAudioDevice(device_);
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        device_ = 0;
    }
}

void Recognition::upload(const QByteArray& pcm) {
    if (pcm.size() < 32000) {
        busy("音频过短或读取失败。", false);
        return;
    }
    busy("正在识别…");
    QByteArray wav;
    QDataStream out(&wav, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::LittleEndian);
    out.writeRawData("RIFF", 4);
    out << quint32(36 + pcm.size());
    out.writeRawData("WAVEfmt ", 8);
    out << quint32(16) << quint16(1) << quint16(1) << quint32(16000)
        << quint32(32000) << quint16(2) << quint16(16);
    out.writeRawData("data", 4);
    out << quint32(pcm.size());
    wav.append(pcm);

    auto* form = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    QHttpPart token, file;
    token.setRawHeader("Content-Disposition", "form-data; name=\"api_token\"");
    QByteArray key = token_->text().trimmed().toUtf8();
    token.setBody(key.isEmpty() ? QByteArray("test") : key);
    file.setRawHeader("Content-Disposition", "form-data; name=\"file\"; filename=\"clip.wav\"");
    file.setRawHeader("Content-Type", "audio/wav");
    file.setBody(wav);
    form->append(token);
    form->append(file);
    QNetworkRequest request(QUrl("https://api.audd.io/"));
    request.setTransferTimeout(20000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    auto* reply = network_.post(request, form);
    form->setParent(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const auto data = QJsonDocument::fromJson(reply->readAll()).object();
        if (data["status"].toString() == "error") {
            busy("识别失败，请检查 AudD Token 或请求额度。", false);
        } else if (reply->error() || data["status"].toString() != "success") {
            busy("无法连接识曲服务，请检查网络后重试。", false);
        } else {
            const auto result = data["result"].toObject();
            title = result["title"].toString();
            artist = result["artist"].toString();
            album = result["album"].toString().trimmed();
            busy(title.isEmpty() ? QString("没有找到匹配的歌曲，请换一段试试。")
                                 : title + "\n" + artist + (album.isEmpty() ? "" : " · " + album), false);
            apply_->setVisible(fromSong_ && !title.isEmpty());
        }
    });
}
