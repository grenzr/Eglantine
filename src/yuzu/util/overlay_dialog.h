// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <memory>
#include <thread>

#include <QString>

#include "common/common_types.h"
#include "yuzu/util/qml_dialog.h"

class InputInterpreter;
class QEvent;
class QKeyEvent;

namespace Core {
class System;
}

namespace Core::HID {
enum class NpadButton : u64;
}

class OverlayDialog final : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString titleText READ titleText CONSTANT)
    Q_PROPERTY(QString bodyText READ bodyText CONSTANT)
    Q_PROPERTY(QString leftButtonText READ leftButtonText CONSTANT)
    Q_PROPERTY(QString rightButtonText READ rightButtonText CONSTANT)
    Q_PROPERTY(int textAlignment READ textAlignment CONSTANT)
    Q_PROPERTY(bool richText READ richText CONSTANT)
    Q_PROPERTY(bool hasButtons READ hasButtons CONSTANT)
    Q_PROPERTY(qreal titleFontSize READ titleFontSize NOTIFY fontsChanged)
    Q_PROPERTY(qreal bodyFontSize READ bodyFontSize NOTIFY fontsChanged)
    Q_PROPERTY(qreal buttonFontSize READ buttonFontSize NOTIFY fontsChanged)

public:
    explicit OverlayDialog(QWidget* parent, Core::System& system, const QString& title_text,
                           const QString& body_text, const QString& left_button_text,
                           const QString& right_button_text,
                           Qt::Alignment alignment = Qt::AlignCenter, bool use_rich_text_ = false);
    ~OverlayDialog() override;

    [[nodiscard]] QString titleText() const {
        return title;
    }
    [[nodiscard]] QString bodyText() const {
        return body;
    }
    [[nodiscard]] QString leftButtonText() const {
        return left_text;
    }
    [[nodiscard]] QString rightButtonText() const {
        return right_text;
    }
    [[nodiscard]] int textAlignment() const {
        return static_cast<int>(text_alignment);
    }
    [[nodiscard]] bool richText() const {
        return use_rich_text;
    }
    [[nodiscard]] bool hasButtons() const {
        return !left_text.isEmpty() || !right_text.isEmpty();
    }
    [[nodiscard]] qreal titleFontSize() const {
        return title_font_size;
    }
    [[nodiscard]] qreal bodyFontSize() const {
        return body_font_size;
    }
    [[nodiscard]] qreal buttonFontSize() const {
        return button_font_size;
    }

    Q_INVOKABLE void pressLeft();
    Q_INVOKABLE void pressRight();

signals:
    void fontsChanged();
    void navigateRequested(bool forward);
    void activateRequested();

protected:
    void changeEvent(QEvent* event) override;

private:
    void MoveAndResizeWindow();

    template <Core::HID::NpadButton... T>
    void HandleButtonPressedOnce();

    void TranslateButtonPress(Core::HID::NpadButton button);

    void StartInputThread();
    void StopInputThread();
    void keyPressEvent(QKeyEvent* e) override;

    QString title;
    QString body;
    QString left_text;
    QString right_text;
    Qt::Alignment text_alignment;
    bool use_rich_text;
    qreal title_font_size{14.0};
    qreal body_font_size{18.0};
    qreal button_font_size{18.0};

    std::unique_ptr<InputInterpreter> input_interpreter;
    std::jthread input_thread;
};
