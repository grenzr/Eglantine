// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "yuzu/configuration/configure_applets.h"

#include <utility>

#include <QQuickWidget>
#include <QUrl>
#include <QVariant>

#include "common/settings.h"
#include "core/core.h"
#include "yuzu/configuration/setting_row.h"
#include "yuzu/configuration/shared_widget.h"

ConfigureApplets::ConfigureApplets(Core::System& system_,
                                   std::shared_ptr<std::vector<ConfigurationShared::Tab*>> group,
                                   const ConfigurationShared::Builder& builder, QWidget* parent)
    : QmlTab(std::move(group), parent), system{system_} {
    setAccessibleName(tr("Applets"));
    Setup(builder);
    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureApplets.qml")));
}

ConfigureApplets::~ConfigureApplets() = default;

void ConfigureApplets::Setup(const ConfigurationShared::Builder& builder) {
    for (auto setting : Settings::values.linkage.by_category[Settings::Category::LibraryApplet]) {
        auto* row = builder.BuildRow(setting, apply_funcs, View());
        if (row == nullptr) {
            continue;
        }
        if (!row->Valid()) {
            row->deleteLater();
            continue;
        }
        row->SetSearchGroup(tr("Applet mode preference"));
        if (setting->Id() == Settings::values.data_erase_applet_mode.Id() ||
            setting->Id() == Settings::values.net_connect_applet_mode.Id() ||
            setting->Id() == Settings::values.shop_applet_mode.Id() ||
            setting->Id() == Settings::values.login_share_applet_mode.Id() ||
            setting->Id() == Settings::values.wifi_web_auth_applet_mode.Id() ||
            setting->Id() == Settings::values.my_page_applet_mode.Id()) {
            row->setVisible(false);
        }
        row_list.push_back(row);
    }
}

void ConfigureApplets::SetConfiguration() {}

void ConfigureApplets::ApplyConfiguration() {
    const bool powered_on = system.IsPoweredOn();
    for (const auto& func : apply_funcs) {
        func(powered_on);
    }
}

QVariantList ConfigureApplets::rows() const {
    QVariantList list;
    list.reserve(static_cast<qsizetype>(row_list.size()));
    for (auto* row : row_list) {
        list.push_back(QVariant::fromValue(static_cast<QObject*>(row)));
    }
    return list;
}
