// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <memory>
#include <span>

#include "audio_core/common.h"
#include "audio_core/renderer/behavior/behavior_info.h"
#include "common/common_types.h"
#include "core/hle/service/audio_types.h"

namespace AudioCore::Renderer {
class MemoryPoolInfo {
public:
    enum class Location {
        CPU = 1,
        DSP = 2,
    };

    enum class State {
        Invalid,
        Acquired,
        RequestDetach,
        Detached,
        RequestAttach,
        Attached,
        Released,
    };

    enum class ResultState {
        Success,
        BadParam,
        MapFailed,
        InUse,
    };

    struct InParameter {
         u64 address;
         u64 size;
         State state;
         bool in_use;
         char unk18[0x8];
    };
    static_assert(sizeof(InParameter) == 0x20, "MemoryPoolInfo::InParameter has the wrong size!");

    struct OutStatus {
         State state;
         char unk04[0xC];
    };
    static_assert(sizeof(OutStatus) == 0x10, "MemoryPoolInfo::OutStatus has the wrong size!");

    MemoryPoolInfo() = default;
    MemoryPoolInfo(Location location_) : location{location_} {}

    CpuAddr GetCpuAddress() const;

    CpuAddr GetDspAddress() const;

    u64 GetSize() const;

    Location GetLocation() const;

    void SetCpuAddress(CpuAddr address, u64 size);

    void SetDspAddress(CpuAddr address);

    bool Contains(CpuAddr address, u64 size) const;

    bool IsMapped() const;

    CpuAddr Translate(CpuAddr address, u64 size) const;

    void SetUsed(bool used);

    bool IsUsed() const;

private:
    CpuAddr cpu_address{};
    CpuAddr dsp_address{};
    u64 size{};
    Location location{Location::DSP};
    bool in_use{};
};

}

namespace AudioCore::Renderer {

class AddressInfo {
public:
    AddressInfo() = default;
    AddressInfo(CpuAddr cpu_address_, u64 size_) : cpu_address{cpu_address_}, size{size_} {}

    void Setup(CpuAddr cpu_address_, u64 size_) {
        cpu_address = cpu_address_;
        size = size_;
        memory_pool = nullptr;
        dsp_address = 0;
    }

    CpuAddr GetCpuAddr() const {
        return cpu_address;
    }

    void SetPool(MemoryPoolInfo* memory_pool_) {
        memory_pool = memory_pool_;
    }

    u64 GetSize() const {
        return size;
    }

    CpuAddr GetForceMappedDspAddr() const {
        return dsp_address;
    }

    void SetForceMappedDspAddr(CpuAddr dsp_addr) {
        dsp_address = dsp_addr;
    }

    bool HasMappedMemoryPool() const {
        return memory_pool != nullptr && memory_pool->GetDspAddress() != 0;
    }

    bool IsMapped() const {
        return HasMappedMemoryPool() || dsp_address != 0;
    }

    bool RelocatePoolForSaveState(uintptr_t old_base, MemoryPoolInfo* new_base, u32 count) {
        if (memory_pool == nullptr) {
            return true;
        }
        const uintptr_t old_ptr = reinterpret_cast<uintptr_t>(memory_pool);
        if (old_ptr < old_base || (old_ptr - old_base) % sizeof(MemoryPoolInfo) != 0 ||
            (old_ptr - old_base) / sizeof(MemoryPoolInfo) >= count) {
            memory_pool = nullptr;
            return false;
        }
        memory_pool = new_base + (old_ptr - old_base) / sizeof(MemoryPoolInfo);
        return true;
    }

    CpuAddr GetReference(bool mark_in_use) {
        if (!HasMappedMemoryPool()) {
            return dsp_address;
        }

        if (mark_in_use) {
            memory_pool->SetUsed(true);
        }

        return memory_pool->Translate(cpu_address, size);
    }

private:
    CpuAddr cpu_address;
    u64 size;
    MemoryPoolInfo* memory_pool;
    CpuAddr dsp_address;
};

}

namespace Kernel {
class KProcess;
}

namespace AudioCore::Renderer {
class AddressInfo;

class PoolMapper {
public:
    explicit PoolMapper(Kernel::KProcess* process_handle, bool force_map);
    explicit PoolMapper(Kernel::KProcess* process_handle, std::span<MemoryPoolInfo> pool_infos,
                        u32 pool_count, bool force_map);

    static void ClearUseState(std::span<MemoryPoolInfo> pools, u32 count);

    MemoryPoolInfo* FindMemoryPool(MemoryPoolInfo* pools, u64 count, CpuAddr address,
                                   u64 size) const;

    MemoryPoolInfo* FindMemoryPool(CpuAddr address, u64 size) const;

    bool FillDspAddr(AddressInfo& address_info, MemoryPoolInfo* pools, u32 count) const;

    bool FillDspAddr(AddressInfo& address_info) const;

    bool TryAttachBuffer(BehaviorInfo::ErrorInfo& error_info, AddressInfo& address_info,
                         CpuAddr address, u64 size) const;

    bool IsForceMapEnabled() const;

    Kernel::KProcess* GetProcessHandle(const MemoryPoolInfo* pool) const;

    bool Map(u32 handle, CpuAddr cpu_addr, u64 size) const;

    bool Map(MemoryPoolInfo& pool) const;

    bool Unmap(u32 handle, CpuAddr cpu_addr, u64 size) const;

    bool Unmap(MemoryPoolInfo& pool) const;

    void ForceUnmapPointer(const AddressInfo& address_info) const;

    MemoryPoolInfo::ResultState Update(MemoryPoolInfo& pool,
                                       const MemoryPoolInfo::InParameter& in_params,
                                       MemoryPoolInfo::OutStatus& out_params) const;

    bool InitializeSystemPool(MemoryPoolInfo& pool, const u8* memory, u64 size) const;

private:
    Kernel::KProcess* process_handle{};
    MemoryPoolInfo* pool_infos{};
    u64 pool_count{};
    bool force_map;
};

}
