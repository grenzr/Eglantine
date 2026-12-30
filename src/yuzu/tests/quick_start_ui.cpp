// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <memory>
#include <QApplication>
#include <QAccessible>
#include <QColor>
#include <QDir>
#include <QFile>
#include <QPalette>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWidget>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTextStream>

#include "common/fs/path_util.h"
#include "common/settings.h"
#include "common/settings_enums.h"
#include "qt_common/config/qt_config.h"
#include "qt_common/config/uisettings.h"
#include "quick_start_ui.h"
#include "yuzu/configuration/settings_theme.h"
#include "yuzu/quick_start_dialog.h"
#include "yuzu/quick_start_model.h"

namespace {

QString EvidenceDir() {
    return qEnvironmentVariable("EGLANTINE_UI_EVIDENCE_DIR");
}

void AppendEvidence(const QString& text) {
    const QString directory = EvidenceDir();
    if (directory.isEmpty()) {
        return;
    }
    QDir{}.mkpath(directory);
    QFile file{directory + QStringLiteral("/quickstart.txt")};
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        return;
    }
    QTextStream stream{&file};
    stream << text << Qt::endl;
}

void SaveScreenshot(QWidget* widget, const QString& name) {
    const QString directory = EvidenceDir();
    if (directory.isEmpty() || widget == nullptr) {
        return;
    }
    QCoreApplication::processEvents();
    QDir{}.mkpath(directory);
    widget->grab().save(directory + QStringLiteral("/") + name);
}

void ApplyTheme(const std::string& theme_id) {
    qApp->setPalette(UISettings::MakePalette(UISettings::GetTheme(theme_id)));
}

double RelativeLuminance(const QColor& color) {
    const auto linear = [](double channel) {
        return channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) +
           0.0722 * linear(color.blueF());
}

double ContrastRatio(const QColor& first, const QColor& second) {
    const double a = RelativeLuminance(first);
    const double b = RelativeLuminance(second);
    return (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
}

void ResetSettings() {
    UISettings::values.theme = std::string{UISettings::system_theme};
    UISettings::values.language = std::string{};
    UISettings::values.quickstart_completed.SetValue(true);
    Settings::values.graphics_path.SetValue(Settings::GraphicsPath::Emulated);
    Settings::values.use_docked_mode.SetValue(Settings::ConsoleMode::Docked);
    ApplyTheme("system");
}

struct FakeState {
    int import_calls{};
    int import_index{-1};
    MigrationWorker::MigrationStrategy import_strategy{MigrationWorker::MigrationStrategy::Copy};
    bool import_clear_shaders{};
    std::function<void(bool, const QString&)> pending_import;
    bool synchronous_import{};
    QList<QuickStartFolder> folders;
    QList<QuickStartGame> games;
    bool scanning{};
    QString toggled_deep_scan_path;
    bool toggled_deep_scan{};
    QList<QuickStartController> controllers{
        {QStringLiteral("keyboard_only"), QStringLiteral("Keyboard only")},
        {QStringLiteral("sdl:pro"), QStringLiteral("Pro Controller")}};
    QString active_controller{QStringLiteral("keyboard_only")};
    QString profile_name{QStringLiteral("Eglantine")};
    bool keys_installed{};
    bool firmware_installed{};
    int install_keys_calls{};
    int install_firmware_folder_calls{};
    int install_firmware_zip_calls{};
    QStringList previews;
    int apply_calls{};
    QuickStartResult applied;
};

QuickStartSetup MakeSetup(FakeState& state) {
    QuickStartSetup setup;
    setup.version = QStringLiteral("test-1.0");
    setup.emulators = [] {
        return QList<QuickStartEmulator>{
            {0, QStringLiteral("Eden"), QStringLiteral("/home/test/.local/share/eden")},
            {1, QStringLiteral("Lichii"), QStringLiteral("/home/test/.local/share/lichii")}};
    };
    setup.import_emulator = [&state](int index, MigrationWorker::MigrationStrategy strategy,
                                     bool clear_shaders,
                                     std::function<void(bool, const QString&)> done) {
        ++state.import_calls;
        state.import_index = index;
        state.import_strategy = strategy;
        state.import_clear_shaders = clear_shaders;
        if (state.synchronous_import) {
            state.profile_name = QStringLiteral("Imported");
            state.folders.push_back({QStringLiteral("/games/imported"),
                                     QStringLiteral("/games/imported"), false, false});
            state.games.push_back({QStringLiteral("Imported Game"),
                                   QStringLiteral("/games/imported/game.nsp"), QPixmap{}});
            state.games.push_back({QStringLiteral("Second Game"),
                                   QStringLiteral("/games/imported/second.nsp"), QPixmap{}});
            done(true, QStringLiteral("Imported successfully."));
            return;
        }
        state.pending_import = std::move(done);
    };
    setup.game_folders = [&state] { return state.folders; };
    setup.add_game_folder = [&state](const QString& folder) {
        for (const auto& entry : state.folders) {
            if (entry.path == folder) {
                return;
            }
        }
        state.folders.push_back({folder, folder, false, false});
    };
    setup.set_game_folder_deep_scan = [&state](const QString& path, bool deep_scan) {
        state.toggled_deep_scan_path = path;
        state.toggled_deep_scan = deep_scan;
        for (auto& entry : state.folders) {
            if (entry.path == path) {
                entry.deep_scan = deep_scan;
            }
        }
    };
    setup.games = [&state] { return state.games; };
    setup.games_scanning = [&state] { return state.scanning; };
    setup.controllers = [&state] { return state.controllers; };
    setup.active_controller = [&state] { return state.active_controller; };
    setup.profile_name = [&state] { return state.profile_name; };
    setup.keys_present = [&state] { return state.keys_installed; };
    setup.firmware_version = [&state] {
        return state.firmware_installed ? QStringLiteral("23.0.0") : QString{};
    };
    setup.install_keys = [&state](QWidget*) {
        ++state.install_keys_calls;
        state.keys_installed = true;
        state.games.push_back({QStringLiteral("Switch 1 Game"),
                               QStringLiteral("/games/imported/switch1.nsp"), QPixmap{}});
    };
    setup.install_firmware_folder = [&state](QWidget*) {
        ++state.install_firmware_folder_calls;
        state.firmware_installed = true;
    };
    setup.install_firmware_zip = [&state](QWidget*) {
        ++state.install_firmware_zip_calls;
        state.firmware_installed = true;
    };
    setup.preview_theme = [&state](const QString& id) {
        state.previews.push_back(id);
        ApplyTheme(id.toStdString());
    };
    setup.apply = [&state](const QuickStartResult& result) {
        ++state.apply_calls;
        state.applied = result;
    };
    return setup;
}

QStringList Values(const QVariantList& options) {
    QStringList values;
    for (const QVariant& option : options) {
        values.push_back(option.toMap().value(QStringLiteral("value")).toString());
    }
    return values;
}

QStringList Field(const QVariantList& entries, const char* key) {
    QStringList values;
    for (const QVariant& entry : entries) {
        values.push_back(entry.toMap().value(QString::fromLatin1(key)).toString());
    }
    return values;
}

QuickStartModel* DialogModel(QuickStartDialog& dialog) {
    auto* view = dialog.findChild<QQuickWidget*>(QStringLiteral("quickStartView"));
    if (view == nullptr) {
        return nullptr;
    }
    return qobject_cast<QuickStartModel*>(
        view->rootContext()->contextProperty(QStringLiteral("quickStart")).value<QObject*>());
}

}

void QuickStartUiTest::dialogLoadsQmlWizard() {
    ResetSettings();
    FakeState state;
    QuickStartDialog dialog{nullptr, MakeSetup(state)};
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));

    QCOMPARE(dialog.objectName(), QStringLiteral("quickStartDialog"));
    auto* view = dialog.findChild<QQuickWidget*>(QStringLiteral("quickStartView"));
    QVERIFY(view != nullptr);
    QCOMPARE(view->status(), QQuickWidget::Ready);
    QVERIFY(view->errors().isEmpty());
    QVERIFY(view->rootObject() != nullptr);
    SaveScreenshot(&dialog, QStringLiteral("quickstart-welcome.png"));
    AppendEvidence(QStringLiteral("dialog: view status=%1 errors=%2")
                       .arg(static_cast<int>(view->status()))
                       .arg(view->errors().size()));

    dialog.reject();
    QCOMPARE(dialog.result(), static_cast<int>(QDialog::Rejected));
    QCOMPARE(state.apply_calls, 0);
    ResetSettings();
}

void QuickStartUiTest::controllerIconsAndAccessibility() {
    ResetSettings();
    FakeState state;
    QuickStartDialog dialog{nullptr, MakeSetup(state)};
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
    auto* view = dialog.findChild<QQuickWidget*>(QStringLiteral("quickStartView"));
    QVERIFY(view != nullptr);
    QCOMPARE(view->status(), QQuickWidget::Ready);
    QVERIFY(view->rootObject()->setProperty("page", 4));
    auto* combo = view->rootObject()->findChild<QQuickItem*>(QStringLiteral("quickStartControllerCombo"));
    QVERIFY(combo != nullptr);
    auto* accessible = QAccessible::queryAccessibleInterface(combo);
    QVERIFY(accessible != nullptr);
    QCOMPARE(accessible->role(), QAccessible::ComboBox);
    QCOMPARE(accessible->text(QAccessible::Name), QStringLiteral("Player 1 device"));
    auto* current = combo->findChild<QObject*>(QStringLiteral("settingsComboCurrentIcon"));
    QVERIFY(current != nullptr);
    QTRY_COMPARE(current->property("status").toInt(), 1);
    QVERIFY(current->property("source").toUrl().toString().startsWith(QStringLiteral("image://themeicon/keyboard?")));
    QVERIFY(view->rootObject()->setProperty("selectedController", QStringLiteral("sdl:pro")));
    QTRY_VERIFY(current->property("source").toUrl().toString().startsWith(QStringLiteral("image://themeicon/gamepad-2?")));
    QTRY_COMPARE(current->property("status").toInt(), 1);
    dialog.reject();
    ResetSettings();
}

void QuickStartUiTest::wizardAppliesSettingsAndNavigates() {
    ResetSettings();
    FakeState state;
    state.synchronous_import = true;
    state.folders = {
        {QStringLiteral("SDMC"), QStringLiteral("System SD card (SDMC)"), false, true}};
    state.games = {
        {QStringLiteral("Existing Game"), QStringLiteral("/games/existing.nsp"), QPixmap{}}};

    QuickStartModel model{MakeSetup(state), nullptr};
    QCOMPARE(model.version(), QStringLiteral("test-1.0"));
    QCOMPARE(model.steps().size(), 7);
    QCOMPARE(Values(model.themes()).size(), std::ssize(UISettings::themes));
    QVERIFY(Values(model.themes()).contains(QStringLiteral("default_dark")));
    QVERIFY(Values(model.themes()).contains(QStringLiteral("briar_dark")));
    QCOMPARE(model.emulators().size(), 2);
    QCOMPARE(model.profileName(), QStringLiteral("Eglantine"));

    model.previewTheme(QStringLiteral("default_dark"));
    QCOMPARE(state.previews.constLast(), QStringLiteral("default_dark"));
    model.previewTheme(QStringLiteral("system"));
    QCOMPARE(state.previews.constLast(), QStringLiteral("system"));

    model.setImportStrategy(static_cast<int>(MigrationWorker::MigrationStrategy::Link));
    QVERIFY(!model.clearShadersEnabled());
    QVERIFY(model.importHint().contains(QStringLiteral("Shares")));
    model.setImportStrategy(static_cast<int>(MigrationWorker::MigrationStrategy::Move));
    QVERIFY(model.clearShadersEnabled());

    QSignalSpy import_spy{&model, &QuickStartModel::importStateChanged};
    model.startImport(1, static_cast<int>(MigrationWorker::MigrationStrategy::Move), true);
    QCOMPARE(state.import_calls, 1);
    QCOMPARE(state.import_index, 1);
    QCOMPARE(state.import_strategy, MigrationWorker::MigrationStrategy::Move);
    QCOMPARE(state.import_clear_shaders, true);
    QVERIFY(import_spy.count() >= 2);
    QVERIFY(model.importDone());
    QVERIFY(!model.importing());
    QVERIFY(model.importStatus().contains(QStringLiteral("Imported successfully")));
    QCOMPARE(model.profileName(), QStringLiteral("Imported"));
    QVERIFY(Field(model.gameFolders(), "path").contains(QStringLiteral("/games/imported")));

    model.startImport(0, static_cast<int>(MigrationWorker::MigrationStrategy::Copy), false);
    QCOMPARE(state.import_calls, 1);

    QCOMPARE(model.games().size(), 3);
    QVERIFY(model.gamesSummary().contains(QStringLiteral("3")));
    QCOMPARE(Values(model.controllers()),
             (QStringList{QStringLiteral("keyboard_only"), QStringLiteral("sdl:pro")}));

    QVERIFY(!model.keysPresent());
    QVERIFY(model.firmwareVersion().isEmpty());
    model.installKeys();
    QCOMPARE(state.install_keys_calls, 1);
    QVERIFY(model.keysPresent());
    QCOMPARE(model.games().size(), 4);
    model.installFirmwareFolder();
    QCOMPARE(state.install_firmware_folder_calls, 1);
    QCOMPARE(model.firmwareVersion(), QStringLiteral("23.0.0"));

    QSignalSpy finished_spy{&model, &QuickStartModel::finished};
    model.finish(QStringLiteral("default_dark"), QStringLiteral("en"),
                 static_cast<int>(Settings::GraphicsPath::Hle),
                 static_cast<int>(Settings::ConsoleMode::Handheld), QStringLiteral(" Tester "),
                 QStringLiteral("sdl:pro"));
    QCOMPARE(finished_spy.count(), 1);
    QCOMPARE(state.apply_calls, 1);
    QCOMPARE(state.applied.theme, std::string("default_dark"));
    QCOMPARE(state.applied.language, std::string("en"));
    QCOMPARE(state.applied.graphics_path, Settings::GraphicsPath::Hle);
    QCOMPARE(state.applied.console_mode, Settings::ConsoleMode::Handheld);
    QCOMPARE(state.applied.profile_name, QStringLiteral("Tester"));
    QCOMPARE(state.applied.controller_id, QStringLiteral("sdl:pro"));
    AppendEvidence(QStringLiteral("wizard result: theme=%1 language=%2 graphics_path=%3 "
                                  "console_mode=%4 profile=%5 controller=%6")
                       .arg(QString::fromStdString(state.applied.theme),
                            QString::fromStdString(state.applied.language))
                       .arg(static_cast<int>(state.applied.graphics_path))
                       .arg(static_cast<int>(state.applied.console_mode))
                       .arg(state.applied.profile_name, state.applied.controller_id));
    ResetSettings();
}

void QuickStartUiTest::unchangedControllerIsNotApplied() {
    ResetSettings();
    FakeState state;
    QuickStartModel model{MakeSetup(state), nullptr};
    model.finish(QStringLiteral("system"), QString{},
                 static_cast<int>(Settings::GraphicsPath::Emulated),
                 static_cast<int>(Settings::ConsoleMode::Docked), QStringLiteral("Eglantine"),
                 QStringLiteral("keyboard_only"));
    QCOMPARE(state.apply_calls, 1);
    QVERIFY(state.applied.controller_id.isEmpty());
    ResetSettings();
}

void QuickStartUiTest::importShowsBusyAndErrorStates() {
    ResetSettings();
    FakeState state;
    QuickStartDialog dialog{nullptr, MakeSetup(state)};
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
    auto* model = DialogModel(dialog);
    QVERIFY(model != nullptr);

    model->startImport(0, static_cast<int>(MigrationWorker::MigrationStrategy::Copy), false);
    QCOMPARE(state.import_calls, 1);
    QVERIFY(state.pending_import != nullptr);
    QVERIFY(model->importing());
    QVERIFY(!model->clearShadersEnabled());
    QVERIFY(model->importStatus().contains(QStringLiteral("Importing")));

    dialog.reject();
    QVERIFY(dialog.isVisible());
    QCOMPARE(dialog.result(), 0);

    state.pending_import(false, QStringLiteral("Import failed badly"));
    QVERIFY(!model->importing());
    QVERIFY(!model->importDone());
    QVERIFY(model->importStatus().contains(QStringLiteral("Import failed badly")));
    QVERIFY(model->clearShadersEnabled());
    SaveScreenshot(&dialog, QStringLiteral("quickstart-import-failed.png"));

    dialog.reject();
    QCOMPARE(dialog.result(), static_cast<int>(QDialog::Rejected));
    ResetSettings();
}

void QuickStartUiTest::cancelRestoresThemePreview() {
    ResetSettings();
    FakeState state;
    QuickStartModel model{MakeSetup(state), nullptr};
    QSignalSpy skipped_spy{&model, &QuickStartModel::skipped};
    model.previewTheme(QStringLiteral("eglantine_dark"));
    QCOMPARE(state.previews.constLast(), QStringLiteral("eglantine_dark"));
    model.skip();
    QCOMPARE(skipped_spy.count(), 1);
    QCOMPARE(state.previews.constLast(), QStringLiteral("system"));
    QCOMPARE(state.apply_calls, 0);
    ResetSettings();
}

void QuickStartUiTest::gamesRefreshShowsScanningAndResults() {
    ResetSettings();
    FakeState state;
    state.scanning = true;
    state.folders = {
        {QStringLiteral("SDMC"), QStringLiteral("System SD card (SDMC)"), false, true}};
    QuickStartModel model{MakeSetup(state), nullptr};
    QVERIFY(model.scanning());
    QVERIFY(model.gamesSummary().contains(QStringLiteral("Scanning")));
    QCOMPARE(model.games().size(), 0);

    state.scanning = false;
    state.games = {{QStringLiteral("First"), QStringLiteral("/games/first.nsp"), QPixmap{}},
                   {QStringLiteral("Second"), QStringLiteral("/games/second.nsp"), QPixmap{}}};
    model.refreshGames();
    QVERIFY(!model.scanning());
    QCOMPARE(model.games().size(), 2);
    QVERIFY(model.gamesSummary().contains(QStringLiteral("2")));

    state.folders.push_back(
        {QStringLiteral("/games/sub"), QStringLiteral("/games/sub"), false, false});
    state.folders.push_back(
        {QStringLiteral("/games/other"), QStringLiteral("/games/other"), true, false});
    model.refreshGames();
    const QVariantList folders = model.gameFolders();
    QCOMPARE(folders.size(), 3);
    QVERIFY(folders[0].toMap().value(QStringLiteral("builtIn")).toBool());
    QVERIFY(!folders[1].toMap().value(QStringLiteral("deepScan")).toBool());
    QVERIFY(folders[2].toMap().value(QStringLiteral("deepScan")).toBool());
    model.setFolderDeepScan(QStringLiteral("/games/sub"), true);
    QCOMPARE(state.toggled_deep_scan_path, QStringLiteral("/games/sub"));
    QCOMPARE(state.toggled_deep_scan, true);
    QVERIFY(state.folders[1].deep_scan);
    QVERIFY(state.folders[2].deep_scan);
    ResetSettings();
}

void QuickStartUiTest::configReloadReplacesListValues() {
    ResetSettings();
    auto config = std::make_unique<QtConfig>(std::string("quickstart-ui-test"));
    UISettings::values.quickstart_completed.SetValue(false);
    UISettings::values.game_dirs = {UISettings::GameDir{"/tmp/game-a", false, true},
                                    UISettings::GameDir{"/tmp/game-b", true, true}};
    UISettings::values.favorited_ids = {1, 2};
    const UISettings::GameEntry selected{QStringLiteral("/tmp/game-b/version-2.nsp"), 4};
    UISettings::values.favorite_games = {selected};
    UISettings::values.last_selected_game = selected;
    UISettings::values.skipped_recommended_settings = {3, 4};
    UISettings::values.shortcuts.clear();
    Settings::values.external_content_dirs = {"/tmp/external"};
    config->SaveAllValues();

    QFile file{QString::fromStdString(config->GetConfigFilePath())};
    QVERIFY(file.open(QIODevice::ReadOnly | QIODevice::Text));
    const QByteArray contents = file.readAll();
    QVERIFY(contents.contains("quickstart_completed"));
    QVERIFY(contents.contains("false"));

    UISettings::values.game_dirs.append(UISettings::GameDir{"/tmp/game-c", false, true});
    UISettings::values.favorited_ids.append(5);
    UISettings::values.favorite_games.clear();
    UISettings::values.last_selected_game = {};
    UISettings::values.skipped_recommended_settings.insert(6);
    Settings::values.external_content_dirs.push_back("/tmp/other-external");
    UISettings::values.shortcuts.clear();
    config->ReloadAllValues();

    QCOMPARE(UISettings::values.game_dirs.size(), 2);
    QCOMPARE(UISettings::values.favorited_ids.size(), 2);
    QCOMPARE(UISettings::values.favorite_games.size(), 1);
    QVERIFY(UISettings::values.favorite_games.front() == selected);
    QVERIFY(UISettings::values.last_selected_game == selected);
    QCOMPARE(UISettings::values.skipped_recommended_settings.size(), 2);
    QCOMPARE(Settings::values.external_content_dirs.size(), 1);
    QCOMPARE(UISettings::values.shortcuts.size(), UISettings::default_hotkeys.size());
    QCOMPARE(UISettings::values.quickstart_completed.GetValue(), false);
    config.reset();

    UISettings::values.game_dirs.clear();
    UISettings::values.favorited_ids.clear();
    UISettings::values.favorite_games.clear();
    UISettings::values.last_selected_game = {};
    UISettings::values.skipped_recommended_settings.clear();
    Settings::values.external_content_dirs.clear();
    ResetSettings();
}

void QuickStartUiTest::themePreviewsApplyAcrossThemes() {
    ResetSettings();
    FakeState state;
    QuickStartDialog dialog{nullptr, MakeSetup(state)};
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog, 1000));
    auto* model = DialogModel(dialog);
    QVERIFY(model != nullptr);
    for (const auto& preset : UISettings::themes) {
        const std::string id{preset.id};
        const QString qid = QString::fromStdString(id);
        model->previewTheme(qid);
        const QPalette expected = UISettings::MakePalette(preset);
        QCOMPARE(qApp->palette().color(QPalette::Window), expected.color(QPalette::Window));
        QCOMPARE(qApp->palette().color(QPalette::Highlight),
                 expected.color(QPalette::Highlight));
        SaveScreenshot(&dialog, QStringLiteral("quickstart-theme-%1.png").arg(qid));
        AppendEvidence(QStringLiteral("theme=%1 window=%2 highlight=%3")
                           .arg(qid, qApp->palette().color(QPalette::Window).name(),
                                qApp->palette().color(QPalette::Highlight).name()));
    }
    dialog.reject();
    QCOMPARE(dialog.result(), static_cast<int>(QDialog::Rejected));
    QCOMPARE(qApp->palette().color(QPalette::Window),
             UISettings::MakePalette(UISettings::GetTheme("system")).color(QPalette::Window));
    ResetSettings();
}

void QuickStartUiTest::paletteContrastMeetsWcagAA() {
    const struct Pair {
        QPalette::ColorRole foreground;
        QPalette::ColorRole background;
        const char* label;
    } pairs[] = {
        {QPalette::WindowText, QPalette::Window, "WindowText on Window"},
        {QPalette::Text, QPalette::Base, "Text on Base"},
        {QPalette::Text, QPalette::AlternateBase, "Text on AlternateBase"},
        {QPalette::ButtonText, QPalette::Button, "ButtonText on Button"},
        {QPalette::HighlightedText, QPalette::Highlight, "HighlightedText on Highlight"},
        {QPalette::Link, QPalette::Window, "Link on Window"},
        {QPalette::Link, QPalette::Base, "Link on Base"},
        {QPalette::Link, QPalette::Button, "Link on Button"},
        {QPalette::Link, QPalette::AlternateBase, "Link on AlternateBase"},
        {QPalette::PlaceholderText, QPalette::Base, "PlaceholderText on Base"},
    };
    for (const auto& preset : UISettings::themes) {
        const std::string id{preset.id};
        const QPalette palette = UISettings::MakePalette(preset);
        for (const auto& pair : pairs) {
            const QColor foreground = palette.color(pair.foreground);
            const QColor background = palette.color(pair.background);
            const double ratio = ContrastRatio(foreground, background);
            QVERIFY2(ratio >= 4.5,
                     qPrintable(QStringLiteral("%1 in %2: %3 on %4 is %5:1")
                                    .arg(QLatin1String(pair.label), QString::fromStdString(id),
                                         foreground.name(), background.name())
                                    .arg(ratio, 0, 'f', 2)));
        }
        SettingsTheme semantic;
        semantic.Update(palette);
        for (const auto& surface : {semantic.window(), semantic.base(), semantic.alternateBase(),
                                    semantic.button()}) {
            QVERIFY(ContrastRatio(semantic.controlBorder(), surface) >= 3.0);
            QVERIFY(ContrastRatio(semantic.focus(), surface) >= 3.0);
            for (const auto& foreground : {semantic.success(), semantic.warning(), semantic.error()}) {
                QVERIFY2(ContrastRatio(foreground, surface) >= 4.5,
                         qPrintable(QStringLiteral("%1: status %2 on %3")
                                        .arg(QString::fromStdString(id), foreground.name(), surface.name())));
                const QColor tinted = QColor::fromRgbF(
                    surface.redF() * 0.78 + foreground.redF() * 0.22,
                    surface.greenF() * 0.78 + foreground.greenF() * 0.22,
                    surface.blueF() * 0.78 + foreground.blueF() * 0.22);
                QVERIFY(ContrastRatio(foreground, tinted) >= 4.5);
            }
        }
        for (const auto& surface : {semantic.libraryCard(), semantic.libraryHover(),
                                    semantic.librarySelected(), semantic.libraryUnfocused()}) {
            QCOMPARE(surface.alpha(), 255);
            QVERIFY(ContrastRatio(semantic.text(), surface) >= 4.5);
            QVERIFY(ContrastRatio(semantic.librarySecondary(), surface) >= 4.5);
        }
        QVERIFY(ContrastRatio(semantic.focus(), semantic.librarySelected()) >= 3.0);
        QVERIFY(ContrastRatio(semantic.onSuccess(), semantic.success()) >= 4.5);
        QVERIFY(ContrastRatio(semantic.highlightedText(), semantic.accentHover()) >= 4.5);
        QVERIFY(ContrastRatio(semantic.highlightedText(), semantic.accentPressed()) >= 4.5);
    }
    const QPalette palette = UISettings::MakePalette(UISettings::GetTheme("eglantine_dark"));
    SettingsTheme theme;
    theme.Update(palette);
    for (const QColor& surface : {theme.window(), theme.base(), theme.button(), theme.alternateBase()}) {
        QVERIFY2(ContrastRatio(theme.controlBorder(), surface) >= 3.0,
                 "Interactive control outline must contrast with its adjacent surfaces");
    }
    QVERIFY(ContrastRatio(theme.highlightedText(), theme.highlight().darker(115)) >= 4.5);
    QVERIFY(ContrastRatio(theme.highlightedText(), theme.highlight()) >= 3.0);
    QVERIFY(ContrastRatio(theme.muted(), theme.window()) >= 4.5);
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
    QApplication::setStyle(QStringLiteral("Fusion"));
    ApplyTheme("system");
    QuickStartUiTest test;
    return QTest::qExec(&test, argc, argv);
}
