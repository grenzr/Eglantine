// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QStringList>
#include <QVariantList>
#include <QVector>
#include "yuzu/util/qml_dialog.h"

class InstallDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QVariantList files READ files CONSTANT)

public:
    explicit InstallDialog(QWidget* parent, const QStringList& files);
    ~InstallDialog() override;

    [[nodiscard]] QStringList GetFiles() const;
    [[nodiscard]] int GetMinimumWidth() const;

    [[nodiscard]] QVariantList files() const;

    Q_INVOKABLE void setChecked(int index, bool checked);

private:
    QStringList paths;
    QVector<bool> checked_state;
};
