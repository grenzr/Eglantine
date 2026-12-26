// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QStringList>
#include <QVariantList>

#include "yuzu/configuration/qml_tab.h"

namespace Core {
class System;
}

class ConfigureNetwork : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(QVariantList interfaces READ interfaces CONSTANT)
    Q_PROPERTY(int currentInterfaceIndex READ currentInterfaceIndex WRITE setCurrentInterfaceIndex
                   NOTIFY currentInterfaceIndexChanged)
    Q_PROPERTY(bool airplaneMode READ airplaneMode WRITE setAirplaneMode NOTIFY airplaneModeChanged)
    Q_PROPERTY(bool interfaceEnabled READ interfaceEnabled CONSTANT)

public:
    explicit ConfigureNetwork(const Core::System& system_, QWidget* parent = nullptr);
    ~ConfigureNetwork() override;

    void ApplyConfiguration() override;
    void SetConfiguration() override;

    [[nodiscard]] QVariantList interfaces() const {
        return interfaces_;
    }
    [[nodiscard]] int currentInterfaceIndex() const {
        return current_interface_index_;
    }
    void setCurrentInterfaceIndex(int index);
    [[nodiscard]] bool airplaneMode() const {
        return airplane_mode_;
    }
    void setAirplaneMode(bool enabled);
    [[nodiscard]] bool interfaceEnabled() const {
        return interface_enabled_;
    }

signals:
    void currentInterfaceIndexChanged();
    void airplaneModeChanged();

private:
    const Core::System& system;
    QStringList interface_names_;
    QVariantList interfaces_;
    int current_interface_index_{-1};
    bool airplane_mode_{};
    bool interface_enabled_{};
};
