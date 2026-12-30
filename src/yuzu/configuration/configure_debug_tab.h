// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <memory>
#include <utility>
#include <vector>

#include <QObject>
#include <QString>
#include <QVariantList>

#include "yuzu/configuration/qml_tab.h"

namespace Core {
class System;
}

class DebugToggleRow : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString label READ label CONSTANT)
    Q_PROPERTY(QString toolTip READ toolTip CONSTANT)
    Q_PROPERTY(bool checked READ checked WRITE setChecked NOTIFY checkedChanged)
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    Q_PROPERTY(bool visible READ visible WRITE setVisible NOTIFY visibleChanged)

public:
    explicit DebugToggleRow(QString label, QString tool_tip, bool checked, bool enabled,
                            QObject* parent = nullptr)
        : QObject(parent), label_{std::move(label)}, tool_tip_{std::move(tool_tip)},
          checked_{checked}, enabled_{enabled} {}

    [[nodiscard]] QString label() const {
        return label_;
    }
    [[nodiscard]] QString toolTip() const {
        return tool_tip_;
    }
    [[nodiscard]] bool checked() const {
        return checked_;
    }
    void setChecked(bool checked) {
        if (checked_ == checked) {
            return;
        }
        checked_ = checked;
        emit checkedChanged();
    }
    [[nodiscard]] bool enabled() const {
        return enabled_;
    }
    void setEnabled(bool enabled) {
        if (enabled_ == enabled) {
            return;
        }
        enabled_ = enabled;
        emit enabledChanged();
    }
    [[nodiscard]] bool visible() const {
        return visible_;
    }
    void setVisible(bool visible) {
        if (visible_ == visible) {
            return;
        }
        visible_ = visible;
        emit visibleChanged();
    }

signals:
    void checkedChanged();
    void enabledChanged();
    void visibleChanged();

private:
    QString label_;
    QString tool_tip_;
    bool checked_{};
    bool enabled_{true};
    bool visible_{true};
};

class ConfigureDebugMcp : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(bool mcpEnabled READ mcpEnabled WRITE setMcpEnabled NOTIFY mcpEnabledChanged)
    Q_PROPERTY(QString mcpBindAddress READ mcpBindAddress WRITE setMcpBindAddress
                   NOTIFY mcpBindAddressChanged)
    Q_PROPERTY(int mcpPort READ mcpPort WRITE setMcpPort NOTIFY mcpPortChanged)
    Q_PROPERTY(bool mcpAllowWrites READ mcpAllowWrites WRITE setMcpAllowWrites
                   NOTIFY mcpAllowWritesChanged)
    Q_PROPERTY(QString mcpToken READ mcpToken WRITE setMcpToken NOTIFY mcpTokenChanged)
    Q_PROPERTY(bool mcpDebugServer READ mcpDebugServer WRITE setMcpDebugServer
                   NOTIFY mcpDebugServerChanged)
    Q_PROPERTY(QString mcpDebugServerBindAddress READ mcpDebugServerBindAddress
                   WRITE setMcpDebugServerBindAddress NOTIFY mcpDebugServerBindAddressChanged)
    Q_PROPERTY(int mcpDebugServerPort READ mcpDebugServerPort WRITE setMcpDebugServerPort
                   NOTIFY mcpDebugServerPortChanged)

public:
    explicit ConfigureDebugMcp(QWidget* parent = nullptr);
    ~ConfigureDebugMcp() override;

    void ApplyConfiguration() override;
    void SetConfiguration() override;

    [[nodiscard]] bool mcpEnabled() const {
        return mcp_enabled_;
    }
    void setMcpEnabled(bool enabled);
    [[nodiscard]] QString mcpBindAddress() const {
        return mcp_bind_address_;
    }
    void setMcpBindAddress(const QString& address);
    [[nodiscard]] int mcpPort() const {
        return mcp_port_;
    }
    void setMcpPort(int port);
    [[nodiscard]] bool mcpAllowWrites() const {
        return mcp_allow_writes_;
    }
    void setMcpAllowWrites(bool writes);
    [[nodiscard]] QString mcpToken() const {
        return mcp_token_;
    }
    void setMcpToken(const QString& token);
    [[nodiscard]] bool mcpDebugServer() const {
        return mcp_debug_server_;
    }
    void setMcpDebugServer(bool enabled);
    [[nodiscard]] QString mcpDebugServerBindAddress() const {
        return mcp_debug_server_bind_address_;
    }
    void setMcpDebugServerBindAddress(const QString& address);
    [[nodiscard]] int mcpDebugServerPort() const {
        return mcp_debug_server_port_;
    }
    void setMcpDebugServerPort(int port);

signals:
    void mcpEnabledChanged();
    void mcpBindAddressChanged();
    void mcpPortChanged();
    void mcpAllowWritesChanged();
    void mcpTokenChanged();
    void mcpDebugServerChanged();
    void mcpDebugServerBindAddressChanged();
    void mcpDebugServerPortChanged();

private:
    bool mcp_enabled_{};
    QString mcp_bind_address_;
    int mcp_port_{};
    bool mcp_allow_writes_{};
    QString mcp_token_;
    bool mcp_debug_server_{};
    QString mcp_debug_server_bind_address_;
    int mcp_debug_server_port_{};
};

class ConfigureDebugTab : public ConfigurationShared::QmlTab {
    Q_OBJECT

    Q_PROPERTY(bool runtimeLock READ runtimeLock CONSTANT)
    Q_PROPERTY(QVariantList debuggerRows READ debuggerRows CONSTANT)
    Q_PROPERTY(QVariantList loggingRows READ loggingRows CONSTANT)
    Q_PROPERTY(QVariantList graphicsRows READ graphicsRows CONSTANT)
    Q_PROPERTY(QVariantList emulationRows READ emulationRows CONSTANT)
    Q_PROPERTY(QObject* gdbStubRow READ gdbStubRow CONSTANT)
    Q_PROPERTY(QString logFilter READ logFilter WRITE setLogFilter NOTIFY logFilterChanged)
    Q_PROPERTY(int gpuLogLevel READ gpuLogLevel WRITE setGpuLogLevel NOTIFY gpuLogLevelChanged)
    Q_PROPERTY(QString programArgs READ programArgs WRITE setProgramArgs NOTIFY programArgsChanged)
    Q_PROPERTY(QString serialBattery READ serialBattery WRITE setSerialBattery
                   NOTIFY serialBatteryChanged)
    Q_PROPERTY(QString serialUnit READ serialUnit WRITE setSerialUnit NOTIFY serialUnitChanged)
    Q_PROPERTY(int debugKnobs READ debugKnobs WRITE setDebugKnobs NOTIFY debugKnobsChanged)
    Q_PROPERTY(int gdbPort READ gdbPort WRITE setGdbPort NOTIFY gdbPortChanged)
    Q_PROPERTY(bool showResetRenHdrum READ showResetRenHdrum CONSTANT)
    Q_PROPERTY(bool resetRenHdrumEnabled READ resetRenHdrumEnabled
                   NOTIFY resetRenHdrumEnabledChanged)

public:
    explicit ConfigureDebugTab(const Core::System& system_, QWidget* parent = nullptr);
    ~ConfigureDebugTab() override;

    void ApplyConfiguration() override;
    void SetConfiguration() override;
    [[nodiscard]] QWidget* McpPage() const;

    [[nodiscard]] bool runtimeLock() const;
    [[nodiscard]] QVariantList debuggerRows() const {
        return debugger_rows_;
    }
    [[nodiscard]] QVariantList loggingRows() const {
        return logging_rows_;
    }
    [[nodiscard]] QVariantList graphicsRows() const {
        return graphics_rows_;
    }
    [[nodiscard]] QVariantList emulationRows() const {
        return emulation_rows_;
    }
    [[nodiscard]] QObject* gdbStubRow() const;
    [[nodiscard]] QString logFilter() const {
        return log_filter_;
    }
    void setLogFilter(const QString& filter);
    [[nodiscard]] int gpuLogLevel() const {
        return gpu_log_level_;
    }
    void setGpuLogLevel(int level);
    [[nodiscard]] QString programArgs() const {
        return program_args_;
    }
    void setProgramArgs(const QString& args);
    [[nodiscard]] QString serialBattery() const {
        return serial_battery_;
    }
    void setSerialBattery(const QString& value);
    [[nodiscard]] QString serialUnit() const {
        return serial_unit_;
    }
    void setSerialUnit(const QString& value);
    [[nodiscard]] int debugKnobs() const {
        return debug_knobs_;
    }
    void setDebugKnobs(int value);
    [[nodiscard]] int gdbPort() const {
        return gdb_port_;
    }
    void setGdbPort(int port);
    [[nodiscard]] bool showResetRenHdrum() const {
        return show_reset_renhdrum_;
    }
    [[nodiscard]] bool resetRenHdrumEnabled() const {
        return reset_renhdrum_enabled_;
    }

    Q_INVOKABLE void openLogLocation();
    Q_INVOKABLE void resetRenHdrumWarning();

signals:
    void logFilterChanged();
    void gpuLogLevelChanged();
    void programArgsChanged();
    void serialBatteryChanged();
    void serialUnitChanged();
    void debugKnobsChanged();
    void gdbPortChanged();
    void resetRenHdrumEnabledChanged();

private:
    DebugToggleRow* AddToggle(QVariantList& list, const QString& group, const QString& label,
                              const QString& tool_tip, bool checked, bool enabled,
                              std::function<void(bool)> apply, bool visible = true);

    const Core::System& system;
    QVariantList debugger_rows_;
    QVariantList logging_rows_;
    QVariantList graphics_rows_;
    QVariantList emulation_rows_;
    std::vector<std::function<void()>> toggle_apply_funcs_;
    DebugToggleRow* gdb_stub_row_{};
    QString log_filter_;
    int gpu_log_level_{};
    QString program_args_;
    QString serial_battery_;
    QString serial_unit_;
    int debug_knobs_{};
    int gdb_port_{};
    bool show_reset_renhdrum_{};
    bool reset_renhdrum_enabled_{};
#ifdef YUZU_ENABLE_MCP
    std::unique_ptr<ConfigureDebugMcp> mcp_page_;
#endif
};
