// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <chrono>
#include <deque>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>

#include <QString>

#include "common/common_types.h"
#include "yuzu/util/qml_dialog.h"

namespace Core {
class System;
}

namespace VideoCommon::ShaderWarm {
struct Result;
}

class QTimer;

bool ShaderWarmFilesExist(u64 title_id);

bool DeleteShaderWarmFiles(u64 title_id, std::string& error);

class ShaderWarmDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString gameName READ gameName CONSTANT)
    Q_PROPERTY(bool hasIcon READ hasIcon CONSTANT)
    Q_PROPERTY(QString stageText READ stageText NOTIFY stateChanged)
    Q_PROPERTY(double progress READ progress NOTIFY stateChanged)
    Q_PROPERTY(QString timeText READ timeText NOTIFY stateChanged)
    Q_PROPERTY(QString resultText READ resultText NOTIFY stateChanged)
    Q_PROPERTY(bool resultVisible READ resultVisible NOTIFY stateChanged)
    Q_PROPERTY(QString buttonText READ buttonText NOTIFY stateChanged)
    Q_PROPERTY(bool buttonEnabled READ buttonEnabled NOTIFY stateChanged)

public:
    explicit ShaderWarmDialog(Core::System& system, std::filesystem::path game_path, u64 title_id,
                              QWidget* parent = nullptr);
    ~ShaderWarmDialog() override;

    void Start();
    bool IsRunning() const {
        return running;
    }
    u64 TitleId() const {
        return title_id;
    }

    [[nodiscard]] QString gameName() const {
        return game_name;
    }
    [[nodiscard]] bool hasIcon() const {
        return has_icon;
    }
    [[nodiscard]] QString stageText() const {
        return stage_text;
    }
    [[nodiscard]] double progress() const {
        return progress_value;
    }
    [[nodiscard]] QString timeText() const {
        return time_text;
    }
    [[nodiscard]] QString resultText() const {
        return result_text;
    }
    [[nodiscard]] bool resultVisible() const {
        return result_visible;
    }
    [[nodiscard]] QString buttonText() const {
        return button_text;
    }
    [[nodiscard]] bool buttonEnabled() const {
        return button_enabled;
    }

signals:
    void BuildFinished(bool ok);
    void stateChanged();

protected:
    void reject() override;

private:
    struct Reported {
        QString stage;
        size_t done{};
        size_t total{};
        size_t programs{};
        double fraction{};
    };

    void Tick();
    void UpdateTimeLeft(double fraction, std::chrono::steady_clock::time_point now);
    void OnFinished(const VideoCommon::ShaderWarm::Result& result);

    Core::System& system;
    std::filesystem::path game_path;
    u64 title_id;

    QString game_name;
    bool has_icon{};
    QString stage_text;
    double progress_value{};
    QString time_text;
    QString result_text;
    bool result_visible{};
    QString button_text;
    bool button_enabled{true};
    QTimer* timer{};

    std::mutex reported_mutex;
    std::optional<Reported> reported;

    double shown_fraction{};
    std::chrono::steady_clock::time_point start_time{};
    std::chrono::steady_clock::time_point last_tick{};
    std::chrono::steady_clock::time_point last_time_left{};
    std::deque<std::pair<double, double>> samples;
    std::optional<double> seconds_left;

    bool running{};
    bool stopping{};
    std::jthread worker;
};
