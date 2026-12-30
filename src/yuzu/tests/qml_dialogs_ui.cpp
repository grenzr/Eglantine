// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <filesystem>
#include <string>
#include <vector>
#include <QApplication>
#include <QBuffer>
#include <QColor>
#include <QDialog>
#include <QDir>
#include <QGuiApplication>
#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWidget>
#include <QQmlContext>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QVBoxLayout>
#include <QVariantMap>
#include <QtMath>

#include "common/fs/path_util.h"
#include "common/settings.h"
#include "dep_hashes.h"
#include "qml_dialogs_ui.h"
#include "qt_common/config/uisettings.h"
#include "yuzu/tests/find_item.h"
#include "yuzu/about_dialog.h"
#include "yuzu/checklist_dialog.h"
#include "yuzu/configuration/addon/mod_select_dialog.h"
#include "yuzu/configuration/configure_mouse_panning.h"
#include "yuzu/configuration/configure_tas.h"
#include "yuzu/configuration/configure_touchscreen_advanced.h"
#include "yuzu/configuration/settings_theme.h"
#include "yuzu/deps_dialog.h"
#include "yuzu/install_dialog.h"
#include "yuzu/multiplayer/lobby_model.h"
#include "yuzu/nx_metadata_dialog.h"
#include "yuzu/set_play_time_dialog.h"
#include "yuzu/util/icon_choice_dialog.h"
#include "yuzu/util/limitable_input_dialog.h"
#include "yuzu/util/qml_message_box.h"
#include "yuzu/util/qml_progress_dialog.h"
#include "yuzu/util/sequence_dialog/sequence_dialog.h"
#include "yuzu/util/theme_icon_provider.h"
#include "yuzu/util/title_bar.h"
#include "yuzu/util/window_decoration.h"

namespace {

void SaveScreenshot(QWidget* widget, const QString& name) {
    const QString directory = qEnvironmentVariable("EGLANTINE_UI_EVIDENCE_DIR");
    if (directory.isEmpty()) {
        return;
    }
    QCoreApplication::processEvents();
    QDir{}.mkpath(directory);
    widget->grab().save(directory + QStringLiteral("/") + name);
}

void RequireLoaded(QmlDialog& dialog) {
    QQuickWidget* view = dialog.View();
    QVERIFY(view != nullptr);
    QCOMPARE(view->status(), QQuickWidget::Ready);
    QVERIFY(view->errors().isEmpty());
    QVERIFY(view->rootObject() != nullptr);
}

}

void QmlDialogsUiTest::newUserFitsContent() {
    SettingsTheme theme;
    TestNewUserModel model;
    QDialog dialog;
    theme.Update(dialog.palette());
    auto* view = new QQuickWidget(&dialog);
    view->setResizeMode(QQuickWidget::SizeRootObjectToView);
    view->engine()->addImageProvider(QStringLiteral("themeicon"), new ThemeIconProvider{&dialog});
    view->rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    view->rootContext()->setContextProperty(QStringLiteral("newUser"), &model);
    view->rootContext()->setContextProperty(QStringLiteral("dialog"), &dialog);
    view->setSource(QUrl(QStringLiteral("qrc:/qml/NewUser.qml")));
    QCOMPARE(view->status(), QQuickWidget::Ready);
    auto* root = view->rootObject();
    QVERIFY(root != nullptr);
    QVERIFY2(root->implicitHeight() > 230,
             qPrintable(QString::number(root->implicitHeight())));
    QVERIFY(root->implicitHeight() >= root->childrenRect().height() + 20);

    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(view);
    dialog.resize(qCeil(root->implicitWidth()), qCeil(root->implicitHeight()));
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
    QTest::qWait(30);

    auto* ok = FindItem(root, QStringLiteral("okButton"));
    auto* cancel = FindItem(root, QStringLiteral("cancelButton"));
    QVERIFY(ok != nullptr && cancel != nullptr);
    QVERIFY(ok->isVisible() && cancel->isVisible());
    const QPointF ok_bottom = ok->mapToScene(QPointF{0.0, ok->height()});
    const QPointF cancel_bottom = cancel->mapToScene(QPointF{0.0, cancel->height()});
    QVERIFY(ok_bottom.y() <= root->height());
    QVERIFY(cancel_bottom.y() <= root->height());
    SaveScreenshot(&dialog, QStringLiteral("new-user.png"));
    dialog.close();
}

void QmlDialogsUiTest::setPlayTimeLoadsAndSplitsTime() {
    SetPlayTimeDialog dialog{nullptr, 3ULL * 3600 + 25 * 60 + 7};
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
    RequireLoaded(dialog);
    QCOMPARE(dialog.objectName(), QStringLiteral("setPlayTimeDialog"));
    QCOMPARE(dialog.windowTitle(), QStringLiteral("Set Play Time Data"));
    QCOMPARE(dialog.hours(), 3);
    QCOMPARE(dialog.minutes(), 25);
    QCOMPARE(dialog.seconds(), 7);
    QVERIFY(dialog.error().isEmpty());
    QVERIFY(FindItem(dialog.View()->rootObject(), QStringLiteral("hoursSpinBox")));
    SaveScreenshot(&dialog, QStringLiteral("set-play-time.png"));

    dialog.setHours(12);
    dialog.setMinutes(0);
    dialog.setSeconds(30);
    QCOMPARE(dialog.GetTotalSeconds(), 12ULL * 3600 + 30);
    QMetaObject::invokeMethod(&dialog, "accept");
    QCOMPARE(dialog.result(), static_cast<int>(QDialog::Accepted));
}

void QmlDialogsUiTest::setPlayTimeClampsAndReportsMaximum() {
    SetPlayTimeDialog dialog{nullptr, 0};
    QSignalSpy spy{&dialog, &SetPlayTimeDialog::timeChanged};
    dialog.setMinutes(75);
    QCOMPARE(dialog.minutes(), 59);
    dialog.setSeconds(-4);
    QCOMPARE(dialog.seconds(), 0);
    dialog.setMinutes(0);
    dialog.setHours(SetPlayTimeDialog::MaxHours);
    QVERIFY(dialog.error().isEmpty());
    dialog.setMinutes(1);
    QVERIFY(dialog.error().contains(QStringLiteral("maximum")));
    QVERIFY(spy.count() >= 3);
}

void QmlDialogsUiTest::setPlayTimeEscapeRejects() {
    SetPlayTimeDialog dialog{nullptr, 60};
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
    QTest::keyClick(&dialog, Qt::Key_Escape);
    QCOMPARE(dialog.result(), static_cast<int>(QDialog::Rejected));
}

void QmlDialogsUiTest::aboutShowsBuildAndAccepts() {
    AboutDialog dialog{nullptr};
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
    RequireLoaded(dialog);
    QCOMPARE(dialog.windowTitle(), QStringLiteral("About Eglantine"));
    QVERIFY(!dialog.buildName().isEmpty());
    QVERIFY(dialog.buildDetails().contains(QStringLiteral(" | ")));
    QVERIFY(FindItem(dialog.View()->rootObject(), QStringLiteral("aboutLinks")));
    SaveScreenshot(&dialog, QStringLiteral("about.png"));
    QMetaObject::invokeMethod(&dialog, "accept");
    QCOMPARE(dialog.result(), static_cast<int>(QDialog::Accepted));
}

void QmlDialogsUiTest::dependenciesListsEveryDependency() {
    DepsDialog dialog{nullptr};
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
    RequireLoaded(dialog);
    QCOMPARE(dialog.windowTitle(), QStringLiteral("Eglantine Dependencies"));
    const QVariantList dependencies = dialog.dependencies();
    QCOMPARE(static_cast<std::size_t>(dependencies.size()), Common::dep_names.size());
    for (qsizetype i = 0; i < dependencies.size(); ++i) {
        const QVariantMap entry = dependencies[i].toMap();
        QCOMPARE(entry.value(QStringLiteral("name")).toString(),
                 QString::fromUtf8(Common::dep_names[static_cast<std::size_t>(i)]));
        QCOMPARE(entry.value(QStringLiteral("url")).toString(),
                 QString::fromUtf8(Common::dep_urls[static_cast<std::size_t>(i)]));
    }
    QQuickItem* list =
        FindItem(dialog.View()->rootObject(), QStringLiteral("dependencyList"));
    QVERIFY(list != nullptr);
    QCOMPARE(list->property("count").toInt(), static_cast<int>(dependencies.size()));
    SaveScreenshot(&dialog, QStringLiteral("dependencies.png"));
}

void QmlDialogsUiTest::touchscreenAdvancedRestoresAndApplies() {
    Settings::values.touchscreen.diameter_x = 40;
    Settings::values.touchscreen.diameter_y = 41;
    Settings::values.touchscreen.rotation_angle = 7;
    ConfigureTouchscreenAdvanced dialog{nullptr};
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
    RequireLoaded(dialog);
    QCOMPARE(dialog.windowTitle(), QStringLiteral("Configure Touchscreen"));
    QQuickItem* root_item = dialog.View()->rootObject();
    QVERIFY(FindItem(root_item, QStringLiteral("diameterXSpinBox")));
    QVERIFY(FindItem(root_item, QStringLiteral("restoreDefaultsButton")));
    QCOMPARE(dialog.diameterX(), 40);
    QCOMPARE(dialog.rotationAngle(), 7);
    SaveScreenshot(&dialog, QStringLiteral("touchscreen-advanced.png"));

    dialog.setDiameterY(500);
    QCOMPARE(dialog.diameterY(), ConfigureTouchscreenAdvanced::MaxValue);
    dialog.restoreDefaults();
    QCOMPARE(dialog.diameterX(), 15);
    QCOMPARE(dialog.diameterY(), 15);
    QCOMPARE(dialog.rotationAngle(), 0);
    dialog.setRotationAngle(3);
    dialog.ApplyConfiguration();
    QCOMPARE(Settings::values.touchscreen.diameter_x, 15U);
    QCOMPARE(Settings::values.touchscreen.rotation_angle, 3U);
    QTest::keyClick(dialog.View(), Qt::Key_Escape);
    QCOMPARE(dialog.result(), static_cast<int>(QDialog::Rejected));
}

void QmlDialogsUiTest::tasDialogLoadsAndApplies() {
    Settings::values.tas_enable.SetValue(false);
    Settings::values.tas_loop.SetValue(true);
    ConfigureTasDialog dialog{nullptr};
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
    RequireLoaded(dialog);
    QCOMPARE(dialog.windowTitle(), QStringLiteral("TAS Configuration"));
    QQuickItem* root_item = dialog.View()->rootObject();
    auto* pause = FindItem(root_item, QStringLiteral("tasPauseOnLoadCheckBox"));
    QVERIFY(pause != nullptr);
    QVERIFY(!pause->isEnabled());
    QVERIFY(!dialog.tasEnabled());
    QVERIFY(dialog.loopScript());
    QVERIFY(!dialog.path().isEmpty());
    SaveScreenshot(&dialog, QStringLiteral("tas.png"));

    dialog.setTasEnabled(true);
    dialog.setLoopScript(false);
    dialog.ApplyConfiguration();
    QVERIFY(Settings::values.tas_enable.GetValue());
    QVERIFY(!Settings::values.tas_loop.GetValue());
}

void QmlDialogsUiTest::mousePanningClampsAndRestoresDefaults() {
    Settings::values.mouse_enabled = false;
    ConfigureMousePanning dialog{nullptr, nullptr, 0.0f, 1.0f};
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
    RequireLoaded(dialog);
    QVERIFY(dialog.warning().isEmpty());
    QCOMPARE(dialog.values().size(), 5);

    dialog.setValue(0, 500);
    QCOMPARE(dialog.values().at(0).toMap().value(QStringLiteral("value")).toInt(), 100);
    dialog.setValue(2, -3);
    QCOMPARE(dialog.values().at(2).toMap().value(QStringLiteral("value")).toInt(), 0);
    dialog.restoreDefaults();
    QCOMPARE(dialog.values().at(0).toMap().value(QStringLiteral("value")).toInt(),
             static_cast<int>(Settings::values.mouse_panning_x_sensitivity.GetDefault()));
    SaveScreenshot(&dialog, QStringLiteral("mouse-panning.png"));

    dialog.setPanningEnabled(true);
    dialog.confirm();
    QCOMPARE(dialog.result(), static_cast<int>(QDialog::Accepted));
    QVERIFY(Settings::values.mouse_panning.GetValue());

    ConfigureMousePanning warned{nullptr, nullptr, 0.2f, 0.9f};
    QVERIFY(warned.warning().contains(QStringLiteral("20%")));
    QVERIFY(warned.warning().contains(QStringLiteral("90%")));
}

void QmlDialogsUiTest::sequenceDialogCapturesFirstCombination() {
    SequenceDialog dialog{nullptr};
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
    RequireLoaded(dialog);
    QCOMPARE(dialog.windowTitle(), QStringLiteral("Enter a hotkey"));
    QVERIFY(dialog.GetSequence().isEmpty());
    QVERIFY(!dialog.capture(Qt::Key_Control, Qt::ControlModifier, QString{}));
    QVERIFY(dialog.GetSequence().isEmpty());
    QVERIFY(dialog.capture(Qt::Key_F, Qt::ControlModifier, QStringLiteral("f")));
    QCOMPARE(dialog.GetSequence(), QKeySequence(Qt::CTRL | Qt::Key_F));
    QVERIFY(dialog.capture(Qt::Key_Exclam, Qt::ShiftModifier, QStringLiteral("!")));
    QCOMPARE(dialog.GetSequence(), QKeySequence(Qt::Key_Exclam));
    QVERIFY(FindItem(dialog.View()->rootObject(), QStringLiteral("sequenceField")));
    SaveScreenshot(&dialog, QStringLiteral("sequence.png"));
    dialog.close();
    QCOMPARE(dialog.result(), static_cast<int>(QDialog::Rejected));
}

void QmlDialogsUiTest::limitableInputStripsInvalidCharacters() {
    LimitableInputDialog dialog{nullptr, QStringLiteral("New Profile"),
                                QStringLiteral("Enter a profile name:"), 2, 8,
                                LimitableInputDialog::InputLimiter::Filesystem};
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
    RequireLoaded(dialog);
    QCOMPARE(dialog.windowTitle(), QStringLiteral("New Profile"));
    QVERIFY(!dialog.acceptable());
    const QVariantMap result = dialog.edit(QStringLiteral("a/b:c"), 5);
    QCOMPARE(result.value(QStringLiteral("text")).toString(), QStringLiteral("abc"));
    QCOMPARE(result.value(QStringLiteral("cursor")).toInt(), 3);
    QVERIFY(dialog.acceptable());
    dialog.edit(QStringLiteral("a"), 1);
    QVERIFY(!dialog.acceptable());
    dialog.edit(QStringLiteral("abcdefghijk"), 11);
    QCOMPARE(dialog.text(), QStringLiteral("abcdefgh"));
    QQuickItem* invalid =
        FindItem(dialog.View()->rootObject(), QStringLiteral("invalidLabel"));
    QVERIFY(invalid != nullptr);
    QVERIFY(invalid->isVisible());
    SaveScreenshot(&dialog, QStringLiteral("limitable-input.png"));

    LimitableInputDialog plain{nullptr, QStringLiteral("t"), QStringLiteral("l"), 0, 4,
                               LimitableInputDialog::InputLimiter::None};
    QCOMPARE(plain.edit(QStringLiteral("a/b"), 3).value(QStringLiteral("text")).toString(),
             QStringLiteral("a/b"));
}

void QmlDialogsUiTest::installDialogReturnsCheckedFiles() {
    const QStringList files{QStringLiteral("/games/a.nsp"), QStringLiteral("/games/b.xci")};
    InstallDialog dialog{nullptr, files};
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
    RequireLoaded(dialog);
    QCOMPARE(dialog.windowTitle(), QStringLiteral("Install Files to NAND"));
    QCOMPARE(dialog.GetFiles(), files);
    QQuickItem* list =
        FindItem(dialog.View()->rootObject(), QStringLiteral("fileList"));
    QVERIFY(list != nullptr);
    QCOMPARE(list->property("count").toInt(), 2);
    dialog.setChecked(0, false);
    QCOMPARE(dialog.GetFiles(), QStringList{files[1]});
    SaveScreenshot(&dialog, QStringLiteral("install-files.png"));
    QTest::keyClick(&dialog, Qt::Key_Escape);
    QCOMPARE(dialog.result(), static_cast<int>(QDialog::Rejected));
}

void QmlDialogsUiTest::checklistReturnsTicks() {
    ChecklistDialog dialog{nullptr,
                           QStringLiteral("Remove from NX"),
                           QStringLiteral("Select the content to remove from the archive:"),
                           {QStringLiteral("Update"), QStringLiteral("DLC")},
                           false,
                           QStringLiteral("Remove"),
                           QSize(480, 320)};
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
    RequireLoaded(dialog);
    QCOMPARE(dialog.Checked(), (QVector<bool>{false, false}));
    QQuickItem* list =
        FindItem(dialog.View()->rootObject(), QStringLiteral("checklist"));
    QVERIFY(list != nullptr);
    QCOMPARE(list->property("count").toInt(), 2);
    dialog.setChecked(1, true);
    QCOMPARE(dialog.Checked(), (QVector<bool>{false, true}));
    SaveScreenshot(&dialog, QStringLiteral("checklist.png"));
    QTest::keyClick(&dialog, Qt::Key_Escape);
    QCOMPARE(dialog.result(), static_cast<int>(QDialog::Rejected));
}

void QmlDialogsUiTest::iconCropKeepsSquareInside() {
    QImage image(400, 200, QImage::Format_RGB32);
    image.fill(Qt::red);
    IconCropDialog dialog{image, nullptr};
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
    RequireLoaded(dialog);
    QCOMPARE(dialog.Selection(), QRect(100, 0, 200, 200));
    dialog.moveBy(1000, 0);
    QCOMPARE(dialog.Selection(), QRect(200, 0, 200, 200));
    dialog.setZoom(200);
    QCOMPARE(dialog.Selection().width(), 100);
    dialog.centerAt(0, 0);
    QCOMPARE(dialog.Selection(), QRect(0, 0, 100, 100));
    SaveScreenshot(&dialog, QStringLiteral("icon-crop.png"));
}

void QmlDialogsUiTest::modSelectReturnsCheckedMods() {
    const QStringList mods{QStringLiteral("/mods/zeta"), QStringLiteral("/mods/Alpha"),
                           QStringLiteral("/mods/beta")};
    ModSelectDialog dialog{mods, nullptr};
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
    RequireLoaded(dialog);
    QCOMPARE(dialog.windowTitle(), QStringLiteral("Import Mods"));
    const QVariantList listed = dialog.mods();
    QCOMPARE(listed.size(), 3);
    QCOMPARE(listed[0].toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Alpha"));
    QCOMPARE(listed[2].toMap().value(QStringLiteral("name")).toString(), QStringLiteral("zeta"));
    QVERIFY(FindItem(dialog.View()->rootObject(), QStringLiteral("modCheck1")));
    SaveScreenshot(&dialog, QStringLiteral("mod-select.png"));

    dialog.setChecked(1, false);
    QSignalSpy spy{&dialog, &ModSelectDialog::modsSelected};
    QMetaObject::invokeMethod(&dialog, "accept");
    QCOMPARE(spy.count(), 1);
    const QStringList selected = spy.at(0).at(0).toStringList();
    QCOMPARE(selected, (QStringList{QStringLiteral("/mods/Alpha"), QStringLiteral("/mods/zeta")}));
}

void QmlDialogsUiTest::messageDialogChoosesAndCancels() {
    {
        QmlMessageBox dialog{nullptr, QmlMessageBox::Icon::Warning,
                             QStringLiteral("Default Name Detected"),
                             QStringLiteral("A default nickname <b>Eden</b> has been detected")};
        const int change =
            dialog.AddButton(QStringLiteral("Change Nickname"), QmlMessageBox::Role::Accept);
        const int proceed =
            dialog.AddButton(QStringLiteral("Continue Anyway"), QmlMessageBox::Role::Accept);
        const int cancel = dialog.AddButton(QStringLiteral("Cancel"), QmlMessageBox::Role::Reject);
        dialog.SetDefaultButton(change);
        dialog.SetEscapeButton(cancel);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
        RequireLoaded(dialog);
        QCOMPARE(dialog.windowTitle(), QStringLiteral("Default Name Detected"));
        QCOMPARE(dialog.iconName(), QStringLiteral("warning"));
        QCOMPARE(dialog.iconColor(), QStringLiteral("#d29922"));
        QQuickItem* root = dialog.View()->rootObject();
        QVERIFY(FindItem(root, QStringLiteral("messageButton0")));
        QVERIFY(FindItem(root, QStringLiteral("messageButton2")));
        QVERIFY(!FindItem(root, QStringLiteral("messageInput"))->isVisible());
        QVERIFY(!FindItem(root, QStringLiteral("messageCheckBox"))->isVisible());
        SaveScreenshot(&dialog, QStringLiteral("message-dialog.png"));
        dialog.click(proceed);
        QCOMPARE(dialog.ClickedButton(), proceed);
        QCOMPARE(dialog.result(), static_cast<int>(QDialog::Accepted));
    }
    {
        QmlMessageBox dialog{nullptr, QmlMessageBox::Icon::Question, QStringLiteral("Kick Player"),
                             QStringLiteral("Kick?"), QmlMessageBox::Yes | QmlMessageBox::No};
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
        QTest::keyClick(dialog.View(), Qt::Key_Escape);
        QCOMPARE(dialog.ClickedStandardButton(), QmlMessageBox::No);
        QCOMPARE(dialog.result(), static_cast<int>(QDialog::Rejected));
    }
}

void QmlDialogsUiTest::decoratedMessageBoxInsetsViewFromCorners() {
    UISettings::values.custom_window_decoration = true;
    WindowDecoration decoration{qApp};
    QmlMessageBox dialog{nullptr, QmlMessageBox::Icon::Question, QStringLiteral("Eglantine"),
                         QStringLiteral("Are you sure you want to close Eglantine?"),
                         QmlMessageBox::Yes | QmlMessageBox::No};
    if (QGuiApplication::platformName().startsWith(QStringLiteral("wayland"))) {
        QVERIFY(dialog.testAttribute(Qt::WA_TranslucentBackground));
    }
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
    RequireLoaded(dialog);
    QQuickWidget* view = dialog.View();
    QVERIFY(view != nullptr);
    const QMargins margins = dialog.layout()->contentsMargins();
    QCOMPARE(margins.left(), TitleBarCornerRadius);
    QCOMPARE(margins.right(), TitleBarCornerRadius);
    QCOMPARE(margins.bottom(), TitleBarCornerRadius);
    QVERIFY(margins.top() >= TitleBarCornerRadius);
    QVERIFY(view->geometry().left() >= TitleBarCornerRadius);
    QVERIFY(view->geometry().right() <= dialog.width() - 1 - TitleBarCornerRadius);
    QVERIFY(view->geometry().bottom() <= dialog.height() - 1 - TitleBarCornerRadius);
    QVERIFY(!view->testAttribute(Qt::WA_TranslucentBackground));
    QQuickItem* root = view->rootObject();
    QVERIFY(FindItem(root, QStringLiteral("yesButton")) != nullptr);
    QVERIFY(FindItem(root, QStringLiteral("noButton")) != nullptr);
    QVERIFY(view->width() >= qCeil(root->property("implicitWidth").toDouble()));
    QVERIFY(view->height() >= qCeil(root->property("implicitHeight").toDouble()));
    QCOMPARE(dialog.findChildren<TitleBar*>(QString(), Qt::FindDirectChildrenOnly).size(), 1);
}

void QmlDialogsUiTest::plainDialogPreparesTranslucencyBeforeChildren() {
    UISettings::values.custom_window_decoration = true;
    WindowDecoration decoration{qApp};
    QDialog dialog;
    auto* view = new QQuickWidget(&dialog);
    view->setResizeMode(QQuickWidget::SizeRootObjectToView);
    if (QGuiApplication::platformName().startsWith(QStringLiteral("wayland"))) {
        QVERIFY(dialog.testAttribute(Qt::WA_TranslucentBackground));
    }
    auto* layout = new QVBoxLayout(&dialog);
    layout->addWidget(view);
    dialog.resize(320, 180);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
    QCOMPARE(dialog.findChildren<TitleBar*>(QString(), Qt::FindDirectChildrenOnly).size(), 1);
}

void QmlDialogsUiTest::passwordPromptReturnsInput() {
    QmlMessageBox dialog{nullptr, QmlMessageBox::Icon::None,
                         QStringLiteral("Password Required to Join"), QString{},
                         QmlMessageBox::Ok | QmlMessageBox::Cancel};
    dialog.SetTextInput(QStringLiteral("Password:"), {}, true);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
    RequireLoaded(dialog);
    QQuickItem* input =
        FindItem(dialog.View()->rootObject(), QStringLiteral("messageInput"));
    QVERIFY(input != nullptr);
    QVERIFY(input->isVisible());
    QCOMPARE(input->property("echoMode").toInt(), 2);
    dialog.setInputText(QStringLiteral("secret"));
    QCOMPARE(input->property("text").toString(), QStringLiteral("secret"));
    dialog.click(dialog.Button(QmlMessageBox::Ok));
    QCOMPARE(dialog.ClickedStandardButton(), QmlMessageBox::Ok);
    QCOMPARE(dialog.inputText(), QStringLiteral("secret"));
}

void QmlDialogsUiTest::messageBoxMapsStandardButtons() {
    {
        QmlMessageBox box{nullptr, QmlMessageBox::Icon::Question, QStringLiteral("Title"),
                          QStringLiteral("Text"), QmlMessageBox::Yes | QmlMessageBox::No};
        QCOMPARE(box.ButtonTexts(), (QStringList{QStringLiteral("Yes"), QStringLiteral("No")}));
        QCOMPARE(box.DefaultButtonObjectName(), QStringLiteral("yesButton"));
        QCOMPARE(box.StandardButtonOf(box.EscapeButton()), QmlMessageBox::No);
    }
    {
        QmlMessageBox box{nullptr, QmlMessageBox::Icon::Warning, QStringLiteral("Title"),
                          QStringLiteral("Text"),
                          QmlMessageBox::Yes | QmlMessageBox::No | QmlMessageBox::Cancel};
        box.SetDefaultButton(QmlMessageBox::No);
        QCOMPARE(box.DefaultButtonObjectName(), QStringLiteral("noButton"));
        QCOMPARE(box.StandardButtonOf(box.EscapeButton()), QmlMessageBox::Cancel);
    }
    {
        QmlMessageBox box{nullptr, QmlMessageBox::Icon::Information, QStringLiteral("Title"),
                          QStringLiteral("Text"), QmlMessageBox::Ok};
        QCOMPARE(box.StandardButtonOf(box.EscapeButton()), QmlMessageBox::Ok);
    }
    {
        QmlMessageBox box{nullptr, QmlMessageBox::Icon::Question, QStringLiteral("Title"),
                          QStringLiteral("Text"), QmlMessageBox::Cancel};
        const int custom =
            box.AddButton(QStringLiteral("Reset to NAND"), QmlMessageBox::Role::Action);
        QCOMPARE(box.StandardButtonOf(custom), QmlMessageBox::NoButton);
        QCOMPARE(box.StandardButtonOf(box.EscapeButton()), QmlMessageBox::Cancel);
        box.SetButtonVisible(custom, false);
        QCOMPARE(box.ButtonTexts(), QStringList{QStringLiteral("Cancel")});
    }
    QTimer::singleShot(0, [] {
        for (QWidget* widget : QApplication::topLevelWidgets()) {
            if (auto* box = qobject_cast<QmlMessageBox*>(widget); box && box->isVisible()) {
                box->click(box->Button(QmlMessageBox::No));
            }
        }
    });
    QCOMPARE(QmlMessageBox::question(nullptr, QStringLiteral("Delete"), QStringLiteral("Sure?"),
                                     QmlMessageBox::Yes | QmlMessageBox::No, QmlMessageBox::No),
             QmlMessageBox::No);
    QTimer::singleShot(0, [] {
        for (QWidget* widget : QApplication::topLevelWidgets()) {
            if (auto* box = qobject_cast<QmlMessageBox*>(widget); box && box->isVisible()) {
                QVERIFY(QTest::qWaitForWindowActive(box));
                QTest::keyClick(box->View(), Qt::Key_Escape);
            }
        }
    });
    QCOMPARE(QmlMessageBox::warning(nullptr, QStringLiteral("Launch"), QStringLiteral("Go?"),
                                    QmlMessageBox::Ok | QmlMessageBox::Cancel, QmlMessageBox::Ok),
             QmlMessageBox::Cancel);
}

void QmlDialogsUiTest::messageBoxCheckBoxReportsState() {
    QmlMessageBox box{nullptr, QmlMessageBox::Icon::Information, QStringLiteral("Converted"),
                      QStringLiteral("Done"), QmlMessageBox::Ok | QmlMessageBox::Cancel};
    box.SetCheckBox(QStringLiteral("Move the original game to the Recycle Bin"));
    box.show();
    QVERIFY(QTest::qWaitForWindowExposed(&box, 1000));
    RequireLoaded(box);
    QQuickItem* check =
        FindItem(box.View()->rootObject(), QStringLiteral("messageCheckBox"));
    QVERIFY(check != nullptr);
    QVERIFY(check->isVisible());
    QVERIFY(!box.IsChecked());
    const QPointF center = check->mapToScene(QPointF{8.0, check->height() / 2.0});
    QTest::mouseClick(box.View(), Qt::LeftButton, Qt::NoModifier, center.toPoint());
    QVERIFY(box.IsChecked());
    SaveScreenshot(&box, QStringLiteral("message-checkbox.png"));
    QTest::keyClick(box.View(), Qt::Key_Return);
    QCOMPARE(box.ClickedStandardButton(), QmlMessageBox::Ok);
}

void QmlDialogsUiTest::messageBoxPromptsReturnInput() {
    QTimer::singleShot(0, [] {
        for (QWidget* widget : QApplication::topLevelWidgets()) {
            if (auto* box = qobject_cast<QmlMessageBox*>(widget); box && box->isVisible()) {
                box->setInputText(QStringLiteral("to_gameplay"));
                box->click(box->Button(QmlMessageBox::Ok));
            }
        }
    });
    QCOMPARE(QmlMessageBox::GetText(nullptr, QStringLiteral("Record Route"),
                                    QStringLiteral("Route name:"))
                 .value_or(QString{}),
             QStringLiteral("to_gameplay"));

    QTimer::singleShot(0, [] {
        for (QWidget* widget : QApplication::topLevelWidgets()) {
            if (auto* box = qobject_cast<QmlMessageBox*>(widget); box && box->isVisible()) {
                QVERIFY(QTest::qWaitForWindowActive(box));
                QTest::keyClick(box->View(), Qt::Key_Escape);
            }
        }
    });
    QVERIFY(!QmlMessageBox::GetText(nullptr, QStringLiteral("New Profile"), QStringLiteral("Name"))
                 .has_value());

    QmlMessageBox items{nullptr, QmlMessageBox::Icon::None, QStringLiteral("Dump"), QString{},
                        QmlMessageBox::Ok | QmlMessageBox::Cancel};
    items.SetItemInput(QStringLiteral("Mode"), {QStringLiteral("Full"), QStringLiteral("Skeleton")},
                       5);
    QCOMPARE(items.inputIndex(), 1);
    items.show();
    QVERIFY(QTest::qWaitForWindowExposed(&items, 1000));
    RequireLoaded(items);
    QQuickItem* combo =
        FindItem(items.View()->rootObject(), QStringLiteral("messageItemInput"));
    QVERIFY(combo != nullptr);
    QVERIFY(combo->isVisible());
    QCOMPARE(combo->property("currentIndex").toInt(), 1);
    items.setInputIndex(0);
    QCOMPARE(items.inputText(), QStringLiteral("Full"));
    SaveScreenshot(&items, QStringLiteral("message-item-prompt.png"));
    items.click(items.Button(QmlMessageBox::Ok));
    QCOMPARE(items.ClickedStandardButton(), QmlMessageBox::Ok);

    QmlMessageBox number{nullptr, QmlMessageBox::Icon::None, QStringLiteral("Set threshold"),
                         QString{}, QmlMessageBox::Ok | QmlMessageBox::Cancel};
    number.SetIntInput(QStringLiteral("Choose a value between 0% and 100%"), 150, 0, 100);
    QCOMPARE(number.inputValue(), 100);
    number.setInputValue(-5);
    QCOMPARE(number.inputValue(), 0);
    number.setInputValue(42);
    QCOMPARE(number.inputValue(), 42);
}

void QmlDialogsUiTest::iconChoiceSkipsUnreadableImages() {
    const auto encode = [](QColor color) {
        QImage image{16, 16, QImage::Format_RGB32};
        image.fill(color);
        QByteArray bytes;
        QBuffer buffer{&bytes};
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");
        return std::vector<u8>(bytes.begin(), bytes.end());
    };
    const std::vector<std::vector<u8>> images{encode(Qt::red), std::vector<u8>{1, 2, 3},
                                              encode(Qt::blue)};
    IconChoiceDialog dialog{nullptr, QStringLiteral("Choose an Icon"), QStringLiteral("Pick one:"),
                            false, images};
    QCOMPARE(dialog.Count(), 2);
    QCOMPARE(dialog.Selected(), 0);
    const QVariantList choices = dialog.choices();
    QCOMPARE(choices[1].toMap().value(QStringLiteral("label")).toString(), QStringLiteral("3"));
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
    RequireLoaded(dialog);
    QVERIFY(FindItem(dialog.View()->rootObject(), QStringLiteral("iconChoiceGrid")));
    SaveScreenshot(&dialog, QStringLiteral("icon-choice.png"));
    dialog.setCurrentIndex(1);
    QCOMPARE(dialog.Selected(), 2);
    QTest::keyClick(dialog.View(), Qt::Key_Escape);
    QCOMPARE(dialog.result(), static_cast<int>(QDialog::Rejected));

    QmlMessageBox key{nullptr, QmlMessageBox::Icon::None, QStringLiteral("SteamGridDB API Key"),
                      QStringLiteral("Needs a key"), QmlMessageBox::Ok | QmlMessageBox::Cancel};
    key.SetTextInput({}, QStringLiteral("saved"), true);
    key.SetInputPlaceholder(QStringLiteral("API key"));
    key.show();
    QVERIFY(QTest::qWaitForWindowExposed(&key, 1000));
    QQuickItem* input =
        FindItem(key.View()->rootObject(), QStringLiteral("messageInput"));
    QVERIFY(input != nullptr);
    QCOMPARE(input->property("placeholderText").toString(), QStringLiteral("API key"));
    QCOMPARE(input->property("text").toString(), QStringLiteral("saved"));
    QVERIFY(!FindItem(key.View()->rootObject(), QStringLiteral("messageInputLabel"))
                 ->isVisible());
}

void QmlDialogsUiTest::progressDialogBehavesLikeQProgressDialog() {
    {
        QmlProgressDialog progress{
            nullptr, QString{}, QStringLiteral("Installing"), QStringLiteral("Cancel"), 0, 3};
        progress.setWindowModality(Qt::NonModal);
        progress.SetAutoClose(true);
        progress.SetAutoReset(true);
        QCOMPARE(progress.value(), -1);
        progress.show();
        QVERIFY(QTest::qWaitForWindowExposed(&progress, 1000));
        RequireLoaded(progress);
        SaveScreenshot(&progress, QStringLiteral("progress.png"));
        progress.SetValue(progress.value() + 1);
        progress.SetValue(progress.value() + 1);
        progress.SetValue(progress.value() + 1);
        QCOMPARE(progress.value(), 2);
        QVERIFY(progress.isVisible());
        progress.SetValue(progress.value() + 1);
        QVERIFY(!progress.isVisible());
        QCOMPARE(progress.value(), -1);
        QVERIFY(!progress.WasCanceled());
    }
    {
        auto* progress = new QmlProgressDialog{
            nullptr, QString{}, QStringLiteral("Installing"), QStringLiteral("Cancel"), 0, 10};
        progress->setAttribute(Qt::WA_DeleteOnClose, true);
        QPointer<QmlProgressDialog> guard{progress};
        progress->show();
        QVERIFY(QTest::qWaitForWindowExposed(progress, 1000));
        QSignalSpy spy{progress, &QmlProgressDialog::canceled};
        QTest::keyClick(progress->View(), Qt::Key_Escape);
        QCOMPARE(spy.count(), 1);
        QVERIFY(progress->WasCanceled());
        QVERIFY(!progress->isVisible());
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(!guard.isNull());
        progress->close();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(guard.isNull());
    }
    {
        QmlProgressDialog busy{
            nullptr, QStringLiteral("Save State"), QStringLiteral("Saving state..."), QString{}, 0,
            0};
        busy.show();
        QVERIFY(QTest::qWaitForWindowExposed(&busy, 1000));
        QTest::keyClick(busy.View(), Qt::Key_Escape);
        QVERIFY(busy.isVisible());
        QVERIFY(!busy.WasCanceled());
        busy.SetRange(0, 1000);
        busy.SetValue(500);
        QCOMPARE(busy.maximum(), 1000);
        QCOMPARE(busy.value(), 500);
        busy.close();
        QVERIFY(!busy.isVisible());
    }
}

void QmlDialogsUiTest::lobbyModelFiltersAndSorts() {
    const auto make_room = [](const char* name, const char* game, u64 id, u32 slot_count,
                              std::size_t members, const char* host, bool password) {
        AnnounceMultiplayerRoom::Room room;
        room.information.name = name;
        room.information.preferred_game.name = game;
        room.information.preferred_game.id = id;
        room.information.member_slots = slot_count;
        room.information.host_username = host;
        room.information.port = 24872;
        room.information.description = members > 0 ? "Friendly" : "";
        room.has_password = password;
        room.ip = "192.0.2.1";
        for (std::size_t i = 0; i < members; ++i) {
            AnnounceMultiplayerRoom::Member member;
            member.nickname = "player" + std::to_string(i);
            member.game.name = i == 0 ? game : "";
            room.members.push_back(member);
        }
        return room;
    };
    const AnnounceMultiplayerRoom::RoomList list{
        make_room("Zelda night", "Zelda", 0x0100000000010000ULL, 4, 4, "alice", true),
        make_room("Kart cup", "Kart", 0x0100000000020000ULL, 8, 2, "bob", false),
        make_room("Empty", "Animal", 0x0100000000030000ULL, 4, 0, "carol", false),
    };

    LobbyRoomModel model;
    model.SetRooms(LobbyRoomModel::FromRoomList(list, {}));
    QCOMPARE(model.rowCount(), 3);
    QCOMPARE(model.totalCount(), 3);
    QCOMPARE(model.RoomAt(0)->game_name, QStringLiteral("Animal"));
    QCOMPARE(model.RoomAt(2)->game_name, QStringLiteral("Zelda"));
    const QModelIndex zelda = model.index(2);
    QCOMPARE(zelda.data(LobbyRoomModel::PlayersTextRole).toString(), QStringLiteral("4 / 4"));
    QCOMPARE(zelda.data(LobbyRoomModel::PlayersColorRole).value<QColor>(), QColor(255, 48, 32));
    QVERIFY(zelda.data(LobbyRoomModel::HasPasswordRole).toBool());
    QVERIFY(zelda.data(LobbyRoomModel::HasDetailsRole).toBool());
    QVERIFY(zelda.data(LobbyRoomModel::MemberDetailsRole)
                .toString()
                .contains(QStringLiteral("player0 is playing Zelda")));
    QVERIFY(zelda.data(LobbyRoomModel::MemberDetailsRole)
                .toString()
                .contains(QStringLiteral("player1 is not playing a game")));
    QCOMPARE(model.index(0).data(LobbyRoomModel::PlayersColorRole).value<QColor>(),
             QColor(128, 128, 128));
    QVERIFY(!model.index(0).data(LobbyRoomModel::HasDetailsRole).toBool());

    model.sortBy(LobbyRoomModel::Members);
    QCOMPARE(model.RoomAt(0)->room_name, QStringLiteral("Empty"));
    model.sortBy(LobbyRoomModel::Members);
    QVERIFY(!model.sortAscending());
    QCOMPARE(model.RoomAt(0)->room_name, QStringLiteral("Zelda night"));

    model.SetFilterEmpty(true);
    QCOMPARE(model.rowCount(), 2);
    model.SetFilterFull(true);
    QCOMPARE(model.rowCount(), 1);
    QCOMPARE(model.RoomAt(0)->host_username, QStringLiteral("bob"));
    model.SetFilterEmpty(false);
    model.SetFilterFull(false);

    model.SetFilterSearch(QStringLiteral("CAROL"));
    QCOMPARE(model.rowCount(), 1);
    QCOMPARE(model.RoomAt(0)->room_name, QStringLiteral("Empty"));
    model.SetFilterSearch({});

    model.SetOwnedGames({0x0100000000020000ULL});
    model.SetFilterOwned(true);
    QCOMPARE(model.rowCount(), 1);
    QCOMPARE(model.RoomAt(0)->game_name, QStringLiteral("Kart"));
    QCOMPARE(model.RoomAt(0)->ip, QStringLiteral("192.0.2.1"));
    QCOMPARE(model.RoomAt(0)->port, static_cast<u16>(24872));
}

int main(int argc, char** argv) {
    QTemporaryDir scratch;
    if (!scratch.isValid()) {
        return 1;
    }
    qputenv("XDG_CONFIG_HOME", (scratch.path() + QStringLiteral("/config")).toUtf8());
    qputenv("XDG_DATA_HOME", (scratch.path() + QStringLiteral("/data")).toUtf8());
    qputenv("XDG_CACHE_HOME", (scratch.path() + QStringLiteral("/cache")).toUtf8());
    qputenv("HOME", scratch.path().toUtf8());
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    if (qEnvironmentVariableIsEmpty("QT_QUICK_BACKEND")) {
        qputenv("QT_QUICK_BACKEND", "software");
    }
    std::error_code error;
    std::filesystem::current_path(scratch.path().toStdString(), error);
    Common::FS::CreateEdenPaths();

    QApplication app{argc, argv};
    QmlDialogsUiTest test;
    return QTest::qExec(&test, argc, argv);
}
