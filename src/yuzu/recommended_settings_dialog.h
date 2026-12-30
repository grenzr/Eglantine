// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <set>
#include <string>
#include <vector>

#include <QObject>
#include <QString>
#include <QVariantList>

#include "yuzu/util/qml_dialog.h"
#include "yuzu/util/qml_panel.h"

class ControllerNavigation;

namespace Core::HID {
class HIDCore;
}

namespace Settings {
struct GamePreset;
}

struct RecommendedSettingText {
    std::string key;
    QString label;
    QString current;
    QString recommended;
    bool already_set;
};

std::vector<RecommendedSettingText> DescribeSettings(const Settings::GamePreset& preset);

class RecommendedSettingsModel : public QObject {
    Q_OBJECT

    Q_PROPERTY(QVariantList rows READ rows NOTIFY rowsChanged)
    Q_PROPERTY(bool hasChanges READ HasChanges NOTIFY rowsChanged)
    Q_PROPERTY(bool anySelected READ AnySelected NOTIFY selectionChanged)

public:
    explicit RecommendedSettingsModel(const Settings::GamePreset& preset,
                                      QObject* parent = nullptr);
    ~RecommendedSettingsModel() override;

    void Refresh();

    [[nodiscard]] QVariantList rows() const;
    [[nodiscard]] std::set<std::string> SelectedKeys() const;
    [[nodiscard]] bool HasChanges() const;
    [[nodiscard]] bool AnySelected() const;

    Q_INVOKABLE bool isActive(int index) const;
    Q_INVOKABLE void setChecked(int index, bool checked);
    Q_INVOKABLE void setAllChecked(bool checked);

signals:
    void rowsChanged();
    void selectionChanged();

private:
    struct Row {
        RecommendedSettingText text;
        bool checked;
    };

    const Settings::GamePreset& preset;
    std::vector<Row> row_list;
};

class RecommendedSettingsList : public QmlPanel {
    Q_OBJECT

public:
    explicit RecommendedSettingsList(const Settings::GamePreset& preset,
                                     QWidget* parent = nullptr);
    ~RecommendedSettingsList() override;

    void Refresh();

    std::set<std::string> SelectedKeys() const;
    bool HasChanges() const;
    void SetAllChecked(bool checked);

signals:
    void SelectionChanged();

private:
    void UpdateHeight();

    RecommendedSettingsModel* model;
};

class RecommendedSettingsDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QString gameName READ gameName CONSTANT)
    Q_PROPERTY(bool canSave READ canSave CONSTANT)
    Q_PROPERTY(bool saveForGame READ saveForGameChecked WRITE setSaveForGame NOTIFY optionsChanged)
    Q_PROPERTY(bool skipPrompt READ SkipPrompt WRITE setSkipPrompt NOTIFY optionsChanged)

public:
    enum Choice { Apply = QDialog::Accepted, Keep = QDialog::Accepted + 1 };

    explicit RecommendedSettingsDialog(const Settings::GamePreset& preset, bool can_save,
                                       Core::HID::HIDCore& hid_core, QWidget* parent = nullptr);
    ~RecommendedSettingsDialog() override;

    std::set<std::string> SelectedKeys() const;
    bool SaveForGame() const;
    bool SkipPrompt() const;

    [[nodiscard]] QString gameName() const {
        return game_name;
    }
    [[nodiscard]] bool canSave() const {
        return can_save;
    }
    [[nodiscard]] bool saveForGameChecked() const {
        return save_for_game;
    }
    void setSaveForGame(bool value);
    void setSkipPrompt(bool value);

    Q_INVOKABLE void apply();
    Q_INVOKABLE void keep();

signals:
    void optionsChanged();

private:
    RecommendedSettingsModel* model;
    QString game_name;
    bool can_save;
    bool save_for_game{};
    bool skip_prompt{};
    ControllerNavigation* controller_navigation = nullptr;
};
