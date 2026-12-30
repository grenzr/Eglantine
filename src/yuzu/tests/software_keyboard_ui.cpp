// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QApplication>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWidget>
#include <QSignalSpy>
#include <QTest>
#include <QUrl>
#include <QVariantMap>

#include "hid_core/hid_types.h"
#include "software_keyboard_ui.h"
#include "yuzu/tests/find_item.h"
#include "yuzu/applets/software_keyboard_model.h"
#include "yuzu/configuration/settings_theme.h"

namespace {

using Layout = SoftwareKeyboardModel::Layout;
using namespace Service::AM::Frontend;

Core::Frontend::KeyboardInitializeParameters Parameters(SwkbdType type, u32 max_length) {
    Core::Frontend::KeyboardInitializeParameters parameters{};
    parameters.left_optional_symbol_key = u'\0';
    parameters.right_optional_symbol_key = u'\0';
    parameters.max_text_length = max_length;
    parameters.min_text_length = 1;
    parameters.type = type;
    parameters.password_mode = SwkbdPasswordMode::Disabled;
    parameters.text_draw_type = SwkbdTextDrawType::Line;
    parameters.use_blur_background = false;
    parameters.enable_backspace_button = true;
    parameters.enable_return_button = true;
    parameters.disable_cancel_button = false;
    return parameters;
}

int Key(const SoftwareKeyboardModel& model, Layout layout, const char* name) {
    const int key = model.KeyIndex(layout, name);
    if (key < 0) {
        qFatal("missing key %s", name);
    }
    return key;
}

}

void SoftwareKeyboardUiTest::tableHasEveryLayoutAndKey() {
    SoftwareKeyboardModel model{false, Parameters(SwkbdType::Normal, 32)};
    QCOMPARE(model.layouts().size(), 3);
    QCOMPARE(model.keys().size(), 112);
    const auto lower = model.layouts()[0].toMap();
    QCOMPARE(lower.value(QStringLiteral("name")).toString(), QStringLiteral("lower-case"));
    QCOMPARE(lower.value(QStringLiteral("columnStretch")).toList().size(), 14);
    QCOMPARE(model.keys()[Key(model, Layout::UpperCase, "ampersand")].toMap()
                 .value(QStringLiteral("label"))
                 .toString(),
             QStringLiteral("&"));
}

void SoftwareKeyboardUiTest::normalTypingAndSubmit() {
    SoftwareKeyboardModel model{false, Parameters(SwkbdType::Normal, 3)};
    model.Show();
    QSignalSpy submitted{&model, &SoftwareKeyboardModel::SubmitNormalText};

    QVERIFY(!model.IsKeyEnabled(Key(model, Layout::LowerCase, "ok")));
    QVERIFY(!model.IsKeyEnabled(Key(model, Layout::LowerCase, "backspace")));

    model.pressKey(Key(model, Layout::LowerCase, "a"));
    model.pressKey(Key(model, Layout::LowerCase, "b"));
    model.pressKey(Key(model, Layout::LowerCase, "c"));
    model.pressKey(Key(model, Layout::LowerCase, "d"));
    QCOMPARE(model.text(), QStringLiteral("abc"));
    QCOMPARE(model.charactersText(), QStringLiteral("3/3"));
    QVERIFY(model.IsKeyEnabled(Key(model, Layout::LowerCase, "ok")));

    model.pressKey(Key(model, Layout::LowerCase, "backspace"));
    QCOMPARE(model.text(), QStringLiteral("ab"));

    model.moveCursor(0);
    QVERIFY(!model.IsKeyEnabled(Key(model, Layout::LowerCase, "backspace")));
    model.TranslateButtonPress(Core::HID::NpadButton::R);
    QCOMPARE(model.cursorPosition(), 1);

    model.TranslateButtonPress(Core::HID::NpadButton::Plus);
    QCOMPARE(submitted.count(), 1);
    QCOMPARE(submitted[0][0].value<SwkbdResult>(), SwkbdResult::Ok);
    QCOMPARE(submitted[0][1].value<std::u16string>(), std::u16string{u"ab"});

    model.TranslateButtonPress(Core::HID::NpadButton::X);
    QCOMPARE(submitted.count(), 2);
    QCOMPARE(submitted[1][0].value<SwkbdResult>(), SwkbdResult::Cancel);
}

void SoftwareKeyboardUiTest::shiftIsOneShotUntilCapsLock() {
    SoftwareKeyboardModel model{false, Parameters(SwkbdType::Normal, 32)};
    model.Show();

    model.pressKey(Key(model, Layout::LowerCase, "shift"));
    QCOMPARE(model.layoutIndex(), 1);
    QVERIFY(!model.capsLock());
    model.pressKey(Key(model, Layout::UpperCase, "a"));
    QCOMPARE(model.text(), QStringLiteral("A"));
    QCOMPARE(model.layoutIndex(), 0);

    model.TranslateButtonPress(Core::HID::NpadButton::StickL);
    model.TranslateButtonPress(Core::HID::NpadButton::StickL);
    QCOMPARE(model.layoutIndex(), 1);
    QVERIFY(model.capsLock());
    model.pressKey(Key(model, Layout::UpperCase, "b"));
    model.pressKey(Key(model, Layout::UpperCase, "at"));
    QCOMPARE(model.text(), QStringLiteral("AB@"));
    QCOMPARE(model.layoutIndex(), 1);

    model.pressKey(Key(model, Layout::UpperCase, "shift"));
    QCOMPARE(model.layoutIndex(), 0);
    QVERIFY(!model.capsLock());
}

void SoftwareKeyboardUiTest::disabledKeysAreSkipped() {
    auto parameters = Parameters(SwkbdType::Normal, 32);
    parameters.key_disable_flags.numbers.Assign(1);
    parameters.key_disable_flags.username.Assign(1);
    parameters.enable_return_button = false;
    SoftwareKeyboardModel model{false, parameters};
    model.Show();
    model.ResetNavigation();

    QVERIFY(!model.IsKeyEnabled(Key(model, Layout::LowerCase, "1")));
    QVERIFY(!model.IsKeyEnabled(Key(model, Layout::LowerCase, "return")));
    QVERIFY(!model.IsKeyEnabled(Key(model, Layout::UpperCase, "at")));
    QVERIFY(!model.IsKeyEnabled(Key(model, Layout::UpperCase, "percent")));
    QVERIFY(model.IsKeyEnabled(Key(model, Layout::LowerCase, "minus")));

    model.pressKey(Key(model, Layout::LowerCase, "1"));
    QVERIFY(model.text().isEmpty());

    QCOMPARE(model.focusedKey(), Key(model, Layout::LowerCase, "1"));
    model.TranslateButtonPress(Core::HID::NpadButton::Right);
    QCOMPARE(model.focusedKey(), Key(model, Layout::LowerCase, "minus"));
    model.TranslateButtonPress(Core::HID::NpadButton::Down);
    QCOMPARE(model.focusedKey(), Key(model, Layout::LowerCase, "slash"));
    model.TranslateButtonPress(Core::HID::NpadButton::A);
    QCOMPARE(model.text(), QStringLiteral("/"));

    model.editText(QStringLiteral("/1"), 2);
    QVERIFY(!model.IsKeyEnabled(Key(model, Layout::LowerCase, "ok")));
}

void SoftwareKeyboardUiTest::numberPadOptionalKeys() {
    auto parameters = Parameters(SwkbdType::NumberPad, 8);
    parameters.left_optional_symbol_key = u'-';
    SoftwareKeyboardModel model{false, parameters};
    model.Show();

    QCOMPARE(model.layoutIndex(), 2);
    const int left = Key(model, Layout::NumberPad, "left-optional");
    const int right = Key(model, Layout::NumberPad, "right-optional");
    QVERIFY(model.IsKeyEnabled(left));
    QVERIFY(!model.IsKeyEnabled(right));
    QVERIFY(!model.keyVisible()[right].toBool());
    QCOMPARE(model.keys()[left].toMap().value(QStringLiteral("label")).toString(),
             QStringLiteral("-"));

    model.pressKey(left);
    model.pressKey(Key(model, Layout::NumberPad, "4"));
    QCOMPARE(model.text(), QStringLiteral("-4"));
    QVERIFY(model.IsKeyEnabled(Key(model, Layout::NumberPad, "ok")));
    model.editText(QStringLiteral("-4a"), 3);
    QVERIFY(!model.IsKeyEnabled(Key(model, Layout::NumberPad, "ok")));
}

void SoftwareKeyboardUiTest::inlineEditsReportReplies() {
    SoftwareKeyboardModel model{true, Parameters(SwkbdType::Normal, 2)};
    model.Show();
    QSignalSpy replies{&model, &SoftwareKeyboardModel::SubmitInlineText};

    model.pressKey(Key(model, Layout::LowerCase, "x"));
    QVERIFY(model.inlineKeyPressed(Qt::Key_Y, QStringLiteral("y")));
    QVERIFY(model.inlineKeyPressed(Qt::Key_Z, QStringLiteral("z")));
    QCOMPARE(model.text(), QStringLiteral("xy"));
    QCOMPARE(replies.count(), 2);
    QCOMPARE(replies[1][0].value<SwkbdReplyType>(), SwkbdReplyType::ChangedString);
    QCOMPARE(replies[1][2].toInt(), 2);

    QVERIFY(model.inlineKeyPressed(Qt::Key_Left, QString{}));
    QCOMPARE(replies.last()[0].value<SwkbdReplyType>(), SwkbdReplyType::MovedCursor);
    QVERIFY(model.inlineKeyPressed(Qt::Key_Backspace, QString{}));
    QCOMPARE(model.text(), QStringLiteral("y"));

    model.SetInlineText(u"hi", 2);
    QCOMPARE(model.text(), QStringLiteral("hi"));
    QVERIFY(model.inlineKeyPressed(Qt::Key_Return, QString{}));
    QCOMPARE(replies.last()[0].value<SwkbdReplyType>(), SwkbdReplyType::DecidedEnter);
    QVERIFY(!model.inlineKeyPressed(Qt::Key_Escape, QString{}));
    model.TranslateButtonPress(Core::HID::NpadButton::X);
    QCOMPARE(replies.last()[0].value<SwkbdReplyType>(), SwkbdReplyType::DecidedCancel);
}

void SoftwareKeyboardUiTest::qmlLoadsAndDrawsKeys() {
    SoftwareKeyboardModel model{false, Parameters(SwkbdType::Normal, 32)};
    model.Show();
    SettingsTheme theme;
    QQuickWidget view;
    view.setResizeMode(QQuickWidget::SizeRootObjectToView);
    view.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    view.rootContext()->setContextProperty(QStringLiteral("keyboard"), &model);
    view.rootContext()->setContextProperty(QStringLiteral("dialog"), &view);
    view.setSource(QUrl{QStringLiteral("qrc:/qml/SoftwareKeyboard.qml")});
    QCOMPARE(view.status(), QQuickWidget::Ready);
    QVERIFY(view.errors().isEmpty());
    view.resize(1280, 720);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view, 1000));

    auto* key = FindItem(view.rootObject(), QStringLiteral("key_lower-case_q"));
    QVERIFY(key != nullptr);
    QVERIFY(key->isVisible());
    QVERIFY(key->width() > 0);
    QVERIFY(view.rootObject()->findChild<QQuickItem*>(QStringLiteral("lineEdit")) != nullptr);

    const QPointF centre = key->mapToScene(QPointF{key->width() / 2, key->height() / 2});
    QTest::mouseClick(&view, Qt::LeftButton, {}, centre.toPoint());
    QTRY_COMPARE(model.text(), QStringLiteral("q"));

    model.pressKey(Key(model, Layout::LowerCase, "shift"));
    QTRY_VERIFY(FindItem(view.rootObject(), QStringLiteral("key_upper-case_q")));
}

int main(int argc, char** argv) {
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    if (qEnvironmentVariableIsEmpty("QT_QUICK_BACKEND")) {
        qputenv("QT_QUICK_BACKEND", "software");
    }
    QApplication app{argc, argv};
    qRegisterMetaType<SwkbdResult>();
    qRegisterMetaType<SwkbdReplyType>();
    qRegisterMetaType<std::u16string>();
    SoftwareKeyboardUiTest test;
    return QTest::qExec(&test, argc, argv);
}
