// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QString>
#include "yuzu/util/qml_dialog.h"

class AboutDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString buildName READ buildName CONSTANT)
    Q_PROPERTY(QString buildDetails READ buildDetails CONSTANT)

public:
    explicit AboutDialog(QWidget* parent);
    ~AboutDialog() override;

    [[nodiscard]] QString buildName() const {
        return build_name;
    }
    [[nodiscard]] QString buildDetails() const {
        return build_details;
    }

private:
    QString build_name;
    QString build_details;
};
