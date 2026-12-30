// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <QBuffer>
#include <QByteArray>
#include <QFileInfo>
#include <QIODevice>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QQmlEngine>
#include <QQuickWidget>
#include <QUrl>
#include "core/frontend/framebuffer_layout.h"
#include "core/loader/loader.h"
#include "qt_common/util/game_art.h"
#include "video_core/rasterizer_interface.h"
#include "yuzu/loading_screen.h"
#include "yuzu/util/image_store_provider.h"

#if !YUZU_QT_MOVIE_MISSING
#include <QMovie>
#endif

namespace {

constexpr int IconSize = 128;
constexpr std::chrono::milliseconds BuildDetailDelay{300};
constexpr std::chrono::milliseconds TextUpdateInterval{100};
constexpr std::chrono::milliseconds RateSampleInterval{500};
constexpr std::chrono::seconds EtaDelay{2};
constexpr double RateSmoothing = 0.3;

QImage RoundedIcon(const QImage& image, int size) {
    QImage out(QSize(size, size), QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);

    QPainter painter(&out);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath clip;
    const qreal radius = size * 0.16;
    clip.addRoundedRect(QRectF(0, 0, size, size), radius, radius);
    painter.setClipPath(clip);
    painter.drawImage(QRectF(0, 0, size, size), image);
    return out;
}

QImage TransparentStartupFrame(const QImage& source) {
    if (source.isNull()) {
        return {};
    }
    const auto black_corner = [&source](int x, int y) {
        const QColor color = source.pixelColor(x, y);
        return color.alpha() == 255 && color.red() <= 4 && color.green() <= 4 &&
               color.blue() <= 4;
    };
    if (!black_corner(0, 0) || !black_corner(source.width() - 1, 0) ||
        !black_corner(0, source.height() - 1) ||
        !black_corner(source.width() - 1, source.height() - 1)) {
        return source;
    }

    QImage image = source.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < image.height(); ++y) {
        auto* pixels = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const QRgb pixel = pixels[x];
            const int brightness = std::max({qRed(pixel), qGreen(pixel), qBlue(pixel)});
            if (brightness == 0) {
                pixels[x] = qRgba(0, 0, 0, 0);
            } else {
                const int alpha = qAlpha(pixel) * brightness / 255;
                pixels[x] = qRgba(qRed(pixel) * 255 / brightness, qGreen(pixel) * 255 / brightness,
                                  qBlue(pixel) * 255 / brightness, alpha);
            }
        }
    }
    return image;
}

}

LoadingScreen::LoadingScreen(QWidget* parent)
    : QmlPanel(parent), previous_stage(VideoCore::LoadCallbackStage::Complete) {
    setObjectName(QStringLiteral("loadingScreen"));
    setMinimumSize(Layout::MinimumSize::Width, Layout::MinimumSize::Height);

    images = new ImageStoreProvider;
    View()->engine()->addImageProvider(QStringLiteral("loading"), images);

    fadeout_animation = std::make_unique<QPropertyAnimation>(this, "contentOpacity");
    fadeout_animation->setDuration(400);
    fadeout_animation->setStartValue(1.0);
    fadeout_animation->setEndValue(0.0);
    fadeout_animation->setEasingCurve(QEasingCurve::OutCubic);

    connect(fadeout_animation.get(), &QPropertyAnimation::finished, this, [this] {
        hide();
        setContentOpacity(1.0);
        emit Hidden();
    });
    connect(this, &LoadingScreen::LoadProgress, this, &LoadingScreen::OnLoadProgress,
            Qt::QueuedConnection);
    first_frame_timer.setInterval(1000);
    connect(&first_frame_timer, &QTimer::timeout, this, [this] {
        const auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                                 Clock::now() - first_frame_wait_start)
                                 .count();
        detail_text = tr("Waiting for the first frame · %1:%2 elapsed")
                          .arg(elapsed / 60)
                          .arg(elapsed % 60, 2, 10, QLatin1Char('0'));
        emit progressChanged();
    });
    qRegisterMetaType<VideoCore::LoadCallbackStage>();

    Expose(QStringLiteral("loading"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/LoadingScreen.qml")});
}

LoadingScreen::~LoadingScreen() = default;

void LoadingScreen::setContentOpacity(qreal value) {
    if (qFuzzyCompare(content_opacity, value)) {
        return;
    }
    content_opacity = value;
    emit contentOpacityChanged();
}

void LoadingScreen::Prepare(Loader::AppLoader& loader) {
    std::vector<u8> buffer;
    has_icon = false;
    if (loader.ReadIcon(buffer) == Loader::ResultStatus::Success) {
        QImage image;
        image.loadFromData(buffer.data(), static_cast<int>(buffer.size()));
        if (!image.isNull()) {
            const int pixels = static_cast<int>(IconSize * devicePixelRatioF());
            images->Set(QStringLiteral("icon"), RoundedIcon(image, pixels));
            has_icon = true;
        }
        buffer.clear();
    }

    u64 program_id = 0;
    QImage hero;
    if (loader.ReadProgramId(program_id) == Loader::ResultStatus::Success && program_id != 0) {
        const QString hero_path = QtCommon::GameArt::HeroPath(program_id);
        if (QFileInfo::exists(hero_path)) {
            hero.load(hero_path);
        }
    }
    has_hero = !hero.isNull();
    images->Set(QStringLiteral("hero"), hero);

    std::string name;
    if (loader.ReadTitle(name) == Loader::ResultStatus::Success) {
        title_text = QString::fromStdString(name);
    }

    if (loader.ReadBanner(buffer) == Loader::ResultStatus::Success) {
#ifdef YUZU_QT_MOVIE_MISSING
        QImage image;
        image.loadFromData(buffer.data(), static_cast<int>(buffer.size()));
        SetBanner(TransparentStartupFrame(image));
#else
        backing_mem = std::make_unique<QByteArray>(reinterpret_cast<char*>(buffer.data()),
                                                   static_cast<int>(buffer.size()));
        backing_buf = std::make_unique<QBuffer>(backing_mem.get());
        backing_buf->open(QIODevice::ReadOnly);
        animation = std::make_unique<QMovie>(backing_buf.get(), QByteArray());
        connect(animation.get(), &QMovie::frameChanged, this,
                [this] { SetBanner(TransparentStartupFrame(animation->currentImage())); });
        animation->start();
#endif
        buffer.clear();
    }
    has_logo = false;
    if (loader.ReadLogo(buffer) == Loader::ResultStatus::Success) {
        QImage logo;
        logo.loadFromData(buffer.data(), static_cast<int>(buffer.size()));
        has_logo = !logo.isNull();
        images->Set(QStringLiteral("logo"), logo);
    }

    ++image_revision;
    emit contentChanged();

    OnLoadProgress(VideoCore::LoadCallbackStage::Prepare, 0, 0);
}

void LoadingScreen::SetBanner(const QImage& frame) {
    images->Set(QStringLiteral("banner"), frame);
    has_banner = !frame.isNull();
    ++banner_revision;
    emit bannerChanged();
}

void LoadingScreen::OnLoadComplete() {
    first_frame_timer.stop();
    fadeout_animation->start(QPropertyAnimation::KeepWhenStopped);
}

void LoadingScreen::OnLoadProgress(VideoCore::LoadCallbackStage stage, std::size_t value,
                                   std::size_t total) {
    const auto now = Clock::now();
    const bool stage_changed = stage != previous_stage;
    previous_stage = stage;

    if (stage != VideoCore::LoadCallbackStage::Complete) {
        first_frame_timer.stop();
    }

    switch (stage) {
    case VideoCore::LoadCallbackStage::Prepare:
        ShowBusy(tr("Loading…"));
        return;
    case VideoCore::LoadCallbackStage::Complete:
        if (stage_changed || !first_frame_timer.isActive()) {
            ShowBusy(tr("Starting game…"));
            detail_text = tr("Waiting for the first frame · 0:00 elapsed");
            first_frame_wait_start = now;
            first_frame_timer.start();
            emit progressChanged();
        }
        return;
    case VideoCore::LoadCallbackStage::Build:
        break;
    }

    if (stage_changed) {
        build_start = now;
        last_sample_time = now;
        last_sample_value = value;
        last_text_update = {};
        pipelines_per_second = 0.0;
    }
    if (total == 0 || now - build_start < BuildDetailDelay) {
        ShowBusy(tr("Loading…"));
        return;
    }

    if (now - last_sample_time >= RateSampleInterval && value >= last_sample_value) {
        const double seconds = std::chrono::duration<double>(now - last_sample_time).count();
        const double rate = static_cast<double>(value - last_sample_value) / seconds;
        pipelines_per_second =
            pipelines_per_second == 0.0
                ? rate
                : RateSmoothing * rate + (1.0 - RateSmoothing) * pipelines_per_second;
        last_sample_time = now;
        last_sample_value = value;
    }

    SetProgress(value, total);
    if (value < total && now - last_text_update < TextUpdateInterval) {
        return;
    }
    last_text_update = now;
    UpdateBuildText(value, total, now);
}

void LoadingScreen::ShowBusy(const QString& text) {
    stage_text = text;
    detail_text.clear();
    is_busy = true;
    emit progressChanged();
}

void LoadingScreen::SetProgress(std::size_t value, std::size_t total) {
    const double next =
        total == 0 ? 0.0
                   : std::clamp(static_cast<double>(value) / static_cast<double>(total), 0.0, 1.0);
    if (!is_busy && next == fraction) {
        return;
    }
    is_busy = false;
    fraction = next;
    emit progressChanged();
}

void LoadingScreen::UpdateBuildText(std::size_t value, std::size_t total, Clock::time_point now) {
    stage_text = tr("Building shaders");

    const int percent = static_cast<int>(value * 100 / total);
    QString text = tr("%1 / %2  ·  %3%").arg(value).arg(total).arg(percent);
    if (value < total && now - build_start >= EtaDelay && pipelines_per_second > 0.0) {
        const auto remaining = std::chrono::seconds{static_cast<long long>(
            static_cast<double>(total - value) / pipelines_per_second + 0.5)};
        text += QStringLiteral("  ·  ") + FormatRemaining(remaining);
    }
    detail_text = text;
    emit progressChanged();
}

QString LoadingScreen::FormatRemaining(std::chrono::seconds remaining) const {
    const auto secs = remaining.count();
    if (secs < 10) {
        return tr("a few seconds left");
    }
    if (secs < 60) {
        return tr("about %1 s left").arg((secs + 4) / 5 * 5);
    }
    const auto minutes = (secs + 30) / 60;
    if (minutes < 60) {
        return tr("about %n min left", nullptr, static_cast<int>(minutes));
    }
    return tr("about %1 h %2 min left").arg(minutes / 60).arg(minutes % 60);
}

void LoadingScreen::Clear() {
    first_frame_timer.stop();
#ifndef YUZU_QT_MOVIE_MISSING
    animation.reset();
    backing_buf.reset();
    backing_mem.reset();
#endif
    is_busy = false;
    fraction = 0.0;
    emit progressChanged();
    for (const auto* name : {"icon", "hero", "logo", "banner"}) {
        images->Set(QString::fromLatin1(name), QImage{});
    }
    has_icon = false;
    has_hero = false;
    has_logo = false;
    has_banner = false;
    title_text.clear();
    ++image_revision;
    ++banner_revision;
    emit contentChanged();
    emit bannerChanged();
}
