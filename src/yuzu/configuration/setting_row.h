// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include "yuzu/configuration/shared_widget.h"

namespace Settings {
class BasicSetting;
}

namespace ConfigurationShared {

class SettingRow : public QObject {
    Q_OBJECT

    Q_PROPERTY(QVariantList draftValues READ DraftValues WRITE RestoreDraft NOTIFY draftValuesChanged)
    Q_PROPERTY(QString type READ type CONSTANT)
    Q_PROPERTY(QString label READ displayLabel NOTIFY labelChanged)
    Q_PROPERTY(QString toolTip READ displayToolTip NOTIFY toolTipChanged)
    Q_PROPERTY(QString searchTitle READ searchTitle CONSTANT)
    Q_PROPERTY(QString searchGroup READ searchGroup CONSTANT)
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)
    Q_PROPERTY(bool controlEnabled READ controlEnabled WRITE setControlEnabled
                   NOTIFY controlEnabledChanged)
    Q_PROPERTY(bool unavailable READ unavailable NOTIFY unavailableChanged)
    Q_PROPERTY(bool visible READ visible WRITE setVisible NOTIFY visibleChanged)
    Q_PROPERTY(bool highlighted READ highlighted NOTIFY highlightedChanged)
    Q_PROPERTY(bool hasOther READ hasOther CONSTANT)
    Q_PROPERTY(bool hasRestore READ hasRestore CONSTANT)
    Q_PROPERTY(bool customized READ customized NOTIFY customizedChanged)
    Q_PROPERTY(bool restoreEnabled READ restoreEnabled NOTIFY restoreEnabledChanged)
    Q_PROPERTY(bool checked READ checked WRITE setChecked NOTIFY checkedChanged)
    Q_PROPERTY(bool otherChecked READ otherChecked WRITE setOtherChecked NOTIFY otherCheckedChanged)
    Q_PROPERTY(QVariantList options READ options NOTIFY optionsChanged)
    Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY currentIndexChanged)
    Q_PROPERTY(QString placeholder READ placeholder NOTIFY optionsChanged)
    Q_PROPERTY(bool legacyTarget READ legacyTarget NOTIFY optionsChanged)
    Q_PROPERTY(int sliderValue READ sliderValue WRITE setSliderValue NOTIFY sliderValueChanged)
    Q_PROPERTY(int sliderMinimum READ sliderMinimum CONSTANT)
    Q_PROPERTY(int sliderMaximum READ sliderMaximum CONSTANT)
    Q_PROPERTY(bool sliderReversed READ sliderReversed CONSTANT)
    Q_PROPERTY(QString sliderText READ sliderText NOTIFY sliderValueChanged)
    Q_PROPERTY(double spinValue READ spinValue WRITE setSpinValue NOTIFY spinValueChanged)
    Q_PROPERTY(double spinMinimum READ spinMinimum CONSTANT)
    Q_PROPERTY(double spinMaximum READ spinMaximum CONSTANT)
    Q_PROPERTY(bool spinDecimal READ spinDecimal CONSTANT)
    Q_PROPERTY(QString suffix READ suffix CONSTANT)
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY textChanged)
    Q_PROPERTY(bool hex READ hex CONSTANT)
    Q_PROPERTY(int maxLength READ maxLength CONSTANT)
    Q_PROPERTY(double dateTimeSeconds READ dateTimeSeconds WRITE setDateTimeSeconds NOTIFY dateTimeSecondsChanged)
    Q_PROPERTY(QString dateTimeText READ dateTimeText WRITE setDateTimeText NOTIFY dateTimeSecondsChanged)

public:
    explicit SettingRow(Settings::BasicSetting* setting, const TranslationMap& translations,
                        const ComboboxTranslationMap& combobox_translations, QObject* parent,
                        bool runtime_lock, std::vector<std::function<void(bool)>>& apply_funcs,
                        RequestType request = RequestType::Default, bool managed = true,
                        float multiplier = default_multiplier,
                        Settings::BasicSetting* other_setting = nullptr,
                        const QString& suffix = default_suffix);
    ~SettingRow() override;

    [[nodiscard]] bool Valid() const {
        return created_;
    }
    [[nodiscard]] Settings::BasicSetting* Setting() const {
        return setting_;
    }

    [[nodiscard]] QVariantList DraftValues() const;
    void RestoreDraft(const QVariantList& values);

    void SetUnavailable(const QString& reason, const QString& label_suffix);
    void SetSearchGroup(const QString& group);
    [[nodiscard]] int OptionIndexForValue(u32 value) const;
    void SetOptionIndexProgrammatic(int index);
    void SetOptionValueProgrammatic(u32 value);
    [[nodiscard]] int FindOptionText(const QString& text) const;
    [[nodiscard]] QString currentOptionText() const;
    void SetCustomOptions(const QStringList& texts, const QList<u32>& values, int selected_index);
    void SetStringOptions(const QStringList& texts, int selected_index);
    void EnableRestore();
    void SetCustomized(bool customized);
    void SetDateTimeSecondsProgrammatic(qint64 seconds);
    void SetRestoreHandler(std::function<void()> handler);
    void SetRestoreEnabled(bool enabled);
    [[nodiscard]] bool restoreEnabled() const {
        return restore_enabled_;
    }
    void AppendToolTip(const QString& extra);
    void SetToolTipText(const QString& text);

    [[nodiscard]] QString type() const {
        return type_;
    }
    [[nodiscard]] QString displayLabel() const;
    [[nodiscard]] QString displayToolTip() const;
    [[nodiscard]] QString searchTitle() const;
    [[nodiscard]] QString searchGroup() const {
        return search_group_;
    }
    [[nodiscard]] bool enabled() const {
        return enabled_;
    }
    void setEnabled(bool enabled);
    [[nodiscard]] bool active() const {
        return enabled_ && !unavailable_;
    }
    [[nodiscard]] bool controlEnabled() const {
        return control_enabled_;
    }
    void setControlEnabled(bool enabled);
    [[nodiscard]] bool unavailable() const {
        return unavailable_;
    }
    [[nodiscard]] bool visible() const {
        return visible_;
    }
    void setVisible(bool visible);
    [[nodiscard]] bool highlighted() const {
        return highlighted_;
    }
    [[nodiscard]] bool hasOther() const {
        return has_other_;
    }
    [[nodiscard]] bool hasRestore() const {
        return has_restore_;
    }
    [[nodiscard]] bool customized() const {
        return customized_;
    }
    [[nodiscard]] bool checked() const {
        return checked_;
    }
    void setChecked(bool checked);
    [[nodiscard]] bool otherChecked() const {
        return other_checked_;
    }
    void setOtherChecked(bool checked);
    [[nodiscard]] QVariantList options() const {
        return option_list_;
    }
    [[nodiscard]] int currentIndex() const {
        return current_index_;
    }
    [[nodiscard]] u32 currentOptionValue() const {
        return current_index_ >= 0 && current_index_ < static_cast<int>(option_values_.size())
                   ? option_values_[static_cast<size_t>(current_index_)].value
                   : 0;
    }
    void setCurrentIndex(int index);
    [[nodiscard]] QString placeholder() const {
        return placeholder_;
    }
    [[nodiscard]] bool legacyTarget() const {
        return legacy_target_;
    }
    [[nodiscard]] int sliderValue() const {
        return slider_value_;
    }
    void setSliderValue(int value);
    [[nodiscard]] int sliderMinimum() const {
        return slider_minimum_;
    }
    [[nodiscard]] int sliderMaximum() const {
        return slider_maximum_;
    }
    [[nodiscard]] bool sliderReversed() const {
        return slider_reversed_;
    }
    [[nodiscard]] QString sliderText() const;
    [[nodiscard]] double spinValue() const {
        return spin_value_;
    }
    void setSpinValue(double value);
    [[nodiscard]] double spinMinimum() const {
        return spin_minimum_;
    }
    [[nodiscard]] double spinMaximum() const {
        return spin_maximum_;
    }
    [[nodiscard]] bool spinDecimal() const {
        return spin_decimal_;
    }
    [[nodiscard]] QString suffix() const {
        return suffix_;
    }
    [[nodiscard]] QString text() const {
        return text_;
    }
    void setText(const QString& text);
    [[nodiscard]] bool hex() const {
        return hex_mode_;
    }
    [[nodiscard]] int maxLength() const {
        return max_length_;
    }
    [[nodiscard]] double dateTimeSeconds() const {
        return static_cast<double>(date_time_seconds_);
    }
    void setDateTimeSeconds(double seconds);
    [[nodiscard]] QString dateTimeText() const;
    void setDateTimeText(const QString& text);

    Q_INVOKABLE void restore();
    Q_INVOKABLE void highlight();

signals:
    void draftValuesChanged();
    void labelChanged();
    void toolTipChanged();
    void enabledChanged();
    void activeChanged();
    void controlEnabledChanged();
    void unavailableChanged();
    void visibleChanged();
    void highlightedChanged();
    void customizedChanged();
    void restoreEnabledChanged();
    void checkedChanged();
    void otherCheckedChanged();
    void optionsChanged();
    void currentIndexChanged();
    void sliderValueChanged();
    void spinValueChanged();
    void textChanged();
    void dateTimeSecondsChanged();

private:
    struct Option {
        QString text;
        u32 value{};
        QString string_value;
    };

    void Setup(const TranslationMap& translations,
               const ComboboxTranslationMap& combobox_translations,
               std::vector<std::function<void(bool)>>& apply_funcs, RequestType request,
               float multiplier, const QString& suffix);
    void CreateCheckBoxControl();
    void CreateComboboxControl(const ComboboxTranslationMap& combobox_translations);
    void CreateRadioGroupControl(const ComboboxTranslationMap& combobox_translations);
    void CreateLineEditControl();
    void CreateHexEditControl();
    void CreateSliderControl(float multiplier, const QString& given_suffix);
    void CreateDateTimeEditControl();
    void CreateSpinBoxControl(const QString& given_suffix);
    void CreateDoubleSpinBoxControl(const QString& given_suffix);
    void SetComboIndexInternal(int index);
    void SetSliderValueInternal(int value);
    void SetSpinValueInternal(double value);
    void SetTextInternal(const QString& text);
    void SetDateTimeSecondsInternal(qint64 seconds);
    void SetCheckedInternal(bool checked);
    void SetOtherCheckedInternal(bool checked);
    void Load();
    [[nodiscard]] std::string Serialize() const;
    [[nodiscard]] std::string SerializeOther() const;
    [[nodiscard]] QString DefaultSuffix(const Settings::BasicSetting& setting) const;
    void MarkCustomized();
    void RebuildOptionList();

    Settings::BasicSetting* setting_{};
    Settings::BasicSetting* other_setting_{};
    bool has_other_{};
    bool managed_{true};
    bool runtime_lock_{};
    bool global_{true};
    bool created_{};
    bool available_{};
    bool unavailable_{};
    bool enabled_{true};
    bool control_enabled_{true};
    bool visible_{true};
    bool highlighted_{};
    bool customized_{};
    bool has_restore_{};
    bool restore_enabled_{true};
    bool checked_{};
    bool other_checked_{};
    bool suppress_touch_{};
    int highlight_generation_{};
    bool hex_mode_{};
    bool spin_decimal_{};
    bool slider_reversed_{};
    bool legacy_target_{};
    bool nx2_target_{};
    RequestType request_type_{RequestType::Default};

    QString label_;
    QString base_tooltip_;
    QString unavailable_reason_;
    QString unavailable_suffix_;
    QString search_group_;
    QString type_;
    QString suffix_;
    QString text_;
    QString placeholder_;
    int max_length_{};
    int current_index_{-1};
    int slider_minimum_{};
    int slider_maximum_{};
    int slider_value_{};
    float slider_multiplier_{1.f};
    bool slider_float_{};
    float slider_float_max_{};
    double spin_value_{};
    double spin_minimum_{};
    double spin_maximum_{};
    qint64 date_time_seconds_{};

    std::vector<Option> option_values_;
    QVariantList option_list_;

    std::function<std::string()> serializer_;
    std::function<void()> restore_func_;
    std::function<std::string()> other_serializer_;
    std::function<void()> other_restore_func_;
    std::function<void()> restore_handler_;

    friend class Builder;
};


[[nodiscard]] QVariantList ToVariantList(const std::vector<SettingRow*>& rows);

void TakeSettingRow(std::unordered_map<u32, SettingRow*>& rows, u32 id,
                    std::vector<SettingRow*>& destination, const QString& group);

}
