// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>
#include <mutex>

#include <QWidget>

#include "common/common_types.h"
#include "common/galaxy_mouse.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QSlider;
class QSpinBox;
class QTimer;

class ConfigureGalaxyMouse final : public QWidget {
    Q_OBJECT

public:
    explicit ConfigureGalaxyMouse(u64 title_id_, QWidget* parent = nullptr);
    ~ConfigureGalaxyMouse() override;

    static bool HasContent(u64 title_id);

    void ApplyConfiguration();

private:
    void BuildUi();
    void LoadFromConfig(Common::Input::GalaxyMouseConfig cfg);
    Common::Input::GalaxyMouseConfig ReadFromUi() const;
    void LiveSync();
    void BeginBind(Common::Input::GalaxySwapTarget target);
    void RefreshHardwareBadges();
    void CopyToOtherGalaxyTitle();
    void ResetDefaults();

    u64 title_id;
    bool binding_active{false};
    bool loading_ui{false};
    bool accepted_changes{false};
    Common::Input::GalaxyMouseConfig original_config{};
    Common::Input::GalaxyMouseConfig draft{};
    std::shared_ptr<std::mutex> callback_mutex;
    std::shared_ptr<bool> callback_alive;

    QComboBox* routing_combo{};
    QLabel* p1_dev_label{};
    QPushButton* p1_bind_btn{};
    QPushButton* p1_clear_btn{};
    QLabel* p2_dev_label{};
    QPushButton* p2_bind_btn{};
    QPushButton* p2_clear_btn{};
    QSpinBox* p2_sens_spin{};
    QCheckBox* either_recenter_check{};

    QSpinBox* jc2_sens_spin{};
    QSpinBox* pc_sens_spin{};
    QSpinBox* sens_x_spin{};
    QSpinBox* sens_y_spin{};
    QCheckBox* inv_x_check{};
    QCheckBox* inv_y_check{};
    QCheckBox* aspect_lock_check{};
    QDoubleSpinBox* deadzone_spin{};
    QDoubleSpinBox* max_yaw_spin{};
    QDoubleSpinBox* max_pitch_spin{};
    QDoubleSpinBox* margin_x_spin{};
    QDoubleSpinBox* margin_y_spin{};
    QSpinBox* recenter_ms_spin{};
    QCheckBox* auto_recenter_check{};
    QCheckBox* handheld_touch_check{};

    QComboBox* preset_combo{};
    QCheckBox* swap_js_check{};
    QCheckBox* three_btn_check{};
    QComboBox* mouse5_combo{};
    QComboBox* gl_combo{};
    QComboBox* gr_combo{};

    QSpinBox* slerp_ms_spin{};
    QSpinBox* liftoff_ms_spin{};
    QSpinBox* debounce_ms_spin{};
    QCheckBox* left_jc_imu_check{};
    QCheckBox* left_jc_inv_roll_check{};
    QCheckBox* left_jc_inv_pitch_check{};

    QCheckBox* desk_mode_check{};
    QDoubleSpinBox* desk_lo_spin{};
    QDoubleSpinBox* desk_hi_spin{};
    QCheckBox* fold_r2l_check{};
    QCheckBox* follow_either_check{};
    QSpinBox* p1_gain_spin{};
    QSpinBox* p2_gain_spin{};
    QSpinBox* low_trim_spin{};
    QSpinBox* high_trim_spin{};
    QCheckBox* low_bat_throttle_check{};

    QCheckBox* led_flash_check{};
    QCheckBox* chime_bind_check{};
    QCheckBox* chime_swap_check{};
    QCheckBox* overlay_check{};
    QCheckBox* toast_check{};
    QLabel* battery_label{};
    QLabel* status_warn_label{};
    QTimer* hw_timer{};
};
