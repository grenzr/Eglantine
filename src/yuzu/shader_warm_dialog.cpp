// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cmath>
#include <exception>

#include <QFileInfo>
#include <QIcon>
#include <QLocale>
#include <QPixmap>
#include <QQmlEngine>
#include <QQuickWidget>
#include <QTimer>
#include <QUrl>

#include "common/fs/path_util.h"
#include "core/core.h"
#include "core/file_sys/vfs/vfs_real.h"
#include "core/loader/loader.h"
#include "video_core/shader_warm/shader_warm_builder.h"
#include "yuzu/shader_warm_dialog.h"
#include "yuzu/util/image_store_provider.h"

namespace ShaderWarm = VideoCommon::ShaderWarm;

namespace {

constexpr int ProgressSteps = 10000;
constexpr double SmoothingSeconds = 0.35;
constexpr double RateWindowSeconds = 15.0;

std::pair<QString, QPixmap> ReadGameInfo(Core::System& system,
                                         const std::filesystem::path& game_path) {
    const std::string path = Common::FS::PathToUTF8String(game_path);
    QString name = QFileInfo(QString::fromStdString(path)).completeBaseName();
    QPixmap icon;
    FileSys::RealVfsFilesystem filesystem;
    if (const auto loader =
            Loader::GetLoader(system, filesystem.OpenFile(path, FileSys::OpenMode::Read))) {
        std::string title;
        if (loader->ReadTitle(title) == Loader::ResultStatus::Success && !title.empty()) {
            name = QString::fromStdString(title);
        }
        std::vector<u8> bytes;
        if (loader->ReadIcon(bytes) == Loader::ResultStatus::Success) {
            icon.loadFromData(bytes.data(), static_cast<u32>(bytes.size()));
        }
    }
    return {name, icon};
}

QString StageText(const QString& stage, size_t done, size_t total, size_t programs) {
    const QLocale locale;
    if (stage == QStringLiteral("Extracting shaders")) {
        return ShaderWarmDialog::tr("Reading shader archive %1 of %2 · %3 shaders found")
            .arg(locale.toString(qulonglong{std::min(done + 1, total)}))
            .arg(locale.toString(qulonglong{total}))
            .arg(locale.toString(qulonglong{programs}));
    }
    if (stage == QStringLiteral("Converting")) {
        return ShaderWarmDialog::tr("Converting shaders: %1 of %2")
            .arg(locale.toString(qulonglong{done}))
            .arg(locale.toString(qulonglong{total}));
    }
    if (stage == QStringLiteral("Writing")) {
        return ShaderWarmDialog::tr("Saving…");
    }
    return ShaderWarmDialog::tr("Opening the game files…");
}

QString DurationText(double seconds) {
    const int total = static_cast<int>(std::lround(seconds));
    if (total >= 3600) {
        return ShaderWarmDialog::tr("%1 h %2 min").arg(total / 3600).arg((total % 3600) / 60);
    }
    if (total >= 60) {
        return ShaderWarmDialog::tr("%1 min %2 s").arg(total / 60).arg(total % 60, 2, 10,
                                                                         QLatin1Char('0'));
    }
    return ShaderWarmDialog::tr("%1 s").arg(total);
}

}

bool ShaderWarmFilesExist(u64 title_id) {
    return ShaderWarm::HasWarmFile(title_id);
}

bool DeleteShaderWarmFiles(u64 title_id, std::string& error) {
    return ShaderWarm::DeleteWarmFiles(title_id, &error);
}

ShaderWarmDialog::ShaderWarmDialog(Core::System& system_, std::filesystem::path game_path_,
                                   u64 title_id_, QWidget* parent)
    : QmlDialog(parent), system{system_}, game_path{std::move(game_path_)}, title_id{title_id_} {
    const auto [name, icon] = ReadGameInfo(system, game_path);
    setObjectName(QStringLiteral("shaderWarmDialog"));
    setWindowTitle(tr("Pre-compile Shaders"));
    game_name = name;
    has_icon = !icon.isNull();
    auto* const images = new ImageStoreProvider;
    if (has_icon) {
        setWindowIcon(QIcon(icon));
        images->Set(QStringLiteral("icon"), icon.toImage());
    }
    View()->engine()->addImageProvider(QStringLiteral("shaderwarm"), images);
    setMinimumWidth(480);

    stage_text = StageText({}, 0, 0, 0);
    time_text = tr("Estimating time left…");
    button_text = tr("Cancel");

    timer = new QTimer(this);
    timer->setInterval(16);
    connect(timer, &QTimer::timeout, this, &ShaderWarmDialog::Tick);

    LoadQml(QUrl{QStringLiteral("qrc:/qml/ShaderWarm.qml")});
}

ShaderWarmDialog::~ShaderWarmDialog() {
    worker.request_stop();
}

void ShaderWarmDialog::Start() {
    if (running) {
        return;
    }
    running = true;
    stopping = false;
    start_time = std::chrono::steady_clock::now();
    last_tick = start_time;
    timer->start();
    worker = std::jthread([this](std::stop_token stop) {
        const auto on_progress = [this](const ShaderWarm::Progress& progress) {
            std::scoped_lock lock{reported_mutex};
            reported = Reported{QString::fromStdString(progress.stage), progress.done,
                                progress.total, progress.programs, progress.fraction};
        };
        ShaderWarm::Result result;
        try {
            result = ShaderWarm::BuildWarmFiles(system, game_path, title_id, on_progress, stop);
        } catch (const std::exception& e) {
            result.ok = false;
            result.error = e.what();
        }
        QMetaObject::invokeMethod(
            this, [this, result] { OnFinished(result); }, Qt::QueuedConnection);
    });
}

void ShaderWarmDialog::reject() {
    if (!running) {
        QDialog::reject();
        return;
    }
    if (!stopping) {
        stopping = true;
        worker.request_stop();
        button_enabled = false;
        button_text = tr("Cancelling…");
        emit stateChanged();
    }
}

void ShaderWarmDialog::Tick() {
    std::optional<Reported> latest;
    {
        std::scoped_lock lock{reported_mutex};
        latest = reported;
    }
    const auto now = std::chrono::steady_clock::now();
    const double dt = std::chrono::duration<double>(now - last_tick).count();
    last_tick = now;
    if (!latest) {
        return;
    }
    if (!stopping) {
        stage_text = StageText(latest->stage, latest->done, latest->total, latest->programs);
    }
    const double target = std::clamp(latest->fraction, 0.0, 1.0);
    shown_fraction += (target - shown_fraction) * (1.0 - std::exp(-dt / SmoothingSeconds));
    progress_value =
        static_cast<double>(std::lround(shown_fraction * ProgressSteps)) / ProgressSteps;
    UpdateTimeLeft(target, now);
    emit stateChanged();
}

void ShaderWarmDialog::UpdateTimeLeft(double fraction, std::chrono::steady_clock::time_point now) {
    const double elapsed = std::chrono::duration<double>(now - start_time).count();
    if (samples.empty() || samples.back().second != fraction) {
        samples.emplace_back(elapsed, fraction);
    }
    while (samples.size() > 2 && elapsed - samples.front().first > RateWindowSeconds) {
        samples.pop_front();
    }
    if (now - last_time_left < std::chrono::milliseconds{500}) {
        return;
    }
    const double previous_tick =
        std::chrono::duration<double>(now - last_time_left).count();
    last_time_left = now;
    if (stopping) {
        time_text = tr("Cancelling…");
        return;
    }
    const double window = samples.size() >= 2 ? samples.back().first - samples.front().first : 0.0;
    const double progress = samples.size() >= 2 ? samples.back().second - samples.front().second : 0.0;
    if (elapsed < 3.0 || fraction < 0.01 || window < 2.0 || progress <= 0.0) {
        if (seconds_left) {
            *seconds_left = std::max(0.0, *seconds_left - previous_tick);
        } else {
            time_text = tr("Estimating time left…  ·  %1 elapsed").arg(DurationText(elapsed));
            return;
        }
    } else {
        const double estimate = (1.0 - fraction) * window / progress;
        seconds_left = seconds_left ? 0.7 * std::max(0.0, *seconds_left - previous_tick) +
                                          0.3 * estimate
                                    : estimate;
    }
    const QString left = *seconds_left < 10.0
                             ? tr("A few seconds left")
                             : tr("About %1 left").arg(DurationText(*seconds_left > 60.0
                                                                        ? std::round(*seconds_left / 10.0) * 10.0
                                                                        : std::round(*seconds_left / 5.0) * 5.0));
    time_text = tr("%1  ·  %2 elapsed").arg(left, DurationText(elapsed));
}

void ShaderWarmDialog::OnFinished(const ShaderWarm::Result& result) {
    if (worker.joinable()) {
        worker.join();
    }
    running = false;
    timer->stop();
    const bool cancelled = stopping;
    stopping = false;
    emit BuildFinished(result.ok);
    if (cancelled) {
        QDialog::reject();
        return;
    }
    const double elapsed =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start_time).count();
    button_enabled = true;
    button_text = tr("Close");
    time_text = tr("Took %1").arg(DurationText(elapsed));
    result_visible = true;
    if (!result.ok) {
        progress_value =
            static_cast<double>(std::lround(shown_fraction * ProgressSteps)) / ProgressSteps;
        stage_text = tr("Pre-compiling failed.");
        result_text = QString::fromStdString(result.error);
        emit stateChanged();
        return;
    }
    shown_fraction = 1.0;
    progress_value = 1.0;
    stage_text = tr("Done.");
    if (result.compute_programs == 0) {
        result_text = tr("No compute shaders were found in this game's files.");
        emit stateChanged();
        return;
    }
    const QLocale locale;
    result_text =
        tr("%1 compute shaders are ready. They are compiled into the GPU driver's cache in the "
           "background the next time you start the game, so the game doesn't wait for them later.")
            .arg(locale.toString(qulonglong{result.compute_programs}));
    emit stateChanged();
}
