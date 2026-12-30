// SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "hid_core/hid_types.h"
#include "hid_core/resources/controller_base.h"

namespace Service::HID {

struct SleepButtonState {
    s64 sampling_number{};
    Core::HID::SleepButtonState buttons;
};
static_assert(sizeof(SleepButtonState) == 0x10, "SleepButtonState is an invalid size");

struct HomeButtonState {
    s64 sampling_number{};
    Core::HID::HomeButtonState buttons;
};
static_assert(sizeof(HomeButtonState) == 0x10, "HomeButtonState is an invalid size");

struct CaptureButtonState {
    s64 sampling_number{};
    Core::HID::CaptureButtonState buttons;
};
static_assert(sizeof(CaptureButtonState) == 0x10, "CaptureButtonState is an invalid size");

}

namespace Service::HID {

class CaptureButton final : public ControllerBase {
public:
    explicit CaptureButton(Core::HID::HIDCore& hid_core_);
    ~CaptureButton() override;

    void OnInit() override;

    void OnRelease() override;

    void OnUpdate(const Core::Timing::CoreTiming& core_timing) override;

private:
    CaptureButtonState next_state{};
};
}

namespace Service::HID {

class HomeButton final : public ControllerBase {
public:
    explicit HomeButton(Core::HID::HIDCore& hid_core_);
    ~HomeButton() override;

    void OnInit() override;

    void OnRelease() override;

    void OnUpdate(const Core::Timing::CoreTiming& core_timing) override;

private:
    HomeButtonState next_state{};
};
}

namespace Service::HID {

class SleepButton final : public ControllerBase {
public:
    explicit SleepButton(Core::HID::HIDCore& hid_core_);
    ~SleepButton() override;

    void OnInit() override;

    void OnRelease() override;

    void OnUpdate(const Core::Timing::CoreTiming& core_timing) override;

private:
    SleepButtonState next_state{};
};
}
