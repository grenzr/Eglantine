// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>

#include <QPalette>
#include <QString>
#include <QUrl>
#include <QWidget>

#include "yuzu/configuration/configuration_shared.h"
#include "yuzu/configuration/settings_theme.h"

class QEvent;
class QQuickWidget;

namespace ConfigurationShared {

class QmlTab : public Tab {
    Q_OBJECT

public:
    explicit QmlTab(std::shared_ptr<std::vector<Tab*>> group, QWidget* parent = nullptr);
    ~QmlTab() override;

protected:
    void Expose(const QString& name, QObject* object);
    void LoadQml(const QUrl& source);
    [[nodiscard]] QQuickWidget* View() const {
        return view_.get();
    }
    [[nodiscard]] SettingsTheme& Theme() {
        return theme_;
    }

    void changeEvent(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void RefreshPalette();
    void LoadPendingQml();

    SettingsTheme theme_;
    std::unique_ptr<QQuickWidget> view_;
    QUrl source_;
    bool loaded_{};
};

}
