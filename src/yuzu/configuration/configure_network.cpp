// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "yuzu/configuration/configure_network.h"

#include <QUrl>
#include <QVariantMap>

#include "common/settings.h"
#include "core/core.h"
#include "core/internal_network/network_interface.h"

ConfigureNetwork::ConfigureNetwork(const Core::System& system_, QWidget* parent)
    : QmlTab(nullptr, parent), system{system_} {
    setAccessibleName(tr("Network"));

    for (const auto& iface : Network::GetAvailableNetworkInterfaces()) {
        interface_names_.push_back(QString::fromStdString(iface.name));
        QVariantMap item;
        item.insert(QStringLiteral("text"), interface_names_.back());
        interfaces_.push_back(item);
    }

    interface_enabled_ = !system.IsPoweredOn();
    SetConfiguration();

    const QString group = tr("General");
    AddSearchItem(tr("Network Interface"), group,
                  tr("Network adapter used for local wireless and LDN communication"));
    AddSearchItem(tr("Enable Airplane Mode"), group,
                  tr("Disables network connectivity for emulated software"));

    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureNetwork.qml")));
}

ConfigureNetwork::~ConfigureNetwork() = default;

void ConfigureNetwork::SetConfiguration() {
    const QString configured =
        QString::fromStdString(Settings::values.network_interface.GetValue());
    int index = interface_names_.indexOf(configured);
    if (index < 0 && !interface_names_.isEmpty()) {
        index = 0;
    }
    current_interface_index_ = index;
    airplane_mode_ = Settings::values.airplane_mode.GetValue();
}

void ConfigureNetwork::ApplyConfiguration() {
    const QString selected = current_interface_index_ >= 0 &&
                                     current_interface_index_ < interface_names_.size()
                                 ? interface_names_[current_interface_index_]
                                 : QString{};
    Settings::values.network_interface = selected.toStdString();
    Settings::values.airplane_mode = airplane_mode_;
}

void ConfigureNetwork::setCurrentInterfaceIndex(int index) {
    if (index < 0 || index >= interface_names_.size() || index == current_interface_index_) {
        return;
    }
    current_interface_index_ = index;
    emit currentInterfaceIndexChanged();
}

void ConfigureNetwork::setAirplaneMode(bool enabled) {
    if (airplane_mode_ == enabled) {
        return;
    }
    airplane_mode_ = enabled;
    emit airplaneModeChanged();
}
