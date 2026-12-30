// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstddef>
#include <memory>
#include <mutex>

#include <QColor>
#include <QDialog>
#include <QPointF>
#include <QWidget>

#include "common/joycon2_mouse.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QSlider;
class QSpinBox;
class QTabWidget;
class QTimer;

class Switch2MousePadPreview final : public QWidget {
    Q_OBJECT

public:
    explicit Switch2MousePadPreview(QColor accent_color, QWidget* parent = nullptr);

    void FeedTelemetry(const Common::Input::MouseSlotLiveTelemetry& telemetry);
    void ResetPosition();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    QColor accent;
    QPointF norm_pos{0.5, 0.5};
    bool is_connected{false};
    bool is_active{false};
    int pulse_ticks{0};
    s32 last_dx{0};
    s32 last_dy{0};
};

class ConfigureSwitch2Mouse final : public QDialog {
    Q_OBJECT

public:
    explicit ConfigureSwitch2Mouse(QWidget* parent = nullptr, int initial_player = 0);
    ~ConfigureSwitch2Mouse() override;

    void ApplyConfiguration();

private:
    static constexpr std::size_t Players = Common::Input::JoyCon2MouseHub::ConfigurablePlayers;
    static constexpr std::size_t Sides = Common::Input::JoyCon2MouseHub::Sides;

    struct SideWidgets {
        QComboBox* mode_combo{};
        QLabel* device_label{};
        QPushButton* bind_btn{};
        QPushButton* clear_btn{};
        Switch2MousePadPreview* preview{};
        QLabel* telemetry_label{};
        QSlider* sens_x_slider{};
        QLabel* sens_x_label{};
        QSlider* sens_y_slider{};
        QLabel* sens_y_label{};
        QCheckBox* link_xy_check{};
        QSlider* rot_slider{};
        QSpinBox* rot_spin{};
        QCheckBox* invert_x_check{};
        QCheckBox* invert_y_check{};
        QComboBox* activation_combo{};
        QSpinBox* timeout_spin{};
        QCheckBox* spoof_imu_check{};
        QCheckBox* map_buttons_check{};
    };

    void BuildUi(int initial_player);
    void LoadConfigsToUi(
        const std::array<std::array<Common::Input::MouseSlotConfig, Sides>, Players>& configs);
    std::array<std::array<Common::Input::MouseSlotConfig, Sides>, Players> ReadConfigsFromUi()
        const;
    void SyncDraftToHub();
    void UpdateSideEnabledState(std::size_t player, std::size_t side);
    void BeginMouseBind(std::size_t player, std::size_t side);
    void FinishMouseBind(std::size_t player, std::size_t side, bool bound,
                         const std::string& device_id, const std::string& display_name);
    void RefreshLivePreview();
    void RestoreDefaults();

    QTabWidget* tabs{};
    std::array<std::array<SideWidgets, Sides>, Players> side_widgets{};
    std::array<std::array<Common::Input::MouseSlotConfig, Sides>, Players> original_configs{};
    std::array<std::array<Common::Input::MouseSlotConfig, Sides>, Players> draft_configs{};
    QTimer* preview_timer{};
    bool binding_active{false};
    std::size_t binding_player{0};
    std::size_t binding_side{0};
    bool raw_was_running_before{false};
    bool accepted_changes{false};
    std::shared_ptr<std::mutex> callback_mutex;
    std::shared_ptr<bool> callback_alive;
};
