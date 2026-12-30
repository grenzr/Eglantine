// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <chrono>
#include <memory>
#include <QString>
#include <QTimer>
#include <QtGlobal>

#include "yuzu/util/qml_panel.h"

#if !QT_CONFIG(movie)
#define YUZU_QT_MOVIE_MISSING 1
#endif

namespace Loader {
class AppLoader;
}

namespace VideoCore {
enum class LoadCallbackStage;
}

class ImageStoreProvider;
class QBuffer;
class QByteArray;
class QMovie;
class QPropertyAnimation;

class LoadingScreen : public QmlPanel {
    Q_OBJECT

    Q_PROPERTY(QString titleText READ titleText NOTIFY contentChanged)
    Q_PROPERTY(QString stageText READ stageText NOTIFY progressChanged)
    Q_PROPERTY(QString detailText READ detailText NOTIFY progressChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY progressChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(bool hasIcon READ hasIcon NOTIFY contentChanged)
    Q_PROPERTY(bool hasHero READ hasHero NOTIFY contentChanged)
    Q_PROPERTY(bool hasLogo READ hasLogo NOTIFY contentChanged)
    Q_PROPERTY(bool hasBanner READ hasBanner NOTIFY bannerChanged)
    Q_PROPERTY(int imageRevision READ imageRevision NOTIFY contentChanged)
    Q_PROPERTY(int bannerRevision READ bannerRevision NOTIFY bannerChanged)
    Q_PROPERTY(qreal contentOpacity READ contentOpacity WRITE setContentOpacity NOTIFY
                   contentOpacityChanged)

public:
    explicit LoadingScreen(QWidget* parent = nullptr);

    ~LoadingScreen();

    void Prepare(Loader::AppLoader& loader);

    void Clear();

    void OnLoadProgress(VideoCore::LoadCallbackStage stage, std::size_t value, std::size_t total);

    void OnLoadComplete();

    [[nodiscard]] QString titleText() const {
        return title_text;
    }
    [[nodiscard]] QString stageText() const {
        return stage_text;
    }
    [[nodiscard]] QString detailText() const {
        return detail_text;
    }
    [[nodiscard]] bool busy() const {
        return is_busy;
    }
    [[nodiscard]] double progress() const {
        return fraction;
    }
    [[nodiscard]] bool hasIcon() const {
        return has_icon;
    }
    [[nodiscard]] bool hasHero() const {
        return has_hero;
    }
    [[nodiscard]] bool hasLogo() const {
        return has_logo;
    }
    [[nodiscard]] bool hasBanner() const {
        return has_banner;
    }
    [[nodiscard]] int imageRevision() const {
        return image_revision;
    }
    [[nodiscard]] int bannerRevision() const {
        return banner_revision;
    }
    [[nodiscard]] qreal contentOpacity() const {
        return content_opacity;
    }
    void setContentOpacity(qreal value);

signals:
    void LoadProgress(VideoCore::LoadCallbackStage stage, std::size_t value, std::size_t total);
    void Hidden();
    void contentChanged();
    void progressChanged();
    void bannerChanged();
    void contentOpacityChanged();

private:
    using Clock = std::chrono::steady_clock;

    void ShowBusy(const QString& text);
    void SetProgress(std::size_t value, std::size_t total);
    void SetBanner(const QImage& frame);
    void UpdateBuildText(std::size_t value, std::size_t total, Clock::time_point now);
    QString FormatRemaining(std::chrono::seconds remaining) const;

#ifndef YUZU_QT_MOVIE_MISSING
    std::unique_ptr<QMovie> animation;
    std::unique_ptr<QBuffer> backing_buf;
    std::unique_ptr<QByteArray> backing_mem;
#endif

    ImageStoreProvider* images = nullptr;
    QString title_text;
    QString stage_text;
    QString detail_text;
    bool is_busy = false;
    double fraction = 0.0;
    bool has_icon = false;
    bool has_hero = false;
    bool has_logo = false;
    bool has_banner = false;
    int image_revision = 0;
    int banner_revision = 0;
    qreal content_opacity = 1.0;

    std::unique_ptr<QPropertyAnimation> fadeout_animation;
    QTimer first_frame_timer;
    Clock::time_point first_frame_wait_start;

    VideoCore::LoadCallbackStage previous_stage;

    Clock::time_point build_start;
    Clock::time_point last_sample_time;
    Clock::time_point last_text_update;
    std::size_t last_sample_value = 0;
    double pipelines_per_second = 0.0;
};

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
Q_DECLARE_METATYPE(VideoCore::LoadCallbackStage);
#endif
