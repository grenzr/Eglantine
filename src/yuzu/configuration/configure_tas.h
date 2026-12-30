// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QString>

#include "yuzu/util/qml_dialog.h"

class ConfigureTasDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString path READ path WRITE setPath NOTIFY valuesChanged)
    Q_PROPERTY(bool tasEnabled READ tasEnabled WRITE setTasEnabled NOTIFY valuesChanged)
    Q_PROPERTY(bool loopScript READ loopScript WRITE setLoopScript NOTIFY valuesChanged)
    Q_PROPERTY(bool pauseOnLoad READ pauseOnLoad WRITE setPauseOnLoad NOTIFY valuesChanged)
    Q_PROPERTY(bool showRecordingDialog READ showRecordingDialog WRITE setShowRecordingDialog
                   NOTIFY valuesChanged)

public:
    explicit ConfigureTasDialog(QWidget* parent);
    ~ConfigureTasDialog() override;

    void ApplyConfiguration();

    [[nodiscard]] QString path() const {
        return tas_path;
    }
    [[nodiscard]] bool tasEnabled() const {
        return tas_enable;
    }
    [[nodiscard]] bool loopScript() const {
        return tas_loop;
    }
    [[nodiscard]] bool pauseOnLoad() const {
        return pause_on_load;
    }
    [[nodiscard]] bool showRecordingDialog() const {
        return show_recording_dialog;
    }

    void setPath(const QString& value);
    void setTasEnabled(bool value);
    void setLoopScript(bool value);
    void setPauseOnLoad(bool value);
    void setShowRecordingDialog(bool value);

    Q_INVOKABLE void browse();

signals:
    void valuesChanged();

private:
    void LoadConfiguration();
    void SetFlag(bool& field, bool value);
    void changeEvent(QEvent* event) override;

    QString tas_path;
    bool tas_enable{};
    bool tas_loop{};
    bool pause_on_load{};
    bool show_recording_dialog{};
};
