// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QEvent>
#include <QKeyEvent>
#include <QMetaObject>
#include <QQuickWidget>
#include <QScreen>
#include <QUrl>

#include "core/core.h"
#include "hid_core/frontend/input_interpreter.h"
#include "hid_core/hid_types.h"
#include "yuzu/util/overlay_dialog.h"

namespace {

constexpr float BASE_TITLE_FONT_SIZE = 14.0f;
constexpr float BASE_FONT_SIZE = 18.0f;
constexpr float BASE_WIDTH = 1280.0f;
constexpr float BASE_HEIGHT = 720.0f;

}

OverlayDialog::OverlayDialog(QWidget* parent, Core::System& system, const QString& title_text,
                             const QString& body_text, const QString& left_button_text,
                             const QString& right_button_text, Qt::Alignment alignment,
                             bool use_rich_text_)
    : QmlDialog(parent), title{title_text}, body{body_text}, left_text{left_button_text},
      right_text{right_button_text}, text_alignment{alignment}, use_rich_text{use_rich_text_} {
    setObjectName(QStringLiteral("OverlayDialog"));
    setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowTitleHint |
                   Qt::WindowSystemMenuHint | Qt::CustomizeWindowHint);
    setWindowModality(Qt::WindowModal);
    setAttribute(Qt::WA_TranslucentBackground);
    View()->setAttribute(Qt::WA_AlwaysStackOnTop);
    View()->setAttribute(Qt::WA_TranslucentBackground);
    View()->setClearColor(Qt::transparent);

    MoveAndResizeWindow();
    const QSize geometry = size();
    LoadQml(QUrl{QStringLiteral("qrc:/qml/OverlayDialog.qml")});
    resize(geometry);

    if (system.IsPoweredOn() && hasButtons()) {
        input_interpreter = std::make_unique<InputInterpreter>(system);
        StartInputThread();
    }
}

OverlayDialog::~OverlayDialog() {
    StopInputThread();
}

void OverlayDialog::pressLeft() {
    if (left_text.isEmpty()) {
        return;
    }
    StopInputThread();
    QMetaObject::invokeMethod(this, &QDialog::reject, Qt::QueuedConnection);
}

void OverlayDialog::pressRight() {
    if (right_text.isEmpty()) {
        return;
    }
    StopInputThread();
    QMetaObject::invokeMethod(this, &QDialog::accept, Qt::QueuedConnection);
}

void OverlayDialog::changeEvent(QEvent* event) {
    QmlDialog::changeEvent(event);
    if (event->type() == QEvent::PaletteChange ||
        event->type() == QEvent::ApplicationPaletteChange) {
        View()->setClearColor(Qt::transparent);
    }
}

void OverlayDialog::MoveAndResizeWindow() {
    QWidget* parent = parentWidget();
    if (parent == nullptr) {
        return;
    }
    const auto pos = parent->mapToGlobal(parent->rect().topLeft());
    const auto width = static_cast<float>(parent->width());
    const auto height = static_cast<float>(parent->height());

    const float dpi_scale = screen()->logicalDotsPerInch() / 96.0f;

    title_font_size = BASE_TITLE_FONT_SIZE * (height / BASE_HEIGHT) / dpi_scale;
    body_font_size =
        BASE_FONT_SIZE * (((width / BASE_WIDTH) + (height / BASE_HEIGHT)) / 2.0f) / dpi_scale;
    button_font_size = BASE_FONT_SIZE * (height / BASE_HEIGHT) / dpi_scale;
    emit fontsChanged();

    QDialog::move(pos);
    QDialog::resize(static_cast<int>(width), static_cast<int>(height));
}

template <Core::HID::NpadButton... T>
void OverlayDialog::HandleButtonPressedOnce() {
    const auto f = [this](Core::HID::NpadButton button) {
        if (input_interpreter->IsButtonPressedOnce(button)) {
            QMetaObject::invokeMethod(
                this, [this, button] { TranslateButtonPress(button); }, Qt::QueuedConnection);
        }
    };

    (f(T), ...);
}

void OverlayDialog::TranslateButtonPress(Core::HID::NpadButton button) {
    switch (button) {
    case Core::HID::NpadButton::A:
    case Core::HID::NpadButton::B:
        emit activateRequested();
        break;
    case Core::HID::NpadButton::Left:
    case Core::HID::NpadButton::StickLLeft:
        emit navigateRequested(false);
        break;
    case Core::HID::NpadButton::Right:
    case Core::HID::NpadButton::StickLRight:
        emit navigateRequested(true);
        break;
    default:
        break;
    }
}

void OverlayDialog::StartInputThread() {
    input_thread = std::jthread([this](std::stop_token stoken) {
        while (!stoken.stop_requested()) {
            input_interpreter->PollInput();
            HandleButtonPressedOnce<Core::HID::NpadButton::A, Core::HID::NpadButton::B,
                                    Core::HID::NpadButton::Left, Core::HID::NpadButton::Right,
                                    Core::HID::NpadButton::StickLLeft,
                                    Core::HID::NpadButton::StickLRight>();
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    });
}

void OverlayDialog::StopInputThread() {
    input_thread.request_stop();
}

void OverlayDialog::keyPressEvent(QKeyEvent* e) {
    if (hasButtons() || e->key() != Qt::Key_Escape) {
        QDialog::keyPressEvent(e);
    }
}
