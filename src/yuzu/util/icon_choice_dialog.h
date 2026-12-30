// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <vector>

#include <QString>
#include <QVariantList>

#include "common/common_types.h"
#include "yuzu/util/qml_dialog.h"

class IconChoiceDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString prompt READ prompt CONSTANT)
    Q_PROPERTY(QVariantList choices READ choices CONSTANT)
    Q_PROPERTY(int iconWidth READ iconWidth CONSTANT)
    Q_PROPERTY(int iconHeight READ iconHeight CONSTANT)
    Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY currentIndexChanged)

public:
    explicit IconChoiceDialog(QWidget* parent, const QString& title, const QString& prompt,
                              bool hero, const std::vector<std::vector<u8>>& images);
    ~IconChoiceDialog() override;

    static int Choose(QWidget* parent, const QString& title, const QString& prompt, bool hero,
                      const std::vector<std::vector<u8>>& images);

    [[nodiscard]] int Count() const {
        return static_cast<int>(sources.size());
    }
    [[nodiscard]] int Selected() const;

    [[nodiscard]] QString prompt() const {
        return prompt_text;
    }
    [[nodiscard]] QVariantList choices() const;
    [[nodiscard]] int iconWidth() const {
        return hero ? 310 : 128;
    }
    [[nodiscard]] int iconHeight() const {
        return hero ? 100 : 128;
    }
    [[nodiscard]] int currentIndex() const {
        return current;
    }
    void setCurrentIndex(int index);

signals:
    void currentIndexChanged();

private:
    QString prompt_text;
    bool hero;
    std::vector<int> sources;
    int current{-1};
};
