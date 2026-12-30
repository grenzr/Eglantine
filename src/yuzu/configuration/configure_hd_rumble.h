// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include "yuzu/util/qml_dialog.h"

class QTimer;

namespace Core::HID {
class HIDCore;
}

void ShowRenHDrumNoControllerWarningOnce(QWidget* parent);

class RenHDrumHardwareDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QVariantList devices READ devices CONSTANT)

public:
    explicit RenHDrumHardwareDialog(QWidget* parent);
    ~RenHDrumHardwareDialog() override;

    [[nodiscard]] QVariantList devices() const;
};

class RenHDrumWarningDialog : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(int countdown READ countdown NOTIFY countdownChanged)

public:
    explicit RenHDrumWarningDialog(QWidget* parent, int countdown_);
    ~RenHDrumWarningDialog() override;

    [[nodiscard]] int countdown() const {
        return remaining;
    }

    Q_INVOKABLE void showSupportedHardware();
    Q_INVOKABLE void confirm();

signals:
    void countdownChanged();

protected:
    void reject() override {}

private:
    int remaining;
};

class ConfigureHdRumble : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(bool libraryLoaded READ libraryLoaded CONSTANT)
    Q_PROPERTY(QString libraryNames READ libraryNames CONSTANT)
    Q_PROPERTY(bool controllerConnected READ controllerConnected CONSTANT)
    Q_PROPERTY(QVariantList cards READ cards CONSTANT)
    Q_PROPERTY(QVariantList rows READ rows NOTIFY valuesChanged)
    Q_PROPERTY(bool xboxNoTriggers READ xboxNoTriggers CONSTANT)
    Q_PROPERTY(bool rawInputOffered READ rawInputOffered NOTIFY rawInputOfferedChanged)
    Q_PROPERTY(bool sw2Available READ sw2Available CONSTANT)
    Q_PROPERTY(bool sw2Connected READ sw2Connected CONSTANT)
    Q_PROPERTY(QString sw2StatusSummary READ sw2StatusSummary CONSTANT)
    Q_PROPERTY(QVariantList sw2Tests READ sw2Tests CONSTANT)
    Q_PROPERTY(QVariantMap sw2Settings READ sw2Settings NOTIFY sw2SettingsChanged)
    Q_PROPERTY(QVariantList sw2Finders READ sw2Finders NOTIFY sw2FindersChanged)

public:
    explicit ConfigureHdRumble(Core::HID::HIDCore& hid_core_, QWidget* parent);
    ~ConfigureHdRumble() override;

    void ApplyConfiguration();

    [[nodiscard]] bool libraryLoaded() const;
    [[nodiscard]] QString libraryNames() const;
    [[nodiscard]] bool controllerConnected() const {
        return active_device != 0u;
    }
    [[nodiscard]] QVariantList cards() const {
        return card_list;
    }
    [[nodiscard]] QVariantList rows() const;
    [[nodiscard]] bool xboxNoTriggers() const {
        return xbox_triggers_state == 0;
    }
    [[nodiscard]] bool rawInputOffered() const {
        return raw_input_offered;
    }
    [[nodiscard]] bool sw2Available() const;
    [[nodiscard]] bool sw2Connected() const {
        return sw2_connected_;
    }
    [[nodiscard]] QString sw2StatusSummary() const {
        return sw2_status_summary_;
    }
    [[nodiscard]] QVariantList sw2Tests() const {
        return sw2_tests_;
    }
    [[nodiscard]] QVariantMap sw2Settings() const;

    Q_INVOKABLE void setValue(const QString& key, int value);
    Q_INVOKABLE void setSw2Setting(const QString& key, int value);
    Q_INVOKABLE void runSw2RumbleTest(int kind);
    Q_INVOKABLE void sw2FinderTap(int slot);
    Q_INVOKABLE void sw2FinderHold(int slot);
    Q_INVOKABLE void sw2FinderRing(int slot);
    Q_INVOKABLE void sw2FinderStop();
    Q_INVOKABLE void restoreDefaults();
    Q_INVOKABLE void testRumble();
    Q_INVOKABLE void showSupportedHardware();
    Q_INVOKABLE void enableRawInput();
    [[nodiscard]] QVariantList sw2Finders() const {
        return sw2_finders_;
    }

signals:
    void valuesChanged();
    void rawInputOfferedChanged();
    void sw2SettingsChanged();
    void sw2FindersChanged();

private:
    struct OptionRow {
        std::string key;
        QString label;
        QString help;
        QStringList choices;
        int kind{};
        int min{};
        int max{};
        int step{1};
        int def{};
        int table_index{-1};
    };

    void BuildCards();
    QVariantList AddRows(unsigned device, int tier);
    int AddRow(const OptionRow& row);
    void LoadConfiguration();
    void RefreshSw2Finders();
    [[nodiscard]] int Normalize(const OptionRow& row, int value) const;
    [[nodiscard]] int RowValue(const std::string& key) const;
    [[nodiscard]] bool RowEnabled(const OptionRow& row) const;

    Core::HID::HIDCore& hid_core;
    int test_generation{};
    unsigned active_device{};
    int xbox_triggers_state{-1};
    bool raw_input_offered{};
    bool sw2_connected_{};
    QString sw2_status_summary_;
    QVariantList sw2_tests_;
    QVariantList sw2_finders_;
    QTimer* sw2_finder_timer_{};

    std::vector<OptionRow> option_rows;
    std::map<std::string, int> values;
    QVariantList card_list;
};
