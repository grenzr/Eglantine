// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <numeric>
#include <QCoreApplication>
#include <QKeyEvent>
#include <QQuickItem>
#include <QQuickWidget>
#include <QScreen>
#include <QUrl>
#include <QVariantMap>

#include "common/game_presets.h"
#include "common/settings.h"
#include "qt_common/config/shared_translation.h"
#include "yuzu/recommended_settings_dialog.h"
#include "yuzu/util/controller_navigation.h"

std::vector<RecommendedSettingText> DescribeSettings(const Settings::GamePreset& preset) {
    const auto labels = ConfigurationShared::InitializeTranslations(nullptr);
    const auto enums = ConfigurationShared::ComboboxEnumeration(nullptr);
    enums->emplace(Settings::EnumMetadata<Settings::VSyncMode>::Index(),
                   ConfigurationShared::ComboboxTranslations{
                       {static_cast<u32>(Settings::VSyncMode::Immediate),
                        QCoreApplication::translate("RecommendedSettingsDialog", "Immediate")},
                       {static_cast<u32>(Settings::VSyncMode::Mailbox), QStringLiteral("Mailbox")},
                       {static_cast<u32>(Settings::VSyncMode::Fifo), QStringLiteral("FIFO")},
                       {static_cast<u32>(Settings::VSyncMode::FifoRelaxed),
                        QStringLiteral("FIFO Relaxed")}});

    std::vector<RecommendedSettingText> result;
    result.reserve(preset.settings.size());
    for (const auto& recommendation : preset.settings) {
        const auto* setting = Settings::values.linkage.by_key.at(recommendation.key);
        QString label = QString::fromStdString(recommendation.key);
        if (const auto it = labels->find(setting->Id());
            it != labels->end() && !it->second.first.isEmpty()) {
            label = it->second.first;
        }
        if (label.endsWith(QLatin1Char(':'))) {
            label.chop(1);
        }

        const auto format = [&](const std::string& encoded) {
            if (setting->IsEnum()) {
                if (const auto it = enums->find(setting->EnumIndex()); it != enums->end()) {
                    const auto enum_value = static_cast<u32>(std::stoul(encoded));
                    for (const auto& [id, text] : it->second) {
                        if (id == enum_value) {
                            return text;
                        }
                    }
                }
            } else if (setting->TypeId() == "bool") {
                return encoded == "true"
                           ? QCoreApplication::translate("RecommendedSettingsDialog", "On")
                           : QCoreApplication::translate("RecommendedSettingsDialog", "Off");
            }
            return QString::fromStdString(encoded);
        };

        const std::string current = setting->ToString();
        result.push_back({recommendation.key, label, format(current), format(recommendation.value),
                          current == recommendation.value});
    }
    return result;
}


RecommendedSettingsModel::RecommendedSettingsModel(const Settings::GamePreset& preset_,
                                                   QObject* parent)
    : QObject(parent), preset{preset_} {
    Refresh();
}

RecommendedSettingsModel::~RecommendedSettingsModel() = default;

void RecommendedSettingsModel::Refresh() {
    auto descriptions = DescribeSettings(preset);
    std::ranges::stable_partition(descriptions,
                                  [](const RecommendedSettingText& text) {
                                      return !text.already_set;
                                  });
    row_list.clear();
    row_list.reserve(descriptions.size());
    for (auto& text : descriptions) {
        const bool checked = !text.already_set;
        row_list.push_back({std::move(text), checked});
    }
    emit rowsChanged();
    emit selectionChanged();
}

QVariantList RecommendedSettingsModel::rows() const {
    QVariantList list;
    list.reserve(static_cast<qsizetype>(row_list.size()));
    for (const Row& row : row_list) {
        list.append(QVariantMap{
            {QStringLiteral("key"), QString::fromStdString(row.text.key)},
            {QStringLiteral("label"), row.text.label},
            {QStringLiteral("current"), row.text.current},
            {QStringLiteral("recommended"),
             row.text.already_set
                 ? QCoreApplication::translate("RecommendedSettingsList", "Already set")
                 : row.text.recommended},
            {QStringLiteral("alreadySet"), row.text.already_set},
            {QStringLiteral("checked"), row.checked},
        });
    }
    return list;
}

std::set<std::string> RecommendedSettingsModel::SelectedKeys() const {
    std::set<std::string> keys;
    for (const Row& row : row_list) {
        if (!row.text.already_set && row.checked) {
            keys.insert(row.text.key);
        }
    }
    return keys;
}

bool RecommendedSettingsModel::HasChanges() const {
    return std::ranges::any_of(row_list, [](const Row& row) { return !row.text.already_set; });
}

bool RecommendedSettingsModel::AnySelected() const {
    return std::ranges::any_of(row_list,
                               [](const Row& row) { return !row.text.already_set && row.checked; });
}

bool RecommendedSettingsModel::isActive(int index) const {
    if (index < 0 || index >= static_cast<int>(row_list.size())) {
        return false;
    }
    const Row& row = row_list[static_cast<std::size_t>(index)];
    return !row.text.already_set && row.checked;
}

void RecommendedSettingsModel::setChecked(int index, bool checked) {
    if (index < 0 || index >= static_cast<int>(row_list.size())) {
        return;
    }
    Row& row = row_list[static_cast<std::size_t>(index)];
    if (row.text.already_set || row.checked == checked) {
        return;
    }
    row.checked = checked;
    emit selectionChanged();
}

void RecommendedSettingsModel::setAllChecked(bool checked) {
    bool changed = false;
    for (Row& row : row_list) {
        if (!row.text.already_set && row.checked != checked) {
            row.checked = checked;
            changed = true;
        }
    }
    if (changed) {
        emit rowsChanged();
        emit selectionChanged();
    }
}

RecommendedSettingsList::RecommendedSettingsList(const Settings::GamePreset& preset,
                                                 QWidget* parent)
    : QmlPanel(parent), model{new RecommendedSettingsModel(preset, this)} {
    setObjectName(QStringLiteral("recommendedSettingsList"));
    connect(model, &RecommendedSettingsModel::selectionChanged, this,
            &RecommendedSettingsList::SelectionChanged);
    Expose(QStringLiteral("recommended"), model);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/RecommendedSettingsList.qml")});
    if (QQuickItem* root = View()->rootObject()) {
        connect(root, &QQuickItem::implicitHeightChanged, this,
                &RecommendedSettingsList::UpdateHeight);
    }
    UpdateHeight();
}

RecommendedSettingsList::~RecommendedSettingsList() = default;

void RecommendedSettingsList::UpdateHeight() {
    if (QQuickItem* root = View()->rootObject()) {
        setMinimumHeight(static_cast<int>(root->implicitHeight()));
    }
}

void RecommendedSettingsList::Refresh() {
    model->Refresh();
}

std::set<std::string> RecommendedSettingsList::SelectedKeys() const {
    return model->SelectedKeys();
}

bool RecommendedSettingsList::HasChanges() const {
    return model->HasChanges();
}

void RecommendedSettingsList::SetAllChecked(bool checked) {
    model->setAllChecked(checked);
}

RecommendedSettingsDialog::RecommendedSettingsDialog(const Settings::GamePreset& preset,
                                                     bool can_save_, Core::HID::HIDCore& hid_core,
                                                     QWidget* parent)
    : QmlDialog(parent), model{new RecommendedSettingsModel(preset, this)},
      game_name{QString::fromUtf8(preset.name)}, can_save{can_save_} {
    setObjectName(QStringLiteral("recommendedSettingsDialog"));
    setWindowTitle(tr("Recommended settings for %1").arg(game_name));
    Expose(QStringLiteral("recommended"), model);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/RecommendedSettings.qml")});

    controller_navigation = new ControllerNavigation(hid_core, this);
    connect(controller_navigation, &ControllerNavigation::TriggerKeyboardEvent, this,
            [this](Qt::Key key) {
                if (key == Qt::Key_Down || key == Qt::Key_Right) {
                    key = Qt::Key_Tab;
                } else if (key == Qt::Key_Up || key == Qt::Key_Left) {
                    key = Qt::Key_Backtab;
                } else if (key == Qt::Key_Enter || key == Qt::Key_Return) {
                    QCoreApplication::postEvent(
                        View(), new QKeyEvent(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier));
                    QCoreApplication::postEvent(
                        View(), new QKeyEvent(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier));
                    return;
                }
                QCoreApplication::postEvent(View(),
                                            new QKeyEvent(QEvent::KeyPress, key, Qt::NoModifier));
            });

    QSize size = this->size().expandedTo(QSize(560, 0));
    if (const QScreen* screen = parent ? parent->screen() : this->screen()) {
        const QSize available = screen->availableGeometry().size() * 0.85;
        size = size.boundedTo(available);
    }
    resize(size);
}

RecommendedSettingsDialog::~RecommendedSettingsDialog() = default;

std::set<std::string> RecommendedSettingsDialog::SelectedKeys() const {
    return model->SelectedKeys();
}

bool RecommendedSettingsDialog::SaveForGame() const {
    return can_save && save_for_game;
}

bool RecommendedSettingsDialog::SkipPrompt() const {
    return skip_prompt;
}

void RecommendedSettingsDialog::setSaveForGame(bool value) {
    if (!can_save || save_for_game == value) {
        return;
    }
    save_for_game = value;
    emit optionsChanged();
}

void RecommendedSettingsDialog::setSkipPrompt(bool value) {
    if (skip_prompt == value) {
        return;
    }
    skip_prompt = value;
    emit optionsChanged();
}

void RecommendedSettingsDialog::apply() {
    if (model->AnySelected()) {
        done(Apply);
    }
}

void RecommendedSettingsDialog::keep() {
    done(Keep);
}
