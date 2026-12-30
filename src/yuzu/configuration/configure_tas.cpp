// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QEvent>
#include <QFileDialog>
#include <QUrl>

#include "common/fs/fs.h"
#include "common/fs/path_util.h"
#include "common/settings.h"
#include "yuzu/configuration/configure_tas.h"

ConfigureTasDialog::ConfigureTasDialog(QWidget* parent) : QmlDialog(parent) {
    setObjectName(QStringLiteral("ConfigureTas"));
    setFocusPolicy(Qt::ClickFocus);
    setWindowTitle(tr("TAS Configuration"));
    LoadConfiguration();
    Expose(QStringLiteral("tas"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/ConfigureTas.qml")});
}

ConfigureTasDialog::~ConfigureTasDialog() = default;

void ConfigureTasDialog::LoadConfiguration() {
    tas_path = QString::fromStdString(Common::FS::GetEdenPathString(Common::FS::EdenPath::TASDir));
    tas_enable = Settings::values.tas_enable.GetValue();
    tas_loop = Settings::values.tas_loop.GetValue();
    pause_on_load = Settings::values.pause_tas_on_load.GetValue();
    show_recording_dialog = Settings::values.tas_show_recording_dialog.GetValue();
}

void ConfigureTasDialog::ApplyConfiguration() {
    Common::FS::SetEdenPath(Common::FS::EdenPath::TASDir, tas_path.toStdString());
    Settings::values.tas_enable.SetValue(tas_enable);
    Settings::values.tas_loop.SetValue(tas_loop);
    Settings::values.pause_tas_on_load.SetValue(pause_on_load);
    Settings::values.tas_show_recording_dialog.SetValue(show_recording_dialog);
}

void ConfigureTasDialog::setPath(const QString& value) {
    if (tas_path == value) {
        return;
    }
    tas_path = value;
    emit valuesChanged();
}

void ConfigureTasDialog::SetFlag(bool& field, bool value) {
    if (field == value) {
        return;
    }
    field = value;
    emit valuesChanged();
}

void ConfigureTasDialog::setTasEnabled(bool value) {
    SetFlag(tas_enable, value);
}

void ConfigureTasDialog::setLoopScript(bool value) {
    SetFlag(tas_loop, value);
}

void ConfigureTasDialog::setPauseOnLoad(bool value) {
    SetFlag(pause_on_load, value);
}

void ConfigureTasDialog::setShowRecordingDialog(bool value) {
    SetFlag(show_recording_dialog, value);
}

void ConfigureTasDialog::browse() {
    QString str =
        QFileDialog::getExistingDirectory(this, tr("Select TAS Load Directory..."), tas_path);
    if (str.isEmpty()) {
        return;
    }
    if (str.back() != QChar::fromLatin1('/')) {
        str.append(QChar::fromLatin1('/'));
    }
    setPath(str);
}

void ConfigureTasDialog::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        setWindowTitle(tr("TAS Configuration"));
    }
    QmlDialog::changeEvent(event);
}
