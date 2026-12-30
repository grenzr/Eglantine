// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>
#include <set>
#include <string>
#include <vector>

#include <QString>
#include <QVariantList>

#include "common/common_types.h"
#include "yuzu/configuration/qml_tab.h"

namespace Core {
class System;
}

namespace Settings {
struct GamePreset;
}

namespace ConfigurationShared {
class Builder;
class SettingRow;
}

class ConfigurePerGameTweaks : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(bool hasRecommended READ hasRecommended CONSTANT)
    Q_PROPERTY(QString recommendedIntro READ recommendedIntro CONSTANT)
    Q_PROPERTY(QVariantList recommendations READ recommendations NOTIFY recommendationsChanged)
    Q_PROPERTY(bool running READ running CONSTANT)
    Q_PROPERTY(bool hasChanges READ hasChanges NOTIFY recommendationsChanged)
    Q_PROPERTY(bool anySelected READ anySelected NOTIFY recommendationsChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY recommendationsChanged)
    Q_PROPERTY(bool hasTweaks READ hasTweaks CONSTANT)
    Q_PROPERTY(QVariantList tweakRows READ tweakRows CONSTANT)

public:
    explicit ConfigurePerGameTweaks(u64 title_id, const Core::System& system_,
                                    const ConfigurationShared::Builder& builder,
                                    QWidget* parent = nullptr);
    ~ConfigurePerGameTweaks() override;

    static bool HasContent(u64 title_id);

    void ApplyConfiguration() override;
    void SetConfiguration() override;
    void RefreshRecommendations();

    [[nodiscard]] bool hasRecommended() const {
        return preset != nullptr;
    }
    [[nodiscard]] QString recommendedIntro() const;
    [[nodiscard]] QVariantList recommendations() const;
    [[nodiscard]] bool running() const;
    [[nodiscard]] bool hasChanges() const;
    [[nodiscard]] bool anySelected() const;
    [[nodiscard]] QString statusText() const;
    [[nodiscard]] bool hasTweaks() const {
        return !tweak_rows.empty();
    }
    [[nodiscard]] QVariantList tweakRows() const;

    Q_INVOKABLE void setRecommendationChecked(int index, bool checked);
    Q_INVOKABLE void setAllChecked(bool checked);
    Q_INVOKABLE void applySelected();

signals:
    void ApplyRecommendedRequested(const std::set<std::string>& keys);
    void recommendationsChanged();

private:
    struct Recommendation {
        std::string key;
        QString label;
        QString current;
        QString recommended;
        bool already_set{};
        bool checked{};
    };

    [[nodiscard]] std::set<std::string> SelectedKeys() const;

    const Core::System& system;
    const Settings::GamePreset* preset{};
    std::vector<Recommendation> recommendation_list;
    std::vector<std::function<void(bool)>> apply_funcs;
    std::vector<ConfigurationShared::SettingRow*> tweak_rows;
};
