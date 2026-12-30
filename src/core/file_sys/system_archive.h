// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstdint>
#include <string>

#include "common/common_types.h"
#include "core/file_sys/vfs/vfs_types.h"

namespace FileSys::SystemArchive {

VirtualDir MiiModel();

}

namespace FileSys::SystemArchive {

VirtualDir NgWord1();
VirtualDir NgWord2();

}

namespace FileSys::SystemArchive {

VirtualDir FontNintendoExtension();
VirtualDir FontStandard();
VirtualDir FontKorean();
VirtualDir FontChineseTraditional();
VirtualDir FontChineseSimple();

}

namespace FileSys::SystemArchive {

VirtualFile SynthesizeSystemArchive(u64 title_id);

}

namespace FileSys::SystemArchive {

VirtualDir SystemVersion();

}

namespace FileSys::SystemArchive {

VirtualDir TimeZoneBinary();

}

extern "C" {
extern const unsigned char* const xspe_pl_font[6];
extern const std::uint32_t xspe_pl_font_size[6];
extern const unsigned char eglantine_fallback_font[];
extern const std::uint32_t eglantine_fallback_font_size;
}
