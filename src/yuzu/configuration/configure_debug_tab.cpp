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
    mcp_enabled_ = Settings::values.enable_mcp_server.GetValue();
    mcp_bind_address_ = QString::fromStdString(Settings::values.mcp_address.GetValue());
    mcp_port_ = Settings::values.mcp_port.GetValue();
    mcp_allow_writes_ = Settings::values.mcp_allow_writes.GetValue();
    mcp_token_ = QString::fromStdString(Settings::values.mcp_token.GetValue());
    mcp_debug_server_ = Settings::values.mcp_debug_server.GetValue();
    mcp_debug_server_bind_address_ =
        QString::fromStdString(Settings::values.mcp_debug_server_bind_address.GetValue());
    mcp_debug_server_port_ = Settings::values.mcp_debug_server_port.GetValue();

    gdb_stub_row_ = AddToggle(debugger_rows_, tr("Enable GDB Stub"), QString(),
                              Settings::values.use_gdbstub.GetValue(), true,
                              [](bool value) { Settings::values.use_gdbstub = value; });

    AddToggle(logging_rows_, tr("Show Log in Console"), QString(),
              UISettings::values.show_console.GetValue(), runtime_lock,
              [](bool value) { UISettings::values.show_console = value; });
    AddToggle(logging_rows_, tr("Enable Extended Logging**"),
              tr("When checked, the max size of the log increases from 100 MB to 1 GB"),
              Settings::values.extended_logging.GetValue(), true,
              [](bool value) { Settings::values.extended_logging = value; });

    AddToggle(graphics_rows_, tr("Disable Loop safety checks"),
              tr("When checked, it executes shaders without loop logic changes"),
              Settings::values.disable_shader_loop_safety_checks.GetValue(), runtime_lock,
              [](bool value) { Settings::values.disable_shader_loop_safety_checks = value; });
    AddToggle(graphics_rows_, tr("Dump Maxwell Macros"),
              tr("When checked, it will dump all the macro programs of the GPU"),
              Settings::values.dump_macros.GetValue(), runtime_lock,
              [](bool value) { Settings::values.dump_macros = value; });
    AddToggle(graphics_rows_, tr("Enable Nsight Aftermath"),
              tr("When checked, it enables Nsight Aftermath crash dumps"),
              Settings::values.enable_nsight_aftermath.GetValue(), runtime_lock,
              [](bool value) { Settings::values.enable_nsight_aftermath = value; });
    AddToggle(graphics_rows_, tr("Dump Guest (Maxwell) Shaders"),
              tr("When checked, it will dump original Maxwell guest shader bytecode (the input to "
                 "the recompiler) as .ash files under DumpDir/shaders/. Useful for inspection with "
                 "nvdisasm."),
              Settings::values.dump_guest_shaders.GetValue(), runtime_lock,
              [](bool value) { Settings::values.dump_guest_shaders = value; });
    AddToggle(graphics_rows_, tr("Enable Renderdoc Hotkey"), QString(),
              Settings::values.enable_renderdoc_hotkey.GetValue(), runtime_lock,
              [](bool value) { Settings::values.enable_renderdoc_hotkey = value; });
    AddToggle(graphics_rows_, tr("Disable Macro JIT"),
              tr("When checked, it disables the macro Just In Time compiler. Enabling this makes "
                 "games run slower"),
              Settings::values.disable_macro_jit.GetValue(), runtime_lock,
              [](bool value) { Settings::values.disable_macro_jit = value; });
    AddToggle(graphics_rows_, tr("Disable Macro HLE"),
              tr("When checked, it disables the macro HLE functions. Enabling this makes games "
                 "run slower"),
              Settings::values.disable_macro_hle.GetValue(), runtime_lock,
              [](bool value) { Settings::values.disable_macro_hle = value; });
    AddToggle(graphics_rows_, tr("Enable Graphics Debugging"),
              tr("When checked, the graphics API enters a slower debugging mode"),
              Settings::values.renderer_debug.GetValue(), runtime_lock,
              [](bool value) { Settings::values.renderer_debug = value; });
    AddToggle(graphics_rows_, tr("Enable Shader Feedback"),
              tr("When checked, yuzu will log statistics about the compiled pipeline cache"),
              Settings::values.renderer_shader_feedback.GetValue(), runtime_lock,
              [](bool value) { Settings::values.renderer_shader_feedback = value; });
    AddToggle(graphics_rows_, tr("Disable Buffer Reorder"),
              tr("When checked, disables reordering of mapped memory uploads which allows to "
                 "associate uploads with specific draws. May reduce performance in some cases."),
              Settings::values.disable_buffer_reorder.GetValue(), runtime_lock,
              [](bool value) { Settings::values.disable_buffer_reorder = value; });
    AddToggle(graphics_rows_, tr("Dump SPIR-V Shaders"),
              tr("When checked, it will dump the recompiler's output SPIR-V binaries (.spv) under "
                 "LogDir/shaders/. Inspect via SPIRV-Tools (spirv-dis / spirv-cross / spirv-val) "
                 "or RenderDoc."),
              Settings::values.gpu_log_shader_dumps.GetValue(), runtime_lock,
              [](bool value) { Settings::values.gpu_log_shader_dumps = value; });

    AddToggle(advanced_rows_, tr("Perform Startup Vulkan Check"),
              tr("Enables yuzu to check for a working Vulkan environment when the program starts "
                 "up. Disable this if this is causing issues with external programs seeing yuzu."),
              Settings::values.perform_vulkan_check.GetValue(), true,
              [](bool value) { Settings::values.perform_vulkan_check = value; });
#ifdef YUZU_USE_QT_WEB_ENGINE
    AddToggle(advanced_rows_, tr("Disable Web Applet"), QString(),
              Settings::values.disable_web_applet.GetValue(), true,
              [](bool value) { Settings::values.disable_web_applet = value; });
#else
    AddToggle(advanced_rows_, tr("Disable Web Applet"), QString(), true, true,
              [](bool value) { Settings::values.disable_web_applet = value; }, false);
#endif
    AddToggle(advanced_rows_, tr("Enable All Controller Types"), QString(),
              Settings::values.enable_all_controllers.GetValue(), true,
              [](bool value) { Settings::values.enable_all_controllers = value; });
    AddToggle(advanced_rows_, tr("Enable Auto-Stub"), QString(),
              Settings::values.use_auto_stub.GetValue(), true,
              [](bool value) { Settings::values.use_auto_stub = value; });
    AddToggle(advanced_rows_, tr("Kiosk (Quest) Mode"), QString(),
              Settings::values.quest_flag.GetValue(), true,
              [](bool value) { Settings::values.quest_flag = value; });
    AddToggle(advanced_rows_, tr("Use dev.keys"), QString(),
              Settings::values.use_dev_keys.GetValue(), true,
              [](bool value) { Settings::values.use_dev_keys = value; });
    AddToggle(advanced_rows_, tr("Enable Debug Asserts"), QString(),
              Settings::values.use_debug_asserts.GetValue(), true,
              [](bool value) { Settings::values.use_debug_asserts = value; });

    AddToggle(debugging_rows_, tr("Dump Audio Commands To Console**"),
              tr("Enable this to output the latest generated audio command list to the console. "
                 "Only affects games using the audio renderer."),
              Settings::values.dump_audio_commands.GetValue(), true,
              [](bool value) { Settings::values.dump_audio_commands = value; });
    AddToggle(debugging_rows_, tr("Flush log output on each line"), QString(),
              Settings::values.log_flush_line.GetValue(), true,
              [](bool value) { Settings::values.log_flush_line = value; });
    AddToggle(debugging_rows_, tr("Enable FS Access Log"), QString(),
              Settings::values.enable_fs_access_log.GetValue(), runtime_lock,
              [](bool value) { Settings::values.enable_fs_access_log = value; });
    AddToggle(debugging_rows_, tr("Enable Verbose Reporting Services**"), QString(),
              Settings::values.reporting_services.GetValue(), true,
              [](bool value) { Settings::values.reporting_services = value; });
    AddToggle(debugging_rows_, tr("Offer to send crash reports"),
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
    AddToggle(debugging_rows_, tr("Censor username in logs"), QString(),
              Settings::values.censor_username.GetValue(), true,
              [](bool value) { Settings::values.censor_username = value; });
    AddToggle(debugging_rows_, tr("Enable JIT Compile Diagnostics**"),
              tr("Logs which CPU cores compile the same guest code, each core's JIT code cache "
                 "use and code cache drops, and adds the counts to the frame spike recorder. "
                 "Slows down JIT compilation. Takes effect when a game starts."),
              Settings::values.jit_compile_diagnostics.GetValue(), runtime_lock,
              [](bool value) { Settings::values.jit_compile_diagnostics = value; });

    AddToggle(cpu_rows_, tr("Enable inline page tables"),
              tr("This optimization speeds up memory accesses by the guest program.\n"
                 "Enabling it inlines accesses to PageTable::pointers into emitted code.\n"
                 "Disabling this forces all memory accesses to go through the Memory::Read/Memory::Write functions."),
              Settings::values.cpuopt_page_tables.GetValue(), runtime_lock,
              [](bool value) { Settings::values.cpuopt_page_tables = value; });
    AddToggle(cpu_rows_, tr("Enable block linking"),
              tr("This optimization avoids dispatcher lookups by allowing emitted basic blocks to jump directly to other basic blocks if the destination PC is static."),
              Settings::values.cpuopt_block_linking.GetValue(), runtime_lock,
              [](bool value) { Settings::values.cpuopt_block_linking = value; });
    AddToggle(cpu_rows_, tr("Enable return stack buffer"),
              tr("This optimization avoids dispatcher lookups by keeping track potential return addresses of BL instructions. This approximates what happens with a return stack buffer on a real CPU."),
              Settings::values.cpuopt_return_stack_buffer.GetValue(), runtime_lock,
              [](bool value) { Settings::values.cpuopt_return_stack_buffer = value; });
    AddToggle(cpu_rows_, tr("Enable fast dispatcher"),
              tr("Enable a two-tiered dispatch system. A faster dispatcher written in assembly has a small MRU cache of jump destinations is used first. If that fails, dispatch falls back to the slower C++ dispatcher."),
              Settings::values.cpuopt_fast_dispatcher.GetValue(), runtime_lock,
              [](bool value) { Settings::values.cpuopt_fast_dispatcher = value; });
    AddToggle(cpu_rows_, tr("Enable context elimination"),
              tr("Enables an IR optimization that reduces unnecessary accesses to the CPU context structure."),
              Settings::values.cpuopt_context_elimination.GetValue(), runtime_lock,
              [](bool value) { Settings::values.cpuopt_context_elimination = value; });
    AddToggle(cpu_rows_, tr("Enable constant propagation"),
              tr("Enables IR optimizations that involve constant propagation."),
              Settings::values.cpuopt_const_prop.GetValue(), runtime_lock,
              [](bool value) { Settings::values.cpuopt_const_prop = value; });
    AddToggle(cpu_rows_, tr("Enable miscellaneous optimizations"),
              tr("Enables miscellaneous IR optimizations."),
              Settings::values.cpuopt_misc_ir.GetValue(), runtime_lock,
              [](bool value) { Settings::values.cpuopt_misc_ir = value; });
    AddToggle(cpu_rows_, tr("Enable misalignment check reduction"),
              tr("When enabled, a misalignment is only triggered when an access crosses a page boundary.\nWhen disabled, a misalignment is triggered on all misaligned accesses."),
              Settings::values.cpuopt_reduce_misalign_checks.GetValue(), runtime_lock,
              [](bool value) { Settings::values.cpuopt_reduce_misalign_checks = value; });
    AddToggle(cpu_rows_, tr("Enable Host MMU Emulation (general memory instructions)"),
              tr("This optimization speeds up memory accesses by the guest program.\nEnabling it causes guest memory reads/writes to be done directly into memory and make use of Host's MMU.\nDisabling this forces all memory accesses to use Software MMU Emulation."),
              Settings::values.cpuopt_fastmem.GetValue(), runtime_lock,
              [](bool value) { Settings::values.cpuopt_fastmem = value; });
    AddToggle(cpu_rows_, tr("Enable Host MMU Emulation (exclusive memory instructions)"),
              tr("This optimization speeds up exclusive memory accesses by the guest program.\nEnabling it causes guest exclusive memory reads/writes to be done directly into memory and make use of Host's MMU.\nDisabling this forces all exclusive memory accesses to use Software MMU Emulation."),
              Settings::values.cpuopt_fastmem_exclusives.GetValue(), runtime_lock,
              [](bool value) { Settings::values.cpuopt_fastmem_exclusives = value; });
    AddToggle(cpu_rows_, tr("Enable recompilation of exclusive memory instructions"),
              tr("This optimization speeds up exclusive memory accesses by the guest program.\nEnabling it reduces the overhead of fastmem failure of exclusive memory accesses."),
              Settings::values.cpuopt_recompile_exclusives.GetValue(), runtime_lock,
              [](bool value) { Settings::values.cpuopt_recompile_exclusives = value; });
    AddToggle(cpu_rows_, tr("Enable fallbacks for invalid memory accesses"),
              tr("This optimization speeds up memory accesses by allowing invalid memory accesses to succeed.\nEnabling it reduces the overhead of all memory accesses and has no impact on programs that don't access invalid memory."),
              Settings::values.cpuopt_ignore_memory_aborts.GetValue(), runtime_lock,
              [](bool value) { Settings::values.cpuopt_ignore_memory_aborts = value; });

    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureDebugTab.qml")));
}

ConfigureDebugTab::~ConfigureDebugTab() = default;

DebugToggleRow* ConfigureDebugTab::AddToggle(QVariantList& list, const QString& label,
                                             const QString& tool_tip, bool checked, bool enabled,
                                             std::function<void(bool)> apply, bool visible) {
    auto* row = new DebugToggleRow(label, tool_tip, checked, enabled, this);
    row->setVisible(visible);
    list.push_back(QVariant::fromValue(static_cast<QObject*>(row)));
    toggle_apply_funcs_.push_back(
        [row, apply = std::move(apply)] { apply(row->checked()); });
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

    Debugger::ToggleConsole();
    Common::Log::Filter filter;
    filter.ParseFilterString(Settings::values.log_filter.GetValue());
    Common::Log::SetGlobalFilter(filter);
    Core::Crypto::KeyManager::Instance().ReloadKeys();
}

void ConfigureDebugTab::SetCurrentIndex(int index) {
    setCurrentTab(index);
}

bool ConfigureDebugTab::runtimeLock() const {
    return !system.IsPoweredOn();
}

bool ConfigureDebugTab::mcpAvailable() const {
#ifdef YUZU_ENABLE_MCP
    return true;
#else
    return false;
#endif
}

void ConfigureDebugTab::setCurrentTab(int tab) {
    tab = std::clamp(tab, 0, mcpAvailable() ? 2 : 1);
    if (current_tab_ == tab) {
        return;
    }
    current_tab_ = tab;
    emit currentTabChanged();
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

void ConfigureDebugTab::setMcpEnabled(bool enabled) {
    if (mcp_enabled_ == enabled) {
        return;
    }
    mcp_enabled_ = enabled;
    emit mcpEnabledChanged();
}

void ConfigureDebugTab::setMcpBindAddress(const QString& address) {
    if (mcp_bind_address_ == address) {
        return;
    }
    mcp_bind_address_ = address;
    emit mcpBindAddressChanged();
}

void ConfigureDebugTab::setMcpPort(int port) {
    port = std::clamp(port, 1, 65535);
    if (mcp_port_ == port) {
        return;
    }
    mcp_port_ = port;
    emit mcpPortChanged();
}

void ConfigureDebugTab::setMcpAllowWrites(bool writes) {
    if (mcp_allow_writes_ == writes) {
        return;
    }
    mcp_allow_writes_ = writes;
    emit mcpAllowWritesChanged();
}

void ConfigureDebugTab::setMcpToken(const QString& token) {
    if (mcp_token_ == token) {
        return;
    }
    mcp_token_ = token;
    emit mcpTokenChanged();
}

void ConfigureDebugTab::setMcpDebugServer(bool enabled) {
    if (mcp_debug_server_ == enabled) {
        return;
    }
    mcp_debug_server_ = enabled;
    emit mcpDebugServerChanged();
}

void ConfigureDebugTab::setMcpDebugServerBindAddress(const QString& address) {
    if (mcp_debug_server_bind_address_ == address) {
        return;
    }
    mcp_debug_server_bind_address_ = address;
    emit mcpDebugServerBindAddressChanged();
}

void ConfigureDebugTab::setMcpDebugServerPort(int port) {
    port = std::clamp(port, 1, 65535);
    if (mcp_debug_server_port_ == port) {
        return;
    }
    mcp_debug_server_port_ = port;
    emit mcpDebugServerPortChanged();
}
