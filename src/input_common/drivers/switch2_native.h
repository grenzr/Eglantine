// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "common/polyfill_thread.h"
#include "input_common/drivers/switch2_dsp.h"
#include "input_common/drivers/switch2_finder.h"
#include "input_common/input_engine.h"

namespace Sw2Bridge {
class Runtime;
}

namespace InputCommon {

enum class Sw2RumbleTestKind : int {
    LeftSweep = 0,
    RightSweep = 1,
    Pro2Sweep = 2,
    BothSyncSweep = 3,
    Chime1Up = 4,
    ChimeCoin = 5,
    Checkup5Part = 6,
};

struct Sw2DeviceInfo {
    std::uint32_t slot{0};
    std::size_t port{0};
    std::uint32_t kind{0};
    std::uint32_t transport{0};
    std::uint8_t battery_percent{100};
    std::uint8_t charging{0};
    float ci_ms{15.0f};
    float polling_hz{0.0f};
    float avg_gap_ms{0.0f};
    float worst_gap_ms{0.0f};
    std::uint32_t stalls_per_min{0};
    bool on_surface{false};
    bool c_pressed{false};
    std::string name;
};

bool IsSwitch2NativeConnected();
std::string GetSwitch2NativeStatusSummary();
std::vector<Sw2DeviceInfo> GetSwitch2DeviceInfos();
void TriggerSwitch2ActiveScan(std::uint32_t duration_ms = 30000);
void StopSwitch2ActiveScan();
bool IsSwitch2Scanning();
std::uint32_t GetSwitch2ScanReason();
std::uint32_t GetSwitch2ScanRemainingMs();
bool IsSwitch2AdapterAvailable();
bool HasSwitch2StaleOsPairing();
bool RunSwitch2RumbleTest(Sw2RumbleTestKind kind);
bool StartSwitch2FinderTap(std::uint32_t slot);
bool StartSwitch2FinderHold(std::uint32_t slot);
bool StartSwitch2FinderRing(std::uint32_t slot, std::uint32_t duration_ms = 5000);
void StopSwitch2Finder();
bool IsSwitch2FinderActive();
std::uint32_t GetSwitch2FinderTargetSlot();
void StopSwitch2RumbleAll();
void SleepSwitch2Controllers();
std::string GetSwitch2DiagnosticsText();
void StartSwitch2GyroCalibration();
void StartSwitch2MagCalibration();
std::string GetSwitch2CalibrationStatus();
void ApplySwitch2LiveSettings();

class Switch2Native final : public InputEngine {
public:
    explicit Switch2Native(std::string input_engine_);
    ~Switch2Native() override;

    Common::Input::DriverResult SetVibration(
        const PadIdentifier& identifier,
        const Common::Input::VibrationStatus& vibration) override;

    bool IsVibrationEnabled(const PadIdentifier& identifier) override;
    bool IsVibrationStreamed(const PadIdentifier& identifier) override;
    bool HoldsVibration(const PadIdentifier& identifier,
                        Common::Input::VibrationSide side) override;

    std::vector<Common::ParamPackage> GetInputDevices() const override;
    ButtonMapping GetButtonMappingForDevice(const Common::ParamPackage& params) override;
    AnalogMapping GetAnalogMappingForDevice(const Common::ParamPackage& params) override;
    MotionMapping GetMotionMappingForDevice(const Common::ParamPackage& params) override;
    Common::Input::ButtonNames GetUIName(const Common::ParamPackage& params) const override;

    void TriggerActiveScan(std::uint32_t duration_ms = 30000);
    void StopScan();
    bool IsScanning() const;
    std::uint32_t GetScanReason() const;
    std::uint32_t GetScanRemainingMs() const;
    bool IsAdapterAvailable() const;
    bool HasStaleOsPairing() const;
    bool StartRumbleTest(Sw2RumbleTestKind kind);
    bool StartFinderMode(std::uint32_t slot, Sw2FinderMode mode, std::uint32_t duration_ms = 5000);
    void StopFinder();
    bool IsFinderActive() const;
    std::uint32_t GetFinderTargetSlot() const;
    void StopAllRumble();
    void SleepAll();
    std::string GetDiagnosticsText() const;
    bool HasConnectedController() const;
    std::string GetStatusSummary() const;
    std::vector<Sw2DeviceInfo> GetDeviceInfos() const;
    void BeginGyroCalibration();
    void BeginMagCalibration();
    std::string GetCalibrationStatus() const;
    void ReloadLiveSettings();

private:
    enum class PadType : std::size_t {
        None = 0,
        Left = 1,
        Right = 2,
        Pro2 = 3,
        GameCube = 4,
        ThirdParty = 5,
        Dual = 6,
    };

    struct SlotBinding {
        bool occupied{false};
        std::uint32_t bridge_slot{0};
        std::uint64_t device_key{0};
        std::uint32_t kind{0};
        std::uint32_t transport{0};
        PadType pad_type{PadType::None};
        std::size_t port{0};
        std::uint64_t last_seq{0};
        std::uint8_t has_rumble{0};
        std::uint8_t battery_percent{100};
        std::uint8_t charging{0};
        bool on_surface{false};
        bool c_pressed{false};
        float ci_ms{15.0f};
        float polling_hz{0.0f};
        float avg_gap_ms{0.0f};
        float worst_gap_ms{0.0f};
        std::uint32_t stalls_per_min{0};
        std::string name;
    };

    struct SlotDspState {
        Sw2OpticalMouseFilter optical{};
        Sw2GyroProcessor gyro{};
        Sw2ExtraButtonMapper extra_buttons{};
        Sw2CalibratorState calibrator{};
        Sw2LinkStats link_stats{};
        Sw2PairComboDetector combo_detector{};
        Sw2MotionSample last_motion{};
        bool has_motion{false};
        bool logged_motion{false};
        std::uint64_t last_activity_us{0};
        bool sleep_sent{false};
        bool shoulder_held{false};
        std::uint32_t last_output_buttons{0};
        std::uint32_t last_injected_buttons{0};
    };

    struct PortRuntimeState {
        Sw2DjgFusion djg{};
        bool hybrid_overlay_active{false};
        int sens_cycle_step{2};
    };

    static constexpr std::size_t MaxPorts = 8;

    PadIdentifier MakeIdentifier(std::size_t port, PadType type) const;
    Common::ParamPackage MakeParamPackage(std::size_t port, PadType type) const;
    void PollThread(std::stop_token st);
    int FindBridgeSlotForIdentifier(const PadIdentifier& identifier) const;
    void EnsureRuntimeStarted();
    void ApplyCalibrationsToSlot(SlotDspState& dsp, PadType ptype) const;
    void PlayConnectionRumble(std::uint32_t slot, std::uint32_t side);

    std::unique_ptr<Sw2Bridge::Runtime> runtime;
    std::string storage_dir_utf8;
    std::atomic<bool> runtime_started{false};
    mutable std::mutex bindings_mutex;
    std::array<SlotBinding, 16> bindings{};
    std::array<SlotDspState, 16> slot_dsp{};
    std::array<PortRuntimeState, MaxPorts> port_state{};
    std::atomic<bool> pending_gyro_cal{false};
    std::atomic<bool> pending_mag_cal{false};
    std::atomic<bool> pending_settings_reload{true};
    mutable std::mutex cal_status_mutex;
    std::string cal_status_text{"Idle"};
    std::jthread poll_thread;
    std::jthread test_thread;
    std::atomic<std::uint32_t> test_generation{0};
    std::atomic<bool> finder_active{false};
    std::atomic<std::uint32_t> finder_target_slot{0};
};

}
