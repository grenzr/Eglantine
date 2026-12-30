// SPDX-FileCopyrightText: 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/configuration/setting_row.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <utility>

#include <QCoreApplication>
#include <QDateTime>
#include <QMetaType>
#include <QTimer>
#include <QVariantMap>
#include <fmt/core.h>

#include "common/common_types.h"
#include "common/logging.h"
#include "common/settings.h"
#include "common/settings_common.h"
#include "common/settings_enums.h"
#include "qt_common/config/shared_translation.h"

namespace ConfigurationShared {

QVariantList ToVariantList(const std::vector<SettingRow*>& rows) {
    QVariantList list;
    list.reserve(static_cast<qsizetype>(rows.size()));
    for (auto* row : rows) {
        list.push_back(QVariant::fromValue(static_cast<QObject*>(row)));
    }
    return list;
}

void TakeSettingRow(std::unordered_map<u32, SettingRow*>& rows, u32 id,
                    std::vector<SettingRow*>& destination, const QString& group) {
    const auto it = rows.find(id);
    if (it == rows.end()) {
        return;
    }
    it->second->SetSearchGroup(group);
    destination.push_back(it->second);
    rows.erase(it);
}

namespace {

std::string RelevantDefault(const Settings::BasicSetting& setting) {
    return Settings::IsConfiguringGlobal() ? setting.DefaultToString() : setting.ToStringGlobal();
}

}

SettingRow::SettingRow(Settings::BasicSetting* setting, const TranslationMap& translations,
                       const ComboboxTranslationMap& combobox_translations, QObject* parent,
                       bool runtime_lock, std::vector<std::function<void(bool)>>& apply_funcs,
                       RequestType request, bool managed, float multiplier,
                       Settings::BasicSetting* other_setting, const QString& suffix)
    : QObject(parent), setting_{setting}, other_setting_{other_setting}, managed_{managed},
      runtime_lock_{runtime_lock}, global_{Settings::IsConfiguringGlobal()} {
    if (setting_ == nullptr) {
        return;
    }
    if (!global_ && !setting_->Switchable()) {
        LOG_DEBUG(Frontend, "\"{}\" is not switchable, skipping...", setting_->GetLabel());
        return;
    }

    const int id = static_cast<int>(setting_->Id());
    const auto [label, tooltip] = [&]() {
        const auto& setting_label = setting_->GetLabel();
        if (translations.contains(static_cast<u32>(id))) {
            return std::pair{translations.at(static_cast<u32>(id)).first,
                             translations.at(static_cast<u32>(id)).second};
        }
        LOG_WARNING(Frontend, "Translation table lacks entry for \"{}\"", setting_label);
        return std::pair{QString::fromStdString(setting_label), QString()};
    }();
    if (label.isEmpty()) {
        LOG_DEBUG(Frontend, "Translation table has empty entry for \"{}\", skipping...",
                  setting_->GetLabel());
        return;
    }
    label_ = label;
    base_tooltip_ = tooltip;

    Setup(translations, combobox_translations, apply_funcs, request, multiplier, suffix);
    if (!created_) {
        LOG_WARNING(Frontend, "No row was created for \"{}\"", setting_->GetLabel());
        return;
    }

    apply_funcs.push_back([this](bool powered_on) {
        if (setting_->RuntimeModifiable() || !powered_on) {
            Load();
        }
    });

    bool enable = runtime_lock_ || setting_->RuntimeModifiable();
    if (setting_->Switchable() && global_ && !runtime_lock_) {
        enable &= setting_->UsingGlobal();
    }
    enabled_ = enable;

    for (const auto signal : {&SettingRow::checkedChanged, &SettingRow::otherCheckedChanged,
                              &SettingRow::currentIndexChanged, &SettingRow::sliderValueChanged,
                              &SettingRow::spinValueChanged, &SettingRow::textChanged,
                              &SettingRow::dateTimeSecondsChanged, &SettingRow::customizedChanged,
                              &SettingRow::optionsChanged}) {
        connect(this, signal, this, &SettingRow::draftValuesChanged);
    }
}

SettingRow::~SettingRow() = default;

QVariantList SettingRow::DraftValues() const {
    if (!created_) {
        return {};
    }
    return {checked_, other_checked_, current_index_, slider_value_, spin_value_, text_,
            date_time_seconds_, customized_, legacy_target_, placeholder_};
}

void SettingRow::RestoreDraft(const QVariantList& values) {
    if (values.size() != 10 || values == DraftValues()) {
        return;
    }
    const bool previous = suppress_touch_;
    suppress_touch_ = true;
    setOtherChecked(values[1].toBool());
    setChecked(values[0].toBool());
    SetComboIndexInternal(values[2].toInt());
    setSliderValue(values[3].toInt());
    setSpinValue(values[4].toDouble());
    setText(values[5].toString());
    SetDateTimeSecondsInternal(values[6].toLongLong());
    SetCustomized(values[7].toBool());
    legacy_target_ = values[8].toBool();
    placeholder_ = values[9].toString();
    emit optionsChanged();
    suppress_touch_ = previous;
}

void SettingRow::Setup(const TranslationMap&, const ComboboxTranslationMap& combobox_translations,
                       std::vector<std::function<void(bool)>>&, RequestType request,
                       float multiplier, const QString& suffix) {
    request_type_ = request;

    if (other_setting_ == nullptr) {
        auto* const paired_setting = setting_->PairedSetting();
        if (paired_setting != nullptr &&
            paired_setting->Specialization() == Settings::Specialization::Paired) {
            other_setting_ = paired_setting;
        }
    }

    const bool require_checkbox =
        other_setting_ != nullptr && other_setting_->TypeId() == "bool";
    if (other_setting_ != nullptr && other_setting_->TypeId() != "bool") {
        LOG_WARNING(Frontend,
                    "Extra setting \"{}\" specified but is not bool, refusing to create checkbox "
                    "for it.",
                    other_setting_->GetLabel());
    }
    has_other_ = require_checkbox;

    if (request_type_ == RequestType::Default) {
        switch (setting_->Specialization() & Settings::SpecializationTypeMask) {
        case Settings::Specialization::Default:
            request_type_ = RequestType::Default;
            break;
        case Settings::Specialization::Time:
            request_type_ = RequestType::DateTimeEdit;
            break;
        case Settings::Specialization::Hex:
            request_type_ = RequestType::HexEdit;
            break;
        case Settings::Specialization::RuntimeList:
            managed_ = false;
            [[fallthrough]];
        case Settings::Specialization::List:
            request_type_ = RequestType::ComboBox;
            break;
        case Settings::Specialization::Scalar:
            request_type_ = RequestType::Slider;
            break;
        case Settings::Specialization::Countable:
            request_type_ = RequestType::SpinBox;
            break;
        case Settings::Specialization::Radio:
            request_type_ = RequestType::RadioGroup;
            break;
        default:
            break;
        }
    }

    has_restore_ = !global_ && managed_;
    customized_ = has_restore_ && !setting_->UsingGlobal();

    if (has_other_) {
        other_checked_ = other_setting_->ToString() == "true";
        other_serializer_ = [this]() {
            return other_checked_ ? std::string{"true"} : std::string{"false"};
        };
        other_restore_func_ = [this]() {
            const bool value = RelevantDefault(*other_setting_) == "true";
            SetOtherCheckedInternal(value);
        };
    }

    const auto type_id = setting_->TypeId();
    if (type_id == "bool") {
        CreateCheckBoxControl();
    } else if (type_id == "string") {
        switch (request_type_) {
        case RequestType::Default:
        case RequestType::LineEdit:
            CreateLineEditControl();
            break;
        case RequestType::ComboBox:
            CreateComboboxControl(combobox_translations);
            break;
        default:
            LOG_ERROR(Frontend, "Unsupported widget request for string setting \"{}\"",
                      setting_->GetLabel());
            break;
        }
    } else if (setting_->IsEnum()) {
        if (request_type_ == RequestType::RadioGroup) {
            CreateRadioGroupControl(combobox_translations);
        } else {
            CreateComboboxControl(combobox_translations);
        }
    } else if (setting_->IsIntegral()) {
        switch (request_type_) {
        case RequestType::Slider:
        case RequestType::ReverseSlider:
            CreateSliderControl(multiplier, suffix);
            break;
        case RequestType::Default:
        case RequestType::LineEdit:
            CreateLineEditControl();
            break;
        case RequestType::DateTimeEdit:
            CreateDateTimeEditControl();
            break;
        case RequestType::SpinBox:
            CreateSpinBoxControl(suffix);
            break;
        case RequestType::HexEdit:
            CreateHexEditControl();
            break;
        case RequestType::ComboBox:
            CreateComboboxControl(combobox_translations);
            break;
        default:
            LOG_ERROR(Frontend, "Unsupported widget request for integer setting \"{}\"",
                      setting_->GetLabel());
            break;
        }
    } else if (setting_->IsFloatingPoint()) {
        switch (request_type_) {
        case RequestType::Default:
        case RequestType::SpinBox:
            CreateDoubleSpinBoxControl(suffix);
            break;
        case RequestType::Slider:
        case RequestType::ReverseSlider:
            CreateSliderControl(multiplier, suffix);
            break;
        default:
            LOG_ERROR(Frontend, "Unsupported widget request for floating setting \"{}\"",
                      setting_->GetLabel());
            break;
        }
    }

    if (!created_) {
        LOG_ERROR(Frontend, "Failed to create widget for \"{}\"", setting_->GetLabel());
    }
}

void SettingRow::CreateCheckBoxControl() {
    type_ = QStringLiteral("checkbox");
    checked_ = setting_->ToString() == "true";
    serializer_ = [this]() {
        return checked_ ? std::string{"true"} : std::string{"false"};
    };
    restore_func_ = [this]() {
        const bool value = RelevantDefault(*setting_) == "true";
        SetCheckedInternal(value);
    };
    created_ = true;
}

void SettingRow::CreateComboboxControl(const ComboboxTranslationMap& combobox_translations) {
    type_ = QStringLiteral("combobox");

    const auto type_index = setting_->EnumIndex();
    if (combobox_translations.contains(type_index)) {
        const auto& enumeration = combobox_translations.at(type_index);
        option_values_.reserve(enumeration.size());
        for (const auto& [id, name] : enumeration) {
            if (type_index == Settings::EnumMetadata<Settings::AppletMode>::Index() &&
                id == static_cast<u32>(Settings::AppletMode::Disabled) &&
                setting_->Id() != Settings::values.controller_applet_mode.Id()) {
                continue;
            }
            option_values_.push_back({name, id});
        }
    }
    RebuildOptionList();

    nx2_target_ = type_index == Settings::EnumMetadata<Settings::Nx2RenderTarget>::Index();

    const auto find_index = [this](u32 value) -> int {
        for (int i = 0; i < static_cast<int>(option_values_.size()); ++i) {
            if (option_values_[static_cast<size_t>(i)].value == value) {
                return i;
            }
        }
        return -1;
    };

    const auto select_value = [this, find_index](u32 value) {
        const bool previous_legacy = legacy_target_;
        const QString previous_placeholder = placeholder_;
        legacy_target_ = false;
        placeholder_.clear();
        if (nx2_target_ &&
            value == static_cast<u32>(Settings::Nx2RenderTarget::Legacy)) {
            legacy_target_ = true;
            const auto matching = Settings::MatchingNx2RenderTarget(
                Settings::values.resolution_setup.GetValue(), Settings::IsDockedMode());
            if (matching) {
                SetComboIndexInternal(find_index(static_cast<u32>(*matching)));
            } else {
                SetComboIndexInternal(-1);
            }
            placeholder_ = QCoreApplication::translate("ConfigurationShared::Widget",
                                                       "Existing multiplier");
        } else {
            SetComboIndexInternal(find_index(value));
        }
        if (previous_legacy != legacy_target_ || previous_placeholder != placeholder_) {
            emit optionsChanged();
        }
    };

    const u32 setting_value = static_cast<u32>(std::strtoul(setting_->ToString().c_str(),
                                                            nullptr, 0));
    select_value(setting_value);

    serializer_ = [this]() {
        if (setting_->TypeId() == "string") {
            if (current_index_ >= 0 &&
                current_index_ < static_cast<int>(option_values_.size())) {
                return option_values_[static_cast<size_t>(current_index_)].string_value.toStdString();
            }
            return std::string{};
        }
        if (nx2_target_ && legacy_target_) {
            return std::to_string(static_cast<u32>(Settings::Nx2RenderTarget::Legacy));
        }
        if (current_index_ >= 0 &&
            current_index_ < static_cast<int>(option_values_.size())) {
            return std::to_string(option_values_[static_cast<size_t>(current_index_)].value);
        }
        return std::to_string(static_cast<u32>(0));
    };
    restore_func_ = [this, select_value]() {
        const u32 value = static_cast<u32>(std::strtoul(RelevantDefault(*setting_).c_str(),
                                                        nullptr, 0));
        select_value(value);
    };
    created_ = true;
}

void SettingRow::CreateRadioGroupControl(const ComboboxTranslationMap& combobox_translations) {
    type_ = QStringLiteral("radiogroup");

    const auto type_index = setting_->EnumIndex();
    if (combobox_translations.contains(type_index)) {
        const auto& enumeration = combobox_translations.at(type_index);
        option_values_.reserve(enumeration.size());
        for (const auto& [id, name] : enumeration) {
            option_values_.push_back({name, id});
        }
    }
    RebuildOptionList();

    const auto find_index = [this](u32 value) -> int {
        for (int i = 0; i < static_cast<int>(option_values_.size()); ++i) {
            if (option_values_[static_cast<size_t>(i)].value == value) {
                return i;
            }
        }
        return -1;
    };

    const u32 setting_value = static_cast<u32>(std::strtoul(setting_->ToString().c_str(),
                                                            nullptr, 0));
    current_index_ = find_index(setting_value);

    serializer_ = [this]() {
        if (current_index_ >= 0 &&
            current_index_ < static_cast<int>(option_values_.size())) {
            return std::to_string(option_values_[static_cast<size_t>(current_index_)].value);
        }
        return std::to_string(-1);
    };
    restore_func_ = [this, find_index]() {
        const u32 value = static_cast<u32>(std::strtoul(RelevantDefault(*setting_).c_str(),
                                                        nullptr, 0));
        SetComboIndexInternal(find_index(value));
    };
    created_ = true;
}

void SettingRow::CreateLineEditControl() {
    type_ = QStringLiteral("lineedit");
    text_ = QString::fromStdString(setting_->ToString());
    serializer_ = [this]() { return text_.toStdString(); };
    restore_func_ = [this]() {
        SetTextInternal(QString::fromStdString(RelevantDefault(*setting_)));
    };
    created_ = true;
}

void SettingRow::CreateHexEditControl() {
    type_ = QStringLiteral("hexedit");
    hex_mode_ = true;
    max_length_ = 8;
    const auto to_hex = [](const std::string& input) {
        return QString::fromStdString(fmt::format(
            "{:08x}", static_cast<u32>(std::strtoul(input.c_str(), nullptr, 0))));
    };
    text_ = to_hex(setting_->ToString());
    serializer_ = [this]() {
        return std::to_string(std::strtoul(text_.toStdString().c_str(), nullptr, 16));
    };
    restore_func_ = [this, to_hex]() {
        SetTextInternal(to_hex(RelevantDefault(*setting_)));
    };
    created_ = true;
}

void SettingRow::CreateSliderControl(float multiplier, const QString& given_suffix) {
    if (!setting_->Ranged()) {
        LOG_ERROR(Frontend, "\"{}\" is not a ranged setting, but a slider was requested.",
                  setting_->GetLabel());
        return;
    }

    type_ = QStringLiteral("slider");
    slider_reversed_ = request_type_ == RequestType::ReverseSlider;
    slider_multiplier_ = multiplier;
    suffix_ = given_suffix == default_suffix ? DefaultSuffix(*setting_) : given_suffix;

    if (setting_->IsIntegral()) {
        slider_float_ = false;
        const long min_val = std::strtol(setting_->MinVal().c_str(), nullptr, 0);
        const long max_val = std::strtol(setting_->MaxVal().c_str(), nullptr, 0);
        long initial = std::strtol(setting_->ToString().c_str(), nullptr, 0);
        slider_minimum_ = static_cast<int>(min_val);
        slider_maximum_ = static_cast<int>(max_val);
        initial = std::clamp(initial, min_val, max_val);
        slider_value_ = static_cast<int>(initial);
        serializer_ = [this]() { return std::to_string(slider_value_); };
        restore_func_ = [this]() {
            const long value = std::strtol(RelevantDefault(*setting_).c_str(), nullptr, 0);
            SetSliderValueInternal(static_cast<int>(value));
        };
    } else {
        slider_float_ = true;
        const float max_val = std::strtof(setting_->MaxVal().c_str(), nullptr);
        const float min_val = std::strtof(setting_->MinVal().c_str(), nullptr);
        const float use_multiplier =
            multiplier == default_multiplier ? default_float_multiplier : multiplier;
        slider_multiplier_ = use_multiplier;
        slider_float_max_ = max_val;
        slider_minimum_ = static_cast<int>(min_val * use_multiplier);
        slider_maximum_ = static_cast<int>(max_val * use_multiplier);
        int initial = static_cast<int>(std::strtof(setting_->ToString().c_str(), nullptr) *
                                       use_multiplier);
        initial = std::clamp(initial, slider_minimum_, slider_maximum_);
        slider_value_ = initial;
        serializer_ = [this]() {
            return std::to_string(slider_value_ / slider_multiplier_);
        };
        restore_func_ = [this]() {
            const float value = std::strtof(RelevantDefault(*setting_).c_str(), nullptr);
            SetSliderValueInternal(static_cast<int>(value * slider_multiplier_));
        };
    }
    created_ = true;
}

void SettingRow::CreateDateTimeEditControl() {
    type_ = QStringLiteral("datetime");
    const qint64 current_time = QDateTime::currentSecsSinceEpoch();
    const bool disabled =
        other_setting_ != nullptr && other_setting_->ToString() != "true";
    const qint64 the_time =
        disabled ? current_time
                 : static_cast<qint64>(std::strtoll(setting_->ToString().c_str(), nullptr, 0));
    date_time_seconds_ = the_time;
    serializer_ = [this]() { return std::to_string(date_time_seconds_); };
    restore_func_ = [this, current_time]() {
        qint64 value = current_time;
        if (other_setting_ != nullptr && other_checked_) {
            value = static_cast<qint64>(
                std::strtoll(RelevantDefault(*setting_).c_str(), nullptr, 0));
        }
        SetDateTimeSecondsInternal(value);
    };
    created_ = true;
}

void SettingRow::CreateSpinBoxControl(const QString& given_suffix) {
    type_ = QStringLiteral("spinbox");
    spin_decimal_ = false;
    suffix_ = given_suffix == default_suffix ? DefaultSuffix(*setting_) : given_suffix;
    const long min_val = std::strtol(setting_->MinVal().c_str(), nullptr, 0);
    const long max_val = std::strtol(setting_->MaxVal().c_str(), nullptr, 0);
    long initial = std::strtol(setting_->ToString().c_str(), nullptr, 0);
    initial = std::clamp(initial, min_val, max_val);
    spin_minimum_ = static_cast<double>(min_val);
    spin_maximum_ = static_cast<double>(max_val);
    spin_value_ = static_cast<double>(initial);
    serializer_ = [this]() {
        return std::to_string(static_cast<int>(std::llround(spin_value_)));
    };
    restore_func_ = [this]() {
        const long value = std::strtol(RelevantDefault(*setting_).c_str(), nullptr, 0);
        SetSpinValueInternal(static_cast<double>(
            std::clamp(value, static_cast<long>(spin_minimum_),
                       static_cast<long>(spin_maximum_))));
    };
    created_ = true;
}

void SettingRow::CreateDoubleSpinBoxControl(const QString& given_suffix) {
    type_ = QStringLiteral("doublespinbox");
    spin_decimal_ = true;
    suffix_ = given_suffix == default_suffix ? DefaultSuffix(*setting_) : given_suffix;
    const double min_val = std::strtod(setting_->MinVal().c_str(), nullptr);
    const double max_val = std::strtod(setting_->MaxVal().c_str(), nullptr);
    double initial = std::strtod(setting_->ToString().c_str(), nullptr);
    initial = std::clamp(initial, min_val, max_val);
    spin_minimum_ = min_val;
    spin_maximum_ = max_val;
    spin_value_ = initial;
    serializer_ = [this]() { return fmt::format("{:f}", spin_value_); };
    restore_func_ = [this]() {
        const double value = std::strtod(RelevantDefault(*setting_).c_str(), nullptr);
        SetSpinValueInternal(std::clamp(value, spin_minimum_, spin_maximum_));
    };
    created_ = true;
}

QString SettingRow::DefaultSuffix(const Settings::BasicSetting& setting) const {
    if ((setting.Specialization() & Settings::SpecializationAttributeMask) ==
        Settings::Specialization::Percentage) {
        const std::string context{
            fmt::format("{} percentage (e.g. 50%)", setting.GetLabel())};
        return QCoreApplication::translate("ConfigurationShared::Widget", "%", context.c_str());
    }
    return default_suffix;
}

QString SettingRow::displayLabel() const {
    if (!unavailable_ || unavailable_suffix_.isEmpty()) {
        return label_;
    }
    QString suffixed = label_;
    if (suffixed.endsWith(QLatin1Char(':'))) {
        suffixed.chop(1);
        suffixed += unavailable_suffix_;
        suffixed += QLatin1Char(':');
    } else {
        suffixed += unavailable_suffix_;
    }
    return suffixed;
}

QString SettingRow::displayToolTip() const {
    if (!unavailable_) {
        return base_tooltip_;
    }
    QString tip = base_tooltip_;
    if (!tip.isEmpty()) {
        tip += QStringLiteral("\n\n");
    }
    tip += unavailable_reason_;
    return tip;
}

QString SettingRow::searchTitle() const {
    return label_;
}

void SettingRow::SetUnavailable(const QString& reason, const QString& label_suffix) {
    const bool make_unavailable = !reason.isEmpty();
    if (make_unavailable == unavailable_) {
        return;
    }
    unavailable_ = make_unavailable;
    if (unavailable_) {
        unavailable_reason_ = reason;
        unavailable_suffix_ = label_suffix;
    } else {
        unavailable_reason_.clear();
        unavailable_suffix_.clear();
    }
    emit labelChanged();
    emit toolTipChanged();
    emit unavailableChanged();
    emit activeChanged();
}

void SettingRow::SetSearchGroup(const QString& group) {
    search_group_ = group;
}

int SettingRow::OptionIndexForValue(u32 value) const {
    for (int i = 0; i < static_cast<int>(option_values_.size()); ++i) {
        if (option_values_[static_cast<size_t>(i)].value == value) {
            return i;
        }
    }
    return -1;
}

void SettingRow::SetOptionIndexProgrammatic(int index) {
    if (index < 0 || index >= static_cast<int>(option_values_.size())) {
        return;
    }
    if (legacy_target_ || !placeholder_.isEmpty()) {
        legacy_target_ = false;
        placeholder_.clear();
        emit optionsChanged();
    }
    SetComboIndexInternal(index);
}

void SettingRow::SetOptionValueProgrammatic(u32 value) {
    SetOptionIndexProgrammatic(OptionIndexForValue(value));
}

int SettingRow::FindOptionText(const QString& text) const {
    for (int i = 0; i < static_cast<int>(option_values_.size()); ++i) {
        if (option_values_[static_cast<size_t>(i)].text == text) {
            return i;
        }
    }
    return -1;
}

QString SettingRow::currentOptionText() const {
    if (current_index_ >= 0 && current_index_ < static_cast<int>(option_values_.size())) {
        return option_values_[static_cast<size_t>(current_index_)].text;
    }
    return {};
}

void SettingRow::SetCustomOptions(const QStringList& texts, const QList<u32>& values,
                                  int selected_index) {
    option_values_.clear();
    option_values_.reserve(static_cast<size_t>(texts.size()));
    for (int i = 0; i < texts.size(); ++i) {
        Option option;
        option.text = texts[i];
        option.value = i < values.size() ? values[i] : 0;
        option_values_.push_back(std::move(option));
    }
    RebuildOptionList();
    legacy_target_ = false;
    placeholder_.clear();
    emit optionsChanged();
    SetComboIndexInternal(selected_index >= 0 &&
                                  selected_index < static_cast<int>(option_values_.size())
                              ? selected_index
                              : (option_values_.empty() ? -1 : 0));
}

void SettingRow::SetStringOptions(const QStringList& texts, int selected_index) {
    option_values_.clear();
    option_values_.reserve(static_cast<size_t>(texts.size()));
    for (const QString& text : texts) {
        Option option;
        option.text = text;
        option.string_value = text;
        option_values_.push_back(std::move(option));
    }
    RebuildOptionList();
    legacy_target_ = false;
    placeholder_.clear();
    emit optionsChanged();
    const int index = selected_index >= 0 &&
                              selected_index < static_cast<int>(option_values_.size())
                          ? selected_index
                          : (option_values_.empty() ? -1 : 0);
    current_index_ = index;
    emit currentIndexChanged();
}

void SettingRow::EnableRestore() {
    has_restore_ = true;
}

void SettingRow::SetCustomized(bool customized) {
    if (customized_ == customized) {
        return;
    }
    customized_ = customized;
    emit customizedChanged();
}

void SettingRow::SetDateTimeSecondsProgrammatic(qint64 seconds) {
    SetDateTimeSecondsInternal(seconds);
}

void SettingRow::SetRestoreHandler(std::function<void()> handler) {
    restore_handler_ = std::move(handler);
}

void SettingRow::SetRestoreEnabled(bool enabled) {
    if (restore_enabled_ == enabled) {
        return;
    }
    restore_enabled_ = enabled;
    emit restoreEnabledChanged();
}

void SettingRow::AppendToolTip(const QString& extra) {
    if (extra.isEmpty()) {
        return;
    }
    base_tooltip_ += extra;
    emit toolTipChanged();
}

void SettingRow::SetToolTipText(const QString& text) {
    if (base_tooltip_ == text) {
        return;
    }
    base_tooltip_ = text;
    emit toolTipChanged();
}

void SettingRow::setEnabled(bool enabled) {
    if (enabled_ == enabled) {
        return;
    }
    enabled_ = enabled;
    emit enabledChanged();
    emit activeChanged();
}

void SettingRow::setControlEnabled(bool enabled) {
    if (control_enabled_ == enabled) {
        return;
    }
    control_enabled_ = enabled;
    emit controlEnabledChanged();
}

void SettingRow::setVisible(bool visible) {
    if (visible_ == visible) {
        return;
    }
    visible_ = visible;
    emit visibleChanged();
}

void SettingRow::MarkCustomized() {
    if (!has_restore_ || customized_ || suppress_touch_) {
        return;
    }
    customized_ = true;
    emit customizedChanged();
}

void SettingRow::SetCheckedInternal(bool checked) {
    if (checked_ == checked) {
        return;
    }
    checked_ = checked;
    emit checkedChanged();
}

void SettingRow::SetOtherCheckedInternal(bool checked) {
    if (other_checked_ == checked) {
        return;
    }
    other_checked_ = checked;
    emit otherCheckedChanged();
}

void SettingRow::setChecked(bool checked) {
    if (checked_ == checked) {
        return;
    }
    checked_ = checked;
    emit checkedChanged();
    MarkCustomized();
}

void SettingRow::setOtherChecked(bool checked) {
    if (other_checked_ == checked) {
        return;
    }
    other_checked_ = checked;
    if (!checked && restore_func_) {
        const bool previous = suppress_touch_;
        suppress_touch_ = true;
        restore_func_();
        suppress_touch_ = previous;
    }
    emit otherCheckedChanged();
    MarkCustomized();
}

void SettingRow::SetComboIndexInternal(int index) {
    if (current_index_ == index) {
        return;
    }
    current_index_ = index;
    emit currentIndexChanged();
}

void SettingRow::setCurrentIndex(int index) {
    if (index < -1 || index >= static_cast<int>(option_values_.size())) {
        return;
    }
    bool changed = false;
    if (type_ == QStringLiteral("combobox") &&
        (legacy_target_ || !placeholder_.isEmpty())) {
        legacy_target_ = false;
        placeholder_.clear();
        emit optionsChanged();
        changed = true;
    }
    if (current_index_ != index) {
        current_index_ = index;
        emit currentIndexChanged();
        changed = true;
    }
    if (changed) {
        MarkCustomized();
    }
}

void SettingRow::RebuildOptionList() {
    option_list_.clear();
    option_list_.reserve(static_cast<qsizetype>(option_values_.size()));
    for (const Option& option : option_values_) {
        QVariantMap item;
        item.insert(QStringLiteral("text"), option.text);
        item.insert(QStringLiteral("value"), option.value);
        option_list_.push_back(std::move(item));
    }
}

void SettingRow::SetSliderValueInternal(int value) {
    value = std::clamp(value, slider_minimum_, slider_maximum_);
    if (slider_value_ == value) {
        return;
    }
    slider_value_ = value;
    emit sliderValueChanged();
}

void SettingRow::setSliderValue(int value) {
    value = std::clamp(value, slider_minimum_, slider_maximum_);
    if (slider_value_ == value) {
        return;
    }
    slider_value_ = value;
    emit sliderValueChanged();
    MarkCustomized();
}

QString SettingRow::sliderText() const {
    int present{};
    if (slider_float_) {
        present = static_cast<int>((slider_reversed_ ? slider_float_max_ - slider_value_
                                                     : slider_value_) +
                                   0.5f);
    } else {
        present = static_cast<int>(((slider_reversed_ ? slider_maximum_ - slider_value_
                                                       : slider_value_) *
                                    slider_multiplier_) +
                                   0.5f);
    }
    return QString::number(present) + suffix_;
}

void SettingRow::SetSpinValueInternal(double value) {
    value = std::clamp(value, spin_minimum_, spin_maximum_);
    if (spin_value_ == value) {
        return;
    }
    spin_value_ = value;
    emit spinValueChanged();
}

void SettingRow::setSpinValue(double value) {
    if (std::isnan(value)) {
        return;
    }
    value = std::clamp(value, spin_minimum_, spin_maximum_);
    if (spin_value_ == value) {
        return;
    }
    spin_value_ = value;
    emit spinValueChanged();
    if (!global_) {
        if (spin_decimal_) {
            if (std::abs(value - std::strtod(setting_->ToStringGlobal().c_str(), nullptr)) >
                std::numeric_limits<double>::epsilon()) {
                MarkCustomized();
            }
        } else if (std::to_string(static_cast<int>(std::llround(value))) !=
                   setting_->ToStringGlobal()) {
            MarkCustomized();
        }
    }
}

void SettingRow::SetTextInternal(const QString& text) {
    if (text_ == text) {
        return;
    }
    text_ = text;
    emit textChanged();
}

void SettingRow::setText(const QString& text) {
    if (text_ == text) {
        return;
    }
    text_ = text;
    emit textChanged();
    MarkCustomized();
}

void SettingRow::SetDateTimeSecondsInternal(qint64 seconds) {
    if (date_time_seconds_ == seconds) {
        return;
    }
    date_time_seconds_ = seconds;
    emit dateTimeSecondsChanged();
}

void SettingRow::setDateTimeSeconds(double seconds) {
    const auto value = static_cast<qint64>(seconds);
    if (date_time_seconds_ == value) {
        return;
    }
    date_time_seconds_ = value;
    emit dateTimeSecondsChanged();
    MarkCustomized();
}

QString SettingRow::dateTimeText() const {
    return QDateTime::fromSecsSinceEpoch(date_time_seconds_).toString(Qt::ISODate);
}

void SettingRow::setDateTimeText(const QString& text) {
    const QDateTime parsed = QDateTime::fromString(text, Qt::ISODate);
    if (!parsed.isValid()) {
        bool ok = false;
        const qint64 raw = text.toLongLong(&ok);
        if (ok) {
            setDateTimeSeconds(static_cast<double>(raw));
        }
        return;
    }
    setDateTimeSeconds(static_cast<double>(parsed.toSecsSinceEpoch()));
}

void SettingRow::restore() {
    if (!has_restore_) {
        return;
    }
    if (restore_handler_) {
        const bool previous = suppress_touch_;
        suppress_touch_ = true;
        restore_handler_();
        suppress_touch_ = previous;
        if (customized_) {
            customized_ = false;
            emit customizedChanged();
        }
        return;
    }
    const bool previous = suppress_touch_;
    suppress_touch_ = true;
    if (has_other_ && other_restore_func_) {
        other_restore_func_();
    }
    if (restore_func_) {
        restore_func_();
    }
    suppress_touch_ = previous;
    if (customized_) {
        customized_ = false;
        emit customizedChanged();
    }
}

void SettingRow::highlight() {
    ++highlight_generation_;
    if (!highlighted_) {
        highlighted_ = true;
        emit highlightedChanged();
    } else {
        emit highlightedChanged();
    }
    const int generation = highlight_generation_;
    QTimer::singleShot(1200, this, [this, generation]() {
        if (generation != highlight_generation_ || !highlighted_) {
            return;
        }
        highlighted_ = false;
        emit highlightedChanged();
    });
}

std::string SettingRow::Serialize() const {
    return serializer_ ? serializer_() : std::string{};
}

std::string SettingRow::SerializeOther() const {
    return other_serializer_ ? other_serializer_() : std::string{};
}

void SettingRow::Load() {
    if (!managed_) {
        return;
    }
    if (global_) {
        if (has_other_ && other_setting_->UsingGlobal()) {
            other_setting_->LoadString(SerializeOther());
        }
        if (setting_->UsingGlobal()) {
            setting_->LoadString(Serialize());
        }
        return;
    }
    const bool using_global = !customized_;
    setting_->SetGlobal(using_global);
    if (has_other_) {
        other_setting_->SetGlobal(using_global);
        if (!using_global) {
            other_setting_->LoadString(SerializeOther());
        }
    }
    if (!using_global) {
        setting_->LoadString(Serialize());
    }
}

}
