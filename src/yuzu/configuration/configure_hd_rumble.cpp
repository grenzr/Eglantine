// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <cstdlib>
#include <limits>
#include <string>

#include <QTimer>
#include <QUrl>
#include <QVariantMap>

#include "common/settings.h"
#include "hid_core/frontend/emulated_controller.h"
#include "hid_core/hid_core.h"
#include "hid_core/hid_types.h"
#include "input_common/drivers/renhdrum_pad.h"
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
#include "input_common/drivers/switch2_native.h"
#include "sw2_input_bridge.h"
#endif
#include "yuzu/configuration/configure_hd_rumble.h"
#include "yuzu/util/qml_message_box.h"

namespace {

#include "yuzu/configuration/hd_rumble_options.inc"

const std::vector<InputCommon::RenHDrumOption>& Options() {
    static const std::vector<InputCommon::RenHDrumOption> options =
        InputCommon::GetRenHDrumOptions();
    return options;
}

QString DeviceTitle(unsigned device) {
    switch (device) {
    case 1u:
        return QObject::tr("Switch Controller (first generation Switch only)");
    case 2u:
        return QObject::tr("DualSense Controller (Edge supported)");
    default:
        return QObject::tr("Xbox Controller (Xbox One or newer)");
    }
}

}

RenHDrumHardwareDialog::RenHDrumHardwareDialog(QWidget* parent) : QmlDialog(parent) {
    setObjectName(QStringLiteral("RenHDrumHardwareDialog"));
    setWindowTitle(tr("Supported Hardware"));
    Expose(QStringLiteral("hardware"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/RenHDrumHardware.qml")});
}

RenHDrumHardwareDialog::~RenHDrumHardwareDialog() = default;

QVariantList RenHDrumHardwareDialog::devices() const {
    QVariantList list;
    for (const auto& device : InputCommon::RenHDrumDeviceList()) {
        list.append(QVariantMap{
            {QStringLiteral("id"), QStringLiteral("%1:%2")
                                       .arg(device.vendor_id, 4, 16, QLatin1Char('0'))
                                       .arg(device.product_id, 4, 16, QLatin1Char('0'))},
            {QStringLiteral("name"), QString::fromUtf8(device.official_name)},
            {QStringLiteral("features"), QString::fromUtf8(device.features)},
        });
    }
    list.append(QVariantMap{
        {QStringLiteral("id"), tr("any")},
        {QStringLiteral("name"), tr("Xbox-style controllers (XInput)")},
        {QStringLiteral("features"), tr("Motor drive (Direct or the RenHDrum translation)")},
    });
    return list;
}

RenHDrumWarningDialog::RenHDrumWarningDialog(QWidget* parent, int countdown_)
    : QmlDialog(parent), remaining{countdown_} {
    setObjectName(QStringLiteral("RenHDrumWarningDialog"));
    setWindowTitle(tr("No HD Rumble compatible controller detected"));
    setWindowFlag(Qt::WindowCloseButtonHint, false);
    if (remaining > 0) {
        auto* timer = new QTimer(this);
        connect(timer, &QTimer::timeout, this, [this, timer] {
            if (--remaining <= 0) {
                remaining = 0;
                timer->stop();
            }
            emit countdownChanged();
        });
        timer->start(1000);
    }
    Expose(QStringLiteral("warning"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/RenHDrumWarning.qml")});
}

RenHDrumWarningDialog::~RenHDrumWarningDialog() = default;

void RenHDrumWarningDialog::showSupportedHardware() {
    RenHDrumHardwareDialog dialog(this);
    dialog.exec();
}

void RenHDrumWarningDialog::confirm() {
    if (remaining > 0) {
        return;
    }
    accept();
}

void ShowRenHDrumNoControllerWarningOnce(QWidget* parent) {
    static bool shown_this_launch = false;
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    if (InputCommon::IsSwitch2NativeConnected()) {
        return;
    }
#endif
    if (shown_this_launch || InputCommon::GetRenHDrumConnectedKind() >= 0) {
        return;
    }
    shown_this_launch = true;

    const int seen = std::clamp(Settings::values.hd_rumble_warn_count.GetValue(), 0, 2);
    const int countdown = seen == 0 ? 10 : seen == 1 ? 5 : 0;

    RenHDrumWarningDialog warning(parent, countdown);
    if (warning.exec() == QDialog::Accepted) {
        Settings::values.hd_rumble_warn_count.SetValue(
            std::clamp(Settings::values.hd_rumble_warn_count.GetValue() + 1, 0, 2));
    }
}

ConfigureHdRumble::ConfigureHdRumble(Core::HID::HIDCore& hid_core_, QWidget* parent)
    : QmlDialog(parent), hid_core{hid_core_} {
    setObjectName(QStringLiteral("ConfigureHdRumble"));
    setWindowTitle(tr("HD Rumble (RenHDrum)"));
    setMinimumSize(560, 480);

    const int connected = InputCommon::GetRenHDrumConnectedKind();
    active_device = (connected >= 0 && connected <= 2) ? (1u << connected) : 0u;
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    sw2_connected_ = InputCommon::IsSwitch2NativeConnected();
    if (sw2_connected_) {
        sw2_status_summary_ =
            QString::fromStdString(InputCommon::GetSwitch2NativeStatusSummary());
    }
    sw2_tests_ = {
        QVariantMap{{QStringLiteral("label"), tr("5-Part Check")},
                    {QStringLiteral("kind"),
                     static_cast<int>(InputCommon::Sw2RumbleTestKind::Checkup5Part)}},
        QVariantMap{{QStringLiteral("label"), tr("Test Left")},
                    {QStringLiteral("kind"),
                     static_cast<int>(InputCommon::Sw2RumbleTestKind::LeftSweep)}},
        QVariantMap{{QStringLiteral("label"), tr("Test Right")},
                    {QStringLiteral("kind"),
                     static_cast<int>(InputCommon::Sw2RumbleTestKind::RightSweep)}},
        QVariantMap{{QStringLiteral("label"), tr("Test Pro 2")},
                    {QStringLiteral("kind"),
                     static_cast<int>(InputCommon::Sw2RumbleTestKind::Pro2Sweep)}},
        QVariantMap{{QStringLiteral("label"), tr("Test Both (Sync)")},
                    {QStringLiteral("kind"),
                     static_cast<int>(InputCommon::Sw2RumbleTestKind::BothSyncSweep)}},
        QVariantMap{{QStringLiteral("label"), tr("Test 1-Up")},
                    {QStringLiteral("kind"),
                     static_cast<int>(InputCommon::Sw2RumbleTestKind::Chime1Up)}},
        QVariantMap{{QStringLiteral("label"), tr("Test Coin")},
                    {QStringLiteral("kind"),
                     static_cast<int>(InputCommon::Sw2RumbleTestKind::ChimeCoin)}},
    };
#endif
    sw2_finder_timer_ = new QTimer(this);
    connect(sw2_finder_timer_, &QTimer::timeout, this, &ConfigureHdRumble::RefreshSw2Finders);
    sw2_finder_timer_->start(500);
    RefreshSw2Finders();

    BuildCards();
    LoadConfiguration();

    if (active_device == 0u) {
        ShowRenHDrumNoControllerWarningOnce(this);
    }

    Expose(QStringLiteral("hdRumble"), this);
    LoadQml(QUrl{QStringLiteral("qrc:/qml/ConfigureHdRumble.qml")});
    resize(640, 640);
}

ConfigureHdRumble::~ConfigureHdRumble() {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    InputCommon::StopSwitch2Finder();
#endif
}

bool ConfigureHdRumble::libraryLoaded() const {
    return InputCommon::IsRenHDrumLoaded();
}

QString ConfigureHdRumble::libraryNames() const {
#ifdef _WIN32
    return tr("<b>renhdrum.dll</b> (Linux: librenhdrum.so, macOS: librenhdrum.dylib)");
#elif defined(__APPLE__)
    return tr("<b>librenhdrum.dylib</b> (inside the app bundle; Windows: renhdrum.dll, "
              "Linux: librenhdrum.so)");
#else
    return tr("<b>librenhdrum.so</b> (Windows: renhdrum.dll, macOS: librenhdrum.dylib)");
#endif
}

bool ConfigureHdRumble::sw2Available() const {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    return true;
#else
    return false;
#endif
}

QVariantMap ConfigureHdRumble::sw2Settings() const {
    return {
        {QStringLiteral("weakBoost"),
         std::clamp(Settings::values.switch2_rumble_weak_boost.GetValue(), 0, 100)},
        {QStringLiteral("jc2Strength"),
         std::clamp(Settings::values.switch2_jc2_rumble_strength.GetValue(), 0, 150)},
        {QStringLiteral("pro2Strength"),
         std::clamp(Settings::values.switch2_pro2_rumble_strength.GetValue(), 0, 150)},
    };
}

void ConfigureHdRumble::setSw2Setting(const QString& key, int value) {
    if (key == QStringLiteral("weakBoost")) {
        Settings::values.switch2_rumble_weak_boost.SetValue(std::clamp(value, 0, 100));
    } else if (key == QStringLiteral("jc2Strength")) {
        Settings::values.switch2_jc2_rumble_strength.SetValue(std::clamp(value, 0, 150));
    } else if (key == QStringLiteral("pro2Strength")) {
        Settings::values.switch2_pro2_rumble_strength.SetValue(std::clamp(value, 0, 150));
    } else {
        return;
    }
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    InputCommon::ApplySwitch2LiveSettings();
#endif
    emit sw2SettingsChanged();
}

void ConfigureHdRumble::runSw2RumbleTest(int kind) {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    if (kind < static_cast<int>(InputCommon::Sw2RumbleTestKind::LeftSweep) ||
        kind > static_cast<int>(InputCommon::Sw2RumbleTestKind::Checkup5Part)) {
        return;
    }
    InputCommon::RunSwitch2RumbleTest(static_cast<InputCommon::Sw2RumbleTestKind>(kind));
#else
    (void)kind;
#endif
}

void ConfigureHdRumble::RefreshSw2Finders() {
    QVariantList list;
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    const auto infos = InputCommon::GetSwitch2DeviceInfos();
    struct FinderEntry {
        QString label;
        bool online{};
        std::uint32_t slot{};
    };
    std::array<FinderEntry, 3> entries{{
        {tr("Pro Controller 2"), false, 0},
        {tr("Joy-Con 2 (L)"), false, 0},
        {tr("Joy-Con 2 (R)"), false, 0},
    }};
    for (const auto& info : infos) {
        if ((info.kind == SW2_KIND_PRO_CONTROLLER2 || info.kind == SW2_KIND_THIRD_PARTY_SW2) &&
            !entries[0].online) {
            entries[0].online = true;
            entries[0].slot = info.slot;
        } else if (info.kind == SW2_KIND_JOYCON2_LEFT && !entries[1].online) {
            entries[1].online = true;
            entries[1].slot = info.slot;
        } else if (info.kind == SW2_KIND_JOYCON2_RIGHT && !entries[2].online) {
            entries[2].online = true;
            entries[2].slot = info.slot;
        }
    }
    const bool finder_active = InputCommon::IsSwitch2FinderActive();
    const std::uint32_t finder_slot = InputCommon::GetSwitch2FinderTargetSlot();
    for (const auto& entry : entries) {
        list.append(QVariantMap{
            {QStringLiteral("label"), entry.label},
            {QStringLiteral("online"), entry.online},
            {QStringLiteral("slot"), static_cast<int>(entry.slot)},
            {QStringLiteral("active"), finder_active && finder_slot == entry.slot},
        });
    }
#endif
    if (list == sw2_finders_) {
        return;
    }
    sw2_finders_ = std::move(list);
    emit sw2FindersChanged();
}

void ConfigureHdRumble::sw2FinderTap(int slot) {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    InputCommon::StartSwitch2FinderTap(static_cast<std::uint32_t>(slot));
#endif
    RefreshSw2Finders();
}

void ConfigureHdRumble::sw2FinderHold(int slot) {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    InputCommon::StartSwitch2FinderHold(static_cast<std::uint32_t>(slot));
#endif
    RefreshSw2Finders();
}

void ConfigureHdRumble::sw2FinderRing(int slot) {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    if (InputCommon::IsSwitch2FinderActive() &&
        InputCommon::GetSwitch2FinderTargetSlot() == static_cast<std::uint32_t>(slot)) {
        InputCommon::StopSwitch2Finder();
    } else {
        InputCommon::StartSwitch2FinderRing(static_cast<std::uint32_t>(slot), 5000u);
    }
#else
    (void)slot;
#endif
    RefreshSw2Finders();
}

void ConfigureHdRumble::sw2FinderStop() {
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    InputCommon::StopSwitch2Finder();
#endif
    RefreshSw2Finders();
}

int ConfigureHdRumble::AddRow(const OptionRow& row) {
    option_rows.push_back(row);
    return static_cast<int>(option_rows.size()) - 1;
}

QVariantList ConfigureHdRumble::AddRows(unsigned device, int tier) {
    QVariantList indices;
    const auto& options = Options();
    for (int i = 0; i < static_cast<int>(options.size()); ++i) {
        const auto& opt = options[static_cast<std::size_t>(i)];
        if (opt.key == "enable_hd_rumble" || opt.tier != tier || (opt.devices & device) == 0) {
            continue;
        }
        OptionRow row;
        row.key = opt.key;
        row.label = QString::fromStdString(opt.label);
        row.help = QString::fromStdString(opt.help);
        if (opt.link == 1) {
            row.help += row.help.isEmpty() ? QStringLiteral("(wired only)")
                                           : QStringLiteral(" (wired only)");
        } else if (opt.link == 2) {
            row.help += row.help.isEmpty() ? QStringLiteral("(Bluetooth only)")
                                           : QStringLiteral(" (Bluetooth only)");
        }
        for (const std::string& choice : opt.choices) {
            row.choices.append(QString::fromStdString(choice));
        }
        row.kind = opt.kind;
        row.min = opt.min;
        row.max = opt.max;
        row.step = std::max(1, opt.step);
        row.def = opt.def;
        row.table_index = i;
        indices.append(AddRow(row));
    }
    return indices;
}

void ConfigureHdRumble::BuildCards() {
    xbox_triggers_state = InputCommon::GetRenHDrumXboxTriggers();
    raw_input_offered = InputCommon::GetRenHDrumXboxNeedsRawInput() &&
                        !Settings::values.enable_raw_input.GetValue();

    const auto make_card = [this](unsigned device, bool connected) {
        QVariantList basic = AddRows(device, 0);
        if (device == 2u) {
            OptionRow extra;
            extra.key = "speaker_volume";
            extra.label = QStringLiteral("Speaker volume");
            extra.help = QStringLiteral(
                "How loud the DualSense speaker taps while HD Haptics is on. 0 = off.");
            extra.kind = 1;
            extra.min = 0;
            extra.max = 100;
            extra.step = 5;
            extra.def = 60;
            basic.append(AddRow(extra));
        }
        QString status;
        if (connected) {
            const QString transport = InputCommon::GetRenHDrumConnectedTransport() == 1
                                          ? tr("Bluetooth")
                                          : tr("wired");
            status = tr("connected (%1)").arg(transport);
        }
        return QVariantMap{
            {QStringLiteral("device"), device},
            {QStringLiteral("title"), DeviceTitle(device)},
            {QStringLiteral("connected"), connected},
            {QStringLiteral("status"), status},
            {QStringLiteral("rows"), basic},
            {QStringLiteral("advancedRows"), AddRows(device, 1)},
        };
    };

    if (active_device != 0u) {
        card_list.append(make_card(active_device, true));
    }
    for (unsigned bit : {1u, 2u, 4u}) {
        if (bit != active_device) {
            card_list.append(make_card(bit, false));
        }
    }
}

int ConfigureHdRumble::Normalize(const OptionRow& row, int value) const {
    if (row.kind == 0) {
        return value != 0 ? 1 : 0;
    }
    if (row.kind == 2) {
        return std::clamp(value, 0, std::max(0, static_cast<int>(row.choices.size()) - 1));
    }
    return std::clamp(value, row.min, row.max);
}

int ConfigureHdRumble::RowValue(const std::string& key) const {
    if (key == "enable_hd_rumble") {
        return Settings::values.hd_rumble_enabled.GetValue() ? 1 : 0;
    }
    if (const auto it = values.find(key); it != values.end()) {
        return it->second;
    }
    return HdRumbleOptionValue(key);
}

bool ConfigureHdRumble::RowEnabled(const OptionRow& row) const {
    bool parent_on = true;
    if (row.table_index >= 0) {
        const auto& options = Options();
        const int parent_index = options[static_cast<std::size_t>(row.table_index)].requires_row;
        if (parent_index >= 0 && parent_index < static_cast<int>(options.size())) {
            parent_on = RowValue(options[static_cast<std::size_t>(parent_index)].key) != 0;
        }
    }
    const bool triggers_ok = row.key != "xbox_trigger_mix" || xbox_triggers_state != 0;
    return parent_on && triggers_ok;
}

QVariantList ConfigureHdRumble::rows() const {
    QVariantList list;
    for (const auto& row : option_rows) {
        list.append(QVariantMap{
            {QStringLiteral("key"), QString::fromStdString(row.key)},
            {QStringLiteral("label"), row.label},
            {QStringLiteral("help"), row.help},
            {QStringLiteral("choices"), row.choices},
            {QStringLiteral("kind"), row.kind},
            {QStringLiteral("min"), row.min},
            {QStringLiteral("max"), row.max},
            {QStringLiteral("step"), row.step},
            {QStringLiteral("value"), RowValue(row.key)},
            {QStringLiteral("enabled"), RowEnabled(row)},
        });
    }
    return list;
}

void ConfigureHdRumble::setValue(const QString& key, int value) {
    const std::string name = key.toStdString();
    const auto row = std::find_if(option_rows.begin(), option_rows.end(),
                                  [&name](const OptionRow& entry) { return entry.key == name; });
    if (row == option_rows.end()) {
        return;
    }
    value = Normalize(*row, value);
    if (values[name] == value) {
        return;
    }
    values[name] = value;
    emit valuesChanged();
}

void ConfigureHdRumble::LoadConfiguration() {
    values.clear();
    for (const auto& row : option_rows) {
        values[row.key] = Normalize(row, HdRumbleOptionValue(row.key));
    }
}

void ConfigureHdRumble::restoreDefaults() {
    for (const auto& row : option_rows) {
        values[row.key] = Normalize(row, row.def);
    }
    Settings::values.switch2_rumble_weak_boost.SetValue(0);
    Settings::values.switch2_jc2_rumble_strength.SetValue(100);
    Settings::values.switch2_pro2_rumble_strength.SetValue(100);
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    InputCommon::ApplySwitch2LiveSettings();
#endif
    emit valuesChanged();
    emit sw2SettingsChanged();
}

void ConfigureHdRumble::showSupportedHardware() {
    RenHDrumHardwareDialog dialog(this);
    dialog.exec();
}

void ConfigureHdRumble::enableRawInput() {
    Settings::values.enable_raw_input.SetValue(true);
    raw_input_offered = false;
    emit rawInputOfferedChanged();
    QmlMessageBox::information(
        this, tr("HD Rumble"),
        tr("Turned on. Restart the emulator to feel the triggers.\n\nWhile this is "
           "on, games can't open their web pages (some manuals and logins). You can "
           "turn it off in Controls > Advanced."));
}

void ConfigureHdRumble::testRumble() {
    struct Step {
        Core::HID::VibrationValue value;
        int at_ms;
        int hold_ms;
    };
    const auto tone = [](float frequency, float amplitude) {
        return Core::HID::VibrationValue{
            .low_amplitude = amplitude,
            .low_frequency = frequency,
            .high_amplitude = amplitude,
            .high_frequency = frequency,
        };
    };
    const std::array<Step, 12> steps{{
        {tone(600.0f, 0.30f), 0, 60},
        {tone(600.0f, 1.00f), 120, 60},
        {tone(45.0f, 1.00f), 240, 400},
        {tone(550.0f, 1.00f), 700, 400},
        {tone(120.0f, 0.85f), 1180, 45},
        {tone(180.0f, 0.85f), 1225, 45},
        {tone(270.0f, 0.85f), 1270, 45},
        {tone(400.0f, 0.85f), 1315, 45},
        {tone(550.0f, 0.85f), 1360, 45},
        {tone(700.0f, 0.85f), 1405, 45},
        {tone(50.0f, 1.00f), 1520, 130},
        {tone(50.0f, 0.35f), 1700, 130},
    }};

    const auto send = [this](const Core::HID::VibrationValue& value) {
        auto& players = Settings::values.players.GetValue();
        for (std::size_t i = 0; i < players.size(); ++i) {
            auto& player = players[i];
            auto controller = hid_core.GetEmulatedControllerByIndex(static_cast<int>(i));
            const bool old_enabled = player.vibration_enabled;
            const int old_strength = player.vibration_strength;
            player.vibration_enabled = true;
            player.vibration_strength = 100;
            controller->SetVibration(Core::HID::DeviceIndex::Left, value);
            controller->SetVibration(Core::HID::DeviceIndex::Right, value);
            player.vibration_enabled = old_enabled;
            player.vibration_strength = old_strength;
        }
    };
    const auto silence = [this]() {
        for (std::size_t i = 0; i < Settings::values.players.GetValue().size(); ++i) {
            auto controller = hid_core.GetEmulatedControllerByIndex(static_cast<int>(i));
            controller->SetVibration(Core::HID::DeviceIndex::Left,
                                     Core::HID::DEFAULT_VIBRATION_VALUE);
            controller->SetVibration(Core::HID::DeviceIndex::Right,
                                     Core::HID::DEFAULT_VIBRATION_VALUE);
        }
    };

    const int generation = ++test_generation;
    const auto alive = [this, generation]() { return generation == test_generation; };
    for (const Step& step : steps) {
        QTimer::singleShot(step.at_ms, this, [alive, send, value = step.value]() {
            if (!alive()) {
                return;
            }
            send(value);
        });
        QTimer::singleShot(step.at_ms + step.hold_ms, this, [alive, silence]() {
            if (!alive()) {
                return;
            }
            silence();
        });
    }
    QTimer::singleShot(2000, this, [alive, silence]() {
        if (alive()) {
            silence();
        }
    });
}

void ConfigureHdRumble::ApplyConfiguration() {
    for (const auto& [key, value] : values) {
        SetHdRumbleOptionValue(key, value);
    }
#ifdef ENABLE_SW2_NATIVE_CONTROLLERS
    InputCommon::ApplySwitch2LiveSettings();
#endif
}
