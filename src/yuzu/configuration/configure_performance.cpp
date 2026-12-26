// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QQuickWidget>
#include <QStringList>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QUrl>
#include <QVariant>
#include <QVariantMap>
#include <QVBoxLayout>
#include "common/fs/path_util.h"
#include "common/logging.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/hardware_properties.h"
#include "yuzu/configuration/configure_performance.h"
#include "yuzu/configuration/setting_row.h"
#include "yuzu/configuration/shared_widget.h"
#include "yuzu/nx2_switches.h"

namespace Performance {

namespace {

constexpr const char* BlockBegin =
    "# >>> Performance tab (managed by Eglantine; changes inside this block are overwritten) >>>";
constexpr const char* BlockEnd = "# <<< Performance tab <<<";

constexpr u32 VendorNvidia = 0x10DE;
constexpr u32 VendorAmd = 0x1002;
constexpr u32 VendorIntel = 0x8086;

constexpr const char* ExternalMemoryHost = "VK_EXT_external_memory_host";

struct Context {
    bool windows{};
    bool linux_os{};
    bool macos{};
    const VkDeviceInfo::Record* device{};
};

struct Verdict {
    QString unsupported;
    QString note;
};

struct Feature {
    const char* name;
    const char* value;
    const char* title;
    const char* description;
    bool recommended;
    std::function<Verdict(const Context&)> check;
};

std::string Line(const Feature& feature) {
    return std::string{feature.name} + "=" + feature.value;
}

Verdict HostImportVerdict(const Context& context) {
    Verdict verdict;
    if (context.device != nullptr) {
        const auto& caps = context.device->capabilities;
        if (!caps.HasExtension(ExternalMemoryHost)) {
            verdict.unsupported =
                QObject::tr("The driver of %1 does not offer VK_EXT_external_memory_host.")
                    .arg(QString::fromStdString(context.device->name));
            return verdict;
        }
        if (caps.driver_id == VK_DRIVER_ID_MESA_RADV && context.linux_os) {
            verdict.unsupported = QObject::tr(
                "RADV cannot import the memory the emulator keeps the guest's RAM in "
                "(measured: VK_ERROR_INVALID_EXTERNAL_HANDLE), so it would copy as before.");
            return verdict;
        }
    } else {
        verdict.note =
            QObject::tr("Support could not be checked: no graphics device was detected.");
    }
    if (context.windows) {
        verdict.note = QObject::tr("Not verified on Windows yet. If the driver refuses the "
                                   "import, the emulator copies as before.");
    } else if (context.macos) {
        verdict.note = QObject::tr("Not verified on macOS. If the driver refuses the import, the "
                                   "emulator copies as before.");
    }
    return verdict;
}

std::vector<Feature> FeaturesFor(Platform platform) {
    std::vector<Feature> features;
    const auto none = [](const Context&) { return Verdict{}; };
    features.push_back(
        {"EDEN_NX2_SPLIT", "2", QT_TR_NOOP("Run the GPU commands on a second thread"),
         QT_TR_NOOP("The GPU thread parses command lists and a back thread runs the engine "
                    "methods, macros and draws in order. Up to +54% FPS in Switch 2 games. "
                    "Already on by default; listed so it stays on."),
         true, none});
    features.push_back(
        {"EDEN_NX2_FENCE_BATCH", "1", QT_TR_NOOP("Release GPU fences in batches"),
         QT_TR_NOOP("Switch 2 games signal thousands of fences a second; releasing the ones the "
                    "host GPU already passed together smooths frame times."),
         true, none});
    const bool host_import_recommended = platform == Platform::Nvidia;
    features.push_back(
        {"EDEN_NX2_HOST_IMPORT", "1", QT_TR_NOOP("Read uniform banks straight from guest memory"),
         QT_TR_NOOP("Native 64 KiB uniform banks are bound from the guest's own memory with no "
                    "copy and no re-upload (about 2% faster in Ocarina of Time on NVIDIA, no "
                    "visual change). Uses VK_EXT_external_memory_host; the emulator copies "
                    "instead when the driver refuses. On by default with the NVIDIA proprietary "
                    "driver on Linux; add EDEN_NX2_HOST_IMPORT=0 to turn it off there."),
         host_import_recommended, HostImportVerdict});
    features.push_back(
        {"EDEN_NX2_OOT_AA", "0", QT_TR_NOOP("Replace Ocarina of Time's anti-aliasing"),
         QT_TR_NOOP("Without DLSS, Ocarina of Time's own anti-aliasing pass runs after "
                    "tonemapping (14.8 ms a frame at 1440p on an RX 580). This replaces it with "
                    "a bilinear copy of its input: faster, with more aliasing. With DLSS active "
                    "it changes nothing. Meant for GPUs that cannot keep up."),
         false, [](const Context&) {
             Verdict verdict;
             verdict.note = QObject::tr("Lower image quality; leave it off on GPUs that keep up.");
             return verdict;
         }});
    if (platform == Platform::Amd) {
        features.push_back(
            {"EDEN_NX2_FENCE_WAIT", "host", QT_TR_NOOP("Wait for the frame fence on the host"),
             QT_TR_NOOP(
                 "The present waits for its own GPU fence on the host instead of sleeping in "
                 "the guest kernel on an event. A channel suspended on a semaphore cannot "
                 "then wedge the guest while the fence is waited for: without it, Splatoon "
                 "Raiders freezes on AMD a few seconds after load and Mario Kart World"
                 "deadlocked about one boot in three."),
             platform == Platform::Amd, [](const Context& context) {
                 Verdict verdict;
                 verdict.note = QObject::tr(
                     "This was measured on RADV on Linux; other drivers may "
                     "behave differently. Please report if it does not work on your AMD GPU.");
                 return verdict;
             }});
    }
    if (platform == Platform::Nvidia) {
        features.push_back(
            {"EDEN_NX2_BANK_REUPLOAD", "0", QT_TR_NOOP("Skip the once-per-frame bank re-upload"),
             QT_TR_NOOP("Saves about 5% in the Kokiri Forest vista. The re-upload exists to "
                        "prevent one-frame white flashes, so they may come back. Not part of the "
                        "recommended defaults."),
             false, [](const Context&) {
                 Verdict verdict;
                 verdict.note = QObject::tr("May bring back occasional white flashes.");
                 return verdict;
             }});
    }
    return features;
}

QString PlatformName(Platform platform) {
    switch (platform) {
    case Platform::Nvidia:
        return QStringLiteral("NVIDIA");
    case Platform::Amd:
        return QStringLiteral("AMD");
    case Platform::Intel:
        return QStringLiteral("Intel");
    case Platform::MacOs:
        return QStringLiteral("MacOS");
    }
    return {};
}

u32 PlatformVendor(Platform platform) {
    switch (platform) {
    case Platform::Nvidia:
        return VendorNvidia;
    case Platform::Amd:
        return VendorAmd;
    case Platform::Intel:
        return VendorIntel;
    case Platform::MacOs:
        return 0;
    }
    return 0;
}

Context MakeContext(const std::vector<VkDeviceInfo::Record>& records) {
    Context context;
#ifdef _WIN32
    context.windows = true;
#elif defined(__APPLE__)
    context.macos = true;
#else
    context.linux_os = true;
#endif
    const u32 index = Settings::values.vulkan_device.GetValue();
    if (index < records.size()) {
        context.device = &records[index];
    }
    return context;
}

}

const VkDeviceInfo::Record* PrimaryDevice(const std::vector<VkDeviceInfo::Record>& records) {
    return MakeContext(records).device;
}

State::State(QObject* parent) : QObject(parent) {
    std::ifstream file{SwitchFilePath()};
    std::string text;
    bool inside = false;
    while (std::getline(file, text)) {
        while (!text.empty() && (text.back() == '\r' || text.back() == ' ')) {
            text.pop_back();
        }
        if (text == BlockBegin) {
            inside = true;
        } else if (text == BlockEnd) {
            inside = false;
        } else if (inside && !text.empty() && text[0] != '#') {
            enabled.insert(text);
        }
    }
}

std::filesystem::path State::SwitchFilePath() {
    return Nx2Switches::UserFilePath();
}

bool State::IsEnabled(const std::string& line) const {
    return enabled.contains(line);
}

void State::SetEnabled(const std::string& line, bool on) {
    if (on ? enabled.insert(line).second : enabled.erase(line) != 0) {
        emit Changed();
    }
}

std::string State::Fingerprint() const {
    std::string fingerprint;
    for (const auto& line : enabled) {
        fingerprint += line;
        fingerprint += '\n';
    }
    return fingerprint;
}

bool State::CreateSwitchFile() {
    const auto path = SwitchFilePath();
    std::error_code error;
    if (std::filesystem::exists(path, error)) {
        return true;
    }
    std::filesystem::create_directories(path.parent_path(), error);
    return std::ofstream{path, std::ios::app}.good();
}

void State::Apply() const {
    const auto path = SwitchFilePath();
    std::vector<std::string> kept;
    {
        std::ifstream file{path};
        std::string text;
        bool inside = false;
        while (std::getline(file, text)) {
            std::string trimmed = text;
            while (!trimmed.empty() && (trimmed.back() == '\r' || trimmed.back() == ' ')) {
                trimmed.pop_back();
            }
            if (trimmed == BlockBegin) {
                inside = true;
            } else if (trimmed == BlockEnd) {
                inside = false;
            } else if (!inside) {
                kept.push_back(text);
            }
        }
    }
    while (!kept.empty() && kept.back().empty()) {
        kept.pop_back();
    }
    if (kept.empty() && enabled.empty()) {
        return;
    }
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    std::ofstream out{path, std::ios::trunc};
    if (!out) {
        LOG_ERROR(Frontend, "Could not write {}", path.string());
        return;
    }
    for (const auto& text : kept) {
        out << text << '\n';
    }
    if (!enabled.empty()) {
        if (!kept.empty()) {
            out << '\n';
        }
        out << BlockBegin << '\n';
        for (const auto& line : enabled) {
            out << line << '\n';
        }
        out << BlockEnd << '\n';
    }
}

}

namespace {

QString TranslatePerformance(const char* text) {
    return QCoreApplication::translate("ConfigurePerformance", text);
}

QString TranslateRam(const char* text) {
    return QCoreApplication::translate("ConfigureRam", text);
}

}

namespace Performance {

VendorPage::VendorPage(Platform platform_, State& state_,
                       const std::vector<VkDeviceInfo::Record>& records, QObject* parent)
    : QObject(parent), state(state_) {
    const Context context = MakeContext(records);
    const QString device_name =
        context.device != nullptr ? QString::fromStdString(context.device->name) : QString{};
    QString device_warning;
    QString device_warning_detail;
    if (platform_ == Platform::MacOs) {
        if (!context.macos) {
            device_warning = TranslatePerformance("These flags are meant for macOS.");
            device_warning_detail = TranslatePerformance(
                "This is not macOS. These arguments are meant for macOS (MoltenVK) and may have "
                "no effect or slow the game down here.");
        }
    } else if (context.device == nullptr) {
        device_warning = TranslatePerformance("No graphics device was detected.");
        device_warning_detail = TranslatePerformance(
            "No primary graphics device was detected, so it is unknown whether these arguments "
            "fit it. They may have no effect or slow the game down.");
    } else if (context.device->capabilities.vendor_id != PlatformVendor(platform_)) {
        device_warning = TranslatePerformance("Your primary GPU (%1) is not a %2 GPU.")
                             .arg(device_name, PlatformName(platform_));
        device_warning_detail = TranslatePerformance(
            "These arguments were chosen for %1 hardware and may have no effect or a negative "
            "effect on your gameplay.")
                                    .arg(PlatformName(platform_));
    }
    if (!device_warning.isEmpty()) {
        warning_ = QStringLiteral("? ") + device_warning;
        warning_detail_ = device_warning_detail;
    }

    for (const Feature& feature : FeaturesFor(platform_)) {
        const Verdict verdict = feature.check(context);
        const bool unsupported = !verdict.unsupported.isEmpty();
        const bool from_environment = std::getenv(feature.name) != nullptr;
        Row row;
        row.line = Line(feature);
        row.title = TranslatePerformance(feature.title);

        QStringList details{TranslatePerformance(feature.description)};
        if (unsupported) {
            details.append(TranslatePerformance("? Not supported with this configuration: %1")
                               .arg(verdict.unsupported));
        } else if (!verdict.note.isEmpty()) {
            details.append(QStringLiteral("? ") + verdict.note);
        }
        if (from_environment) {
            details.append(TranslatePerformance(
                               "? %1 is already set in the environment, which overrides this "
                               "file.")
                               .arg(QString::fromLatin1(feature.name)));
        }
        row.tooltip =
            QStringLiteral("<p><b>%1</b><br><code>%2</code></p><p>%3</p>")
                .arg(row.title.toHtmlEscaped(), QString::fromStdString(row.line).toHtmlEscaped(),
                     details.join(QStringLiteral("\n"))
                         .toHtmlEscaped()
                         .replace(QStringLiteral("\n"), QStringLiteral("</p><p>")));

        bool warn = false;
        if (unsupported) {
            row.status = TranslatePerformance("? Unsupported");
            warn = true;
        } else if (from_environment) {
            row.status = TranslatePerformance("? Set by environment");
            warn = true;
        } else if (feature.recommended) {
            row.status = TranslatePerformance("Recommended");
        } else {
            row.status = TranslatePerformance("Optional");
        }
        if (!unsupported && !from_environment && !verdict.note.isEmpty()) {
            row.status += QStringLiteral(" ?");
        }
        row.warn = warn;
        row.recommended = feature.recommended;
        row.unsupported = unsupported;
        if (feature.recommended && !unsupported) {
            recommended_lines.push_back(row.line);
        }
        rows.push_back(std::move(row));
    }

    footer_tooltip_ =
        TranslatePerformance(
            "Written to %1, which the emulator reads when it starts. The NVIDIA recommendations "
            "come from measurements on NVIDIA hardware on Linux; the AMD fence wait was measured "
            "on one RADV system. Other platforms have not been measured.")
            .arg(QString::fromStdString(State::SwitchFilePath().string()));

    connect(&state, &State::Changed, this, &VendorPage::Refresh);
    Refresh();
}

VendorPage::~VendorPage() = default;

void VendorPage::Refresh() {
    for (Row& row : rows) {
        row.checked = state.IsEnabled(row.line);
    }
    RebuildFeatureList();
    emit featuresChanged();
}

void VendorPage::RebuildFeatureList() {
    feature_list_.clear();
    feature_list_.reserve(static_cast<qsizetype>(rows.size()));
    for (const Row& row : rows) {
        QVariantMap item;
        item.insert(QStringLiteral("title"), row.title);
        item.insert(QStringLiteral("status"), row.status);
        item.insert(QStringLiteral("tooltip"), row.tooltip);
        item.insert(QStringLiteral("warn"), row.warn);
        item.insert(QStringLiteral("recommended"), row.recommended);
        item.insert(QStringLiteral("unsupported"), row.unsupported);
        item.insert(QStringLiteral("checked"), row.checked);
        item.insert(QStringLiteral("line"), QString::fromStdString(row.line));
        feature_list_.push_back(std::move(item));
    }
}

void VendorPage::setFeatureEnabled(int index, bool enabled) {
    if (index < 0 || index >= static_cast<int>(rows.size())) {
        return;
    }
    state.SetEnabled(rows[static_cast<size_t>(index)].line, enabled);
}

void VendorPage::selectRecommended() {
    for (const std::string& line : recommended_lines) {
        state.SetEnabled(line, true);
    }
    Refresh();
}

void VendorPage::selectNone() {
    for (const Row& row : rows) {
        state.SetEnabled(row.line, false);
    }
    Refresh();
}

}

ConfigureRam::ConfigureRam(const Core::System& system_, const ConfigurationShared::Builder& builder,
                           QWidget* parent)
    : QmlTab(nullptr, parent), system{system_} {
    setAccessibleName(tr("RAM"));
    for (auto* const setting :
         Settings::values.linkage.by_category[Settings::Category::RendererMemory]) {
        auto* const row = builder.BuildRow(setting, apply_funcs, View());
        if (row == nullptr) {
            continue;
        }
        if (!row->Valid()) {
            row->deleteLater();
            continue;
        }
        row->SetSearchGroup(tr("General"));
        general_rows.push_back(row);
    }

    if constexpr (Settings::JitCodeCacheSizeConfigurable) {
        auto& setting = Settings::values.jit_code_cache_size;
        constexpr u32 minimum_preset_mib = 128;
        constexpr u32 custom_preset = 0;
        jit_preset_values_ = {minimum_preset_mib, setting.GetDefault(),
                              Settings::JitCodeCacheMaxMiB, custom_preset};
        const QStringList preset_texts{
            TranslateRam("Minimum (%L1 MiB)").arg(minimum_preset_mib),
            TranslateRam("Default (%L1 MiB)").arg(setting.GetDefault()),
            TranslateRam("RAM Altman (%L1 MiB)").arg(Settings::JitCodeCacheMaxMiB),
            TranslateRam("Custom"),
        };
        for (const QString& text : preset_texts) {
            QVariantMap option;
            option.insert(QStringLiteral("text"), text);
            jit_preset_options_.push_back(std::move(option));
        }
        const u32 value = setting.GetValue();
        int saved_index = -1;
        for (int i = 0; i < static_cast<int>(jit_preset_values_.size()); ++i) {
            if (jit_preset_values_[static_cast<size_t>(i)] == value) {
                saved_index = i;
                break;
            }
        }
        jit_preset_index_ = saved_index >= 0 ? saved_index : 3;
        jit_custom_size_ = static_cast<int>(value);
        UpdateJitPreview();
        apply_funcs.push_back([this](bool powered_on) {
            if (!powered_on) {
                Settings::values.jit_code_cache_size.SetValue(SelectedJitSizeMiB());
            }
        });
    }

    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureRam.qml")));
}

ConfigureRam::~ConfigureRam() = default;

QVariantList ConfigureRam::generalRows() const {
    QVariantList list;
    list.reserve(static_cast<qsizetype>(general_rows.size()));
    for (auto* row : general_rows) {
        list.push_back(QVariant::fromValue(static_cast<QObject*>(row)));
    }
    return list;
}

bool ConfigureRam::canConfigureJit() const {
    return Settings::JitCodeCacheSizeConfigurable;
}

void ConfigureRam::setJitPresetIndex(int index) {
    if constexpr (!Settings::JitCodeCacheSizeConfigurable) {
        return;
    }
    if (index < 0 || index >= static_cast<int>(jit_preset_values_.size()) ||
        jit_preset_index_ == index) {
        return;
    }
    jit_preset_index_ = index;
    UpdateJitPreview();
    emit jitPreviewChanged();
}

void ConfigureRam::setJitCustomSize(int size) {
    if constexpr (!Settings::JitCodeCacheSizeConfigurable) {
        return;
    }
    size = std::clamp(size, static_cast<int>(Settings::JitCodeCacheMinMiB),
                      static_cast<int>(Settings::JitCodeCacheMaxMiB));
    if (jit_custom_size_ == size) {
        return;
    }
    jit_custom_size_ = size;
    UpdateJitPreview();
    emit jitPreviewChanged();
}

int ConfigureRam::jitCustomMinimum() const {
    return static_cast<int>(Settings::JitCodeCacheMinMiB);
}

int ConfigureRam::jitCustomMaximum() const {
    return static_cast<int>(Settings::JitCodeCacheMaxMiB);
}

bool ConfigureRam::jitEditable() const {
    return !system.IsPoweredOn();
}

QString ConfigureRam::jitPresetToolTip() const {
    return TranslateRam("A larger cache can reduce stutter from recompiling CPU code. Changes "
                        "take effect when a game starts.");
}

u32 ConfigureRam::SelectedJitSizeMiB() const {
    if constexpr (!Settings::JitCodeCacheSizeConfigurable) {
        return Settings::values.jit_code_cache_size.GetValue();
    }
    if (jit_preset_index_ >= 0 &&
        jit_preset_index_ < static_cast<int>(jit_preset_values_.size())) {
        const u32 preset = jit_preset_values_[static_cast<size_t>(jit_preset_index_)];
        if (preset != 0) {
            return preset;
        }
    }
    return static_cast<u32>(jit_custom_size_);
}

void ConfigureRam::UpdateJitPreview() {
    if constexpr (!Settings::JitCodeCacheSizeConfigurable) {
        jit_custom_visible_ = false;
        jit_budget_text_.clear();
        jit_budget_tooltip_.clear();
        return;
    }
    jit_custom_visible_ =
        jit_preset_index_ >= 0 && jit_preset_index_ < static_cast<int>(jit_preset_values_.size()) &&
        jit_preset_values_[static_cast<size_t>(jit_preset_index_)] == 0;
    const u32 selected_mib = SelectedJitSizeMiB();
    const u32 effective_mib = Settings::EffectiveJitCodeCacheSizeMiB(selected_mib);
    constexpr u32 cores = Core::Hardware::NUM_CPU_CORES;
    const u32 total_mib = effective_mib * cores;
    const QString total = total_mib < 1024
                              ? TranslateRam("%L1 MiB").arg(total_mib)
                              : TranslateRam("%L1 GiB").arg(total_mib / 1024.0, 0, 'g', 3);
    jit_budget_text_ = TranslateRam("Up to %1 per process").arg(total);
    QString tooltip = TranslateRam(
                          "Estimated RAM for JIT code if all %1 core caches fill. RAM is used as "
                          "code is compiled.")
                          .arg(cores);
    if (effective_mib != selected_mib) {
        tooltip += TranslateRam(" EDEN_JIT_CODE_CACHE_MB sets %L1 MiB per core for this launch.")
                       .arg(effective_mib);
    }
    jit_budget_tooltip_ = tooltip;
}

void ConfigureRam::ApplyConfiguration() {
    const bool is_powered_on = system.IsPoweredOn();
    for (const auto& func : apply_funcs) {
        func(is_powered_on);
    }
}

void ConfigureRam::SetConfiguration() {}

ConfigureGpu::ConfigureGpu(Performance::State& state_,
                           const std::vector<VkDeviceInfo::Record>& records, QWidget* parent)
    : QmlTab(nullptr, parent), state(state_) {
    setAccessibleName(tr("GPU"));
    const Performance::Context context = Performance::MakeContext(records);

    constexpr std::array platforms{Performance::Platform::Nvidia, Performance::Platform::Amd,
                                   Performance::Platform::Intel, Performance::Platform::MacOs};
    Performance::Platform detected = Performance::Platform::Nvidia;
    bool have_detected = false;
    if (context.macos) {
        detected = Performance::Platform::MacOs;
        have_detected = true;
    } else if (context.device != nullptr) {
        for (const Performance::Platform platform : platforms) {
            if (Performance::PlatformVendor(platform) == context.device->capabilities.vendor_id) {
                detected = platform;
                have_detected = true;
            }
        }
    }

    for (const Performance::Platform platform : platforms) {
        QString text = Performance::PlatformName(platform);
        if (have_detected && platform == detected) {
            text = context.device != nullptr
                       ? tr("%1: %2 (primary GPU)")
                             .arg(text, QString::fromStdString(context.device->name))
                       : tr("%1 (this system)").arg(text);
        }
        QVariantMap option;
        option.insert(QStringLiteral("text"), text);
        vendor_options_.push_back(std::move(option));
        page_models.push_back(new Performance::VendorPage(platform, state, records, this));
    }
    current_vendor_index_ = static_cast<int>(
        std::find(platforms.begin(), platforms.end(), detected) - platforms.begin());
    open_switches_tooltip_ =
        TranslatePerformance(
            "Opens %1 in the default editor so flags without a control on this page can be added "
            "by hand. The file is created if it does not exist.")
            .arg(QString::fromStdString(Performance::State::SwitchFilePath().string()));

    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureGpu.qml")));
}

ConfigureGpu::~ConfigureGpu() = default;

void ConfigureGpu::ApplyConfiguration() {}

void ConfigureGpu::SetConfiguration() {}

QVariantList ConfigureGpu::pages() const {
    QVariantList list;
    list.reserve(static_cast<qsizetype>(page_models.size()));
    for (auto* page_model : page_models) {
        list.push_back(QVariant::fromValue(static_cast<QObject*>(page_model)));
    }
    return list;
}

void ConfigureGpu::setCurrentVendorIndex(int index) {
    if (index < 0 || index >= static_cast<int>(page_models.size()) ||
        current_vendor_index_ == index) {
        return;
    }
    current_vendor_index_ = index;
    emit currentVendorIndexChanged();
}

void ConfigureGpu::openSwitchesFile() {
    const auto path = Performance::State::SwitchFilePath();
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (!std::filesystem::exists(path, error)) {
        std::ofstream{path, std::ios::app};
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromStdString(path.string())));
}

ConfigureShaders::ConfigureShaders(const Core::System& system_,
                                   const ConfigurationShared::Builder& builder,
                                   const std::vector<VkDeviceInfo::Record>& records,
                                   QWidget* parent)
    : QmlTab(nullptr, parent), system{system_} {
    setAccessibleName(tr("Shaders"));
    auto& values = Settings::values;
    const auto add_row = [&](Settings::BasicSetting* setting,
                             std::vector<ConfigurationShared::SettingRow*>& rows,
                             const QString& group) {
        auto* row = setting == &values.driver_shader_cache_size
                        ? builder.BuildRow(setting, apply_funcs, View(),
                                           ConfigurationShared::RequestType::SpinBox, true, 1.0f,
                                           nullptr, tr(" GiB"))
                        : builder.BuildRow(setting, apply_funcs, View());
        if (row == nullptr) {
            return static_cast<ConfigurationShared::SettingRow*>(nullptr);
        }
        if (!row->Valid()) {
            row->deleteLater();
            return static_cast<ConfigurationShared::SettingRow*>(nullptr);
        }
        row->SetSearchGroup(group);
        rows.push_back(row);
        return row;
    };

    add_row(&values.use_asynchronous_shaders, compilation_rows, tr("Compilation"));
    auto* const mesh_row =
        add_row(&values.mesh_shader_mode, compilation_rows, tr("Compilation"));
    add_row(&values.graphics_pipeline_library, compilation_rows, tr("Compilation"));
    if (mesh_row != nullptr) {
        SetUpMeshShaderMode(mesh_row, records, apply_funcs);
    }
    add_row(&values.use_disk_shader_cache, cache_rows, tr("Caches"));
    add_row(&values.use_vulkan_driver_pipeline_cache, cache_rows, tr("Caches"));
    add_row(&values.driver_shader_cache_size, cache_rows, tr("Caches"));

    Expose(QStringLiteral("page"), this);
    LoadQml(QUrl(QStringLiteral("qrc:/qml/ConfigureShaders.qml")));
}

ConfigureShaders::~ConfigureShaders() = default;

QVariantList ConfigureShaders::compilationRows() const {
    QVariantList list;
    list.reserve(static_cast<qsizetype>(compilation_rows.size()));
    for (auto* row : compilation_rows) {
        list.push_back(QVariant::fromValue(static_cast<QObject*>(row)));
    }
    return list;
}

QVariantList ConfigureShaders::cacheRows() const {
    QVariantList list;
    list.reserve(static_cast<qsizetype>(cache_rows.size()));
    for (auto* row : cache_rows) {
        list.push_back(QVariant::fromValue(static_cast<QObject*>(row)));
    }
    return list;
}

bool ConfigureShaders::IsShaderSetting(u32 id) {
    const auto& v = Settings::values;
    return id == v.use_asynchronous_shaders.Id() || id == v.mesh_shader_mode.Id() ||
           id == v.graphics_pipeline_library.Id() ||
           id == v.use_disk_shader_cache.Id() || id == v.use_vulkan_driver_pipeline_cache.Id() ||
           id == v.private_driver_shader_cache.Id() || id == v.driver_shader_cache_size.Id();
}

void ConfigureShaders::SetUpMeshShaderMode(ConfigurationShared::Widget* widget,
                                           const std::vector<VkDeviceInfo::Record>& records,
                                           std::vector<std::function<void(bool)>>& apply_funcs) {
    const VkDeviceInfo::Record* const device = Performance::PrimaryDevice(records);
    if (widget == nullptr || widget->combobox == nullptr || device == nullptr) {
        return;
    }
    const auto& caps = device->capabilities;
    const QString name = QString::fromStdString(device->name);
    if (caps.HasExtension(VK_EXT_MESH_SHADER_EXTENSION_NAME)) {
        const bool amd_driver = caps.driver_id == VK_DRIVER_ID_MESA_RADV ||
                                caps.driver_id == VK_DRIVER_ID_AMD_PROPRIETARY ||
                                caps.driver_id == VK_DRIVER_ID_AMD_OPEN_SOURCE;
        if (amd_driver) {
            widget->setToolTip(
                widget->toolTip() + QStringLiteral("\n\n") +
                tr("%1 has an AMD driver: Auto uses the compute fallback.").arg(name));
        }
        return;
    }
    auto& setting = Settings::values.mesh_shader_mode;
    const bool was_global = setting.UsingGlobal();
    const Settings::MeshShaderMode stored = setting.GetValue();
    {
        const QSignalBlocker blocker(widget->combobox);
        widget->combobox->setCurrentIndex(widget->combobox->findData(
            static_cast<u32>(Settings::MeshShaderMode::ComputeFallback)));
    }
    widget->setEnabled(false);
    widget->setToolTip(widget->toolTip() + QStringLiteral("\n\n") +
                       tr("%1 has no VK_EXT_mesh_shader, so its task/mesh draws always use the "
                          "compute fallback.")
                           .arg(name));
    apply_funcs.push_back([was_global, stored](bool) {
        auto& mode = Settings::values.mesh_shader_mode;
        mode.SetGlobal(was_global);
        mode.SetValue(stored);
    });
}

void ConfigureShaders::SetUpMeshShaderMode(ConfigurationShared::SettingRow* row,
                                           const std::vector<VkDeviceInfo::Record>& records,
                                           std::vector<std::function<void(bool)>>& apply_funcs) {
    const VkDeviceInfo::Record* const device = Performance::PrimaryDevice(records);
    if (row == nullptr || device == nullptr) {
        return;
    }
    const auto& caps = device->capabilities;
    const QString name = QString::fromStdString(device->name);
    if (caps.HasExtension(VK_EXT_MESH_SHADER_EXTENSION_NAME)) {
        const bool amd_driver = caps.driver_id == VK_DRIVER_ID_MESA_RADV ||
                                caps.driver_id == VK_DRIVER_ID_AMD_PROPRIETARY ||
                                caps.driver_id == VK_DRIVER_ID_AMD_OPEN_SOURCE;
        if (amd_driver) {
            row->AppendToolTip(QStringLiteral("\n\n") +
                               tr("%1 has an AMD driver: Auto uses the compute fallback.")
                                   .arg(name));
        }
        return;
    }
    auto& setting = Settings::values.mesh_shader_mode;
    const bool was_global = setting.UsingGlobal();
    const Settings::MeshShaderMode stored = setting.GetValue();
    row->SetOptionIndexProgrammatic(row->OptionIndexForValue(
        static_cast<u32>(Settings::MeshShaderMode::ComputeFallback)));
    row->setEnabled(false);
    row->AppendToolTip(QStringLiteral("\n\n") +
                       tr("%1 has no VK_EXT_mesh_shader, so its task/mesh draws always use the "
                          "compute fallback.")
                           .arg(name));
    apply_funcs.push_back([was_global, stored](bool) {
        auto& mode = Settings::values.mesh_shader_mode;
        mode.SetGlobal(was_global);
        mode.SetValue(stored);
    });
}

void ConfigureShaders::ApplyConfiguration() {
    const bool is_powered_on = system.IsPoweredOn();
    for (const auto& func : apply_funcs) {
        func(is_powered_on);
    }
}

void ConfigureShaders::SetConfiguration() {}
