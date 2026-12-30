// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "yuzu/configuration/configure_debug_tab.h"

#include <algorithm>
#include <utility>

#include <QDesktopServices>
#include <QUrl>

#include "common/crash_record.h"
#include "common/fs/path_util.h"
#include "yuzu/crash_report.h"
#include "common/logging.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/crypto/key_manager.h"
#include "input_common/drivers/renhdrum_pad.h"
#include "qt_common/config/uisettings.h"
#include "yuzu/debugger/console.h"

namespace {

QString ListenAddress(const QString& address) {
    const QString text = address.trimmed();
    return text.isEmpty() ? QStringLiteral("127.0.0.1") : text;
}

}

ConfigureDebugMcp::ConfigureDebugMcp(QWidget* parent) : QmlTab(nullptr, parent) {
    setAccessibleName(tr("MCP & Servers"));
    SetConfiguration();

    const QString mcp_group = tr("MCP Server");
    AddSearchItem(tr("Enable MCP Server"), mcp_group,
                  tr("Model Context Protocol server for AI agents and automation"));
    AddSearchItem(tr("MCP Listen Address"), mcp_group);
    AddSearchItem(tr("MCP Port"), mcp_group);
    AddSearchItem(tr("MCP Allow Writes"), mcp_group,
                  tr("Allow input, memory writes, and settings changes via MCP"));
    AddSearchItem(tr("MCP Bearer Token"), mcp_group);

    const QString debug_server_group = tr("NX2 Debug Server");
    AddSearchItem(tr("Start Debug Session Automatically"), debug_server_group,
                  tr("Live NX2 debug server for screenshots, frame captures, and shader rejects"));
    AddSearchItem(tr("Debug Server Listen Address"), debug_server_group);
    AddSearchItem(tr("Debug Server Port"), debug_server_group);

    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureDebugMcp.qml")));
}

ConfigureDebugMcp::~ConfigureDebugMcp() = default;

void ConfigureDebugMcp::SetConfiguration() {
    mcp_enabled_ = Settings::values.enable_mcp_server.GetValue();
    mcp_bind_address_ = QString::fromStdString(Settings::values.mcp_address.GetValue());
    mcp_port_ = Settings::values.mcp_port.GetValue();
    mcp_allow_writes_ = Settings::values.mcp_allow_writes.GetValue();
    mcp_token_ = QString::fromStdString(Settings::values.mcp_token.GetValue());
    mcp_debug_server_ = Settings::values.mcp_debug_server.GetValue();
    mcp_debug_server_bind_address_ =
        QString::fromStdString(Settings::values.mcp_debug_server_bind_address.GetValue());
    mcp_debug_server_port_ = Settings::values.mcp_debug_server_port.GetValue();
}

void ConfigureDebugMcp::ApplyConfiguration() {
#ifdef YUZU_ENABLE_MCP
    Settings::values.enable_mcp_server = mcp_enabled_;
    Settings::values.mcp_address = ListenAddress(mcp_bind_address_).toStdString();
    Settings::values.mcp_port = static_cast<u16>(mcp_port_);
    Settings::values.mcp_allow_writes = mcp_allow_writes_;
    Settings::values.mcp_token = mcp_token_.toStdString();
    Settings::values.mcp_debug_server = mcp_debug_server_;
    Settings::values.mcp_debug_server_bind_address =
        ListenAddress(mcp_debug_server_bind_address_).toStdString();
    Settings::values.mcp_debug_server_port = static_cast<u16>(mcp_debug_server_port_);
#endif
}

void ConfigureDebugMcp::setMcpEnabled(bool enabled) {
    if (mcp_enabled_ == enabled) {
        return;
    }
    mcp_enabled_ = enabled;
    emit mcpEnabledChanged();
}

void ConfigureDebugMcp::setMcpBindAddress(const QString& address) {
    if (mcp_bind_address_ == address) {
        return;
    }
    mcp_bind_address_ = address;
    emit mcpBindAddressChanged();
}

void ConfigureDebugMcp::setMcpPort(int port) {
    port = std::clamp(port, 1, 65535);
    if (mcp_port_ == port) {
        return;
    }
    mcp_port_ = port;
    emit mcpPortChanged();
}

void ConfigureDebugMcp::setMcpAllowWrites(bool writes) {
    if (mcp_allow_writes_ == writes) {
        return;
    }
    mcp_allow_writes_ = writes;
    emit mcpAllowWritesChanged();
}

void ConfigureDebugMcp::setMcpToken(const QString& token) {
    if (mcp_token_ == token) {
        return;
    }
    mcp_token_ = token;
    emit mcpTokenChanged();
}

void ConfigureDebugMcp::setMcpDebugServer(bool enabled) {
    if (mcp_debug_server_ == enabled) {
        return;
    }
    mcp_debug_server_ = enabled;
    emit mcpDebugServerChanged();
}

void ConfigureDebugMcp::setMcpDebugServerBindAddress(const QString& address) {
    if (mcp_debug_server_bind_address_ == address) {
        return;
    }
    mcp_debug_server_bind_address_ = address;
    emit mcpDebugServerBindAddressChanged();
}

void ConfigureDebugMcp::setMcpDebugServerPort(int port) {
    port = std::clamp(port, 1, 65535);
    if (mcp_debug_server_port_ == port) {
        return;
    }
    mcp_debug_server_port_ = port;
    emit mcpDebugServerPortChanged();
}

ConfigureDebugTab::ConfigureDebugTab(const Core::System& system_, QWidget* parent)
    : QmlTab(nullptr, parent), system{system_} {
    setAccessibleName(tr("Debug"));

    const bool runtime_lock = !system.IsPoweredOn();

    log_filter_ = QString::fromStdString(Settings::values.log_filter.GetValue());
    gpu_log_level_ = static_cast<int>(Settings::values.gpu_log_level.GetValue());
    program_args_ = QString::fromStdString(Settings::values.program_args.GetValue());
    serial_battery_ = QString::number(Settings::values.serial_battery.GetValue());
    serial_unit_ = QString::number(Settings::values.serial_unit.GetValue());
    debug_knobs_ = Settings::values.debug_knobs.GetValue();
    gdb_port_ = Settings::values.gdbstub_port.GetValue();
    show_reset_renhdrum_ = InputCommon::IsRenHDrumBuilt();
    reset_renhdrum_enabled_ = Settings::values.hd_rumble_warn_count.GetValue() != 0;

    const QString logging_group = tr("Logging");
    AddSearchItem(tr("Global Log Filter"), logging_group);
    AddSearchItem(tr("GPU Logging Level"), logging_group,
                  tr("Detail level for GPU logs. Off disables logging entirely."));
    AddToggle(logging_rows_, logging_group, tr("Show Log in Console"), QString(),
              UISettings::values.show_console.GetValue(), runtime_lock,
              [](bool value) { UISettings::values.show_console = value; });
    AddToggle(logging_rows_, logging_group, tr("Flush log output on each line"), QString(),
              Settings::values.log_flush_line.GetValue(), true,
              [](bool value) { Settings::values.log_flush_line = value; });
    AddToggle(logging_rows_, logging_group, tr("Enable Extended Logging (session only)"),
              tr("When checked, the max size of the log increases from 100 MB to 1 GB."),
              Settings::values.extended_logging.GetValue(), true,
              [](bool value) { Settings::values.extended_logging = value; });
    AddToggle(logging_rows_, logging_group, tr("Enable FS Access Log"), QString(),
              Settings::values.enable_fs_access_log.GetValue(), runtime_lock,
              [](bool value) { Settings::values.enable_fs_access_log = value; });
    AddToggle(logging_rows_, logging_group, tr("Enable Verbose Reporting Services (session only)"),
              QString(), Settings::values.reporting_services.GetValue(), true,
              [](bool value) { Settings::values.reporting_services = value; });
    AddToggle(logging_rows_, logging_group, tr("Offer to send crash reports"),
              tr("When a game crashes or stops presenting frames, Eglantine shows what it would "
                 "send and asks before sending an anonymous diagnostic report. Nothing is sent "
                 "unless you choose Send. Turning this off deletes pending reports."),
              Settings::values.crash_report_offer.GetValue(), true,
              [](bool value) {
                  const bool was_on = Settings::values.crash_report_offer.GetValue();
                  Settings::values.crash_report_offer = value;
                  if (was_on && !value) {
                      for (const auto& report : CrashReports::ReadPendingReports()) {
                          CrashReports::DeletePendingReport(report.path);
                      }
                      Common::CrashRecord::Clear();
                      Common::CrashRecord::Disable();
                  }
              });
    AddToggle(logging_rows_, logging_group, tr("Censor username in logs"), QString(),
              Settings::values.censor_username.GetValue(), true,
              [](bool value) { Settings::values.censor_username = value; });
    AddToggle(logging_rows_, logging_group, tr("Dump Audio Commands to Console (session only)"),
              tr("Outputs the latest generated audio command list to the console. "
                 "Only affects games using the audio renderer."),
              Settings::values.dump_audio_commands.GetValue(), true,
              [](bool value) { Settings::values.dump_audio_commands = value; });
    AddSearchItem(tr("Open Log Location"), logging_group);

    const QString debugger_group = tr("Debugger & Homebrew");
    gdb_stub_row_ = AddToggle(debugger_rows_, debugger_group, tr("Enable GDB Stub"), QString(),
                              Settings::values.use_gdbstub.GetValue(), true,
                              [](bool value) { Settings::values.use_gdbstub = value; });
    AddSearchItem(tr("GDB Stub Port"), debugger_group);
    AddSearchItem(tr("Homebrew Arguments"), debugger_group,
                  tr("Command-line arguments passed to homebrew at launch"));

    const QString graphics_group = tr("Graphics Debugging");
    AddToggle(graphics_rows_, graphics_group, tr("Enable Graphics Debugging"),
              tr("When checked, the graphics API enters a slower debugging mode."),
              Settings::values.renderer_debug.GetValue(), runtime_lock,
              [](bool value) { Settings::values.renderer_debug = value; });
    AddToggle(graphics_rows_, graphics_group, tr("Enable Nsight Aftermath"),
              tr("When checked, enables Nsight Aftermath crash dumps."),
              Settings::values.enable_nsight_aftermath.GetValue(), runtime_lock,
              [](bool value) { Settings::values.enable_nsight_aftermath = value; });
    AddToggle(graphics_rows_, graphics_group, tr("Enable RenderDoc Hotkey"), QString(),
              Settings::values.enable_renderdoc_hotkey.GetValue(), runtime_lock,
              [](bool value) { Settings::values.enable_renderdoc_hotkey = value; });
    AddToggle(graphics_rows_, graphics_group, tr("Enable Shader Feedback"),
              tr("When checked, Eglantine logs statistics about the compiled pipeline cache."),
              Settings::values.renderer_shader_feedback.GetValue(), runtime_lock,
              [](bool value) { Settings::values.renderer_shader_feedback = value; });
    AddToggle(graphics_rows_, graphics_group, tr("Dump Guest (Maxwell) Shaders"),
              tr("Dumps original Maxwell guest shader bytecode (the input to the recompiler) "
                 "as .ash files under DumpDir/shaders/. Useful for inspection with nvdisasm."),
              Settings::values.dump_guest_shaders.GetValue(), runtime_lock,
              [](bool value) { Settings::values.dump_guest_shaders = value; });
    AddToggle(graphics_rows_, graphics_group, tr("Dump SPIR-V Shaders"),
              tr("Dumps the recompiler's output SPIR-V binaries (.spv) under LogDir/shaders/. "
                 "Inspect via SPIRV-Tools (spirv-dis / spirv-cross / spirv-val) or RenderDoc."),
              Settings::values.gpu_log_shader_dumps.GetValue(), runtime_lock,
              [](bool value) { Settings::values.gpu_log_shader_dumps = value; });
    AddToggle(graphics_rows_, graphics_group, tr("Dump Maxwell Macros"),
              tr("Dumps all GPU macro programs."), Settings::values.dump_macros.GetValue(),
              runtime_lock, [](bool value) { Settings::values.dump_macros = value; });
    AddToggle(graphics_rows_, graphics_group, tr("Disable Macro JIT"),
              tr("Disables the macro Just-In-Time compiler. Enabling this makes games run slower."),
              Settings::values.disable_macro_jit.GetValue(), runtime_lock,
              [](bool value) { Settings::values.disable_macro_jit = value; });
    AddToggle(graphics_rows_, graphics_group, tr("Disable Macro HLE"),
              tr("Disables the macro HLE functions. Enabling this makes games run slower."),
              Settings::values.disable_macro_hle.GetValue(), runtime_lock,
              [](bool value) { Settings::values.disable_macro_hle = value; });
    AddToggle(graphics_rows_, graphics_group, tr("Disable Loop Safety Checks"),
              tr("Executes shaders without loop safety checks."),
              Settings::values.disable_shader_loop_safety_checks.GetValue(), runtime_lock,
              [](bool value) { Settings::values.disable_shader_loop_safety_checks = value; });
    AddToggle(graphics_rows_, graphics_group, tr("Disable Buffer Reorder"),
              tr("Disables reordering of mapped memory uploads to associate uploads with specific "
                 "draws. May reduce performance in some cases."),
              Settings::values.disable_buffer_reorder.GetValue(), runtime_lock,
              [](bool value) { Settings::values.disable_buffer_reorder = value; });

    const QString emulation_group = tr("Emulation & Hardware");
    AddToggle(emulation_rows_, emulation_group, tr("Perform Startup Vulkan Check"),
              tr("Checks for a working Vulkan environment when Eglantine starts up. Disable this "
                 "if it causes issues with external programs."),
              Settings::values.perform_vulkan_check.GetValue(), true,
              [](bool value) { Settings::values.perform_vulkan_check = value; });
    AddToggle(emulation_rows_, emulation_group, tr("Enable Auto-Stub"), QString(),
              Settings::values.use_auto_stub.GetValue(), true,
              [](bool value) { Settings::values.use_auto_stub = value; });
    AddToggle(emulation_rows_, emulation_group, tr("Enable Debug Asserts"), QString(),
              Settings::values.use_debug_asserts.GetValue(), true,
              [](bool value) { Settings::values.use_debug_asserts = value; });
    AddToggle(emulation_rows_, emulation_group, tr("Use dev.keys"), QString(),
              Settings::values.use_dev_keys.GetValue(), true,
              [](bool value) { Settings::values.use_dev_keys = value; });
    AddToggle(emulation_rows_, emulation_group, tr("Kiosk (Quest) Mode"), QString(),
              Settings::values.quest_flag.GetValue(), true,
              [](bool value) { Settings::values.quest_flag = value; });
    AddToggle(emulation_rows_, emulation_group, tr("Enable All Controller Types"), QString(),
              Settings::values.enable_all_controllers.GetValue(), true,
              [](bool value) { Settings::values.enable_all_controllers = value; });
#ifdef YUZU_USE_QT_WEB_ENGINE
    AddToggle(emulation_rows_, emulation_group, tr("Disable Web Applet"), QString(),
              Settings::values.disable_web_applet.GetValue(), true,
              [](bool value) { Settings::values.disable_web_applet = value; });
#else
    AddToggle(emulation_rows_, emulation_group, tr("Disable Web Applet"), QString(), true, true,
              [](bool value) { Settings::values.disable_web_applet = value; }, false);
#endif
    AddSearchItem(tr("Debug Knobs"), emulation_group,
                  tr("Bitmask for quick development toggles"));
    AddSearchItem(tr("Battery Serial"), emulation_group);
    AddSearchItem(tr("Unit Serial"), emulation_group);
    if (show_reset_renhdrum_) {
        AddSearchItem(tr("Reset RenHDrum warning"), emulation_group);
    }

#ifdef YUZU_ENABLE_MCP
    mcp_page_ = std::make_unique<ConfigureDebugMcp>();
#endif

    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureDebugTab.qml")));
}

ConfigureDebugTab::~ConfigureDebugTab() = default;

QWidget* ConfigureDebugTab::McpPage() const {
#ifdef YUZU_ENABLE_MCP
    return mcp_page_.get();
#else
    return nullptr;
#endif
}

DebugToggleRow* ConfigureDebugTab::AddToggle(QVariantList& list, const QString& group,
                                             const QString& label, const QString& tool_tip,
                                             bool checked, bool enabled,
                                             std::function<void(bool)> apply, bool visible) {
    auto* row = new DebugToggleRow(label, tool_tip, checked, enabled, this);
    row->setVisible(visible);
    list.push_back(QVariant::fromValue(static_cast<QObject*>(row)));
    toggle_apply_funcs_.push_back([row, apply = std::move(apply)] { apply(row->checked()); });
    if (visible) {
        AddSearchItem(label, group, tool_tip);
    }
    return row;
}

QObject* ConfigureDebugTab::gdbStubRow() const {
    return static_cast<QObject*>(gdb_stub_row_);
}

void ConfigureDebugTab::SetConfiguration() {}

void ConfigureDebugTab::ApplyConfiguration() {
    for (const auto& func : toggle_apply_funcs_) {
        func();
    }

    Settings::values.gdbstub_port = static_cast<u16>(gdb_port_);
    Settings::values.log_filter = log_filter_.toStdString();
    Settings::values.program_args = program_args_.toStdString();
    Settings::values.serial_battery = serial_battery_.toUInt();
    Settings::values.serial_unit = serial_unit_.toUInt();
    Settings::values.debug_knobs = static_cast<u16>(debug_knobs_);
    Settings::values.gpu_log_level = static_cast<Settings::GpuLogLevel>(gpu_log_level_);

#ifdef YUZU_ENABLE_MCP
    if (mcp_page_) {
        mcp_page_->ApplyConfiguration();
    }
#endif

    Debugger::ToggleConsole();
    Common::Log::Filter filter;
    filter.ParseFilterString(Settings::values.log_filter.GetValue());
    Common::Log::SetGlobalFilter(filter);
    Core::Crypto::KeyManager::Instance().ReloadKeys();
}

bool ConfigureDebugTab::runtimeLock() const {
    return !system.IsPoweredOn();
}

void ConfigureDebugTab::openLogLocation() {
    const auto path =
        QString::fromStdString(Common::FS::GetEdenPathString(Common::FS::EdenPath::LogDir));
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

void ConfigureDebugTab::resetRenHdrumWarning() {
    Settings::values.hd_rumble_warn_count.SetValue(0);
    if (reset_renhdrum_enabled_) {
        reset_renhdrum_enabled_ = false;
        emit resetRenHdrumEnabledChanged();
    }
}

void ConfigureDebugTab::setLogFilter(const QString& filter) {
    if (log_filter_ == filter) {
        return;
    }
    log_filter_ = filter;
    emit logFilterChanged();
}

void ConfigureDebugTab::setGpuLogLevel(int level) {
    level = std::clamp(level, 0, 4);
    if (gpu_log_level_ == level) {
        return;
    }
    gpu_log_level_ = level;
    emit gpuLogLevelChanged();
}

void ConfigureDebugTab::setProgramArgs(const QString& args) {
    if (program_args_ == args) {
        return;
    }
    program_args_ = args;
    emit programArgsChanged();
}

void ConfigureDebugTab::setSerialBattery(const QString& value) {
    if (serial_battery_ == value) {
        return;
    }
    serial_battery_ = value;
    emit serialBatteryChanged();
}

void ConfigureDebugTab::setSerialUnit(const QString& value) {
    if (serial_unit_ == value) {
        return;
    }
    serial_unit_ = value;
    emit serialUnitChanged();
}

void ConfigureDebugTab::setDebugKnobs(int value) {
    value = std::clamp(value, 0, 65535);
    if (debug_knobs_ == value) {
        return;
    }
    debug_knobs_ = value;
    emit debugKnobsChanged();
}

void ConfigureDebugTab::setGdbPort(int port) {
    port = std::clamp(port, 1024, 65535);
    if (gdb_port_ == port) {
        return;
    }
    gdb_port_ = port;
    emit gdbPortChanged();
}
