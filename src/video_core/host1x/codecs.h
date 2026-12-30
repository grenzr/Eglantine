// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <memory>
#include <mutex>
#include <optional>
#include <queue>
#include <span>
#include <string_view>
#include <tuple>
#include <vector>

#include "common/common_funcs.h"
#include "common/common_types.h"
#include "common/container/unordered_map.h"
#include "common/scratch_buffer.h"
#include "common/stream.h"
#include "video_core/host1x/codec_types.h"
#include "video_core/host1x/ffmpeg.h"
#include "video_core/host1x/nvdec_common.h"

namespace Tegra {

namespace Host1x {
class Host1x;
class FrameQueue;
}

class Decoder {
public:
    virtual ~Decoder();

    void Decode();

    bool UsingDecodeOrder() const {
        return decode_api.UsingDecodeOrder();
    }

    [[nodiscard]] virtual std::string_view GetCurrentCodecName() const = 0;

protected:
    explicit Decoder(Host1x::Host1x& host1x, s32 id, const Host1x::NvdecCommon::NvdecRegisters& regs);

    virtual std::optional<std::span<const u8>> ComposeFrame() = 0;
    virtual std::tuple<u64, u64> GetProgressiveOffsets() = 0;
    virtual std::tuple<u64, u64, u64, u64> GetInterlacedOffsets() = 0;
    virtual bool IsInterlaced() = 0;

    void SetFrameDimensions(s32 width, s32 height);

    std::optional<FFmpeg::FrameDimensions> GetFrameDimensions() const {
        return frame_dimensions;
    }

    FFmpeg::DecodeApi decode_api;
    Host1x::Host1x& host1x;
    const Host1x::NvdecCommon::NvdecRegisters& regs;
    s32 id;
    bool initialized : 1 = false;
    bool vp9_hidden_frame : 1 = false;
    std::optional<FFmpeg::FrameDimensions> frame_dimensions;
};

}

namespace Tegra {

namespace Host1x {
class Host1x;
}

namespace Decoders {

class H264 final : public Decoder {
public:
    explicit H264(Host1x::Host1x& host1x, const Host1x::NvdecCommon::NvdecRegisters& regs, s32 id);
    ~H264() override;

    H264(const H264&) = delete;
    H264& operator=(const H264&) = delete;

    H264(H264&&) = delete;
    H264& operator=(H264&&) = delete;

    [[nodiscard]] std::optional<std::span<const u8>> ComposeFrame() override;

    std::tuple<u64, u64> GetProgressiveOffsets() override;
    std::tuple<u64, u64, u64, u64> GetInterlacedOffsets() override;
    bool IsInterlaced() override;

    std::string_view GetCurrentCodecName() const override {
        return "H264";
    }

private:
    H264DecoderContext current_context{};
    Common::ScratchBuffer<u8> frame_scratch;
    std::vector<u8> last_header;
};

}
}

namespace Tegra {

namespace Host1x {
class Host1x;
}

namespace Decoders {
enum class Vp8SurfaceIndex : u32 {
    Last = 0,
    Golden = 1,
    AltRef = 2,
    Current = 3,
};

class VP8 final : public Decoder {
public:
    explicit VP8(Host1x::Host1x& host1x, const Host1x::NvdecCommon::NvdecRegisters& regs, s32 id);
    ~VP8() override;

    VP8(const VP8&) = delete;
    VP8& operator=(const VP8&) = delete;

    VP8(VP8&&) = delete;
    VP8& operator=(VP8&&) = delete;

    [[nodiscard]] std::optional<std::span<const u8>> ComposeFrame() override;

    std::tuple<u64, u64> GetProgressiveOffsets() override;
    std::tuple<u64, u64, u64, u64> GetInterlacedOffsets() override;

    bool IsInterlaced() override {
        return false;
    }

    std::string_view GetCurrentCodecName() const override {
        return "VP8";
    }

private:
    VP8PictureInfo current_context{};
    Common::ScratchBuffer<u8> frame_scratch;
};

}
}

namespace Tegra {

namespace Host1x {
class Host1x;
}

namespace Decoders {

class VpxRangeEncoder {
public:
    VpxRangeEncoder();
    ~VpxRangeEncoder();

    VpxRangeEncoder(const VpxRangeEncoder&) = delete;
    VpxRangeEncoder& operator=(const VpxRangeEncoder&) = delete;

    VpxRangeEncoder(VpxRangeEncoder&&) = default;
    VpxRangeEncoder& operator=(VpxRangeEncoder&&) = default;

    void Write(s32 value, s32 value_size);

    void Write(bool bit);

    void Write(bool bit, s32 probability);

    [[nodiscard]] bool End();

    [[nodiscard]] std::vector<u8>& GetBuffer() {
        return base_stream.GetBuffer();
    }

    [[nodiscard]] const std::vector<u8>& GetBuffer() const {
        return base_stream.GetBuffer();
    }

private:
    std::optional<u8> PeekByte();
    Common::Stream base_stream{};
    u32 low_value{};
    u32 range{0xff};
    s32 count{-24};
    s32 half_probability{128};
    bool failed{};
};

class VpxBitStreamWriter {
public:
    VpxBitStreamWriter();
    ~VpxBitStreamWriter();

    VpxBitStreamWriter(const VpxBitStreamWriter&) = delete;
    VpxBitStreamWriter& operator=(const VpxBitStreamWriter&) = delete;

    VpxBitStreamWriter(VpxBitStreamWriter&&) = default;
    VpxBitStreamWriter& operator=(VpxBitStreamWriter&&) = default;

    void WriteU(u32 value, u32 value_size);

    void WriteS(s32 value, u32 value_size);

    void WriteDeltaQ(u32 value);

    void WriteBit(bool state);

    void Flush();

    [[nodiscard]] std::vector<u8>& GetByteArray();

    [[nodiscard]] const std::vector<u8>& GetByteArray() const;

private:
    void WriteBits(u32 value, u32 bit_count);

    s32 GetFreeBufferBits();

    s32 buffer_size{8};

    s32 buffer{};
    s32 buffer_pos{};
    std::vector<u8> byte_array;
};

class VP9 final : public Decoder {
public:
    explicit VP9(Host1x::Host1x& host1x, const Host1x::NvdecCommon::NvdecRegisters& regs, s32 id);
    ~VP9() override;

    VP9(const VP9&) = delete;
    VP9& operator=(const VP9&) = delete;

    VP9(VP9&&) = delete;
    VP9& operator=(VP9&&) = delete;

    [[nodiscard]] std::optional<std::span<const u8>> ComposeFrame() override;

    std::tuple<u64, u64> GetProgressiveOffsets() override;
    std::tuple<u64, u64, u64, u64> GetInterlacedOffsets() override;

    bool IsInterlaced() override {
        return false;
    }

    std::string_view GetCurrentCodecName() const override {
        return "VP9";
    }

private:
    [[nodiscard]] bool WasFrameHidden() const {
        return !current_frame_info.show_frame;
    }

    [[nodiscard]] std::span<const u8> GetFrameBytes() const {
        return frame_scratch;
    }

    template <typename T, std::size_t N>
    void WriteProbabilityUpdate(VpxRangeEncoder& writer, const std::array<T, N>& new_prob,
                                const std::array<T, N>& old_prob);

    void WriteProbabilityUpdate(VpxRangeEncoder& writer, u8 new_prob, u8 old_prob);

    void WriteProbabilityDelta(VpxRangeEncoder& writer, u8 new_prob, u8 old_prob);

    void EncodeTermSubExp(VpxRangeEncoder& writer, s32 value);

    bool WriteLessThan(VpxRangeEncoder& writer, s32 value, s32 test);

    void WriteCoefProbabilityUpdate(VpxRangeEncoder& writer, s32 tx_mode,
                                    const std::array<u8, 1728>& new_prob,
                                    const std::array<u8, 1728>& old_prob);

    template <typename T, std::size_t N>
    void WriteProbabilityUpdateAligned4(VpxRangeEncoder& writer, const std::array<T, N>& new_prob,
                                        const std::array<T, N>& old_prob);

    void WriteMvProbabilityUpdate(VpxRangeEncoder& writer, u8 new_prob, u8 old_prob);

    void WriteSegmentation(VpxBitStreamWriter& writer);

    [[nodiscard]] Vp9PictureInfo GetVp9PictureInfo();

    void InsertEntropy(u64 offset, Vp9EntropyProbs& dst);

    [[nodiscard]] Vp9FrameContainer GetCurrentFrame();

    [[nodiscard]] std::optional<std::vector<u8>> ComposeCompressedHeader();
    [[nodiscard]] VpxBitStreamWriter ComposeUncompressedHeader();

    std::array<s8, 4> loop_filter_ref_deltas{};
    std::array<s8, 2> loop_filter_mode_deltas{};

    Common::ScratchBuffer<u8> frame_scratch;
    Vp9FrameContainer next_frame{};
    std::array<Vp9EntropyProbs, 4> frame_ctxs{};
    bool swap_ref_indices{};

    Segmentation last_segmentation{};
    PictureInfo current_picture_info{};
    Vp9PictureInfo current_frame_info{};
    Vp9EntropyProbs prev_frame_probs{};
};

}
}

extern "C" {

u64 xspe_nvdec_h264_parameter_sets(void);
u8 xspe_nvdec_vp8_header(u32 key, u32 version, u32 first_part, u32 width, u32 height);

extern thread_local constinit u8 xspe_nvdec_pic[0x300];
extern thread_local constinit u8 xspe_nvdec_header[512];
}
