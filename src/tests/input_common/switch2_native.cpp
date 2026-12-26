// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#ifdef ENABLE_SW2_NATIVE_CONTROLLERS

#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "common/joycon2_mouse.h"
#include "hid_core/hid_types.h"
#include "input_common/drivers/switch2_dsp.h"
#include "sw2_input_bridge.h"

namespace {

Sw2ControllerRegistration MakeTestReg(uint64_t key, uint32_t kind, uint16_t pid,
                                      uint32_t transport, float ci_ms = 15.0f) {
    Sw2ControllerRegistration reg{};
    reg.device_key = key;
    reg.vendor_id = SW2_NINTENDO_VID;
    reg.product_id = pid;
    reg.kind = kind;
    reg.transport = transport;
    reg.ci_ms = ci_ms;
    reg.conn_latency = 0;
    reg.has_rumble_handle = 1;
    reg.primary_cal = {2048, 2048, 1400, 1400, 1400, 1400, 1, {0, 0, 0}};
    reg.secondary_cal = {2048, 2048, 1400, 1400, 1400, 1400, 1, {0, 0, 0}};
    return reg;
}

}

TEST_CASE("Switch2Native: BLE vs USB Pro 2 button parity (including C, GL, GR)",
          "[input_common][switch2]") {
    CHECK(sw2_bridge_abi_version() == SW2_BRIDGE_ABI_VERSION);
    CHECK(sw2_bridge_pro2_report09_buttons(0x02, 0x20, 0x1C) ==
          (SW2_BTN_A | SW2_BTN_ZL | SW2_BTN_C | SW2_BTN_GL | SW2_BTN_GR));
}

TEST_CASE("Switch2Native: 40-bit HD Rumble 2 encoder frequency clamp & noise floor",
          "[input_common][switch2]") {
    std::array<uint8_t, 5> f_silent{};
    sw2_bridge_encode_hd_rumble2_frame(0.0005f, 160.0f, 0.0008f, 320.0f, 2, 1.0f, f_silent.data());
    const uint64_t w_silent =
        static_cast<uint64_t>(f_silent[0]) | (static_cast<uint64_t>(f_silent[1]) << 8) |
        (static_cast<uint64_t>(f_silent[2]) << 16) | (static_cast<uint64_t>(f_silent[3]) << 24) |
        (static_cast<uint64_t>(f_silent[4]) << 32);
    CHECK(((w_silent >> 10) & 0x3FFu) == 0u);
    CHECK(((w_silent >> 30) & 0x3FFu) == 0u);

    std::array<uint8_t, 5> f_clamp{};
    sw2_bridge_encode_hd_rumble2_frame(0.8f, 160.0f, 0.8f, 7048.0f, 2, 1.0f, f_clamp.data());
    const uint64_t w_clamp =
        static_cast<uint64_t>(f_clamp[0]) | (static_cast<uint64_t>(f_clamp[1]) << 8) |
        (static_cast<uint64_t>(f_clamp[2]) << 16) | (static_cast<uint64_t>(f_clamp[3]) << 24) |
        (static_cast<uint64_t>(f_clamp[4]) << 32);
    CHECK((w_clamp & 0x3FFu) == 385u);
    CHECK(((w_clamp >> 20) & 0x3FFu) == 812u);
    const uint32_t lf_amp = static_cast<uint32_t>((w_clamp >> 10) & 0x3FFu);
    const uint32_t hf_amp = static_cast<uint32_t>((w_clamp >> 30) & 0x3FFu);
    CHECK(lf_amp + hf_amp <= 1002u);

    std::array<uint8_t, 5> f_boost{};
    sw2_bridge_encode_hd_rumble2_frame(0.05f, 160.0f, 0.0f, 320.0f, 2, 1.0f, f_boost.data());
    const uint64_t w_boost =
        static_cast<uint64_t>(f_boost[0]) | (static_cast<uint64_t>(f_boost[1]) << 8) |
        (static_cast<uint64_t>(f_boost[2]) << 16) | (static_cast<uint64_t>(f_boost[3]) << 24) |
        (static_cast<uint64_t>(f_boost[4]) << 32);
    const uint32_t subtle_lf = static_cast<uint32_t>((w_boost >> 10) & 0x3FFu);
    CHECK(subtle_lf >= 300u);
    CHECK(subtle_lf <= 450u);
}

TEST_CASE("Switch2Native: 30s dual Joy-Con 2 steady 0x70 3-slot delivery & rolling Hz",
          "[input_common][switch2]") {
    const auto reg_l = MakeTestReg(0x990000000001ULL, SW2_KIND_JOYCON2_LEFT, SW2_PID_JOYCON2_LEFT,
                                   SW2_TRANSPORT_BLE, 15.0f);
    const auto reg_r = MakeTestReg(0x990000000002ULL, SW2_KIND_JOYCON2_RIGHT, SW2_PID_JOYCON2_RIGHT,
                                   SW2_TRANSPORT_BLE, 15.0f);
    const int32_t slot_l_i = sw2_bridge_register_device(&reg_l);
    const int32_t slot_r_i = sw2_bridge_register_device(&reg_r);
    REQUIRE(slot_l_i >= 0);
    REQUIRE(slot_r_i >= 0);
    const uint32_t slot_l = static_cast<uint32_t>(slot_l_i);
    const uint32_t slot_r = static_cast<uint32_t>(slot_r_i);
    sw2_bridge_reset_rumble_diagnostics(slot_l);
    sw2_bridge_reset_rumble_diagnostics(slot_r);

    sw2_bridge_set_test_mode(true);
    std::array<uint8_t, 63> rx_rpt{};
    std::array<uint8_t, SW2_USB_PRO2_RUMBLE_SIZE> pkt_l{};
    std::array<uint8_t, SW2_USB_PRO2_RUMBLE_SIZE> pkt_r{};
    uint8_t exp_seq_l = 0;
    uint8_t exp_seq_r = 0;

    for (uint64_t tick = 0; tick < 2000; ++tick) {
        const uint64_t t_us = (tick + 1) * 15'000ULL;
        REQUIRE(sw2_bridge_ingest_report(slot_l, 0x05, rx_rpt.data(), rx_rpt.size(), t_us));
        REQUIRE(sw2_bridge_ingest_report(slot_r, 0x05, rx_rpt.data(), rx_rpt.size(), t_us));

        const float amp = 0.45f + 0.35f * std::sin(static_cast<float>(tick) * 0.05f);
        const float freq = 100.0f + 200.0f * (static_cast<float>(tick) / 2000.0f);
        REQUIRE(sw2_bridge_submit_test_vibration(slot_l, SW2_RUMBLE_SIDE_LEFT, amp, freq,
                                                 amp * 0.5f, freq * 2.0f, 2, 1.0f, t_us));
        REQUIRE(sw2_bridge_submit_test_vibration(slot_r, SW2_RUMBLE_SIDE_RIGHT, amp, freq,
                                                 amp * 0.5f, freq * 2.0f, 2, 1.0f, t_us));
        REQUIRE(sw2_bridge_submit_vibration(slot_l, SW2_RUMBLE_SIDE_LEFT, 0.0f, 160.0f, 0.0f,
                                            320.0f, 0, 1.0f, t_us + 100));

        bool act_l = false, neu_l = false, act_r = false, neu_r = false;
        const size_t len_l = sw2_bridge_build_rumble_packet(slot_l, t_us + 200, pkt_l.data(),
                                                            pkt_l.size(), &act_l, &neu_l);
        const size_t len_r = sw2_bridge_build_rumble_packet(slot_r, t_us + 200, pkt_r.data(),
                                                            pkt_r.size(), &act_r, &neu_r);
        REQUIRE(len_l == SW2_BLE_JC2_RUMBLE_SIZE);
        REQUIRE(len_r == SW2_BLE_JC2_RUMBLE_SIZE);
        REQUIRE(act_l);
        REQUIRE(!neu_l);
        REQUIRE(act_r);
        REQUIRE(!neu_r);
        REQUIRE(pkt_l[0] == 0x00u);
        REQUIRE(pkt_l[1] == (0x70u | exp_seq_l));
        REQUIRE(pkt_r[1] == (0x70u | exp_seq_r));
        exp_seq_l = static_cast<uint8_t>((exp_seq_l + 1u) & 0x0Fu);
        exp_seq_r = static_cast<uint8_t>((exp_seq_r + 1u) & 0x0Fu);
        sw2_bridge_record_rumble_tx(slot_l, true, 30, pkt_l.data(), len_l, neu_l);
        sw2_bridge_record_rumble_tx(slot_r, true, 30, pkt_r.data(), len_r, neu_r);
    }
    sw2_bridge_set_test_mode(false);

    const uint64_t burst_t = 2000ULL * 15'000ULL + 95'000ULL;
    for (uint64_t b = 0; b < 6; ++b) {
        REQUIRE(sw2_bridge_ingest_report(slot_l, 0x05, rx_rpt.data(), rx_rpt.size(),
                                         burst_t + b * 200ULL));
    }
    CHECK(sw2_bridge_recommended_ble_pace_us(slot_l, burst_t + 2'000ULL) == 15'000u);

    Sw2RumbleDiagnostics diag_l{};
    Sw2RumbleDiagnostics diag_r{};
    REQUIRE(sw2_bridge_get_rumble_diagnostics(slot_l, &diag_l));
    REQUIRE(sw2_bridge_get_rumble_diagnostics(slot_r, &diag_r));
    CHECK(diag_l.packets_sent == 2000u);
    CHECK(diag_r.packets_sent == 2000u);
    CHECK(diag_l.packets_dedup_skipped == 0u);
    CHECK(diag_l.packets_rx_paused == 0u);
    CHECK(diag_l.neutral_interleaved == 0u);
    CHECK(diag_r.neutral_interleaved == 0u);
    CHECK(diag_l.packets_dropped == 0u);
    CHECK(diag_r.packets_dropped == 0u);
    CHECK(diag_l.polling_hz < 120.0f);
    CHECK(diag_l.burst_count == 1u);
    CHECK(diag_r.burst_count == 0u);

    sw2_bridge_unregister_device(slot_l);
    sw2_bridge_unregister_device(slot_r);
}

TEST_CASE("Switch2Native: NSO GameCube 057E:2073 power-off guard & 1s idle watchdog",
          "[input_common][switch2]") {
    const auto reg_gc = MakeTestReg(0x990000002073ULL, SW2_KIND_NSO_GAMECUBE,
                                    SW2_PID_NSO_GAMECUBE, SW2_TRANSPORT_BLE, 15.0f);
    const int32_t slot_gc_i = sw2_bridge_register_device(&reg_gc);
    REQUIRE(slot_gc_i >= 0);
    const uint32_t slot_gc = static_cast<uint32_t>(slot_gc_i);
    REQUIRE(sw2_bridge_submit_vibration(slot_gc, SW2_RUMBLE_SIDE_BOTH, 0.8f, 160.0f, 0.8f, 320.0f,
                                        2, 1.0f, 100'000ULL));
    bool prio = true;
    CHECK(!sw2_bridge_has_rumble_work(slot_gc, &prio));
    std::array<uint8_t, SW2_USB_PRO2_RUMBLE_SIZE> pkt{};
    bool act = true, neu = false;
    CHECK(sw2_bridge_build_rumble_packet(slot_gc, 115'000ULL, pkt.data(), pkt.size(), &act, &neu) ==
          0u);
    sw2_bridge_unregister_device(slot_gc);

    const auto reg_l = MakeTestReg(0x990000002067ULL, SW2_KIND_JOYCON2_LEFT,
                                   SW2_PID_JOYCON2_LEFT, SW2_TRANSPORT_BLE, 15.0f);
    const int32_t slot_l_i = sw2_bridge_register_device(&reg_l);
    REQUIRE(slot_l_i >= 0);
    const uint32_t slot_l = static_cast<uint32_t>(slot_l_i);
    REQUIRE(sw2_bridge_submit_vibration(slot_l, SW2_RUMBLE_SIDE_LEFT, 0.6f, 160.0f, 0.4f, 320.0f,
                                        2, 1.0f, 100'000ULL));
    REQUIRE(sw2_bridge_build_rumble_packet(slot_l, 115'000ULL, pkt.data(), pkt.size(), &act,
                                           &neu) == SW2_BLE_JC2_RUMBLE_SIZE);
    CHECK(act);
    CHECK(!neu);

    for (uint64_t i = 0; i < 3; ++i) {
        CHECK(sw2_bridge_build_rumble_packet(slot_l, 1'200'000ULL + i * 15'000ULL, pkt.data(),
                                             pkt.size(), &act, &neu) == SW2_BLE_JC2_RUMBLE_SIZE);
        CHECK(!act);
        CHECK(neu);
    }
    CHECK(sw2_bridge_build_rumble_packet(slot_l, 1'260'000ULL, pkt.data(), pkt.size(), &act,
                                         &neu) == 0u);
    sw2_bridge_unregister_device(slot_l);
}

TEST_CASE("Switch2Native: JoyCon2MouseHub dual-side delta accumulation, lift-off & sensitivity",
          "[hid_core][switch2][mouse]") {
    auto& hub = Common::Input::JoyCon2MouseHub::Instance();
    hub.SetConnected(0, 0, false);
    hub.SetConnected(0, 1, false);
    hub.SetSensorEnabled(true);
    hub.SetSensitivityPercent(100);
    CHECK(!hub.HasAnyConnectedSensor(0));
    CHECK(hub.IsSensorEnabled());
    CHECK(hub.GetSensitivityPercent() == 100);

    hub.SetSensitivityPercent(0);
    CHECK(hub.GetSensitivityPercent() == 1);
    hub.SetSensitivityPercent(1500);
    CHECK(hub.GetSensitivityPercent() == 1000);
    hub.SetSensitivityPercent(100);

    hub.ReportSample(0, 0, 12, -8, 120, 40, true, 0x01u);
    hub.ReportSample(0, 0, 4, 2, 125, 42, true, 0x01u);
    hub.ReportSample(0, 0, 99, 99, 10, 5, false, 0x00u);
    hub.ReportSample(0, 1, -20, 15, 130, 50, true, 0x02u);

    CHECK(hub.HasAnyConnectedSensor(0));
    CHECK(hub.GetLastActiveSide(0) == 1);

    const auto left = hub.Consume(0, 0);
    CHECK(left.connected);
    CHECK(!left.on_surface);
    CHECK(left.delta_x == 16);
    CHECK(left.delta_y == -6);
    CHECK(left.sample_seq >= 3u);

    const auto left_after = hub.Consume(0, 0);
    CHECK(left_after.delta_x == 0);
    CHECK(left_after.delta_y == 0);

    const auto right = hub.Consume(0, 1);
    CHECK(right.connected);
    CHECK(right.on_surface);
    CHECK(right.delta_x == -20);
    CHECK(right.delta_y == 15);
    CHECK(right.buttons == 0x02u);

    hub.SetConnected(0, 0, false);
    hub.SetConnected(0, 1, false);
    CHECK(!hub.HasAnyConnectedSensor(0));
    const auto cleared = hub.Consume(0, 1);
    CHECK(!cleared.connected);
    CHECK(!cleared.on_surface);
}

TEST_CASE("Switch2Native: Optical mouse stabilizer, 1000 Hz interpolation, lift-off & hybrid mode",
          "[input_common][switch2][mouse]") {
    using namespace InputCommon;
    Sw2OpticalMouseFilter filter;
    Sw2OpticalConfig cfg{};
    cfg.enabled = true;
    cfg.mode = Sw2MouseMode::AutoSurface;
    cfg.stabilizer = Sw2MouseStabilizer::Raw;
    cfg.smoothing_1000hz = false;
    cfg.liftoff_threshold = 1000;
    cfg.sensitivity_scale = 1.0f;

    auto first = filter.ProcessRaw(32760, -10, 120, 400, true, false, 10'000ULL, cfg);
    CHECK(first.active);
    CHECK(first.on_surface);
    CHECK(first.dx == 0);
    CHECK(first.dy == 0);

    auto wrapped = filter.ProcessRaw(-32760, 10, 120, 400, true, false, 25'000ULL, cfg);
    CHECK(wrapped.on_surface);
    CHECK(wrapped.dx == 16);
    CHECK(wrapped.dy == 20);

    auto lifted = filter.ProcessRaw(-32700, 50, 10, 1500, true, false, 40'000ULL, cfg);
    CHECK(!lifted.on_surface);
    CHECK(lifted.dx == 0);
    CHECK(lifted.dy == 0);

    auto reland = filter.ProcessRaw(-32600, 100, 120, 400, true, false, 55'000ULL, cfg);
    CHECK(reland.on_surface);
    CHECK(reland.dx == 0);
    CHECK(reland.dy == 0);

    Sw2OpticalMouseFilter stable_f;
    Sw2OpticalMouseFilter vstable_f;
    Sw2OpticalConfig c_stable = cfg;
    c_stable.stabilizer = Sw2MouseStabilizer::Stable;
    Sw2OpticalConfig c_vstable = cfg;
    c_vstable.stabilizer = Sw2MouseStabilizer::VStable;
    stable_f.ProcessRaw(0, 0, 120, 300, true, false, 10'000ULL, c_stable);
    vstable_f.ProcessRaw(0, 0, 120, 300, true, false, 10'000ULL, c_vstable);
    const auto out_stable = stable_f.ProcessRaw(20, 0, 120, 300, true, false, 25'000ULL, c_stable);
    const auto out_vstable =
        vstable_f.ProcessRaw(20, 0, 120, 300, true, false, 25'000ULL, c_vstable);
    CHECK(out_stable.dx > out_vstable.dx);

    Sw2OpticalMouseFilter interp_f;
    Sw2OpticalConfig c_interp = cfg;
    c_interp.smoothing_1000hz = true;
    interp_f.ProcessRaw(0, 0, 120, 300, true, false, 10'000ULL, c_interp);
    s32 sum_dx = interp_f.ProcessRaw(30, 0, 120, 300, true, false, 25'000ULL, c_interp).dx;
    for (u64 ms = 1; ms <= 30; ++ms) {
        sum_dx += interp_f.StepInterpolator(25'000ULL + ms * 1'000ULL, c_interp).dx;
    }
    CHECK(sum_dx >= 25);
    CHECK(sum_dx <= 30);

    Sw2OpticalConfig c_hybrid = cfg;
    c_hybrid.mode = Sw2MouseMode::RightHybridOverlay;
    CHECK(!filter.ProcessRaw(100, 100, 120, 300, false, true, 70'000ULL, c_hybrid).active);
    CHECK(!filter.ProcessRaw(100, 100, 120, 300, true, false, 85'000ULL, c_hybrid).active);
    CHECK(filter.ProcessRaw(100, 100, 120, 300, true, true, 100'000ULL, c_hybrid).active);

    CHECK(SensitivityScaleForCycleStep(0) == 0.0f);
    CHECK(SensitivityScaleForCycleStep(1) == 0.50f);
    CHECK(SensitivityScaleForCycleStep(2) == 1.00f);
    CHECK(SensitivityScaleForCycleStep(3) == 1.75f);
}

TEST_CASE("Switch2Native: 9-Axis/6-Axis gyro, Horizon Lock, Soft Deadzone, DJG & calibration",
          "[input_common][switch2][gyro]") {
    using namespace InputCommon;
    Sw2GyroProcessor proc;
    Sw2GyroCalibration gcal{};
    gcal.bias_dps = {2.0f, -1.0f, 0.5f};
    proc.SetGyroCalibration(gcal);

    Sw2GyroConfig cfg{};
    cfg.mode = Sw2GyroMode::SixAxisOnly;
    cfg.horizon_lock = false;
    cfg.soft_deadzone_dps = 1.0f;

    Sw2MotionSample raw{};
    raw.accel_z = 1.0f;
    raw.gyro_x = 2.5f / 360.0f;
    raw.gyro_y = -1.0f / 360.0f;
    raw.gyro_z = 5.5f / 360.0f;
    raw.delta_us = 15'000ULL;

    const auto s6 = proc.Process(raw, 0, 0, 0, false, cfg);
    CHECK(std::abs(s6.gyro_x) < 1e-5f);
    CHECK(std::abs(s6.gyro_y) < 1e-5f);
    CHECK(std::abs(s6.gyro_z * 360.0f - 4.0f) < 0.05f);

    cfg.mode = Sw2GyroMode::NineAxisAssist;
    cfg.soft_deadzone_dps = 0.0f;
    Sw2MotionSample flat{};
    flat.accel_z = 1.0f;
    flat.delta_us = 15'000ULL;
    for (int i = 0; i < 80; ++i) {
        proc.Process(flat, 200, 0, 0, true, cfg);
    }
    CHECK(proc.GetMagConfidence() > 0.5f);
    proc.Process(flat, 900, 0, 0, true, cfg);
    CHECK(proc.GetMagConfidence() == 0.0f);

    cfg.horizon_lock = true;
    Sw2MotionSample roll_in{};
    roll_in.accel_z = 1.0f;
    roll_in.gyro_y = 40.0f / 360.0f;
    roll_in.gyro_z = 15.0f / 360.0f;
    roll_in.delta_us = 15'000ULL;
    const auto hl = proc.Process(roll_in, 0, 0, 0, false, cfg);
    CHECK(std::abs(hl.gyro_y) < 1e-4f);

    CHECK(Sw2DjgFusion::FuseAxis(10.0f, -8.0f, 1.0f) == 10.0f);
    CHECK(Sw2DjgFusion::FuseAxis(10.0f, 25.0f, 1.0f) == 20.0f);
    CHECK(Sw2DjgFusion::FuseAxis(-10.0f, -6.0f, 1.0f) == -16.0f);

    Sw2DjgFusion djg;
    Sw2DjgConfig dcfg{};
    dcfg.enabled = true;
    dcfg.dominant_side = Sw2DjgDominantSide::Right;
    dcfg.trigger_action = Sw2DjgTriggerAction::SingleSideToggle;
    Sw2MotionSample ml{};
    ml.gyro_z = 0.25f;
    Sw2MotionSample mr{};
    mr.gyro_z = 0.50f;
    CHECK(std::abs(djg.Fuse(ml, true, mr, true, dcfg).gyro_z - 0.75f) < 1e-5f);
    djg.HandleTrigger(false, true, dcfg);
    CHECK(!djg.IsRightActive());
    CHECK(std::abs(djg.Fuse(ml, true, mr, true, dcfg).gyro_z - 0.25f) < 1e-5f);

    dcfg.trigger_action = Sw2DjgTriggerAction::SwitchDominantSide;
    djg.HandleTrigger(false, true, dcfg);
    CHECK(dcfg.dominant_side == Sw2DjgDominantSide::Left);
    CHECK(djg.IsLeftActive());
    CHECK(djg.IsRightActive());

    const std::string gser = SerializeGyroCalibration(gcal);
    Sw2GyroCalibration gparsed{};
    REQUIRE(ParseGyroCalibration(gser, gparsed));
    CHECK(std::abs(gparsed.bias_dps[0] - 2.0f) < 1e-3f);

    Sw2MagCalibration mcal{{10.0f, -20.0f, 5.0f}, {1.05f, 0.95f, 1.00f}, true};
    const std::string mser = SerializeMagCalibration(mcal);
    Sw2MagCalibration mparsed{};
    REQUIRE(ParseMagCalibration(mser, mparsed));
    CHECK(mparsed.valid);
    CHECK(std::abs(mparsed.offset[1] - (-20.0f)) < 1e-2f);
}

TEST_CASE("Switch2Native: GL/GR/C programmable remapping, chords, presets & mouse-mode rumble",
          "[input_common][switch2][remap]") {
    using namespace InputCommon;
    Sw2ExtraButtonMapper mapper;
    auto cfg = Sw2ExtraButtonMapper::ConfigForPreset(Sw2ButtonPreset::Shooter);
    const auto r1 = mapper.Apply(SW2_BTN_GL | SW2_BTN_GR | SW2_BTN_C, false, cfg);
    CHECK((r1.output_buttons & SW2_BTN_B) != 0);
    CHECK((r1.output_buttons & SW2_BTN_R_STICK) != 0);
    CHECK((r1.output_buttons & SW2_BTN_GL) == 0);
    CHECK(r1.mouse_sens_cycle_edge);

    cfg.gl_action = Sw2ExtraButtonAction::CustomChord;
    cfg.gl_chord_mask = SW2_BTN_L | SW2_BTN_R;
    cfg.c_action = Sw2ExtraButtonAction::MouseRightOverlayToggle;
    mapper.Reset();
    const auto r2 = mapper.Apply(SW2_BTN_GL | SW2_BTN_C, false, cfg);
    CHECK((r2.output_buttons & (SW2_BTN_L | SW2_BTN_R)) == (SW2_BTN_L | SW2_BTN_R));
    CHECK(r2.mouse_right_overlay_edge);

    const auto reg_r = MakeTestReg(0x990000004444ULL, SW2_KIND_JOYCON2_RIGHT,
                                   SW2_PID_JOYCON2_RIGHT, SW2_TRANSPORT_BLE, 15.0f);
    const int32_t slot_i = sw2_bridge_register_device(&reg_r);
    REQUIRE(slot_i >= 0);
    const uint32_t slot = static_cast<uint32_t>(slot_i);
    REQUIRE(sw2_bridge_submit_vibration(slot, SW2_RUMBLE_SIDE_RIGHT, 0.5f, 160.0f, 0.3f, 320.0f, 2,
                                        1.0f, 100'000ULL));
    Common::Input::JoyCon2MouseHub::Instance().ReportSample(0, 1, 14, -8, 120, 350, true, 0x01u);
    std::array<uint8_t, SW2_USB_PRO2_RUMBLE_SIZE> pkt{};
    bool act = false;
    bool neu = false;
    const size_t len = sw2_bridge_build_rumble_packet(slot, 115'000ULL, pkt.data(), pkt.size(),
                                                      &act, &neu);
    CHECK(len == SW2_BLE_JC2_RUMBLE_SIZE);
    CHECK(act);
    CHECK(!neu);
    CHECK((pkt[1] & 0xF0u) == 0x70u);
    Common::Input::JoyCon2MouseHub::Instance().SetConnected(0, 1, false);
    sw2_bridge_unregister_device(slot);
}

TEST_CASE("Switch2Native: WinUSB 133 Hz HCI, sleep cmd, link telemetry, combos & 6-pad scaling",
          "[input_common][switch2][polish]") {
    using namespace InputCommon;
    char reason[192]{};
    CHECK(sw2_bridge_classify_winusb_dongle(0x0A12u, 0x0001u, reason, sizeof(reason)));
    CHECK(!sw2_bridge_classify_winusb_dongle(0x8087u, 0x0033u, reason, sizeof(reason)));
    CHECK(!sw2_bridge_classify_winusb_dongle(0x2357u, 0x0604u, reason, sizeof(reason)));
    CHECK(!sw2_bridge_classify_winusb_dongle(0x0BDAu, 0x8771u, reason, sizeof(reason)));
    CHECK(!sw2_bridge_classify_winusb_dongle(0x33FAu, 0x0001u, reason, sizeof(reason)));

    std::array<uint8_t, 32> hci_conn{};
    REQUIRE(sw2_bridge_build_le_create_conn_133hz(0x112233445566ULL, true, hci_conn.data(),
                                                  hci_conn.size()) == 28u);
    CHECK(hci_conn[0] == 0x0Du);
    CHECK(hci_conn[1] == 0x20u);
    CHECK(hci_conn[16] == 0x06u);
    CHECK(hci_conn[17] == 0x00u);

    std::array<uint8_t, 16> sleep_cmd{};
    REQUIRE(sw2_bridge_build_sleep_command(sleep_cmd.data(), sleep_cmd.size()) == 9u);
    CHECK(sleep_cmd[0] == 0x01u);
    CHECK(sleep_cmd[1] == 0x91u);
    CHECK(sleep_cmd[2] == 0x01u);
    CHECK(sleep_cmd[3] == 0x06u);

    const auto reg_hci = MakeTestReg(0x990000005501ULL, SW2_KIND_PRO_CONTROLLER2,
                                     SW2_PID_PRO_CONTROLLER2, SW2_TRANSPORT_BLE_WINUSB_HCI, 7.5f);
    const auto reg_winrt = MakeTestReg(0x990000005502ULL, SW2_KIND_PRO_CONTROLLER2,
                                       SW2_PID_PRO_CONTROLLER2, SW2_TRANSPORT_BLE, 15.0f);
    const int32_t s_hci = sw2_bridge_register_device(&reg_hci);
    const int32_t s_winrt = sw2_bridge_register_device(&reg_winrt);
    REQUIRE(s_hci >= 0);
    REQUIRE(s_winrt >= 0);
    CHECK(sw2_bridge_recommended_ble_pace_us(static_cast<uint32_t>(s_hci), 100'000ULL) == 8'000u);
    CHECK(sw2_bridge_recommended_ble_pace_us(static_cast<uint32_t>(s_winrt), 100'000ULL) ==
          15'000u);
    sw2_bridge_unregister_device(static_cast<uint32_t>(s_hci));
    sw2_bridge_unregister_device(static_cast<uint32_t>(s_winrt));

    std::array<uint32_t, 6> six_slots{};
    const std::array<std::pair<uint32_t, uint16_t>, 6> fleet{{
        {SW2_KIND_JOYCON2_LEFT, SW2_PID_JOYCON2_LEFT},
        {SW2_KIND_JOYCON2_RIGHT, SW2_PID_JOYCON2_RIGHT},
        {SW2_KIND_JOYCON2_LEFT, SW2_PID_JOYCON2_LEFT},
        {SW2_KIND_JOYCON2_RIGHT, SW2_PID_JOYCON2_RIGHT},
        {SW2_KIND_PRO_CONTROLLER2, SW2_PID_PRO_CONTROLLER2},
        {SW2_KIND_PRO_CONTROLLER2, SW2_PID_PRO_CONTROLLER2},
    }};
    for (size_t i = 0; i < fleet.size(); ++i) {
        const auto r = MakeTestReg(0x990000006000ULL + i, fleet[i].first, fleet[i].second,
                                   SW2_TRANSPORT_BLE, 15.0f);
        const int32_t sl = sw2_bridge_register_device(&r);
        REQUIRE(sl >= 0);
        six_slots[i] = static_cast<uint32_t>(sl);
    }
    CHECK(sw2_bridge_active_slot_count() >= 6u);
    for (uint32_t sl : six_slots) {
        sw2_bridge_unregister_device(sl);
    }

    Sw2LinkStats stats;
    for (u64 i = 0; i < 70; ++i) {
        stats.RecordReport(1'000'000ULL + i * 15'000ULL);
    }
    stats.RecordReport(1'000'000ULL + 70ULL * 15'000ULL + 75'000ULL);
    const auto tel = stats.Read(1'000'000ULL + 70ULL * 15'000ULL + 80'000ULL);
    CHECK(tel.avg_gap_ms >= 14.0f);
    CHECK(tel.worst_gap_ms >= 74.0f);
    CHECK(tel.stalls_per_min == 1u);

    Sw2PairComboDetector combo;
    CHECK(combo.Update(SW2_BTN_SL_L | SW2_BTN_SR_L, true, false, false, 100'000ULL) ==
          Sw2PairComboEvent::None);
    CHECK(combo.Update(SW2_BTN_SL_L | SW2_BTN_SR_L, true, false, false, 600'000ULL) ==
          Sw2PairComboEvent::SidewaysSingle);
    CHECK(combo.Update(SW2_BTN_L, true, false, true, 700'000ULL) == Sw2PairComboEvent::None);
    CHECK(combo.Update(SW2_BTN_L, true, false, true, 1'200'000ULL) == Sw2PairComboEvent::DualPair);
    Sw2PairComboDetector pro_combo;
    CHECK(pro_combo.Update(SW2_BTN_L | SW2_BTN_R, false, false, false, 100'000ULL) ==
          Sw2PairComboEvent::None);
    CHECK(pro_combo.Update(SW2_BTN_L | SW2_BTN_R, false, false, false, 600'000ULL) ==
          Sw2PairComboEvent::ProFullKey);
}

TEST_CASE("Switch2Native: BLE Scanner Auto-Stop, MouseHandOverride & Charging Grip GL/GR",
          "[input_common][switch2][postpatch]") {
    using namespace Common::Input;
    using namespace InputCommon;

    sw2_bridge_reset_scanner_for_test(1'000'000ULL);
    sw2_set_scan_mode(SW2_SCAN_MODE_AUTO_STOP);
    sw2_bridge_notify_scan_startup(1'000'000ULL);
    CHECK(sw2_bridge_poll_scan_wanted(1'000'000ULL));
    CHECK(sw2_is_scanning());
    CHECK(!sw2_bridge_poll_scan_wanted(46'000'000ULL));
    CHECK(!sw2_is_scanning());

    sw2_bridge_notify_scan_startup(50'000'000ULL);
    const auto reg_l = MakeTestReg(0x990000007701ULL, SW2_KIND_JOYCON2_LEFT, SW2_PID_JOYCON2_LEFT,
                                   SW2_TRANSPORT_BLE, 15.0f);
    const auto reg_r = MakeTestReg(0x990000007702ULL, SW2_KIND_JOYCON2_RIGHT, SW2_PID_JOYCON2_RIGHT,
                                   SW2_TRANSPORT_BLE, 15.0f);
    const uint32_t slot_l = static_cast<uint32_t>(sw2_bridge_register_device(&reg_l));
    CHECK(sw2_is_scanning());
    sw2_set_scan_mode(SW2_SCAN_MODE_ALWAYS_SCAN);
    sw2_set_scan_mode(SW2_SCAN_MODE_AUTO_STOP);
    CHECK(sw2_is_scanning());
    const uint32_t slot_r = static_cast<uint32_t>(sw2_bridge_register_device(&reg_r));
    CHECK(!sw2_is_scanning());

    sw2_bridge_unregister_device(slot_r);
    CHECK(sw2_is_scanning());
    CHECK(sw2_get_scan_reason() == SW2_SCAN_REASON_RECOVERY);
    const uint32_t slot_r2 = static_cast<uint32_t>(sw2_bridge_register_device(&reg_r));
    CHECK(!sw2_is_scanning());
    CHECK(sw2_bridge_active_slot_count() >= 2u);

    sw2_set_scan_mode(SW2_SCAN_MODE_MANUAL);
    CHECK(!sw2_is_scanning());
    sw2_start_scan(0u, 60'000'000ULL);
    CHECK(sw2_is_scanning());
    CHECK(sw2_bridge_poll_scan_wanted(400'000'000ULL));
    sw2_stop_scan();
    CHECK(!sw2_is_scanning());

    sw2_set_scan_mode(SW2_SCAN_MODE_ALWAYS_SCAN);
    CHECK(sw2_bridge_poll_scan_wanted(90'000'000ULL));
    CHECK(sw2_is_scanning());
    sw2_set_scan_mode(SW2_SCAN_MODE_AUTO_STOP);
    CHECK(!sw2_is_scanning());

    auto& hub = JoyCon2MouseHub::Instance();
    hub.SetHandOverride(MouseHandOverride::Auto);
    hub.SetSensitivityPercent(175);
    CHECK(hub.GetSensitivityPercent() == 175);
    std::array<JoyCon2MouseHub::SensorSnapshot, 2> raw{};
    raw[0] = {.connected = true, .on_surface = true, .delta_x = 11, .delta_y = -5, .buttons = 1u};
    raw[1] = {.connected = true, .on_surface = true, .delta_x = -22, .delta_y = 9, .buttons = 2u};
    std::array<JoyCon2MouseHub::SensorSnapshot, 2> routed{};
    std::size_t merged = 0;

    REQUIRE(JoyCon2MouseHub::ResolveRoutedSnaps(raw, MouseHandOverride::Auto, 1, routed, merged));
    CHECK(routed[0].delta_x == 11);
    CHECK(routed[1].delta_x == -22);
    CHECK(merged == 1u);

    REQUIRE(
        JoyCon2MouseHub::ResolveRoutedSnaps(raw, MouseHandOverride::ForceRight, 0, routed, merged));
    CHECK(routed[0].delta_x == -22);
    CHECK(routed[1].delta_x == -22);
    CHECK(merged == 1u);

    REQUIRE(
        JoyCon2MouseHub::ResolveRoutedSnaps(raw, MouseHandOverride::ForceLeft, 1, routed, merged));
    CHECK(routed[0].delta_x == 11);
    CHECK(routed[1].delta_x == 11);
    CHECK(merged == 0u);

    REQUIRE(JoyCon2MouseHub::ResolveRoutedSnaps(raw, MouseHandOverride::SwapLR, 1, routed, merged));
    CHECK(routed[0].delta_x == -22);
    CHECK(routed[1].delta_x == 11);
    CHECK(merged == 0u);

    CHECK(!JoyCon2MouseHub::ResolveRoutedSnaps(raw, MouseHandOverride::Off, 1, routed, merged));

    REQUIRE(sw2_bridge_submit_vibration(slot_r2, SW2_RUMBLE_SIDE_RIGHT, 0.5f, 160.0f, 0.3f, 320.0f,
                                        2, 1.0f, 40'000'000ULL));
    hub.SetHandOverride(MouseHandOverride::ForceLeft);
    std::array<uint8_t, SW2_USB_PRO2_RUMBLE_SIZE> pkt{};
    bool act = false;
    bool neu = false;
    CHECK(sw2_bridge_build_rumble_packet(slot_r2, 40'015'000ULL, pkt.data(), pkt.size(), &act,
                                         &neu) == SW2_BLE_JC2_RUMBLE_SIZE);
    CHECK(act);
    hub.SetHandOverride(MouseHandOverride::Auto);

    std::array<uint8_t, 12> grip_cmd{};
    REQUIRE(sw2_bridge_build_charging_grip_enable_command(true, grip_cmd.data(), grip_cmd.size()) ==
            12u);
    CHECK(grip_cmd[0] == 0x08u);
    CHECK(grip_cmd[3] == 0x02u);
    CHECK(grip_cmd[8] == 0x01u);

    std::array<uint8_t, 63> rpt_gl{};
    rpt_gl[4] = static_cast<uint8_t>(SW2_BTN_GL & 0xFFu);
    rpt_gl[5] = static_cast<uint8_t>((SW2_BTN_GL >> 8) & 0xFFu);
    rpt_gl[6] = static_cast<uint8_t>((SW2_BTN_GL >> 16) & 0xFFu);
    rpt_gl[7] = static_cast<uint8_t>((SW2_BTN_GL >> 24) & 0xFFu);
    REQUIRE(sw2_bridge_ingest_report(slot_l, 0x05, rpt_gl.data(), rpt_gl.size(), 41'000'000ULL));
    Sw2ControllerSnapshot snap_l{};
    REQUIRE(sw2_bridge_read_snapshot(slot_l, &snap_l));
    CHECK((snap_l.buttons & SW2_BTN_GL) == SW2_BTN_GL);

    Sw2ExtraButtonMapper mapper;
    Sw2ExtraButtonConfig bcfg{};
    bcfg.gl_action = Sw2ExtraButtonAction::BtnA;
    bcfg.gr_action = Sw2ExtraButtonAction::BtnB;
    bcfg.c_action = Sw2ExtraButtonAction::MouseHandOverrideToggle;
    const auto res_l = mapper.Apply(snap_l.buttons | SW2_BTN_C, true, bcfg);
    CHECK((res_l.output_buttons & SW2_BTN_A) == SW2_BTN_A);
    CHECK((res_l.injected_buttons & SW2_BTN_A) == SW2_BTN_A);
    CHECK((res_l.output_buttons & SW2_BTN_GL) == 0u);
    CHECK(res_l.mouse_hand_override_edge);

    const auto reg_pro_usb = MakeTestReg(0x990000007703ULL, SW2_KIND_PRO_CONTROLLER2,
                                         SW2_PID_PRO_CONTROLLER2, SW2_TRANSPORT_USB, 2.0f);
    const uint32_t slot_pro = static_cast<uint32_t>(sw2_bridge_register_device(&reg_pro_usb));
    std::array<uint8_t, 16> rpt09{};
    rpt09[4] = 0x0Cu;
    REQUIRE(sw2_bridge_ingest_report(slot_pro, 0x09, rpt09.data(), rpt09.size(), 41'002'000ULL));
    Sw2ControllerSnapshot snap_pro{};
    REQUIRE(sw2_bridge_read_snapshot(slot_pro, &snap_pro));
    CHECK((snap_pro.buttons & (SW2_BTN_GL | SW2_BTN_GR)) == (SW2_BTN_GL | SW2_BTN_GR));

    sw2_bridge_mark_intentional_sleep(slot_l);
    sw2_bridge_mark_intentional_sleep(slot_r2);
    sw2_bridge_unregister_device(slot_l);
    sw2_bridge_unregister_device(slot_r2);
    sw2_bridge_unregister_device(slot_pro);
}

TEST_CASE("Switch2Native: Weak Boost silence gate & hard Joy-Con 2 450/1023 ceiling at 150%+100%",
          "[input_common][switch2][rumble]") {
    constexpr float kJc2Headroom = 450.0f / 1002.54f;
    auto unpack_amps = [](const std::array<uint8_t, 5>& f) -> std::pair<uint32_t, uint32_t> {
        const uint64_t w = static_cast<uint64_t>(f[0]) | (static_cast<uint64_t>(f[1]) << 8) |
                           (static_cast<uint64_t>(f[2]) << 16) |
                           (static_cast<uint64_t>(f[3]) << 24) |
                           (static_cast<uint64_t>(f[4]) << 32);
        return {static_cast<uint32_t>((w >> 10) & 0x3FFu),
                static_cast<uint32_t>((w >> 30) & 0x3FFu)};
    };

    std::array<uint8_t, 5> f_zero{};
    sw2_bridge_encode_hd_rumble2_frame_ex(0.001f, 160.0f, 0.0005f, 320.0f, 2, kJc2Headroom, 1.5f,
                                          1.0f, f_zero.data());
    auto [z_lf, z_hf] = unpack_amps(f_zero);
    CHECK(z_lf == 0u);
    CHECK(z_hf == 0u);

    std::array<uint8_t, 5> f_base{};
    std::array<uint8_t, 5> f_lifted{};
    sw2_bridge_encode_hd_rumble2_frame_ex(0.05f, 160.0f, 0.0f, 320.0f, 0, kJc2Headroom, 1.0f, 0.0f,
                                          f_base.data());
    sw2_bridge_encode_hd_rumble2_frame_ex(0.05f, 160.0f, 0.0f, 320.0f, 0, kJc2Headroom, 1.0f, 1.0f,
                                          f_lifted.data());
    CHECK(unpack_amps(f_lifted).first > unpack_amps(f_base).first);

    for (int step = 0; step <= 100; ++step) {
        const float amp = static_cast<float>(step) / 100.0f;
        for (int mode : {0, 2}) {
            std::array<uint8_t, 5> f{};
            sw2_bridge_encode_hd_rumble2_frame_ex(amp, 160.0f, amp, 320.0f, mode, kJc2Headroom,
                                                  1.5f, 1.0f, f.data());
            const auto [lf, hf] = unpack_amps(f);
            CHECK(lf + hf <= 450u);
        }
    }

    std::array<uint8_t, 5> f_pro{};
    sw2_bridge_encode_hd_rumble2_frame_ex(1.0f, 160.0f, 1.0f, 320.0f, 2, 1.0f, 1.5f, 1.0f,
                                          f_pro.data());
    const auto [pro_lf, pro_hf] = unpack_amps(f_pro);
    CHECK(pro_lf + pro_hf <= 1002u);
    CHECK(pro_lf + pro_hf > 450u);

    sw2_bridge_set_rumble_weak_boost(1.5f);
    CHECK(sw2_bridge_get_rumble_weak_boost() == 1.0f);
    sw2_bridge_set_rumble_weak_boost(0.0f);
    CHECK(sw2_bridge_get_rumble_weak_boost() == 0.0f);
}

TEST_CASE("Switch2Native: Built-in PC Mouse as Virtual Joy-Con 2 Mouse source routing",
          "[hid_core][switch2][mouse]") {
    using namespace Common::Input;
    auto& hub = JoyCon2MouseHub::Instance();
    hub.SetConnected(0, 0, false);
    hub.SetConnected(0, 1, false);
    hub.SetMouseSource(MouseSource::AutoPhysicalThenPc);
    hub.SetHandOverride(MouseHandOverride::Auto);
    hub.SetPcCaptureEnabled(true);
    hub.SetPcClickMappingEnabled(true);
    hub.SetGameWantsMouse(true);

    CHECK(hub.ShouldUsePcMouse(0));
    CHECK(hub.ShouldAcceptPcInput());

    hub.ReportSample(0, 1, 5, -3, 128, 100, true, 0u);
    CHECK(!hub.ShouldUsePcMouse(0));

    hub.ReportSample(0, 1, 0, 0, 0, 0, false, 0u);
    CHECK(!hub.ShouldUsePcMouse(0));

    hub.SetConnected(0, 1, false);
    CHECK(hub.ShouldUsePcMouse(0));

    hub.SetMouseSource(MouseSource::PhysicalOnly);
    CHECK(!hub.ShouldUsePcMouse(0));
    hub.ReportPcPosition(0.25f, 0.75f, 20, 15, 3u, true);
    CHECK(hub.GetPcButtons() == 0u);

    hub.SetMouseSource(MouseSource::Off);
    CHECK(!hub.ShouldUsePcMouse(0));
    hub.ReportPcDelta(10, 10, 1u, true);
    CHECK(hub.GetPcButtons() == 0u);

    hub.SetMouseSource(MouseSource::PcMouseOnly);
    hub.SetPcClickMappingEnabled(false);
    hub.ReportSample(0, 1, 10, 10, 128, 100, true, 0u);
    CHECK(hub.ShouldUsePcMouse(0));
    hub.ReportPcPosition(0.30f, 0.60f, 14, -9, 3u, true);
    CHECK(hub.GetPcButtons() == 0u);
    const auto pc_noclick = hub.ConsumePcSnapshot();
    CHECK(pc_noclick.connected);
    CHECK(pc_noclick.on_surface);
    CHECK(pc_noclick.buttons == 0u);
    CHECK(pc_noclick.has_abs_pos);
    CHECK(std::abs(pc_noclick.abs_norm_x - 0.30f) < 1e-4f);
    CHECK(std::abs(pc_noclick.abs_norm_y - 0.60f) < 1e-4f);

    hub.SetPcClickMappingEnabled(true);
    hub.ReportPcDelta(14, -9, 1u, true);
    const auto pc_snap = hub.ConsumePcSnapshot();
    CHECK(pc_snap.connected);
    CHECK(pc_snap.on_surface);
    CHECK(pc_snap.delta_x == 14);
    CHECK(pc_snap.delta_y == -9);
    CHECK(pc_snap.quality_mq == 128u);
    CHECK(pc_snap.buttons == 1u);

    f32 wx = 0.0f;
    f32 wy = 0.0f;
    hub.SetPcWasdEnabled(false);
    hub.SetPcWasdKey(1u, true);
    hub.SetPcWasdKey(8u, true);
    CHECK(!hub.GetPcWasdStick(wx, wy));

    hub.SetPcWasdEnabled(true);
    hub.SetPcWasdKey(1u, true);
    hub.SetPcWasdKey(8u, true);
    REQUIRE(hub.GetPcWasdStick(wx, wy));
    CHECK(std::abs(std::sqrt(wx * wx + wy * wy) - 1.0f) < 1e-4f);
    CHECK(wx > 0.7f);
    CHECK(wy > 0.7f);
    hub.ClearPcWasdKeys();
    CHECK(!hub.GetPcWasdStick(wx, wy));
    hub.SetPcWasdEnabled(false);

    std::array<JoyCon2MouseHub::SensorSnapshot, 2> routed{};
    std::size_t merged = 0;
    CHECK(JoyCon2MouseHub::ResolvePcRoutedSnaps(pc_snap, MouseHandOverride::ForceRight, routed,
                                                merged));
    CHECK(merged == 1u);
    CHECK(routed[1].delta_x == 14);

    CHECK(JoyCon2MouseHub::ResolvePcRoutedSnaps(pc_snap, MouseHandOverride::ForceLeft, routed,
                                                merged));
    CHECK(merged == 0u);
    CHECK(routed[0].delta_x == 14);

    hub.SetPcWindowActive(false);
    CHECK(hub.GetPcButtons() == 0u);
    hub.SetConnected(0, 1, false);
    hub.SetMouseSource(MouseSource::AutoPhysicalThenPc);
    hub.SetGameWantsMouse(false);
}

TEST_CASE("Switch2Native: Seamless optical mouse exit on lift-off, upright tilt & stick handoff",
          "[input_common][switch2][mouse_exit]") {
    using namespace InputCommon;
    Sw2OpticalMouseFilter filter;
    Sw2OpticalConfig cfg{};
    cfg.enabled = true;
    cfg.mode = Sw2MouseMode::AutoSurface;
    cfg.stabilizer = Sw2MouseStabilizer::Raw;
    cfg.smoothing_1000hz = false;
    cfg.liftoff_threshold = 1000;
    cfg.sensitivity_scale = 1.0f;

    Sw2OpticalInput upright_in{};
    upright_in.surface_ms = 400;
    upright_in.quality_mq = 120;
    upright_in.has_accel = true;
    upright_in.accel_x = 0.0f;
    upright_in.accel_y = 0.1f;
    upright_in.accel_z = 0.99f;
    upright_in.now_us = 10'000ULL;
    CHECK(!filter.ProcessRaw(upright_in, cfg).active);

    Sw2OpticalInput rail_in = upright_in;
    rail_in.accel_x = 0.98f;
    rail_in.accel_y = 0.0f;
    rail_in.accel_z = 0.15f;
    rail_in.quality_mq = 5;
    rail_in.now_us = 25'000ULL;
    auto entered = filter.ProcessRaw(rail_in, cfg);
    CHECK(entered.active);
    CHECK(entered.on_surface);

    Sw2OpticalInput lift_in = rail_in;
    lift_in.surface_ms = 1250;
    lift_in.now_us = 40'000ULL;
    CHECK(filter.ProcessRaw(lift_in, cfg).active);
    lift_in.now_us = 200'000ULL;
    CHECK(!filter.ProcessRaw(lift_in, cfg).active);

    rail_in.now_us = 220'000ULL;
    CHECK(filter.ProcessRaw(rail_in, cfg).active);
    Sw2OpticalInput tilt_exit = rail_in;
    tilt_exit.accel_x = 0.0f;
    tilt_exit.accel_y = 0.1f;
    tilt_exit.accel_z = 0.99f;
    tilt_exit.now_us = 235'000ULL;
    CHECK(filter.ProcessRaw(tilt_exit, cfg).active);
    tilt_exit.now_us = 400'000ULL;
    CHECK(!filter.ProcessRaw(tilt_exit, cfg).active);

    rail_in.now_us = 420'000ULL;
    CHECK(filter.ProcessRaw(rail_in, cfg).active);
    Sw2OpticalInput stick_exit = rail_in;
    stick_exit.stick_magnitude = 0.6f;
    stick_exit.now_us = 700'000ULL;
    CHECK(!filter.ProcessRaw(stick_exit, cfg).active);
}

TEST_CASE("Switch2Native: NpadStyleTag Joy-Con 2 style bits (JoyDual2/JoyLeft2/JoyRight2)",
          "[hid_core][switch2][style]") {
    Core::HID::NpadStyleTag dual2{Core::HID::NpadStyleSet::JoyDual2};
    CHECK(dual2.SupportsJoyDual());
    CHECK(!dual2.SupportsJoyLeft());
    CHECK(!dual2.SupportsJoyRight());

    Core::HID::NpadStyleTag left2{Core::HID::NpadStyleSet::JoyLeft2};
    CHECK(!left2.SupportsJoyDual());
    CHECK(left2.SupportsJoyLeft());
    CHECK(!left2.SupportsJoyRight());

    Core::HID::NpadStyleTag right2{Core::HID::NpadStyleSet::JoyRight2};
    CHECK(!right2.SupportsJoyDual());
    CHECK(!right2.SupportsJoyLeft());
    CHECK(right2.SupportsJoyRight());
}

#endif
