// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QVariantList>
#include "yuzu/util/qml_dialog.h"

class DepsDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QVariantList dependencies READ dependencies CONSTANT)

public:
    explicit DepsDialog(QWidget* parent);
    ~DepsDialog() override;

    [[nodiscard]] QVariantList dependencies() const {
        return dependencies_;
    }

private:
    QVariantList dependencies_;
};
