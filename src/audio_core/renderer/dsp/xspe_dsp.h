// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/common_types.h"

extern "C" {

u8 xspe_audio_resample(s64 ratio, u32 samples, u32 quality);
u32 xspe_audio_adpcm(s32 start, s32 end, u32 offset, u32 want);

extern thread_local constinit s16 xspe_audio_samples[0x4000];
extern thread_local constinit f32 xspe_audio_output[0x1000];
extern thread_local constinit u8 xspe_audio_wave[0x4000];
extern thread_local constinit s16 xspe_audio_coefficients[16];
extern thread_local constinit u64 xspe_audio_wave_size[1];
extern thread_local constinit s64 xspe_audio_fraction[1];
extern thread_local constinit u16 xspe_audio_adpcm_header[1];
extern thread_local constinit s16 xspe_audio_adpcm_yn0[1];
extern thread_local constinit s16 xspe_audio_adpcm_yn1[1];
}
