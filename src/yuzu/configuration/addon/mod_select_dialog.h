// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <vector>

#include <QStringList>
#include <QVariantList>

#include "yuzu/util/qml_dialog.h"

class ModSelectDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QVariantList mods READ mods NOTIFY modsChanged)

public:
    explicit ModSelectDialog(const QStringList& mods, QWidget* parent = nullptr);
    ~ModSelectDialog() override;

    [[nodiscard]] QVariantList mods() const;
    [[nodiscard]] QStringList SelectedMods() const;

    Q_INVOKABLE void setChecked(int index, bool checked);

signals:
    void modsSelected(const QStringList& mods);
    void modsChanged();

private:
    struct Mod {
        QString name;
        QString path;
        bool checked{true};
    };

    std::vector<Mod> mods_;
};
