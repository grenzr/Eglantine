// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <filesystem>
#include <memory>

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTest>
#include <QTextStream>
#include <QTimer>

#include "common/fs/path_util.h"
#include "hardware_warning_ui.h"
#include "qt_common/config/qt_config.h"
#include "qt_common/config/uisettings.h"
#include "yuzu/hardware_warning.h"
#include "yuzu/hardware_warning_dialog.h"

namespace {

using namespace HardwareWarning;

constexpr u64 GiB = u64{1} << 30;
constexpr u64 MiB = u64{1} << 20;

QString EvidenceDir() {
    return qEnvironmentVariable("EGLANTINE_UI_EVIDENCE_DIR");
}

void AppendEvidence(const QString& name, const QString& text) {
    const QString directory = EvidenceDir();
    if (directory.isEmpty()) {
        return;
    }
    QDir{}.mkpath(directory);
    QFile file{directory + QStringLiteral("/") + name};
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        return;
    }
    QTextStream stream{&file};
    stream << text << Qt::endl;
}

HardwareWarningDialog* FindVisibleDialog() {
    for (QWidget* widget : QApplication::topLevelWidgets()) {
        auto* dialog = qobject_cast<HardwareWarningDialog*>(widget);
        if (dialog != nullptr && dialog->isVisible()) {
            return dialog;
        }
    }
    return nullptr;
}

QString FindLabelText(const HardwareWarningDialog& dialog, const QString& object_name) {
    if (const auto* label = dialog.findChild<QLabel*>(object_name)) {
        return label->text();
    }
    return {};
}

QString AllLabelText(const HardwareWarningDialog& dialog) {
    QStringList texts;
    for (const QLabel* label : dialog.findChildren<QLabel*>()) {
        texts.append(label->text());
    }
    return texts.join(QLatin1Char('\n'));
}

struct DialogObservation {
    bool found{};
    QString title;
    QString message;
    QString labels;
    bool skip_checked{};
    bool continue_default{};
    bool cancel_left_of_continue{};
    QString clicked_button;
    int result{};
};

DialogObservation DriveDialog(bool check_skip, const QString& button_object,
                              const QString& evidence) {
    DialogObservation observation;
    HardwareInfo hardware{
        .system_memory = 8 * GiB,
        .video_memory = 4 * GiB,
        .video_memory_known = true,
        .gpu_name = "Test GPU",
    };
    const Result result = Evaluate(hardware);
    QTimer::singleShot(0, [&]() {
        HardwareWarningDialog* const dialog = FindVisibleDialog();
        if (dialog == nullptr) {
            return;
        }
        observation.found = true;
        observation.title = dialog->windowTitle();
        observation.message = FindLabelText(*dialog, QStringLiteral("hardwareWarningMessage"));
        observation.labels = AllLabelText(*dialog);
        auto* const skip =
            dialog->findChild<QCheckBox*>(QStringLiteral("hardwareWarningSkipCheck"));
        if (skip != nullptr) {
            skip->setChecked(check_skip);
        }
        auto* const cancel_button =
            dialog->findChild<QPushButton*>(QStringLiteral("hardwareWarningCancelButton"));
        auto* const continue_button =
            dialog->findChild<QPushButton*>(QStringLiteral("hardwareWarningContinueButton"));
        observation.continue_default = continue_button != nullptr && continue_button->isDefault();
        observation.cancel_left_of_continue =
            cancel_button != nullptr && continue_button != nullptr &&
            cancel_button->geometry().right() < continue_button->geometry().left();
        const QString directory = EvidenceDir();
        if (!directory.isEmpty()) {
            QDir{}.mkpath(directory);
            dialog->grab().save(directory + QStringLiteral("/") + evidence);
        }
        auto* const button = dialog->findChild<QPushButton*>(button_object);
        if (button != nullptr) {
            observation.clicked_button = button->objectName();
            QTest::mouseClick(button, Qt::LeftButton);
        }
    });
    HardwareWarningDialog dialog(hardware, result);
    observation.result = dialog.exec();
    observation.skip_checked = dialog.SkipWarning();
    QString summary;
    QTextStream stream{&summary};
    stream << "case=" << evidence << '\n'
           << "dialog_found=" << (observation.found ? "true" : "false") << '\n'
           << "title=" << observation.title << '\n'
           << "message=" << observation.message << '\n'
           << "labels=" << observation.labels << '\n'
           << "skip_checked=" << (observation.skip_checked ? "true" : "false") << '\n'
           << "continue_default=" << (observation.continue_default ? "true" : "false") << '\n'
           << "cancel_left_of_continue="
           << (observation.cancel_left_of_continue ? "true" : "false") << '\n'
           << "clicked_button=" << observation.clicked_button << '\n'
           << "result=" << observation.result << "\n\n";
    AppendEvidence(QStringLiteral("hardware-warning-prompt.txt"), summary);
    return observation;
}

}

void HardwareWarningUiTest::evaluatesProvisionalHardwareThresholds() {
    QCOMPARE(RoundedGiB(16 * GiB - 512 * MiB), 16);
    QCOMPARE(RoundedGiB(8 * GiB), 8);

    const HardwareInfo low_ram{
        .system_memory = 8 * GiB,
        .video_memory = 8 * GiB,
        .video_memory_known = true,
    };
    const Result low_ram_result = Evaluate(low_ram);
    QVERIFY(low_ram_result.Triggered());
    QVERIFY(low_ram_result.low_system_memory);
    QVERIFY(!low_ram_result.low_video_memory);

    const HardwareInfo low_vram{
        .system_memory = 32 * GiB,
        .video_memory = 6 * GiB,
        .video_memory_known = true,
    };
    const Result low_vram_result = Evaluate(low_vram);
    QVERIFY(low_vram_result.Triggered());
    QVERIFY(!low_vram_result.low_system_memory);
    QVERIFY(low_vram_result.low_video_memory);

    const HardwareInfo adequate{
        .system_memory = 16 * GiB - 512 * MiB,
        .video_memory = 8 * GiB,
        .video_memory_known = true,
    };
    QVERIFY(!Evaluate(adequate).Triggered());

    const HardwareInfo integrated{
        .system_memory = 32 * GiB,
        .video_memory = 8 * GiB,
        .video_memory_known = true,
        .integrated_graphics = true,
    };
    const Result integrated_result = Evaluate(integrated);
    QVERIFY(integrated_result.Triggered());
    QVERIFY(integrated_result.integrated_graphics);

    const HardwareInfo software{
        .system_memory = 32 * GiB,
        .software_rendering = true,
    };
    const Result software_result = Evaluate(software);
    QVERIFY(software_result.Triggered());
    QVERIFY(software_result.software_rendering);

    const HardwareInfo unknown{};
    QVERIFY(!Evaluate(unknown).Triggered());
}

void HardwareWarningUiTest::dialogWarnsAndContinues() {
    const DialogObservation observation =
        DriveDialog(false, QStringLiteral("hardwareWarningContinueButton"),
                    QStringLiteral("hardware-warning-continue.png"));
    QCOMPARE(observation.found, true);
    QCOMPARE(observation.title, QStringLiteral("Hardware Below Target"));
    QVERIFY(observation.message.contains(QStringLiteral("requirements")));
    QVERIFY(observation.message.contains(QStringLiteral("updated constantly")));
    QVERIFY(observation.labels.contains(QStringLiteral("Below target")));
    QVERIFY(observation.labels.contains(
        QStringLiteral("may not meet suggested requirements for the performance target")));
    QVERIFY(observation.labels.contains(QStringLiteral("4 GB VRAM")));
    QVERIFY(observation.labels.contains(QStringLiteral("8 GB RAM")));
    QVERIFY(observation.labels.contains(QStringLiteral("Test GPU")));
    QVERIFY(observation.labels.contains(QStringLiteral("BELOW TARGET")));
    QCOMPARE(observation.continue_default, true);
    QCOMPARE(observation.cancel_left_of_continue, true);
    QCOMPARE(observation.skip_checked, false);
    QCOMPARE(observation.clicked_button, QStringLiteral("hardwareWarningContinueButton"));
    QCOMPARE(observation.result, static_cast<int>(QDialog::Accepted));
}

void HardwareWarningUiTest::dialogCancelRejectsLaunch() {
    const DialogObservation observation =
        DriveDialog(false, QStringLiteral("hardwareWarningCancelButton"),
                    QStringLiteral("hardware-warning-cancel.png"));
    QCOMPARE(observation.found, true);
    QCOMPARE(observation.clicked_button, QStringLiteral("hardwareWarningCancelButton"));
    QCOMPARE(observation.result, static_cast<int>(QDialog::Rejected));
}

void HardwareWarningUiTest::dialogCanSkipFutureWarnings() {
    const DialogObservation observation =
        DriveDialog(true, QStringLiteral("hardwareWarningContinueButton"),
                    QStringLiteral("hardware-warning-skip.png"));
    QCOMPARE(observation.found, true);
    QCOMPARE(observation.skip_checked, true);
    QCOMPARE(observation.result, static_cast<int>(QDialog::Accepted));
}

void HardwareWarningUiTest::configSavePersistsSkipHardwareWarning() {
    auto config = std::make_unique<QtConfig>();
    UISettings::values.skip_hardware_warning = true;
    config->SaveAllValues();

    const std::string path = config->GetConfigFilePath();
    QFile file{QString::fromStdString(path)};
    QVERIFY2(file.open(QIODevice::ReadOnly | QIODevice::Text),
             qPrintable(QString::fromStdString(path)));
    const QByteArray contents = file.readAll();
    QVERIFY(contents.contains("skip_hardware_warning"));
    QVERIFY(contents.contains("skip_hardware_warning=true"));
    UISettings::values.skip_hardware_warning = false;
}
