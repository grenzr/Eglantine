// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cmath>

#include "common/joycon2_mouse.h"
#include "common/logging.h"
#include "core/core_timing.h"
#include "core/hle/kernel/k_process.h"
#include "core/memory.h"
#include "hid_core/frontend/emulated_devices.h"
#include "hid_core/hid_core.h"
#include "hid_core/resources/mouse/nmouse.h"

namespace Service::HID {

Nmouse::Nmouse(Core::HID::HIDCore& hid_core_) : ControllerBase{hid_core_} {
    emulated_devices = hid_core.GetEmulatedDevices();
}

Nmouse::~Nmouse() {
    hid_core.SetNmouseInUse(false);
    Common::Input::JoyCon2MouseHub::Instance().SetGameWantsMouse(false);
}

void Nmouse::OnInit() {}
void Nmouse::OnRelease() {}

void Nmouse::Initialize(Common::ProcessAddress t_mem, u64 size, Kernel::KProcess* process,
                        s32 width, s32 height) {
    std::scoped_lock lock{mutex};
    if (size < MinimumSize || process == nullptr) {
        LOG_ERROR(Service_HID, "Nmouse transfer memory invalid: size={:#x}", size);
        return;
    }
    transfer_memory = t_mem;
    owner = process;
    owner_id = process->GetProcessId();
    range_width = width > 0 ? width : 1920;
    range_height = height > 0 ? height : 1080;
    show_cursor = true;
    last_written_show_cursor = false;
    jc_pos_x = {static_cast<f32>(range_width) * 0.5f, static_cast<f32>(range_width) * 0.5f};
    jc_pos_y = {static_cast<f32>(range_height) * 0.5f, static_cast<f32>(range_height) * 0.5f};
    jc_pos_init = {true, true};
    synced_pointers = {};
    pointer_enabled = {true, true, true};
    lifos = {};
    WriteLayout();
    hid_core.SetNmouseInUse(true);
    Common::Input::JoyCon2MouseHub::Instance().SetGameWantsMouse(true);
}

void Nmouse::Finalize() {
    std::scoped_lock lock{mutex};
    ClearOwner();
}

void Nmouse::ReleaseProcess(u64 process_id) {
    std::scoped_lock lock{mutex};
    if (owner != nullptr && owner_id == process_id) {
        ClearOwner();
    }
    if (jcms_owner != nullptr && jcms_owner_id == process_id) {
        ClearJcmsOwner();
    }
}

void Nmouse::ClearOwner() {
    transfer_memory = {};
    owner = nullptr;
    hid_core.SetNmouseInUse(false);
    if (jcms_owner == nullptr) {
        Common::Input::JoyCon2MouseHub::Instance().SetGameWantsMouse(false);
    }
}

void Nmouse::SetPointerRanges(s32 width, s32 height) {
    std::scoped_lock lock{mutex};
    if (width > 0) {
        range_width = width;
    }
    if (height > 0) {
        range_height = height;
    }
}

void Nmouse::SetPointerPosition(u64 handle, s32 x, s32 y) {
    std::scoped_lock lock{mutex};
    const f32 cx = std::clamp(static_cast<f32>(x), 0.0f, static_cast<f32>(range_width - 1));
    const f32 cy = std::clamp(static_cast<f32>(y), 0.0f, static_cast<f32>(range_height - 1));
    if (handle == 0x4e4d0000ULL) {
        jc_pos_x[0] = cx;
        jc_pos_y[0] = cy;
        jc_pos_init[0] = true;
        synced_pointers[0].OnGameMove();
    } else if (handle == 0x4e4d0001ULL) {
        jc_pos_x[1] = cx;
        jc_pos_y[1] = cy;
        jc_pos_init[1] = true;
        synced_pointers[1].OnGameMove();
    } else {
        jc_pos_x[0] = jc_pos_x[1] = cx;
        jc_pos_y[0] = jc_pos_y[1] = cy;
        jc_pos_init = {true, true};
        synced_pointers[0].OnGameMove();
        synced_pointers[1].OnGameMove();
    }
}

void Nmouse::EnablePointer(u64 handle, bool enable) {
    std::scoped_lock lock{mutex};
    if (handle >= 0x4e4d0000ULL && handle < 0x4e4d0000ULL + Slots.size()) {
        const std::size_t idx = static_cast<std::size_t>(handle - 0x4e4d0000ULL);
        pointer_enabled[idx] = enable;
        if (owner != nullptr) {
            auto& memory = owner->GetMemory();
            memory.Write8(transfer_memory + InfoOffset + idx * InfoStride +
                              offsetof(NmouseInfo, is_pointer_enabled),
                          enable ? 1 : 0);
        }
    }
}

void Nmouse::EnableShowingCursor(bool enable) {
    std::scoped_lock lock{mutex};
    show_cursor = enable;
    if (owner != nullptr) {
        auto& memory = owner->GetMemory();
        const bool effective = show_cursor && last_written_show_cursor;
        memory.Write8(transfer_memory + ShowCursorOffset, effective ? 1 : 0);
    }
}

void Nmouse::InitializeJcms(Common::ProcessAddress t_mem, u64 size, Kernel::KProcess* process) {
    std::scoped_lock lock{mutex};
    if (size < JcmsLifoStride || process == nullptr) {
        LOG_ERROR(Service_HID, "Jcms transfer memory invalid: size={:#x}", size);
        return;
    }
    jcms_transfer_memory = t_mem;
    jcms_transfer_memory_size = size;
    jcms_owner = process;
    jcms_owner_id = process->GetProcessId();
    jcms_started = {};
    jcms_lifos = {};
    auto& memory = jcms_owner->GetMemory();
    const std::size_t max_devs =
        std::min<std::size_t>(JcmsMaxDevices, static_cast<std::size_t>(size / JcmsLifoStride));
    for (std::size_t i = 0; i < max_devs; ++i) {
        memory.WriteBlock(jcms_transfer_memory + i * JcmsLifoStride, &jcms_lifos[i],
                          sizeof(jcms_lifos[i]));
    }
    Common::Input::JoyCon2MouseHub::Instance().SetGameWantsMouse(true);
    LOG_INFO(Service_HID, "Jcms initialized: t_mem={:#x} size={:#x} devices={}",
             GetInteger(t_mem), size, max_devs);
}

void Nmouse::FinalizeJcms() {
    std::scoped_lock lock{mutex};
    ClearJcmsOwner();
}

void Nmouse::ClearJcmsOwner() {
    jcms_transfer_memory = {};
    jcms_transfer_memory_size = 0;
    jcms_owner = nullptr;
    jcms_started = {};
    if (owner == nullptr) {
        Common::Input::JoyCon2MouseHub::Instance().SetGameWantsMouse(false);
    }
}

bool Nmouse::SetJcmsStarted(u32 handle, bool started) {
    std::scoped_lock lock{mutex};
    const u32 npad = handle & 0xffu;
    const u32 hand = handle >> 8;
    if (npad >= 8u || hand >= 2u) {
        return false;
    }
    const std::size_t idx = static_cast<std::size_t>(npad) * 2u + static_cast<std::size_t>(hand);
    if (jcms_started[idx] != started) {
        LOG_INFO(Service_HID, "Jcms sensor {}: handle={:#x} npad={} hand={}",
                 started ? "started" : "stopped", handle, npad, hand);
    }
    jcms_started[idx] = started;
    return true;
}

void Nmouse::WriteLayout() {
    auto& memory = owner->GetMemory();
    for (std::size_t i = 0; i < Slots.size(); ++i) {
        const HandleEntry entry{.handle = 0x4e4d0000 + i, .is_valid = 1};
        memory.WriteBlock(transfer_memory + i * sizeof(HandleEntry), &entry, sizeof(entry));

        NmouseInfo info{};
        info.type_set = Slots[i].type_set;
        info.is_type_set_valid = 1;
        info.npad_id = 0;
        info.is_npad_id_valid = Slots[i].has_npad ? 1 : 0;
        info.is_pointer_enabled = pointer_enabled[i] ? 1 : 0;
        memory.WriteBlock(transfer_memory + InfoOffset + i * InfoStride, &info, sizeof(info));

        memory.WriteBlock(transfer_memory + LifoOffset + i * LifoStride, &lifos[i],
                          sizeof(lifos[i]));
    }
    memory.Write8(transfer_memory + ShowCursorOffset, 0);
    last_written_show_cursor = false;
}

void Nmouse::OnUpdate(const Core::Timing::CoreTiming& core_timing) {
    std::scoped_lock lock{mutex};
    if (owner != nullptr && owner->IsTerminated()) {
        ClearOwner();
    }
    if (jcms_owner != nullptr && jcms_owner->IsTerminated()) {
        ClearJcmsOwner();
    }
    if (owner == nullptr && jcms_owner == nullptr) {
        return;
    }

    const s64 now_ns = core_timing.GetGlobalTimeNs().count();
    auto& hub = Common::Input::JoyCon2MouseHub::Instance();
    const auto hand_override = hub.GetHandOverride();
    const auto mouse_source = hub.GetMouseSource();
    const auto pc_cursor_mode = hub.GetPcCursorMode();
    const bool allow_physical =
        hub.IsSensorEnabled() && hand_override != Common::Input::MouseHandOverride::Off &&
        (mouse_source == Common::Input::MouseSource::AutoPhysicalThenPc ||
         mouse_source == Common::Input::MouseSource::PhysicalOnly);
    const bool allow_pc = hub.ShouldUsePcMouse(0);
    const f32 mouse_sensitivity =
        static_cast<f32>(std::clamp(hub.GetSensitivityPercent(), 1, 1000)) / 100.0f;

    std::array<Common::Input::JoyCon2MouseHub::SensorSnapshot, 2> p0_raw{};
    std::array<Common::Input::JoyCon2MouseHub::SensorSnapshot, 2> p0_snaps{};
    std::size_t merged_side = 1;
    bool use_stream_for_nmouse = false;
    bool using_pc_for_p0 = false;
    if (allow_physical) {
        p0_raw[0] = hub.Consume(0, 0);
        p0_raw[1] = hub.Consume(0, 1);
        use_stream_for_nmouse = Common::Input::JoyCon2MouseHub::ResolveRoutedSnaps(
            p0_raw, hand_override, hub.GetLastActiveSide(0), p0_snaps, merged_side);
    }

    if (allow_pc &&
        (mouse_source == Common::Input::MouseSource::PcMouseOnly || !use_stream_for_nmouse)) {
        const auto pc_snap = hub.ConsumePcSnapshot();
        using_pc_for_p0 = Common::Input::JoyCon2MouseHub::ResolvePcRoutedSnaps(
            pc_snap, hand_override, p0_snaps, merged_side);
        use_stream_for_nmouse = using_pc_for_p0;
    }

    if (jcms_owner != nullptr) {
        auto& memory = jcms_owner->GetMemory();
        const std::size_t max_devs = std::min<std::size_t>(
            JcmsMaxDevices, static_cast<std::size_t>(jcms_transfer_memory_size / JcmsLifoStride));
        const bool any_started =
            std::any_of(jcms_started.begin(), jcms_started.end(), [](bool v) { return v; });
        std::array<std::array<Common::Input::JoyCon2MouseHub::SensorSnapshot, 2>, 8> routed_jcms{};
        routed_jcms[0] = p0_snaps;
        for (std::size_t p = 1; p < 8; ++p) {
            if (allow_physical) {
                std::array<Common::Input::JoyCon2MouseHub::SensorSnapshot, 2> raw_p{
                    hub.Consume(p, 0), hub.Consume(p, 1)};
                std::size_t tmp_merged = 1;
                Common::Input::JoyCon2MouseHub::ResolveRoutedSnaps(
                    raw_p, hand_override, hub.GetLastActiveSide(p), routed_jcms[p], tmp_merged);
            }
        }
        for (std::size_t idx = 0; idx < max_devs; ++idx) {
            if (any_started && !jcms_started[idx]) {
                continue;
            }
            const std::size_t player = idx / 2;
            const std::size_t side = idx % 2;
            const auto& snap = routed_jcms[player][side];
            JcmsState st{};
            st.sampling_number = jcms_lifos[idx].ReadCurrentEntry().state.sampling_number + 1;
            if (snap.connected) {
                if (snap.on_surface) {
                    st.delta_x = static_cast<s32>(
                        std::lround(static_cast<f32>(snap.delta_x) * mouse_sensitivity));
                    st.delta_y = static_cast<s32>(
                        std::lround(static_cast<f32>(snap.delta_y) * mouse_sensitivity));
                    st.attribute = JcmsAttrConnected | JcmsAttrOnSurface;
                } else {
                    st.delta_x = 0;
                    st.delta_y = 0;
                    st.attribute = JcmsAttrConnected;
                }
            } else {
                st.delta_x = 0;
                st.delta_y = 0;
                st.attribute = 0;
            }
            jcms_lifos[idx].timestamp = now_ns;
            jcms_lifos[idx].WriteNextEntry(st);
            memory.WriteBlock(jcms_transfer_memory + idx * JcmsLifoStride, &jcms_lifos[idx],
                              sizeof(jcms_lifos[idx]));
        }
    }

    if (owner == nullptr) {
        return;
    }

    auto& memory = owner->GetMemory();
    const f32 max_x = static_cast<f32>(std::max<s32>(range_width - 1, 1));
    const f32 max_y = static_cast<f32>(std::max<s32>(range_height - 1, 1));
    bool any_active_cursor = false;

    if (use_stream_for_nmouse) {
        std::array<s32, 2> scaled_dx{0, 0};
        std::array<s32, 2> scaled_dy{0, 0};
        for (std::size_t s = 0; s < 2; ++s) {
            if (!jc_pos_init[s]) {
                jc_pos_x[s] = max_x * 0.5f;
                jc_pos_y[s] = max_y * 0.5f;
                jc_pos_init[s] = true;
            }
            const bool on_surface = p0_snaps[s].connected && p0_snaps[s].on_surface;
            const bool synced = on_surface && using_pc_for_p0 &&
                                pc_cursor_mode == Common::Input::PcMouseCursorMode::WindowedSync &&
                                p0_snaps[s].has_abs_pos;
            if (!synced) {
                synced_pointers[s].OnHostLost();
            }
            if (on_surface) {
                any_active_cursor = true;
                if (synced) {
                    const f32 target_x = std::clamp(p0_snaps[s].abs_norm_x * max_x, 0.0f, max_x);
                    const f32 target_y = std::clamp(p0_snaps[s].abs_norm_y * max_y, 0.0f, max_y);
                    const auto motion = synced_pointers[s].Follow(
                        target_x, target_y, max_x, max_y, now_ns, jc_pos_x[s], jc_pos_y[s]);
                    scaled_dx[s] = static_cast<s32>(std::lround(motion.x));
                    scaled_dy[s] = static_cast<s32>(std::lround(motion.y));
                } else {
                    const f32 base_scale =
                        using_pc_for_p0 ? PcRawPointerScale : JoyCon2PointerScale;
                    const f32 pointer_scale = base_scale * mouse_sensitivity;
                    const f32 fdx = static_cast<f32>(p0_snaps[s].delta_x) * pointer_scale;
                    const f32 fdy = static_cast<f32>(p0_snaps[s].delta_y) * pointer_scale;
                    jc_pos_x[s] = std::clamp(jc_pos_x[s] + fdx, 0.0f, max_x);
                    jc_pos_y[s] = std::clamp(jc_pos_y[s] + fdy, 0.0f, max_y);
                    scaled_dx[s] = static_cast<s32>(std::lround(fdx));
                    scaled_dy[s] = static_cast<s32>(std::lround(fdy));
                }
            }
        }

        for (std::size_t i = 0; i < Slots.size(); ++i) {
            const std::size_t s = (i < 2) ? i : merged_side;
            NmouseDevState state{};
            state.sampling_number = lifos[i].ReadCurrentEntry().state.sampling_number + 1;
            if (p0_snaps[s].connected && p0_snaps[s].on_surface && pointer_enabled[i]) {
                state.x = static_cast<s32>(std::lround(jc_pos_x[s]));
                state.y = static_cast<s32>(std::lround(jc_pos_y[s]));
                state.delta_x = scaled_dx[s];
                state.delta_y = scaled_dy[s];
                state.buttons = p0_snaps[s].buttons;
                state.attribute = AttributeConnected | AttributeActive;
            } else {
                state.x = static_cast<s32>(std::lround(jc_pos_x[s]));
                state.y = static_cast<s32>(std::lround(jc_pos_y[s]));
                state.delta_x = 0;
                state.delta_y = 0;
                state.buttons = 0;
                state.attribute = 0;
            }
            lifos[i].timestamp = now_ns;
            lifos[i].WriteNextEntry(state);
            memory.WriteBlock(transfer_memory + LifoOffset + i * LifoStride, &lifos[i],
                              sizeof(lifos[i]));
        }
    } else {
        for (auto& pointer : synced_pointers) {
            pointer.OnHostLost();
        }
        for (std::size_t i = 0; i < Slots.size(); ++i) {
            const std::size_t s = (i < 2) ? i : 1;
            NmouseDevState state{};
            state.sampling_number = lifos[i].ReadCurrentEntry().state.sampling_number + 1;
            state.x = static_cast<s32>(std::lround(jc_pos_x[s]));
            state.y = static_cast<s32>(std::lround(jc_pos_y[s]));
            state.delta_x = 0;
            state.delta_y = 0;
            state.buttons = 0;
            state.attribute = 0;
            lifos[i].timestamp = now_ns;
            lifos[i].WriteNextEntry(state);
            memory.WriteBlock(transfer_memory + LifoOffset + i * LifoStride, &lifos[i],
                              sizeof(lifos[i]));
        }
    }

    const bool effective_cursor = show_cursor && any_active_cursor;
    if (effective_cursor != last_written_show_cursor) {
        last_written_show_cursor = effective_cursor;
        memory.Write8(transfer_memory + ShowCursorOffset, effective_cursor ? 1 : 0);
    }
}

}
