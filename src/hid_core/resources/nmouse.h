// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstddef>
#include <mutex>

#include "common/common_funcs.h"
#include "common/common_types.h"
#include "common/typed_address.h"
#include "hid_core/resources/controller_base.h"
#include "hid_core/resources/synced_pointer.h"
#include "hid_core/resources/ring_lifo.h"

namespace Kernel {
class KProcess;
}

namespace Core::HID {
class EmulatedDevices;
}

namespace Service::HID {

class Nmouse final : public ControllerBase {
public:
    explicit Nmouse(Core::HID::HIDCore& hid_core_);
    ~Nmouse() override;

    void OnInit() override;
    void OnRelease() override;
    void OnUpdate(const Core::Timing::CoreTiming& core_timing) override;

    void Initialize(Common::ProcessAddress t_mem, u64 size, Kernel::KProcess* owner, s32 width,
                    s32 height);
    void Finalize();
    void SetPointerRanges(s32 width, s32 height);
    void SetPointerPosition(u64 handle, s32 x, s32 y);
    void EnablePointer(u64 handle, bool enable);
    void EnableShowingCursor(bool enable);

    void InitializeJcms(Common::ProcessAddress t_mem, u64 size, Kernel::KProcess* owner);
    void FinalizeJcms();
    bool SetJcmsStarted(u32 handle, bool started);

    void ReleaseProcess(u64 process_id);

    static constexpr u32 TypeMerged = 1u << 0;
    static constexpr u32 TypeJoyLeftJcms = 1u << 1;
    static constexpr u32 TypeJoyRightJcms = 1u << 2;

private:
    static constexpr std::size_t MaxHandles = 17;
    static constexpr std::size_t LifoOffset = 0x220;
    static constexpr std::size_t LifoStride = 0x818;
    static constexpr std::size_t InfoOffset = 0x8c40;
    static constexpr std::size_t InfoStride = 0x1c;
    static constexpr std::size_t ShowCursorOffset = 0x8e68;
    static constexpr std::size_t MinimumSize = ShowCursorOffset + 1;

    static constexpr std::size_t JcmsMaxDevices = 16;
    static constexpr std::size_t JcmsLifoStride = 0x2c8;

    struct HandleEntry {
        u64 handle;
        u8 is_valid;
        INSERT_PADDING_BYTES(7);
    };
    static_assert(sizeof(HandleEntry) == 0x10);

    struct NmouseInfo {
        u32 type_set;
        u8 is_type_set_valid;
        INSERT_PADDING_BYTES(3);
        u32 npad_id;
        u8 is_npad_id_valid;
        INSERT_PADDING_BYTES(3);
        u8 is_pointer_enabled;
        INSERT_PADDING_BYTES(0xb);
    };
    static_assert(sizeof(NmouseInfo) == InfoStride);

    struct NmouseDevState {
        u64 unknown_00;
        s64 sampling_number;
        s32 x;
        s32 y;
        s32 delta_x;
        s32 delta_y;
        s32 wheel_x;
        u32 padding_24;
        u32 buttons;
        u32 attribute;
        s32 wheel_y;
        INSERT_PADDING_BYTES(0x3c);
    };
    static_assert(sizeof(NmouseDevState) == 0x70);
    static_assert(offsetof(NmouseDevState, sampling_number) == 0x08);
    static_assert(offsetof(NmouseDevState, x) == 0x10);
    static_assert(offsetof(NmouseDevState, y) == 0x14);
    static_assert(offsetof(NmouseDevState, delta_x) == 0x18);
    static_assert(offsetof(NmouseDevState, delta_y) == 0x1c);
    static_assert(offsetof(NmouseDevState, buttons) == 0x28);
    static_assert(offsetof(NmouseDevState, attribute) == 0x2c);
    static_assert(offsetof(NmouseDevState, wheel_y) == 0x30);

    struct JcmsState {
        u64 unknown_00;
        s64 sampling_number;
        s32 delta_x;
        s32 delta_y;
        u32 attribute;
        u32 padding_1c;
    };
    static_assert(sizeof(JcmsState) == 0x20);

    using NmouseLifo = Lifo<NmouseDevState, MaxHandles>;
    static_assert(sizeof(NmouseLifo) == LifoStride);

    using JcmsLifo = Lifo<JcmsState, MaxHandles>;
    static_assert(sizeof(JcmsLifo) == JcmsLifoStride);

    static constexpr u32 AttributeConnected = 1u << 0;
    static constexpr u32 AttributeActive = 1u << 1;

    static constexpr u32 JcmsAttrConnected = 1u << 0;
    static constexpr u32 JcmsAttrOnSurface = 1u << 1;

    static constexpr f32 JoyCon2PointerScale = 0.25f;
    static constexpr f32 PcRawPointerScale = 1.0f;

    struct Slot {
        u32 type_set;
        bool has_npad;
        u32 player;
        u32 side;
    };
    static constexpr std::size_t MaxNmousePlayers = 4;
    static constexpr std::array<Slot, 9> Slots{{
        {TypeJoyLeftJcms, true, 0, 0},
        {TypeJoyRightJcms, true, 0, 1},
        {TypeMerged, false, 0, 1},
        {TypeJoyLeftJcms, true, 1, 0},
        {TypeJoyRightJcms, true, 1, 1},
        {TypeJoyLeftJcms, true, 2, 0},
        {TypeJoyRightJcms, true, 2, 1},
        {TypeJoyLeftJcms, true, 3, 0},
        {TypeJoyRightJcms, true, 3, 1},
    }};

    void WriteLayout();
    void ClearOwner();
    void ClearJcmsOwner();

    std::mutex mutex;
    Common::ProcessAddress transfer_memory{};
    Kernel::KProcess* owner{};
    u64 owner_id{};
    s32 range_width{1920};
    s32 range_height{1080};
    bool show_cursor{true};
    bool last_written_show_cursor{false};
    std::array<f32, MaxNmousePlayers * 2> jc_pos_x{};
    std::array<f32, MaxNmousePlayers * 2> jc_pos_y{};
    std::array<bool, MaxNmousePlayers * 2> jc_pos_init{};
    std::array<SyncedPointer, MaxNmousePlayers * 2> synced_pointers{};
    std::array<bool, Slots.size()> pointer_enabled{};
    std::array<NmouseLifo, Slots.size()> lifos{};

    Common::ProcessAddress jcms_transfer_memory{};
    u64 jcms_transfer_memory_size{0};
    Kernel::KProcess* jcms_owner{};
    u64 jcms_owner_id{};
    std::array<bool, JcmsMaxDevices> jcms_started{};
    std::array<JcmsLifo, JcmsMaxDevices> jcms_lifos{};

    Core::HID::EmulatedDevices* emulated_devices{};
};

}
