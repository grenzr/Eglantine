// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "core/hle/kernel/k_typed_address.h"
#include "core/hle/result.h"

namespace Kernel {

constexpr inline KPhysicalAddress MainMemoryAddress = 0x80000000;

}

namespace Kernel {
class KernelCore;
class KResourceLimit;
}

namespace Kernel::Board::Nintendo::Nx {

class KSystemControl {
public:
    static constexpr size_t SecureAppletMemorySize = 4 * 1024 * 1024;

    static constexpr size_t Nx2GraphicsServerMemorySize = 2ULL * 1024 * 1024 * 1024;

public:
    class Init {
    public:
        static std::size_t GetRealMemorySize();
        static std::size_t GetIntendedMemorySize();
        static KPhysicalAddress GetKernelPhysicalBaseAddress(KPhysicalAddress base_address);
        static bool ShouldIncreaseThreadResourceLimit();
        static std::size_t GetApplicationPoolSize();
        static std::size_t GetAppletPoolSize();
        static std::size_t GetMinimumNonSecureSystemPoolSize();
    };

    static u64 GenerateRandomRange(u64 min, u64 max);

    static size_t CalculateRequiredSecureMemorySize(size_t size, u32 pool);
    static Result AllocateSecureMemory(KernelCore& kernel, KVirtualAddress* out, size_t size,
                                       u32 pool);
    static void FreeSecureMemory(KernelCore& kernel, KVirtualAddress address, size_t size,
                                 u32 pool);

    static KResourceLimit* GetInsecureMemoryResourceLimit(KernelCore& kernel);
    static u32 GetInsecureMemoryPool();
};

}

namespace Kernel::Board::Nintendo::Nx::Smc {

enum MemorySize {
    MemorySize_4GB = 0,
    MemorySize_6GB = 1,
    MemorySize_8GB = 2,
    MemorySize_10GB = 3,
    MemorySize_12GB = 4,
};

enum MemoryArrangement {
    MemoryArrangement_4GB = 0,
    MemoryArrangement_4GBForAppletDev = 1,
    MemoryArrangement_4GBForSystemDev = 2,
    MemoryArrangement_6GB = 3,
    MemoryArrangement_6GBForAppletDev = 4,
    MemoryArrangement_8GB = 5,
    MemoryArrangement_10GB = 6,
    MemoryArrangement_12GB = 7,
};

}
