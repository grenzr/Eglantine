// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <atomic>
#include <boost/container/small_vector.hpp>
#include <bit>
#include <bitset>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include "common/algorithm.h"
#include "common/assert.h"
#include "common/game_ids.h"
#include "common/logging.h"
#include "common/settings.h"
#include "common/switches.h"
#include "shader_recompiler/exception.h"
#include "core/core.h"
#include "video_core/gpu_split.h"
#include "video_core/nx2_debug_control.h"
#include "video_core/nx2_diag.h"
#include "video_core/nx2_perf.h"
#include "video_core/nx2_compute_writes.h"
#include "video_core/buffer_cache/storage_buffer_size.h"
#include "video_core/nx2_profile.h"
#include "video_core/nx2.h"
#include "video_core/engines/fermi_2d.h"
#include "video_core/texture_cache/texture_cache_base.h"
#include "video_core/engines/kepler_compute.h"
#include "video_core/engines/native_upscale.h"
#include "video_core/legends_za_upscale.h"
#include "video_core/engines/maxwell_3d.h"
#include "video_core/game_dlss_status.h"
#include "video_core/memory_manager.h"
#include "video_core/mme_dma.h"
#include "video_core/native_query_trace.h"
#include "video_core/ocarina_upscale.h"
#include "video_core/upscaler.h"
#ifdef ARCHITECTURE_x86_64
#include "video_core/macro_turing_jit.h"
#endif
#include "video_core/rasterizer_interface.h"
#include "video_core/texture_cache/image_info.h"
#include "video_core/texture_cache/util.h"
#include "video_core/textures/decoders.h"
#include "video_core/native_tensor_programs.h"

namespace Tegra::Engines {

void KeplerCompute::BindRasterizer(VideoCore::RasterizerInterface* rasterizer_) {
    rasterizer = rasterizer_;
    upload_state.BindRasterizer(rasterizer);
}

void KeplerCompute::ConsumeSinkImpl(Core::System& system) {
    for (auto [method, value] : method_sink) {
        if (method < native_registers.size()) {
            native_registers[method] = value;
        }
        if (method < Regs::NUM_REGS) {
            regs.reg_array[method] = value;
        }
    }
    method_sink.clear();
}

void KeplerCompute::CallStateMethod(Core::System& system, u32 method, u32 method_argument) {
    if (method < native_registers.size()) {
        native_registers[method] = method_argument;
    }
    if (method < Regs::NUM_REGS) {
        regs.reg_array[method] = method_argument;
    }
}

size_t KeplerCompute::CallStateMethodRun(const u64* entry, size_t max_words) {
    size_t count = 0;
    do {
        const u64 word = entry[count];
        const u32 method = static_cast<u32>((word >> 8) & 0xffff);
        const u32 value = static_cast<u32>(word >> 32);
        if (method < native_registers.size()) {
            native_registers[method] = value;
        }
        if (method < Regs::NUM_REGS) {
            regs.reg_array[method] = value;
        }
        ++count;
        if (count >= max_words) {
            break;
        }
        const u64 next = entry[count];
        const u32 next_method = static_cast<u32>((next >> 8) & 0xffff);
        if ((next & 0x6f) != 0x42 ||
            (next_method < execution_mask.size() && execution_mask[next_method])) {
            break;
        }
    } while (true);
    return count;
}

void KeplerCompute::ProcessNativeReportSemaphore(u32 argument) {
    const GPUVAddr address = (GPUVAddr{native_registers[0x6c0] & 0x1ffffff} << 32) |
                             native_registers[0x6c1];
    const u32 payload = native_registers[0x6c2];
    const u32 operation = argument & 3;
    const bool one_word = (argument >> 28) & 1;
    static u32 logged{};
    if (logged++ < 32) {
        LOG_INFO(HW_GPU, "Native compute report semaphore {:#x} = {:#x}, control {:#x}", address,
                 payload, argument);
    }
    if (operation != 0 && operation != 2) {
        LOG_WARNING(HW_GPU, "Native compute report semaphore operation {} not supported", operation);
        return;
    }
    if (address == 0) {
        return;
    }
    if ((argument >> 3) & 1) {
        const u32 reduction = (argument >> 9) & 7;
        Tegra::Nx2NoteSemaphoreRelease(address, sizeof(u32));
        rasterizer->SignalFence([this, address, payload, reduction] {
            const u32 value = ReduceSemaphore(reduction, false,
                                              memory_manager.Read<u32>(address), payload);
            memory_manager.Write<u32>(address, value);
            if (const auto device = memory_manager.GpuToCpuAddress(address)) {
                Tegra::Nx2SemaphoreWaiters::Get().OnWrite(*device, value);
            }
        });
        return;
    }
    rasterizer->Query(address, VideoCommon::QueryType::Payload,
                      one_word ? VideoCommon::QueryPropertiesFlags::IsAFence
                               : VideoCommon::QueryPropertiesFlags::HasTimeout,
                      payload, 0);
}

bool KeplerCompute::ProcessNativeMethod(Core::System& system, u32 method, u32 argument, bool is_last_call) {
    if (native_context && !front_macros) {
        if (method == 0x45) native_compute_uploaded = true;
        native_macro = native_compute_uploaded ? &native_context->compute_engine : &native_context->engine;
        native_macro_positions = native_compute_uploaded ? std::span<u32>{native_context->compute_positions} : std::span<u32>{native_context->positions};
    }
    if (method >= native_registers.size()) {
        LOG_ERROR(HW_GPU, "Native compute method out of range: {:#x}", method);
        return true;
    }
    if (method >= 0xe00) {
        if (!native_executing_macro) {
            if (method & 1) { LOG_ERROR(HW_GPU, "Native compute macro starts on argument method"); return true; }
            native_executing_macro = method;
        }
        native_parameters.push_back(argument);
        if (!is_last_call) return true;
        const u32 start = NativeMacroStart(native_starts, native_compute_uploaded,
                                           (*native_executing_macro - 0xe00) / 2);
        native_executing_macro_logged = native_executing_macro;
        native_executing_macro.reset();
        static const u32 watch = [] {
            const char* value = Common::Switch::Get("EDEN_NX2_SEM_WATCH");
            return value ? static_cast<u32>(std::strtoull(value, nullptr, 16)) : 0U;
        }();
        const bool watched = watch != 0 && std::ranges::any_of(native_parameters,
            [](u32 parameter) { return (parameter & ~0xfU) == watch; });
        if (watched) {
            LOG_INFO(HW_GPU, "Semaphore watch: compute macro start={:#x} parameters={:08x}",
                     start, fmt::join(native_parameters, ","));
        }
        if (static const bool mme_dump = Common::Switch::Get("EDEN_NX2_MME_DUMP") != nullptr; mme_dump) {
            if (!native_mme_dumped && start == 0xda) {
                native_mme_dumped = true;
                std::ofstream dump(fmt::format("native-compute-mme-{}.bin", fmt::ptr(this)),
                                   std::ios::binary);
                dump.write(reinterpret_cast<const char*>(native_macro->native_code.data()),
                           sizeof(native_macro->native_code));
            }
            LOG_INFO(HW_GPU, "MME call engine {} method {:#x} start={:#x} parameters={:08x}",
                     fmt::ptr(this), *native_executing_macro_logged, start,
                     fmt::join(native_parameters, ","));
        }
        if (native_data_ram) native_macro->native_interpreter.active_dram = native_data_ram;
        const u32 dram0_before = (*native_macro->native_interpreter.active_dram)[0x27];
        constexpr u32 data_upload = KEPLER_COMPUTE_REG_INDEX(data_upload);
        boost::container::small_vector<u32, 64> upload_batch;
        const auto flush_upload_batch = [&] {
            if (upload_batch.empty()) {
                return;
            }
            const u32 count = static_cast<u32>(upload_batch.size());
            VideoCommon::Nx2Profile::Scope method_scope{VideoCommon::Nx2Profile::Zone::Method};
            CallMultiMethod(system, data_upload, upload_batch.data(), count, count);
            upload_batch.clear();
        };
        bool used_dma = false;
        const auto emit = [&](u32 address, u32 value) {
            static u32 diagnostic_writes{};
            static const bool log_emits = Common::Switch::Get("EDEN_NX2_SEM_WATCH_EMITS") != nullptr;
            if (watched && log_emits) LOG_INFO(HW_GPU, "Semaphore watch: compute macro emit {:#x} = {:#x}", address, value);
            if (diagnostic_writes++ < 4096) LOG_DEBUG(HW_GPU, "Native compute MME emit method={:#x}, value={:#x}", address, value);
            if (address >= 0xe00) {
                flush_upload_batch();
                return false;
            }
            if (address == data_upload && upload_state.CanFastLinearBatch()) {
                native_registers[address] = value;
                if (address < Regs::NUM_REGS) {
                    regs.reg_array[address] = value;
                }
                upload_batch.push_back(value);
                return true;
            }
            flush_upload_batch();
            VideoCommon::Nx2Profile::Scope method_scope{VideoCommon::Nx2Profile::Zone::Method};
            CallMethod(system, address, value, true);
            if (MmeDma::IsDma(address)) {
                used_dma = true;
                RunMacroDma(nullptr, native_registers, native_parameters, address, value);
            }
            return true;
        };
#ifdef ARCHITECTURE_x86_64
        static const bool use_jit = [] {
            const char* value = Common::Switch::Get("EDEN_NX2_MME_JIT");
            return value == nullptr || value[0] != '0';
        }();
        if (use_jit && !watched) {
            if (!native_macro->native_jit) {
                native_macro->native_jit = std::make_shared<TuringMacroJit>();
            }
            native_macro->native_jit->Prepare(native_macro->native_code,
                                              native_macro->native_code_generation);
            const auto result = native_macro->native_jit->Execute(
                start, native_parameters,
                std::span<u32>{*native_macro->native_interpreter.active_dram},
                [&](u32 address) { return address < native_registers.size() ? native_registers[address] : 0U; },
                emit);
            if (!result.success) {
                native_macro->native_execution_failed = true;
                LOG_ERROR(HW_GPU, "Native MME (JIT) failed: compute start={:#x}, consumed={}/{}, error={}",
                          start, result.consumed, native_parameters.size(), result.error);
            }
            flush_upload_batch();
            native_parameters.clear();
            return true;
        }
#endif
        static const bool use_memo = [] {
            const char* value = Common::Switch::Get("EDEN_NX2_MME_MEMO");
            return value == nullptr || value[0] != '0';
        }();
        auto& memo = native_macro->native_memo;
        if (use_memo && !watched) {
            memo.Synchronize(native_macro->native_code_generation);
            if (std::remove_reference_t<decltype(memo)>::Effects effects;
                memo.Find(start, native_parameters, *native_macro->native_interpreter.active_dram,
                          effects)) {
                auto& data_ram = *native_macro->native_interpreter.active_dram;
                for (size_t i = 0; i < effects.data_ram_writes.size(); i += 2) {
                    data_ram[effects.data_ram_writes[i]] = effects.data_ram_writes[i + 1];
                }
                for (size_t i = 0; i < effects.writes.size(); i += 2) {
                    emit(effects.writes[i], effects.writes[i + 1]);
                }
                flush_upload_batch();
                native_parameters.clear();
                return true;
            }
            native_macro->native_writes.clear();
        }
        native_memo_parameters.assign(native_parameters.begin(), native_parameters.end());
        const u64 code_generation = native_macro->native_code_generation;
        const auto result = native_macro->native_interpreter.Execute(native_macro->native_code,
            start, native_parameters,
            [&](u32 address) { return address < native_registers.size() ? native_registers[address] : 0U; },
            [&](u32 address, u32 value) {
                if (use_memo) {
                    native_macro->native_writes.emplace_back(address, value);
                }
                return emit(address, value);
            });
        flush_upload_batch();
        const auto& interpreter = native_macro->native_interpreter;
        if (use_memo && !watched && result.success && !used_dma && !interpreter.read_registers &&
            !interpreter.reread_data_ram && code_generation == native_macro->native_code_generation) {
            memo.Store(start, native_memo_parameters, interpreter.data_ram_reads,
                       interpreter.data_ram_writes, native_macro->native_writes);
        }
        if (static const bool mme_dump = Common::Switch::Get("EDEN_NX2_MME_DUMP") != nullptr;
            mme_dump && (*native_macro->native_interpreter.active_dram)[0x27] != dram0_before) {
            LOG_INFO(HW_GPU, "MME data RAM[0x27] {:#x} -> {:#x} by engine {} macro start={:#x}",
                     dram0_before, (*native_macro->native_interpreter.active_dram)[0x27], fmt::ptr(this),
                     start);
        }
        if (!result.success) {
            native_macro->native_execution_failed = true;
            if (static const bool diagnostics = Common::Switch::Get("EDEN_NATIVE_DRAW_DIAGNOSTICS") != nullptr;
                diagnostics) {
                std::ofstream dump("native-compute-mme.bin", std::ios::binary);
                dump.write(reinterpret_cast<const char*>(native_macro->native_code.data()), sizeof(native_macro->native_code));
            }
            LOG_ERROR(HW_GPU, "Native MME failed: compute start={:#x}, pc={:#x}, consumed={}/{}, error={}, parameters={:08x}",
                start, result.pc, result.consumed, native_parameters.size(), result.error,
                fmt::join(native_parameters, ","));
        }
        native_parameters.clear();
        return true;
    }
    native_registers[method] = argument;
    if (method == 0x6c3) {
        ProcessNativeReportSemaphore(argument);
        return true;
    }
    if (method == 0x5a || (method >= 0xc6 && method <= 0x108)) {
        VideoCommon::TraceNativeQuery(12, memory_manager.GetID(), method, 0, 0, argument, 0);
    }
    if (method == 0x107) {
        const GPUVAddr address = ((GPUVAddr{native_registers[0xc6]} << 32) |
            native_registers[0xc7]) << 8;
        const GPUVAddr program = (GPUVAddr{native_registers[0xc8 + 49] & 0x1ffff} << 32) |
            native_registers[0xc8 + 48];
        const u32 control = native_registers[0xa7];
        LOG_DEBUG(HW_GPU, "Native inline QMD: address={:#x}, program={:#x}, control={:#x}, grid={}/{}/{}",
            address, program, control, native_registers[0xc8 + 12],
            native_registers[0xc8 + 13] & 0xffff, native_registers[0xc8 + 14] & 0xffff);
        if (static const bool diagnostics = Common::Switch::Get("EDEN_NATIVE_DRAW_DIAGNOSTICS") != nullptr;
            diagnostics) {
            std::ofstream dump("native-inline-qmd.bin", std::ios::binary);
            dump.write(reinterpret_cast<const char*>(native_registers.data() + 0xc8), 256);
            std::ofstream registers("native-inline-compute-registers.bin", std::ios::binary);
            registers.write(reinterpret_cast<const char*>(native_registers.data()), sizeof(native_registers));
            if (memory_manager.IsFullyMappedRange(program, 0x10000)) {
                std::vector<u8> code(0x10000);
                memory_manager.ReadBlockUnsafe(program, code.data(), code.size());
                std::ofstream shader("native-inline-compute-shader.bin", std::ios::binary);
                shader.write(reinterpret_cast<const char*>(code.data()), code.size());
            }
        }
        if (!memory_manager.IsFullyMappedRange(address, 256)) {
            native_macro->native_execution_failed = true;
            LOG_ERROR(HW_GPU, "Unmapped native inline QMD destination");
            return true;
        }
        rasterizer->AccelerateInlineToMemory(address, 256,
            std::span<const u8>{reinterpret_cast<const u8*>(native_registers.data() + 0xc8), 256});
        if ((control & (1U << 24)) || !(native_registers[0xcc] & (1U << 12))) {
            const u32 previous = native_registers[0xad];
            native_registers[0xad] = static_cast<u32>(address >> 8);
            ProcessNativeMethod(system, 0xb0, 3, true);
            native_registers[0xad] = previous;
        }
        return true;
    }
    if (front_macros && method >= 0x45 && method <= 0x48) {
        return true;
    }
    switch (method) {
    case 0x45: native_macro->ClearCode(argument); return true;
    case 0x46: native_macro->AddCode(0, argument); return true;
    case 0x47: native_bind_pointer = argument; return true;
    case 0x48:
        if (native_bind_pointer < native_starts.starts.size()) BindNativeMacroStart(native_starts, native_bind_pointer++, argument);
        else LOG_ERROR(HW_GPU, "Native compute macro bind out of bounds");
        return true;
    case 0xae: case 0xaf: case 0xb0: {
        const GPUVAddr qmd_address = GPUVAddr{native_registers[0xad]} << 8;
        const bool trace_queries =
            !VideoCommon::Nx2Perf::On(VideoCommon::Nx2Perf::Opt::QueryDiagnostics) ||
            VideoCommon::NativeQueryTraceEnabled();
        if (trace_queries) {
            VideoCommon::TraceNativeQuery(9, memory_manager.GetID(), qmd_address,
                memory_manager.GpuToCpuAddress(qmd_address).value_or(0), method, argument, 0);
        }
        if (method == 0xae || (method == 0xaf && !(argument & 2)) ||
            (method == 0xb0 && ((argument & 15) == 0 || (argument & 15) == 1))) return true;
        static const bool qmd_diagnostics = Common::Switch::Get("EDEN_NATIVE_DRAW_DIAGNOSTICS") != nullptr;
        if ((argument & 15) == 12 && qmd_diagnostics) {
            static u32 captured{};
            if (captured++ == 0 && memory_manager.IsFullyMappedRange(qmd_address, 256)) {
                std::array<u32, 64> descriptor{};
                memory_manager.ReadBlockUnsafe(qmd_address, descriptor.data(), sizeof(descriptor));
                std::ofstream dump("native-increment-qmd.bin", std::ios::binary);
                dump.write(reinterpret_cast<const char*>(descriptor.data()), sizeof(descriptor));
                LOG_WARNING(HW_GPU, "Native increment dependency descriptor: address={:#x}, words={:08x}",
                    qmd_address, fmt::join(descriptor, ","));
            }
        }
        const auto error = native_qmd.Signal(qmd_address, argument,
            [&](u64 address, NativeQmdScheduler::Descriptor& descriptor) {
                if (!memory_manager.IsFullyMappedRange(address, sizeof(descriptor))) return false;
                memory_manager.ReadBlockUnsafe(address, descriptor.data(), sizeof(descriptor));
                if (static u32 logged{}; (descriptor[53] & (1U << 23)) && logged < 8) {
                    ++logged;
                    LOG_INFO(HW_GPU, "Native QMD {:#x} releases: {:08x} | {:08x} | {:08x}", address,
                             fmt::join(std::span{descriptor}.subspan(24, 4), ","),
                             fmt::join(std::span{descriptor}.subspan(28, 4), ","),
                             fmt::join(std::span{descriptor}.subspan(52, 4), ","));
                }
                for (u32 slot = 0; slot < 2 && trace_queries; ++slot) {
                    const u32 flags = descriptor[25 + slot * 4];
                    if (!(flags & (1U << 23))) continue;
                    const GPUVAddr destination = (GPUVAddr{flags & 0xff} << 32) | descriptor[24 + slot * 4];
                    VideoCommon::TraceNativeQuery(7 + slot, memory_manager.GetID(), destination,
                        memory_manager.GpuToCpuAddress(destination).value_or(0),
                        descriptor[4], descriptor[26 + slot * 4], flags);
                }
                return true;
            },
            [&](u64 address, u32 payload, u32 flags) {
                const bool four_words = (flags >> 30) == 0;
                if (!memory_manager.IsFullyMappedRange(address, four_words ? 16 : sizeof(payload))) return false;
                if (const auto device = memory_manager.GpuToCpuAddress(address);
                    device && (flags & ((1U << 26) | (1U << 19)))) {
                    Tegra::Nx2SemaphoreWaiters::Get().Note(
                        *device, payload, Tegra::Nx2SemaphoreWaiters::Event::Queued);
                }
                if (flags & ((1U << 26) | (1U << 19))) {
                    Tegra::Nx2NoteSemaphoreRelease(address, sizeof(u32));
                }
                if (flags & (1U << 26)) {
                    rasterizer->SignalFence([this, address, payload, flags] {
                        const u32 value = ReduceSemaphore((flags >> 20) & 7, (flags >> 24) & 1,
                                                          memory_manager.Read<u32>(address), payload);
                        memory_manager.Write<u32>(address, value);
                        if (const auto device = memory_manager.GpuToCpuAddress(address)) {
                            Tegra::Nx2SemaphoreWaiters::Get().OnWrite(*device, value);
                        }
                        static const u64 watch = [] {
                            const char* text = Common::Switch::Get("EDEN_NX2_SEM_WATCH");
                            return text ? u64{std::strtoull(text, nullptr, 16)} : u64{};
                        }();
                        if (watch != 0 && (address & ~u64{0xf}) == watch) {
                            LOG_INFO(HW_GPU, "Semaphore watch: QMD release reduction {:#x} -> {:#x}", address, value);
                        }
                        if (!VideoCommon::Nx2Perf::On(VideoCommon::Nx2Perf::Opt::QueryDiagnostics) ||
                            VideoCommon::NativeQueryTraceEnabled()) {
                            VideoCommon::TraceNativeQuery(1, memory_manager.GetID(), address,
                                memory_manager.GpuToCpuAddress(address).value_or(0), 0, value, 1U << 26);
                        }
                    });
                } else if (four_words) {
                    rasterizer->Query(address, VideoCommon::QueryType::Payload,
                        VideoCommon::QueryPropertiesFlags::IsAFence | VideoCommon::QueryPropertiesFlags::HasTimeout,
                        payload, 0);
                } else if (flags & (1U << 19)) {
                    rasterizer->SignalFence([this, address, payload] {
                        const u32 value = (std::max)(memory_manager.Read<u32>(address), payload);
                        memory_manager.Write<u32>(address, value);
                        if (const auto device = memory_manager.GpuToCpuAddress(address)) {
                            Tegra::Nx2SemaphoreWaiters::Get().OnWrite(*device, value);
                        }
                    });
                } else {
                    static const u64 watch = [] {
                        const char* text = Common::Switch::Get("EDEN_NX2_SEM_WATCH");
                        return text ? u64{std::strtoull(text, nullptr, 16)} : u64{};
                    }();
                    if (watch != 0 && (address & ~u64{0xf}) == (watch & ~u64{0xf})) {
                        LOG_INFO(HW_GPU, "Semaphore watch: QMD release {:#x} = {:#x} flags {:#x}", address, payload, flags);
                    }
                    rasterizer->Query(address, VideoCommon::QueryType::Payload,
                        VideoCommon::QueryPropertiesFlags::IsAFence, payload, 0);
                }
                return true;
            }, [&](const auto& descriptor) { return DispatchNativeCompute(descriptor); });
        if (error.empty()) {
            LOG_DEBUG(HW_GPU, "Native QMD control action={:#x}, QMD={:#x}", argument, qmd_address);
            return true;
        }
        native_macro->native_execution_failed = true;
        static std::unordered_map<u64, u32> failures;
        const u64 failure_key =
            (error == "native shader dispatch required" ? regs.code_loc.Address() : qmd_address) ^
            std::hash<std::string_view>{}(error);
        if (failures[failure_key]++ >= 2) {
            return true;
        }
        std::array<u32, 128> qmd{};
        if (memory_manager.IsFullyMappedRange(qmd_address, sizeof(qmd))) {
            memory_manager.ReadBlockUnsafe(qmd_address, qmd.data(), sizeof(qmd));
        }
        LOG_ERROR(HW_GPU, "Native QMD failed: {}", error);
        if (qmd_diagnostics && memory_manager.IsFullyMappedRange(qmd_address, sizeof(qmd))) {
            std::ofstream dump("native-qmd.bin", std::ios::binary);
            dump.write(reinterpret_cast<const char*>(qmd.data()), sizeof(qmd));
            std::ofstream macros("native-dispatch-mme.bin", std::ios::binary);
            macros.write(reinterpret_cast<const char*>(native_macro->native_code.data()), sizeof(native_macro->native_code));
            std::ofstream registers("native-dispatch-registers.bin", std::ios::binary);
            registers.write(reinterpret_cast<const char*>(native_registers.data()), sizeof(native_registers));
        }
        LOG_ERROR(HW_GPU, "Native compute dispatch unsupported: method={:#x}, value={:#x}, QMD={:#x}, words={:08x}", method, argument,
                  qmd_address, fmt::join(qmd, ","));
        return true;
    }
    default:
        if (method < Regs::NUM_REGS) regs.reg_array[method] = argument;
        return method != KEPLER_COMPUTE_REG_INDEX(exec_upload) && method != KEPLER_COMPUTE_REG_INDEX(data_upload);
    }
}

void KeplerCompute::CallMethod(Core::System& system, u32 method, u32 method_argument, bool is_last_call) {
    if (front_macros && !VideoCommon::GpuSplit::OnBackThread()) [[unlikely]] {
        ReleaseFront();
    }
    if (native_mode) {
        if (method < native_plain_methods.size() && native_plain_methods[method]) {
            native_registers[method] = method_argument;
            if (method < Regs::NUM_REGS) {
                regs.reg_array[method] = method_argument;
            }
            return;
        }
        if (ProcessNativeMethod(system, method, method_argument, is_last_call)) return;
    }
    if (method >= Regs::NUM_REGS) {
        LOG_ERROR(HW_GPU, "Compute register out of range: {:#x}", method);
        return;
    }

    regs.reg_array[method] = method_argument;

    switch (method) {
    case KEPLER_COMPUTE_REG_INDEX(exec_upload): {
        UploadInfo info{.upload_address = upload_address,
                        .exec_address = upload_state.ExecTargetAddress(),
                        .copy_size = upload_state.GetUploadSize(),
                        .was_dirty = upload_dirty};
        if (uploads.size() >= MaxPendingUploads) {
            uploads.erase(uploads.begin(), uploads.begin() + MaxPendingUploads / 2);
        }
        uploads.push_back(info);
        upload_state.ProcessExec(regs.exec_upload.linear != 0);
        break;
    }
    case KEPLER_COMPUTE_REG_INDEX(data_upload): {
        upload_address = current_dma_segment;
        upload_dirty = current_dirty;
        current_dirty = false;
        upload_state.ProcessData(method_argument, is_last_call);
        break;
    }
    case KEPLER_COMPUTE_REG_INDEX(launch): {
        const GPUVAddr launch_desc_loc = regs.launch_desc_loc.Address();

        for (auto& data : uploads) {
            const GPUVAddr offset = data.exec_address - launch_desc_loc;
            if (offset / sizeof(u32) == LAUNCH_REG_INDEX(grid_dim_x)) {
                const bool source_dirty = memory_manager.IsMemoryDirty(data.upload_address, data.copy_size);
                if (data.was_dirty || source_dirty) {
                    indirect_compute = {data.upload_address};
                }
            }
        }
        uploads.clear();
        ProcessLaunch();
        indirect_compute = std::nullopt;
        break;
    }
    default:
        break;
    }
}

void KeplerCompute::CallMultiMethod(Core::System& system, u32 method, const u32* base_start, u32 amount, u32 methods_pending) {
    if (amount == 0) {
        return;
    }
    if (method == KEPLER_COMPUTE_REG_INDEX(data_upload) &&
        (!native_mode || upload_state.CanFastLinearBatch())) {
        if (native_mode) {
            if (front_macros && !VideoCommon::GpuSplit::OnBackThread()) {
                ReleaseFront();
            }
            const u32 last = base_start[amount - 1];
            native_registers[method] = last;
            if (method < Regs::NUM_REGS) {
                regs.reg_array[method] = last;
            }
        }
        upload_address = current_dma_segment;
        upload_dirty = current_dirty;
        current_dirty = false;
        upload_state.ProcessData(base_start, amount);
        return;
    }
    if (native_mode) {
        if (front_macros && !VideoCommon::GpuSplit::OnBackThread()) [[unlikely]] {
            ReleaseFront();
        }
        if (method < native_plain_methods.size() && native_plain_methods[method]) {
            const u32 last = base_start[amount - 1];
            native_registers[method] = last;
            if (method < Regs::NUM_REGS) {
                regs.reg_array[method] = last;
            }
            return;
        }
        for (u32 i = 0; i < amount; ++i) {
            CallMethod(system, method, base_start[i], methods_pending - i <= 1);
        }
        return;
    }
    for (u32 i = 0; i < amount; i++) {
        CallMethod(system, method, base_start[i], methods_pending - i <= 1);
    }
}

bool KeplerCompute::DispatchNativeCompute(const NativeQmdScheduler::Descriptor& qmd) {
    uploads.clear();
    launch_description = {};
    launch_description.grid_dim_x.Assign(qmd[12]);
    launch_description.grid_dim_y.Assign(qmd[13] & 0xffff);
    launch_description.grid_dim_z.Assign(qmd[14] & 0xffff);
    launch_description.shared_alloc.Assign(qmd[17] & 0x3ffff);
    launch_description.block_dim_x.Assign(qmd[18] >> 16);
    launch_description.block_dim_y.Assign(qmd[19] & 0xffff);
    launch_description.block_dim_z.Assign(qmd[19] >> 16);
    launch_description.const_buffer_enable_mask.Assign(qmd[20] & 0xff);
    launch_description.local_pos_alloc.Assign(qmd[23] & 0xffffff);
    launch_description.local_crs_alloc.Assign(qmd[50] & 0xffffff);
    regs.code_loc.address_low = qmd[48];
    regs.code_loc.address_high = qmd[49] & 0x1ffff;
    for (u32 slot = 0; slot < NumConstBuffers; ++slot) {
        const u32 high = qmd[33 + slot * 2];
        if (high & 0x1ff00) {
            LOG_ERROR(HW_GPU, "Native compute constant address exceeds supported GPU width");
            if (VideoCommon::Nx2Diag::CountersEnabled()) {
                VideoCommon::Nx2Diag::Diagnostics::Get().Note(true, regs.code_loc.Address(), 0, "dropped", 0, 0,
                                                              "constant address too wide");
            }
            return false;
        }
        auto& buffer = launch_description.const_buffer_config[slot];
        buffer.address_low = qmd[32 + slot * 2];
        buffer.address_high.Assign(high & 0xff);
        buffer.size.Assign(((high >> 19) & 0x1fff) << 4);
    }
    const u64 diag_code = regs.code_loc.Address();
    const u32 diag_groups = launch_description.grid_dim_x.Value() * launch_description.grid_dim_y.Value() *
                            launch_description.grid_dim_z.Value();
    const u32 diag_threads = launch_description.block_dim_x.Value() * launch_description.block_dim_y.Value() *
                             launch_description.block_dim_z.Value();
    const auto diag_note = [&](std::string_view outcome, std::string_view detail = {}) {
        namespace Diag = VideoCommon::Nx2Diag;
        if (!Diag::Active()) {
            return;
        }
        auto& diag = Diag::Diagnostics::Get();
        diag.Touch('c', diag_code, outcome, diag_groups, diag_threads, 0, 0);
        if (const u64 key = diag.ProgramKey(diag_code); diag.Inspecting(key)) {
            for (u32 slot = 0; slot < NumConstBuffers; ++slot) {
                const auto& buffer = launch_description.const_buffer_config[slot];
                std::vector<u32> words(std::min<u32>(buffer.size.Value(), 0x2000) / 4);
                if ((launch_description.const_buffer_enable_mask.Value() >> slot) & 1 && !words.empty() &&
                    memory_manager.IsFullyMappedRange(buffer.Address(), words.size() * 4)) {
                    memory_manager.ReadBlockUnsafe(buffer.Address(), words.data(), words.size() * 4);
                    diag.Observe(key, slot, words);
                }
            }
        }
        if (Diag::CountersEnabled()) {
            diag.Note(true, diag_code, 0, outcome, diag_groups, diag_threads, detail);
        }
        if (diag.Capturing()) {
            diag.Row(fmt::format("{}\tdispatch\t{:#x}\t0x0\t{}\t{}\t{}\t0\t0x0\t0\t0\t0x0\t0\t0\t0x0\tgrid={}x{}x{} block={}x{}x{}\t{:016x}\t0000000000000000",
                                 diag.NextSeq(), diag_code, outcome, diag_threads, diag_groups,
                                 launch_description.grid_dim_x.Value(), launch_description.grid_dim_y.Value(),
                                 launch_description.grid_dim_z.Value(), launch_description.block_dim_x.Value(),
                                 launch_description.block_dim_y.Value(), launch_description.block_dim_z.Value(),
                                 diag.ProgramKey(diag_code)));
        }
    };
    if (!launch_description.block_dim_x || !launch_description.block_dim_y || !launch_description.block_dim_z) {
        diag_note("dropped", "zero block dimension");
        return false;
    }
    if (VideoCommon::Nx2Diag::Ablates() &&
        VideoCommon::Nx2Diag::Diagnostics::Get().Ablated('c', diag_code)) {
        diag_note("ablated");
        return false;
    }
    if (RememberDlssMotionVectors()) {
        dlss_chain.active = true;
        dlss_chain.rejected = 0;
        dlss_chain.dispatches = 0;
        dlss_chain.pending.clear();
        Tegra::g_nx2_compute_mapping_sized.store(true, std::memory_order_relaxed);
    }
    const bool output_pass = dlss_chain.active && IsDlssOutputPass();
    constexpr u32 max_dispatches = 64;
    if (dlss_chain.active && !output_pass && ++dlss_chain.dispatches > max_dispatches) {
        dlss_chain.active = false;
        dlss_chain.pending.clear();
    }
    const GPUVAddr program = regs.code_loc.Address();
    if (dlss_chain.active) {
        if ((dlss_chain.failure != VideoCore::GameDlssReason::None ||
             GameDlssBlocker() != VideoCore::GameDlssReason::None) &&
            dlss_chain.programs.contains(program)) {
            return output_pass ? FinishDlssEvaluation() : true;
        }
        dlss_chain.pending.insert(program);
    }
    static const bool network_replace = [] {
        const char* value = Common::Switch::Get("EDEN_NX2_UPSCALE_REPLACE");
        return value == nullptr || std::string_view{value} != "0";
    }();
    if (network_replace && !dlss_chain.active &&
        (launch_description.const_buffer_enable_mask & 1)) {
        const auto& cbuf = launch_description.const_buffer_config[0];
        const GPUVAddr cbuf_address = (GPUVAddr{cbuf.address_high} << 32) | cbuf.address_low;
        const auto image = [&](u32 offset) -> std::optional<Texture::TICEntry> {
            if (offset + sizeof(u32) > cbuf.size.Value()) return std::nullopt;
            const u32 handle = memory_manager.Read<u32>(cbuf_address + offset);
            if (handle == 0 || (handle & 0xfffff) > regs.tic.limit) return std::nullopt;
            return GetTICEntry(handle & 0xfffff);
        };
        const auto upscale_pair = [](const std::optional<Texture::TICEntry>& from,
                                     const std::optional<Texture::TICEntry>& to,
                                     bool same_format) {
            if (!from || !to || (same_format && from->format != to->format) ||
                from->Address() == 0 || to->Address() == 0 ||
                from->Address() == to->Address() || !from->IsBlockLinear() ||
                !to->IsBlockLinear())
                return false;
            const u64 from_width = from->Width(), from_height = from->Height();
            const u64 to_width = to->Width(), to_height = to->Height();
            const u64 cross_a = to_width * from_height, cross_b = to_height * from_width;
            return from_width >= 64 && to_width > from_width && to_width <= from_width * 4 &&
                   (cross_a > cross_b ? cross_a - cross_b : cross_b - cross_a) * 32 <= cross_a;
        };
        const auto& [reads, stores] = NativeImageHandles(regs.code_loc.Address());
        std::optional<Texture::TICEntry> replacement_input;
        std::optional<Texture::TICEntry> replacement_output;
        if (native_upscale_input && !stores.empty()) {
            if (const auto store = FindNativeUpscaleOutput(native_upscale_input, stores, image,
                                                           upscale_pair)) {
                replacement_input = native_upscale_input;
                replacement_output = image(*store);
            }
        }
        bool skipping{};
        if (reads.size() == 1 && stores.empty() && reads.front() == 0x58) {
            RememberNativeUpscaleInput();
            if (native_upscale_input) {
                network_skip_remaining = 32;
                skipping = true;
            }
        } else if (!replacement_input && network_skip_remaining > 0) {
            --network_skip_remaining;
            skipping = true;
        }
        if (replacement_input && replacement_output) {
            const auto surface = [](const Texture::TICEntry& tic)
                -> std::optional<Fermi2D::Surface> {
                using RTFormat = Tegra::RenderTargetFormat;
                Fermi2D::Surface result{};
                switch (tic.format) {
                case Texture::TextureFormat::B10G11R11:
                    result.format = RTFormat::B10G11R11_FLOAT;
                    break;
                case Texture::TextureFormat::R16G16B16A16:
                    result.format = RTFormat::R16G16B16A16_FLOAT;
                    break;
                case Texture::TextureFormat::A8B8G8R8:
                    result.format = RTFormat::A8B8G8R8_UNORM;
                    break;
                case Texture::TextureFormat::A2B10G10R10:
                    result.format = RTFormat::A2B10G10R10_UNORM;
                    break;
                default:
                    return std::nullopt;
                }
                if (tic.Address() == 0 || !tic.IsBlockLinear()) {
                    return std::nullopt;
                }
                result.linear = Fermi2D::MemoryLayout::BlockLinear;
                result.block_width.Assign(tic.block_width);
                result.block_height.Assign(tic.block_height);
                result.block_depth.Assign(tic.block_depth);
                result.depth = 1;
                result.width = tic.Width();
                result.height = tic.Height();
                result.addr_upper = static_cast<u32>(tic.Address() >> 32);
                result.addr_lower = static_cast<u32>(tic.Address());
                return result;
            };
            const auto source = surface(*replacement_input);
            const auto dest = surface(*replacement_output);
            if (source && dest) {
                const bool decodes_srgb = [&] {
                    const GPUVAddr program = regs.code_loc.Address();
                    std::array<u32, 0x400> block{};
                    bool threshold = false, exponent = false;
                    for (u64 offset = 0; offset < 0x20000 && !(threshold && exponent);
                         offset += sizeof(block)) {
                        if (!memory_manager.IsFullyMappedRange(program + offset, sizeof(block)))
                            break;
                        memory_manager.ReadBlock(program + offset, block.data(), sizeof(block));
                        for (size_t word = 0; word < block.size(); word += 4) {
                            const u32 opcode = block[word] & 0xfff;
                            threshold |= opcode == 0x434 && block[word + 1] == 0x292d292d;
                            exponent |= opcode == 0x832 && block[word + 1] == 0x40cc40cc;
                        }
                    }
                    return threshold && exponent;
                }();
                const Fermi2D::Config config{
                    .operation = decodes_srgb ? Fermi2D::Operation::SrcCopySrgbToLinear
                                              : Fermi2D::Operation::SrcCopy,
                    .filter = Fermi2D::Filter::Bilinear,
                    .must_accelerate = true,
                    .dst_x0 = 0,
                    .dst_y0 = 0,
                    .dst_x1 = static_cast<s32>(replacement_output->Width()),
                    .dst_y1 = static_cast<s32>(replacement_output->Height()),
                    .src_x0 = 0,
                    .src_y0 = 0,
                    .src_x1 = static_cast<s32>(replacement_input->Width()),
                    .src_y1 = static_cast<s32>(replacement_input->Height()),
                };
                const bool done = rasterizer->AccelerateSurfaceCopy(*source, *dest, config);
                LOG_INFO(HW_GPU,
                         "Native network pass {:#x} replaced by input copy {}->{} ({}): {}",
                         regs.code_loc.Address(), replacement_input->Address(),
                         replacement_output->Address(), decodes_srgb ? "sRGB" : "plain", done);
                native_upscale_input.reset();
                network_skip_remaining = 0;
                return true;
            }
        }
        if (skipping) {
            return true;
        }
    }

    const bool emulates_tensor = EmulatesNativeTensorPrograms();
    if (const u64 epoch = VideoCore::Nx2Debug::UnrejectEpoch(); epoch != seen_unreject_epoch) {
        seen_unreject_epoch = epoch;
        rejected_compute_programs.clear();
    }
    if (const auto rejected = rejected_compute_programs.find(program);
        rejected != rejected_compute_programs.end() &&
        rejected->second.emulates_tensor == emulates_tensor &&
        !VideoCommon::Nx2Diag::Active()) {
        diag_note("failed", rejected->second.message);
        if (dlss_chain.active) {
            ++dlss_chain.rejected;
            return output_pass ? FinishDlssEvaluation() : false;
        }
        if (rejected->second.matrix_multiply) {
            if (Settings::GetCurrentProgramID() == VideoCommon::LegendsZA::ProgramId &&
                TryLegendsZAUpscale()) {
                return true;
            }
            if (rejected->second.upscale_failures < 2) {
                if (UpscaleInsteadOfNativeProgram()) {
                    return true;
                }
                ++rejected->second.upscale_failures;
            }
        }
        if (output_pass) {
            return FinishDlssEvaluation();
        }
        return false;
    }
    bool dispatched = true;
    try {
        rasterizer->DispatchCompute();
        diag_note("ok");
    } catch (const Shader::Exception& error) {
        diag_note("failed", error.what());
        static std::unordered_set<std::string> logged;
        if (logged.insert(error.what()).second) {
            LOG_ERROR(HW_GPU, "Native compute shader rejected: {}", error.what());
        }
        dispatched = false;
        const bool matrix_multiply =
            std::string_view{error.what()}.find("matrix multiply") != std::string_view::npos;
        auto& rejected = rejected_compute_programs[program];
        rejected.message = error.what();
        rejected.emulates_tensor = emulates_tensor;
        rejected.matrix_multiply = matrix_multiply;
        rejected.upscale_failures = 0;
        if (dlss_chain.active) {
            ++dlss_chain.rejected;
        } else if (matrix_multiply) {
            DescribeNativeResources(qmd);
            if (Settings::GetCurrentProgramID() == VideoCommon::LegendsZA::ProgramId &&
                TryLegendsZAUpscale()) {
                return true;
            }
            if (CopySceneForStarFoxCutsceneNetwork()) {
                return true;
            }
            if (UpscaleInsteadOfNativeProgram()) {
                return true;
            }
            ++rejected.upscale_failures;
            FollowPhotoUpscale();
            return UpscaleFromConstBuffers();
        }
    }
    if (dispatched && !dlss_chain.active && photo_upscale.window_left != 0) {
        UpscaleFromConstBuffers();
    }
    if (output_pass) {
        return FinishDlssEvaluation() || dispatched;
    }
    return dispatched;
}

namespace {
constexpr u32 DLSS_NETWORK_CLEAN_EVALUATIONS = 8;
constexpr u32 DLSS_NETWORK_GOOD_CHECKS = 30;
constexpr u32 DLSS_NETWORK_BAD_CHECKS = 10;
constexpr u32 DLSS_CHECK_MISMATCH_PERCENT = 3;

bool IsXenobladeDlss() {
    return Settings::GetCurrentProgramID() == Common::GameIds::XenobladeChronicles3ProgramId;
}

bool IsDlssFormatPair(const Texture::TICEntry& input, const Texture::TICEntry& output) {
    return input.format == output.format ||
           (IsXenobladeDlss() && input.format == Texture::TextureFormat::B10G11R11 &&
            output.format == Texture::TextureFormat::A8B8G8R8);
}
}

VideoCore::GameDlssReason KeplerCompute::GameDlssBlocker() const {
    using VideoCore::GameDlssReason;
    static const bool forced_replacement = Common::Switch::Get("EDEN_NX2_DLSS_REPLACEMENT") != nullptr;
    if (forced_replacement || IsXenobladeDlss() ||
        VideoCore::Upscaler::Effective() == Settings::Upscaler::Fsr ||
        VideoCore::Upscaler::Effective() == Settings::Upscaler::Bilinear) {
        return GameDlssReason::TurnedOff;
    }
    if (rasterizer->UsesNvidiaDlss()) {
        return GameDlssReason::NvidiaDlss;
    }
    const auto& scale = Settings::values.resolution_info;
    if (scale.up_scale != 1 || scale.down_shift != 0) {
        return GameDlssReason::ResolutionScaling;
    }
    if (!rasterizer->SupportsGameDlssNetwork()) {
        return GameDlssReason::Unsupported;
    }
    return GameDlssReason::None;
}

bool KeplerCompute::EmulatesNativeTensorPrograms() const {
    if (dlss_chain.active) {
        return dlss_chain.failure == VideoCore::GameDlssReason::None &&
               GameDlssBlocker() == VideoCore::GameDlssReason::None;
    }
    const u64 program_id = Settings::GetCurrentProgramID();
    return (VideoCommon::LowersNativeTensorPrograms(program_id) &&
            !VideoCommon::UsesCompactNativeTensorPrograms(program_id)) ||
           UsesCompactTensorPrograms();
}

bool KeplerCompute::UsesCompactTensorPrograms() const {
    return !dlss_chain.active &&
           VideoCommon::UsesCompactNativeTensorPrograms(Settings::GetCurrentProgramID()) &&
           rasterizer != nullptr && rasterizer->SupportsGameDlssNetwork();
}

void KeplerCompute::CheckDlssNetwork() {
    dlss_chain.checked = rasterizer->CanProbeGameDlssOutput();
    if (!dlss_chain.checked) {
        return;
    }
    const auto& cbuf = launch_description.const_buffer_config[0];
    const GPUVAddr cbuf_address = (GPUVAddr{cbuf.address_high} << 32) | cbuf.address_low;
    const auto surface = [&](u32 offset) -> std::optional<Fermi2D::Surface> {
        const u32 tic_index = memory_manager.Read<u32>(cbuf_address + offset) & 0xfffff;
        if (tic_index > regs.tic.limit) {
            return std::nullopt;
        }
        const auto tic = GetTICEntry(tic_index);
        using RTFormat = Tegra::RenderTargetFormat;
        Fermi2D::Surface result{};
        switch (tic.format) {
        case Texture::TextureFormat::B10G11R11:
            result.format = RTFormat::B10G11R11_FLOAT;
            break;
        case Texture::TextureFormat::R16G16B16A16:
            result.format = RTFormat::R16G16B16A16_FLOAT;
            break;
        case Texture::TextureFormat::A8B8G8R8:
            result.format = RTFormat::A8B8G8R8_UNORM;
            break;
        case Texture::TextureFormat::A2B10G10R10:
            result.format = RTFormat::A2B10G10R10_UNORM;
            break;
        default:
            return std::nullopt;
        }
        if (tic.Address() == 0 || !tic.IsBlockLinear()) {
            return std::nullopt;
        }
        result.linear = Fermi2D::MemoryLayout::BlockLinear;
        result.block_width.Assign(tic.block_width);
        result.block_height.Assign(tic.block_height);
        result.block_depth.Assign(tic.block_depth);
        result.depth = 1;
        result.width = tic.Width();
        result.height = tic.Height();
        result.addr_upper = static_cast<u32>(tic.Address() >> 32);
        result.addr_lower = static_cast<u32>(tic.Address());
        return result;
    };
    const auto input = surface(0x328);
    const auto output = surface(0x348);
    if (!input || !output) {
        return;
    }
    const auto probe = rasterizer->ProbeGameDlssOutput(*input, *output);
    if (!probe) {
        return;
    }
    const bool invalid = probe->invalid_samples != 0;
    const bool mismatched = probe->mismatched * 100 > probe->blocks * DLSS_CHECK_MISMATCH_PERCENT;
    if (!invalid && !mismatched) {
        ++dlss_chain.good_checks;
        dlss_chain.bad_checks = 0;
        return;
    }
    dlss_chain.good_checks = 0;
    if (++dlss_chain.bad_checks < DLSS_NETWORK_BAD_CHECKS) {
        return;
    }
    dlss_chain.failure = invalid ? VideoCore::GameDlssReason::InvalidOutput
                                 : VideoCore::GameDlssReason::OutputMismatch;
    LOG_WARNING(HW_GPU,
                "Game DLSS network: {} in {} checks in a row (last: {}/{} blocks mismatched, worst "
                "{:.3f}, {} invalid samples); the replacement upscale draws the output from now on",
                VideoCore::GameDlssReasonText(dlss_chain.failure), dlss_chain.bad_checks,
                probe->mismatched, probe->blocks, probe->worst, probe->invalid_samples);
}

void KeplerCompute::UpdateGameDlssStatus(bool complete, VideoCore::GameDlssReason blocker) {
    using VideoCore::GameDlssReason;
    using VideoCore::GameDlssState;
    VideoCore::GameDlssStatus shown{.state = GameDlssState::Checking};
    if (dlss_chain.native) {
        shown.state = GameDlssState::Network;
    } else if (dlss_chain.failure != GameDlssReason::None) {
        shown = {.state = GameDlssState::Replacement, .reason = dlss_chain.failure};
    } else if (blocker != GameDlssReason::None) {
        shown = {.state = GameDlssState::Replacement, .reason = blocker};
    } else if (!complete) {
        shown = {.state = GameDlssState::Replacement,
                 .reason = GameDlssReason::PassesCannotRun,
                 .rejected_passes = dlss_chain.rejected};
    }
    if (shown.state == dlss_chain.status.state && shown.reason == dlss_chain.status.reason &&
        shown.rejected_passes == dlss_chain.status.rejected_passes) {
        return;
    }
    if (shown.state == GameDlssState::Checking) {
        LOG_INFO(HW_GPU, "Game DLSS network: checking its output; the replacement upscale draws "
                         "meanwhile");
    } else if (shown.reason == GameDlssReason::PassesCannotRun) {
        LOG_INFO(HW_GPU,
                 "Game DLSS network: {} pass(es) can't run, the replacement upscale "
                 "draws the output",
                 shown.rejected_passes);
    } else if (shown.state == GameDlssState::Replacement && shown.reason != dlss_chain.failure) {
        LOG_INFO(HW_GPU, "Game DLSS network: {}, the replacement upscale draws the output",
                 VideoCore::GameDlssReasonText(shown.reason));
    }
    dlss_chain.status = shown;
}

bool KeplerCompute::FinishDlssEvaluation() {
    dlss_chain.active = false;
    dlss_chain.programs.insert(dlss_chain.pending.begin(), dlss_chain.pending.end());
    dlss_chain.pending.clear();
    const bool complete = dlss_chain.rejected == 0;
    dlss_chain.clean_evaluations = complete ? dlss_chain.clean_evaluations + 1 : 0;
    ++dlss_chain.evaluations;
    using VideoCore::GameDlssReason;
    const GameDlssReason blocker = GameDlssBlocker();
    const bool can_show =
        blocker == GameDlssReason::None && dlss_chain.failure == GameDlssReason::None;
    if (complete && can_show) {
        CheckDlssNetwork();
    } else {
        dlss_chain.good_checks = 0;
        dlss_chain.bad_checks = 0;
    }
    bool native = complete && can_show;
    if (!dlss_chain.native) {
        native = native && dlss_chain.clean_evaluations >= DLSS_NETWORK_CLEAN_EVALUATIONS &&
                 (!dlss_chain.checked || dlss_chain.good_checks >= DLSS_NETWORK_GOOD_CHECKS);
    }
    if (native != dlss_chain.native) {
        dlss_chain.native = native;
        if (native) {
            LOG_INFO(HW_GPU, "Game DLSS network: every pass runs{}, its own output is shown",
                     dlss_chain.checked ? " and its output checks out" : "");
        }
    }
    UpdateGameDlssStatus(complete, blocker);
    if (native) {
        return false;
    }
    return UpscaleInsteadOfNativeProgram();
}

bool KeplerCompute::ProcessLegendsZA(u64 program_id, u64 native_key) {
    namespace ZA = VideoCommon::LegendsZA;
    if (program_id != ZA::ProgramId) {
        return false;
    }
    if (native_key == ZA::PrepassKey) {
        CaptureLegendsZAInputs();
        return false;
    }
    if (native_key == ZA::OutputKey) {
        (void)TryLegendsZAUpscale();
        return true;
    }
    return false;
}

void KeplerCompute::CaptureLegendsZAInputs() {
    namespace ZA = VideoCommon::LegendsZA;
    legends_za.jitter.reset();
    legends_za.motion.reset();
    legends_za.depth.reset();
    const auto& cb = launch_description.const_buffer_config[0];
    if (!(launch_description.const_buffer_enable_mask & 1) || cb.size.Value() < 0x288 ||
        !memory_manager.IsFullyMappedRange(cb.Address(), 0x288)) {
        return;
    }
    const auto word = [&](u32 offset) { return memory_manager.Read<u32>(cb.Address() + offset); };
    const std::array<u32, 2> output_size{word(0x160), word(0x164)};
    const u32 width = word(0x188) + 1;
    const u32 height = word(0x18c) + 1;
    if (!ZA::ValidOutputSize(output_size[0], output_size[1]) ||
        !ZA::ValidRegion(width, height, output_size[0], output_size[1])) {
        return;
    }
    const auto image = [&](u32 offset) -> std::optional<Texture::TICEntry> {
        if (offset + sizeof(u32) > cb.size.Value()) {
            return std::nullopt;
        }
        const u32 index = memory_manager.Read<u32>(cb.Address() + offset) & 0xfffff;
        if (index == 0 || index > regs.tic.limit) {
            return std::nullopt;
        }
        return GetTICEntry(index);
    };
    const auto color = image(ZA::PrepassColorOffset);
    if (!color) {
        return;
    }
    const std::array<f32, 2> offset{
        std::bit_cast<f32>(word(ZA::JitterOffset)),
        std::bit_cast<f32>(word(ZA::JitterOffset + 4))};
    if (!std::isfinite(offset[0]) || !std::isfinite(offset[1]) ||
        std::abs(offset[0]) > 1.0f || std::abs(offset[1]) > 1.0f) {
        return;
    }
    legends_za.jitter =
        LegendsZAState::Jitter{color->Address(), width, height, offset, output_size};
    legends_za.motion = image(ZA::PrepassMotionOffset);
    legends_za.depth = image(ZA::PrepassDepthOffset);
}

bool KeplerCompute::TryLegendsZAUpscale() {
    namespace ZA = VideoCommon::LegendsZA;
    const auto& cb = launch_description.const_buffer_config[0];
    constexpr u32 needed = ZA::RenderLastColumnOffset + 4;
    if (!(launch_description.const_buffer_enable_mask & 1) || cb.size.Value() < needed ||
        !memory_manager.IsFullyMappedRange(cb.Address(), needed)) {
        return false;
    }
    const auto word = [&](u32 offset) { return memory_manager.Read<u32>(cb.Address() + offset); };
    const std::array<u32, 2> last_pixel{word(ZA::RenderLastColumnOffset),
                                        word(ZA::RenderLastRowOffset)};
    const std::array<u32, 2> output_region{word(0x35c), word(0x358)};
    const std::array<f32, 2> output_jitter{std::bit_cast<f32>(word(0x388)),
                                           std::bit_cast<f32>(word(0x38c))};
    if (!ZA::ValidOutputSize(output_region[0], output_region[1])) {
        return false;
    }
    const auto image = [&](u32 offset) -> std::optional<Texture::TICEntry> {
        if (offset + sizeof(u32) > cb.size.Value()) {
            return std::nullopt;
        }
        const u32 index = memory_manager.Read<u32>(cb.Address() + offset) & 0xfffff;
        if (index == 0 || index > regs.tic.limit) {
            return std::nullopt;
        }
        return GetTICEntry(index);
    };
    const auto input = image(ZA::OutputColorInputOffset);
    const auto output = image(ZA::OutputColorOffset);
    const auto plain = [](const Texture::TICEntry& tic) {
        return (tic.texture_type == Texture::TextureType::Texture2D ||
                tic.texture_type == Texture::TextureType::Texture2DNoMipmap) &&
               tic.IsBlockLinear() && tic.Depth() == 1 && tic.BaseLayer() == 0 &&
               tic.max_mip_level == 0 && tic.Address() != 0;
    };
    const auto input_format = [&](const Texture::TICEntry& tic)
        -> std::optional<Tegra::RenderTargetFormat> {
        if (tic.format == Texture::TextureFormat::B10G11R11) {
            return Tegra::RenderTargetFormat::B10G11R11_FLOAT;
        }
        if (tic.format == Texture::TextureFormat::R16G16B16A16) {
            return Tegra::RenderTargetFormat::R16G16B16A16_FLOAT;
        }
        return std::nullopt;
    };
    if (!input || !output || !plain(*input) || !plain(*output) ||
        output->format != Texture::TextureFormat::B10G11R11 || !input_format(*input) ||
        output_region[0] > output->Width() || output_region[1] > output->Height()) {
        return false;
    }
    const std::array<u32, 2> region{last_pixel[0] + 1, last_pixel[1] + 1};
    if (region[0] == 0 || region[1] == 0 || region[0] > input->Width() ||
        region[1] > input->Height()) {
        return false;
    }
    const std::array<u32, 2> render_size =
        legends_za.jitter ? legends_za.jitter->output_size : std::array<u32, 2>{};
    std::array<u32, 2> input_region{region[0], region[1]};
    if (render_size[0] != 0 && render_size[1] != 0 &&
        (render_size[0] != input->Width() || render_size[1] != input->Height())) {
        const auto scale = [&](u32 value, u32 input_extent, u32 render_extent) {
            return std::max<u32>(1, static_cast<u32>((u64{value} * input_extent + render_extent - 1) /
                                                    render_extent));
        };
        input_region = {scale(region[0], input->Width(), render_size[0]),
                        scale(region[1], input->Height(), render_size[1])};
    }
    if (input_region[0] > input->Width() || input_region[1] > input->Height()) {
        return false;
    }
    const std::array<u32, 2> upscale_region{output->Width(), output->Height()};
    const auto surface = [](const Texture::TICEntry& tic, Tegra::RenderTargetFormat format) {
        Fermi2D::Surface result{};
        result.format = format;
        result.linear = Fermi2D::MemoryLayout::BlockLinear;
        result.block_width.Assign(tic.block_width);
        result.block_height.Assign(tic.block_height);
        result.block_depth.Assign(tic.block_depth);
        result.depth = 1;
        result.width = tic.Width();
        result.height = tic.Height();
        result.addr_upper = static_cast<u32>(tic.Address() >> 32);
        result.addr_lower = static_cast<u32>(tic.Address());
        return result;
    };
    const auto in_format = *input_format(*input);
    bool applied = false;
    bool temporal = false;
    if (legends_za.jitter && legends_za.motion) {
        const auto& captured = *legends_za.jitter;
        const auto& motion = *legends_za.motion;
        const auto depth = legends_za.depth ? &*legends_za.depth : nullptr;
        const bool depth_valid =
            depth != nullptr && plain(*depth) && depth->format == Texture::TextureFormat::Z32 &&
            depth->Address() != input->Address() && depth->Address() != output->Address() &&
            depth->Address() != motion.Address() && depth->Width() == input->Width() &&
            depth->Height() == input->Height();
        const std::array<u32, 2> captured_region{captured.width, captured.height};
        if (captured_region == region && captured.color == input->Address() &&
            ZA::MatchesOutput(region, captured.offset, last_pixel, output_region, output_jitter) &&
            plain(motion) && motion.format == Texture::TextureFormat::R16G16 &&
            motion.Address() != input->Address() && motion.Address() != output->Address() &&
            input->Address() != output->Address() && motion.Width() >= input_region[0] &&
            motion.Height() >= input_region[1]) {
            std::array<f32, 2> jitter = captured.offset;
            if (input_region[0] != region[0] || input_region[1] != region[1]) {
                jitter[0] *= static_cast<f32>(input_region[0]) / static_cast<f32>(region[0]);
                jitter[1] *= static_cast<f32>(input_region[1]) / static_cast<f32>(region[1]);
            }
            applied = rasterizer->AccelerateTemporalUpscale(
                surface(*input, in_format),
                surface(*output, Tegra::RenderTargetFormat::B10G11R11_FLOAT),
                surface(motion, Tegra::RenderTargetFormat::R16G16_FLOAT),
                depth_valid ? depth : nullptr, jitter,
                ZA::MotionScale(input_region[0], input_region[1]), true, input_region,
                upscale_region);
            temporal = applied;
        }
    }
    if (!applied) {
        const Fermi2D::Config config{
            .operation = Fermi2D::Operation::SrcCopy,
            .filter = Fermi2D::Filter::Bilinear,
            .must_accelerate = true,
            .dst_x0 = 0,
            .dst_y0 = 0,
            .dst_x1 = static_cast<s32>(upscale_region[0]),
            .dst_y1 = static_cast<s32>(upscale_region[1]),
            .src_x0 = 0,
            .src_y0 = 0,
            .src_x1 = static_cast<s32>(input_region[0]),
            .src_y1 = static_cast<s32>(input_region[1]),
        };
        applied = rasterizer->AccelerateSurfaceCopy(
            surface(*input, in_format),
            surface(*output, Tegra::RenderTargetFormat::B10G11R11_FLOAT), config);
    }
    static std::array<u32, 10> logged{};
    const std::array<u32, 10> sizes{input->Width(), input->Height(), input_region[0],
                                    input_region[1], output->Width(), output->Height(),
                                    upscale_region[0], upscale_region[1],
                                    legends_za.motion ? legends_za.motion->Width() : 0U,
                                    legends_za.motion ? legends_za.motion->Height() : 0U};
    if (logged != sizes) {
        logged = sizes;
        LOG_INFO(HW_GPU,
                 "Legends ZA upscale: input {}x{} region {}x{} motion {}x{} -> output {}x{} "
                 "region {}x{} {} applied={}",
                 input->Width(), input->Height(), input_region[0], input_region[1], sizes[8],
                 sizes[9], output->Width(), output->Height(), upscale_region[0],
                 upscale_region[1], temporal ? "temporal" : "blit", applied);
    }
    if (applied) {
        legends_za.jitter.reset();
        legends_za.motion.reset();
        legends_za.depth.reset();
    }
    return applied;
}

bool KeplerCompute::ProcessOcarinaUpscale(u64 program_id, u64 native_key, u64 shader_hash) {
    using namespace VideoCommon::OcarinaUpscale;
    const bool input_pass = IsInputPass(native_key, shader_hash);
    const bool output_pass = IsOutputPass(native_key, shader_hash);
    if (input_pass || output_pass) {
        static u32 seen{};
        if (seen < 4) {
            ++seen;
            LOG_INFO(HW_GPU,
                     "Ocarina of Time pass seen: input={} output={} program_id={:#x} "
                     "native_key={:#018x} shader_hash={:#018x} uses_dlss={}",
                     input_pass, output_pass, program_id, native_key, shader_hash,
                     rasterizer->UsesNvidiaDlss());
        }
    }
    const bool dlss = rasterizer->UsesNvidiaDlss();
    static const bool copy_aa = [] {
        const char* env = Common::Switch::Get("EDEN_NX2_OOT_AA");
        return env != nullptr && env[0] == '0';
    }();
    if (program_id != Common::GameIds::OcarinaOfTimeProgramId || (!input_pass && !output_pass) ||
        (!dlss && !copy_aa)) {
        return false;
    }
    const auto& cbuf = launch_description.const_buffer_config[0];
    const GPUVAddr address = (GPUVAddr{cbuf.address_high} << 32) | cbuf.address_low;
    const auto image = [&](u32 offset) -> std::optional<Texture::TICEntry> {
        if (!(launch_description.const_buffer_enable_mask & 1) ||
            cbuf.size.Value() < offset + sizeof(u32) ||
            !memory_manager.IsFullyMappedRange(address + offset, sizeof(u32))) {
            return std::nullopt;
        }
        const u32 index = memory_manager.Read<u32>(address + offset) & 0xfffff;
        if (index == 0 || index > regs.tic.limit ||
            !memory_manager.IsFullyMappedRange(
                regs.tic.Address() + u64{index} * sizeof(Texture::TICEntry),
                sizeof(Texture::TICEntry))) {
            return std::nullopt;
        }
        const Texture::TICEntry tic =
            VideoCommon::TextureViewHeader(GetTICEntry(index), memory_manager.UsesNativeTiling());
        if (!PlainImage(tic) || tic.format != Texture::TextureFormat::B10G11R11) {
            return std::nullopt;
        }
        return tic;
    };
    if (input_pass) {
        ocarina_input = image(InputColorOffset);
        if (!ocarina_input) {
            for (const u32 read : NativeImageHandles(regs.code_loc.Address()).first) {
                if (const auto candidate = image(read);
                    candidate && candidate->Width() >= 640 && candidate->Height() >= 360) {
                    ocarina_input = candidate;
                    break;
                }
            }
        }
        return false;
    }
    const auto input = std::exchange(ocarina_input, std::nullopt);
    auto output = image(OutputColorOffset);
    if (!output) {
        for (const u32 store : NativeImageHandles(regs.code_loc.Address()).second) {
            if (const auto candidate = image(store);
                candidate && candidate->Width() >= 640 && candidate->Height() >= 360) {
                output = candidate;
                break;
            }
        }
    }
    const auto valid_scale = [](const Texture::TICEntry& from, const Texture::TICEntry& to) {
        const u64 fw = from.Width(), fh = from.Height();
        const u64 tw = to.Width(), th = to.Height();
        const u64 cross_a = tw * fh, cross_b = th * fw;
        return fw >= 64 && fh >= 64 && tw >= fw && th >= fh && tw <= fw * 4 && th <= fh * 4 &&
               (cross_a > cross_b ? cross_a - cross_b : cross_b - cross_a) * 32 <= cross_a;
    };
    if (!input || !output || input->Address() == output->Address() ||
        !valid_scale(*input, *output)) {
        static bool reported{};
        if (!reported) {
            reported = true;
            LOG_WARNING(HW_GPU,
                        "Ocarina of Time anti-aliasing: unexpected images (input {}, output {}); "
                        "the game's own runs",
                        input.has_value(), output.has_value());
        }
        return false;
    }
    const auto surface = [](const Texture::TICEntry& tic) {
        Fermi2D::Surface result{};
        result.format = Tegra::RenderTargetFormat::B10G11R11_FLOAT;
        result.linear = Fermi2D::MemoryLayout::BlockLinear;
        result.block_width.Assign(tic.block_width);
        result.block_height.Assign(tic.block_height);
        result.block_depth.Assign(tic.block_depth);
        result.depth = 1;
        result.width = tic.Width();
        result.height = tic.Height();
        result.addr_upper = static_cast<u32>(tic.Address() >> 32);
        result.addr_lower = static_cast<u32>(tic.Address());
        return result;
    };
    if (dlss) {
        return rasterizer->AccelerateCameraMotionUpscale(surface(*input), surface(*output));
    }
    const Fermi2D::Config config{
        .operation = Fermi2D::Operation::SrcCopy,
        .filter = Fermi2D::Filter::Bilinear,
        .must_accelerate = true,
        .dst_x0 = 0,
        .dst_y0 = 0,
        .dst_x1 = static_cast<s32>(output->Width()),
        .dst_y1 = static_cast<s32>(output->Height()),
        .src_x0 = 0,
        .src_y0 = 0,
        .src_x1 = static_cast<s32>(input->Width()),
        .src_y1 = static_cast<s32>(input->Height()),
    };
    const bool copied = rasterizer->AccelerateSurfaceCopy(surface(*input), surface(*output), config);
    static bool reported{};
    if (!reported) {
        reported = true;
        LOG_INFO(HW_GPU,
                 "Ocarina of Time anti-aliasing {}x{} -> {}x{} replaced by a bilinear copy: {} "
                 "(EDEN_NX2_OOT_AA=0)",
                 input->Width(), input->Height(), output->Width(), output->Height(), copied);
    }
    return copied;
}

bool KeplerCompute::IsDlssOutputPass() {
    const auto& cbuf = launch_description.const_buffer_config[0];
    if (cbuf.size.Value() < 0x34c) {
        return false;
    }
    const GPUVAddr cbuf_address = (GPUVAddr{cbuf.address_high} << 32) | cbuf.address_low;
    const auto image = [&](u32 offset) -> std::optional<Texture::TICEntry> {
        const u32 tic_index = memory_manager.Read<u32>(cbuf_address + offset) & 0xfffff;
        if (tic_index > regs.tic.limit) {
            return std::nullopt;
        }
        return GetTICEntry(tic_index);
    };
    const auto input = image(0x328), output = image(0x348);
    return input && output && input->Address() == dlss_motion_color && output->Address() != 0 &&
           IsDlssFormatPair(*input, *output) && output->Width() > input->Width();
}

void KeplerCompute::DescribeNativeResources(const NativeQmdScheduler::Descriptor& qmd) {
    static u32 described{};
    if (described++ >= 2) return;
    const auto& cbuf = launch_description.const_buffer_config[0];
    const GPUVAddr cbuf_address = (GPUVAddr{cbuf.address_high} << 32) | cbuf.address_low;
    LOG_INFO(HW_GPU, "Native resources: cbuf0 {:#x} size {:#x}, grid {}x{}x{}, block {}x{}x{}, tic pool {:#x}",
             cbuf_address, cbuf.size.Value(), qmd[12], qmd[13] & 0xffff, qmd[14] & 0xffff,
             launch_description.block_dim_x.Value(), launch_description.block_dim_y.Value(),
             launch_description.block_dim_z.Value(), regs.tic.Address());
    for (u32 offset = 0x80; offset < 0x120; offset += 4) {
        const u32 handle = memory_manager.Read<u32>(cbuf_address + offset);
        const u32 tic_index = handle & 0xfffff;
        if (handle == 0 || tic_index > regs.tic.limit) continue;
        const auto tic = GetTICEntry(tic_index);
        LOG_INFO(HW_GPU, "  handle @{:#x} = {:#x}: tic {} address {:#x} {}x{} format {:#x} types {}/{}/{}/{}",
                 offset, handle, tic_index, tic.Address(), tic.Width(), tic.Height(),
                 static_cast<u32>(tic.format.Value()), static_cast<u32>(tic.r_type.Value()),
                 static_cast<u32>(tic.g_type.Value()), static_cast<u32>(tic.b_type.Value()),
                 static_cast<u32>(tic.a_type.Value()));
    }
}

std::atomic<u32> g_nx2_trace_draws_after_upscale{};
std::atomic<u64> g_nx2_scene_target{};
std::atomic<u64> g_nx2_scene_target_size{};

bool KeplerCompute::RememberDlssMotionVectors() {
    const auto& cbuf = launch_description.const_buffer_config[0];
    if (cbuf.size.Value() < 0x294) return false;
    const GPUVAddr cbuf_address = (GPUVAddr{cbuf.address_high} << 32) | cbuf.address_low;
    const auto image = [&](u32 offset) -> std::optional<Texture::TICEntry> {
        const u32 tic_index = memory_manager.Read<u32>(cbuf_address + offset) & 0xfffff;
        if (tic_index > regs.tic.limit) return std::nullopt;
        return GetTICEntry(tic_index);
    };
    const auto color = image(0x278), motion = image(0x290);
    if (!color || !motion || color->format != Texture::TextureFormat::B10G11R11 ||
        (motion->format != Texture::TextureFormat::R16G16 &&
         !(IsXenobladeDlss() && motion->format == Texture::TextureFormat::R16G16B16A16)) ||
        motion->Address() == 0 ||
        motion->Width() != color->Width() || motion->Height() != color->Height() ||
        !motion->IsBlockLinear())
        return false;
    dlss_motion_vectors = *motion;
    dlss_motion_color = color->Address();
    const auto depth = cbuf.size.Value() >= 0x29c ? image(0x298) : std::nullopt;
    if (depth &&
        (depth->format == Texture::TextureFormat::Z32 ||
         (IsXenobladeDlss() && depth->format == Texture::TextureFormat::Z32_X24S8)) &&
        depth->Address() != 0 &&
        depth->Width() == color->Width() && depth->Height() == color->Height() &&
        depth->IsBlockLinear()) {
        dlss_depth = *depth;
    } else {
        dlss_depth.reset();
    }
    dlss_jitter = {std::bit_cast<f32>(memory_manager.Read<u32>(cbuf_address + 0x1b0)),
                   std::bit_cast<f32>(memory_manager.Read<u32>(cbuf_address + 0x1b4))};
    return true;
}

const std::pair<std::vector<u32>, std::vector<u32>>& KeplerCompute::NativeImageHandles(GPUVAddr program) {
    static std::unordered_map<GPUVAddr, std::pair<std::vector<u32>, std::vector<u32>>> cache;
    if (const auto it = cache.find(program); it != cache.end()) {
        return it->second;
    }
    std::pair<std::vector<u32>, std::vector<u32>> handles;
    const auto add = [](std::vector<u32>& list, u32 offset) {
        if (std::find(list.begin(), list.end(), offset) == list.end()) list.push_back(offset);
    };
    std::array<u32, 0x400> block{};
    bool exited = false;
    for (u64 offset = 0; offset < 0x40000 && !exited; offset += sizeof(block)) {
        if (!memory_manager.IsFullyMappedRange(program + offset, sizeof(block))) break;
        memory_manager.ReadBlock(program + offset, block.data(), sizeof(block));
        for (size_t word = 0; word < block.size() && !exited; word += 4) {
            const u32 opcode = block[word] & 0xfff;
            const u32 binding = (block[word + 1] >> 22) & 0x1f;
            const u32 handle = ((block[word + 1] >> 8) & 0x3fff) * 4;
            switch (opcode) {
            case 0xb60: case 0xb63: case 0xb66: case 0xb6d:
                if (binding == 0) add(handles.first, handle);
                break;
            case 0xb9b:
                if (binding == 0) add(handles.second, handle);
                break;
            case 0x94d:
                exited = ((block[word] >> 12) & 0xf) == 7;
                break;
            default:
                break;
            }
        }
    }
    return cache.emplace(program, std::move(handles)).first->second;
}

void KeplerCompute::RememberNativeUpscaleInput() {
    const auto& [reads, stores] = NativeImageHandles(regs.code_loc.Address());
    if (reads.size() != 1 || !stores.empty()) return;
    const auto& cbuf = launch_description.const_buffer_config[0];
    if (reads.front() + sizeof(u32) > cbuf.size.Value()) return;
    const GPUVAddr address = (GPUVAddr{cbuf.address_high} << 32) | cbuf.address_low;
    const u32 handle = memory_manager.Read<u32>(address + reads.front());
    if (handle == 0 || (handle & 0xfffff) > regs.tic.limit) return;
    const auto input = GetTICEntry(handle & 0xfffff);
    if (input.Address() != 0 && input.IsBlockLinear() && input.Width() >= 64 &&
        input.Height() >= 64) {
        native_upscale_input = input;
    }
}

bool KeplerCompute::UpscaleInsteadOfNativeProgram() {
    const auto& cbuf = launch_description.const_buffer_config[0];
    const GPUVAddr cbuf_address = (GPUVAddr{cbuf.address_high} << 32) | cbuf.address_low;
    const auto image = [&](u32 offset) -> std::optional<Texture::TICEntry> {
        if (offset + sizeof(u32) > cbuf.size.Value()) return std::nullopt;
        const u32 tic_index = memory_manager.Read<u32>(cbuf_address + offset) & 0xfffff;
        if (tic_index > regs.tic.limit) return std::nullopt;
        return GetTICEntry(tic_index);
    };
    const auto upscale_pair = [](const std::optional<Texture::TICEntry>& from,
                                 const std::optional<Texture::TICEntry>& to, bool same_format = true) {
        if (!from || !to || (same_format && from->format != to->format) || from->Address() == 0 ||
            to->Address() == 0 || from->Address() == to->Address() || !from->IsBlockLinear() ||
            !to->IsBlockLinear())
            return false;
        const u64 from_width = from->Width(), from_height = from->Height();
        const u64 to_width = to->Width(), to_height = to->Height();
        const u64 cross_a = to_width * from_height, cross_b = to_height * from_width;
        const bool rgb9e5_to_b10g11r11 = !same_format &&
                                         from->format == Texture::TextureFormat::E5B9G9R9 &&
                                         to->format == Texture::TextureFormat::B10G11R11;
        const bool valid_scale = rgb9e5_to_b10g11r11 ? (to_width >= from_width) : (to_width > from_width);
        return from_width >= 64 && valid_scale && to_width <= from_width * 4 &&
               (cross_a > cross_b ? cross_a - cross_b : cross_b - cross_a) * 32 <= cross_a;
    };
    std::optional<Texture::TICEntry> input = image(0x90), output = image(0xa0);
    const bool starfox_conversion =
        Settings::GetCurrentProgramID() == Common::GameIds::StarFoxProgramId &&
        input && output && input->format == Texture::TextureFormat::R16G16B16A16 &&
        output->format == Texture::TextureFormat::A2B10G10R10 &&
        input->Width() == 1600 && input->Height() == 900 &&
        output->Width() == 1920 && output->Height() == 1080;
    bool have_pair = upscale_pair(input, output, !starfox_conversion);
    bool fortunes_weave = false;
    bool compact_parameters = false;
    if (!have_pair) {
        input = image(0x328);
        output = image(0x348);
        fortunes_weave =
            upscale_pair(input, output, !input || !output || !IsDlssFormatPair(*input, *output));
        have_pair = fortunes_weave;
    }
    bool has_program_handles = false;
    if (!have_pair) {
        const auto& [reads, stores] = NativeImageHandles(regs.code_loc.Address());
        has_program_handles = !reads.empty() || !stores.empty();
        input.reset();
        output.reset();
        for (const u32 store : stores) {
            const auto to = image(store);
            for (const bool same_format : {true, false}) {
                for (const u32 read : reads) {
                    const auto from = image(read);
                    if (upscale_pair(from, to, same_format) &&
                        (!input || u64{from->Width()} * from->Height() > u64{input->Width()} * input->Height())) {
                        input = from;
                        output = to;
                    }
                }
                if (input) break;
            }
            if (input) break;
        }
    }
    if (!have_pair && !(has_program_handles && input)) {
        const auto blittable = [](const Texture::TICEntry& tic, bool as_input) {
            switch (tic.format) {
            case Texture::TextureFormat::A2B10G10R10:
            case Texture::TextureFormat::A8B8G8R8:
            case Texture::TextureFormat::B10G11R11:
            case Texture::TextureFormat::R16G16B16A16:
                return true;
            case Texture::TextureFormat::E5B9G9R9:
                return as_input;
            default:
                return false;
            }
        };
        for (const auto& [from, to] : {std::pair{0x90U, 0xa0U}, {0x328U, 0x348U}, {0x60U, 0x70U}}) {
            const auto in = image(from), out = image(to);
            if (in && out && blittable(*in, true) && blittable(*out, false) &&
                in->Address() != 0 && out->Address() != 0 && in->Address() != out->Address() &&
                in->IsBlockLinear() && out->IsBlockLinear() && in->Width() >= 64 &&
                out->Width() >= in->Width() && out->Height() >= in->Height() &&
                out->Width() <= in->Width() * 4) {
                input = in;
                output = out;
                compact_parameters = from == 0x60U;
                have_pair = true;
                break;
            }
        }
    }
    if (!have_pair && !has_program_handles && !upscale_pair(input, output, false)) {
        input.reset();
        output.reset();
        for (u32 first = 0x80; first < 0x120 && !input; first += 4) {
            const auto from = memory_manager.Read<u32>(cbuf_address + first) != 0 ? image(first)
                                                                                    : std::nullopt;
            for (u32 second = first + 4; from && second < 0x120; second += 4) {
                if (memory_manager.Read<u32>(cbuf_address + second) == 0) continue;
                const auto to = image(second);
                if (to && to->Width() >= 1024 && upscale_pair(from, to)) {
                    input = from;
                    output = to;
                    break;
                }
            }
        }
    }
    const auto skip = [&](std::string_view reason) {
        static std::unordered_set<GPUVAddr> reported;
        if (reported.insert(regs.code_loc.Address()).second && reported.size() <= 64) {
            LOG_INFO(HW_GPU, "Upscale fallback for program {:#x} skipped: {}", regs.code_loc.Address(),
                     reason);
        }
        return false;
    };
    if (!input || !output) {
        const auto describe = [&](u32 offset) {
            const auto tic = image(offset);
            return tic ? fmt::format(" +{:#x}:{:#x} {}x{} f{:#x}{}", offset, tic->Address(), tic->Width(),
                                     tic->Height(), static_cast<u32>(tic->format.Value()),
                                     tic->IsBlockLinear() ? "" : " pitch")
                       : std::string{};
        };
        std::string reads_text, stores_text, slots_text;
        if (has_program_handles) {
            const auto& [reads, stores] = NativeImageHandles(regs.code_loc.Address());
            for (const u32 read : reads) reads_text += describe(read);
            for (const u32 store : stores) stores_text += describe(store);
        }
        for (u32 offset = 0x60; offset < 0x120; offset += 0x10) slots_text += describe(offset);
        slots_text += describe(0x328) + describe(0x348);
        static std::unordered_set<GPUVAddr> described;
        if (described.insert(regs.code_loc.Address()).second && described.size() <= 32) {
            LOG_INFO(HW_GPU, "Upscale fallback candidates for {:#x}: reads[{} ] stores[{} ] slots[{} ]",
                     regs.code_loc.Address(), reads_text, stores_text, slots_text);
        }
        return skip("no input/output image pair in the program's handles or cbuf0+0x80..0x11c");
    }
    using RTFormat = Tegra::RenderTargetFormat;
    const auto blit_format = [](const Texture::TICEntry& tic) -> std::optional<RTFormat> {
        switch (tic.format) {
        case Texture::TextureFormat::A2B10G10R10: return RTFormat::A2B10G10R10_UNORM;
        case Texture::TextureFormat::A8B8G8R8:
            return tic.r_type == Texture::ComponentType::UNORM && tic.srgb_conversion
                       ? RTFormat::A8B8G8R8_SRGB
                       : RTFormat::A8B8G8R8_UNORM;
        case Texture::TextureFormat::B10G11R11: return RTFormat::B10G11R11_FLOAT;
        case Texture::TextureFormat::R16G16B16A16: return RTFormat::R16G16B16A16_FLOAT;
        default: return std::nullopt;
        }
    };
    const bool shared_exponent_input = input->format == Texture::TextureFormat::E5B9G9R9;
    if ((!blit_format(*input) && !shared_exponent_input) || !blit_format(*output)) {
        return skip(fmt::format("formats {} -> {}", static_cast<u32>(input->format.Value()),
                                static_cast<u32>(output->format.Value())));
    }
    const auto surface = [&](const Texture::TICEntry& tic) {
        Fermi2D::Surface result{};
        result.format = blit_format(tic).value_or(RTFormat::B10G11R11_FLOAT);
        result.linear = Fermi2D::MemoryLayout::BlockLinear;
        result.block_width.Assign(tic.block_width);
        result.block_height.Assign(tic.block_height);
        result.block_depth.Assign(tic.block_depth);
        result.depth = 1;
        result.width = tic.Width();
        result.height = tic.Height();
        result.addr_upper = static_cast<u32>(tic.Address() >> 32);
        result.addr_lower = static_cast<u32>(tic.Address());
        return result;
    };
    static std::unordered_map<GPUVAddr, bool> decodes_srgb;
    const GPUVAddr program = regs.code_loc.Address();
    const auto [known, inserted] = decodes_srgb.try_emplace(program, false);
    if (inserted) {
        bool threshold = false, exponent = false;
        std::array<u32, 0x400> block{};
        for (u64 offset = 0; offset < 0x20000 && !(threshold && exponent); offset += sizeof(block)) {
            if (!memory_manager.IsFullyMappedRange(program + offset, sizeof(block))) break;
            memory_manager.ReadBlock(program + offset, block.data(), sizeof(block));
            for (size_t word = 0; word < block.size(); word += 4) {
                const u32 opcode = block[word] & 0xfff;
                threshold |= opcode == 0x434 && block[word + 1] == 0x292d292d;
                exponent |= opcode == 0x832 && block[word + 1] == 0x40cc40cc;
            }
        }
        known->second = threshold && exponent;
        LOG_INFO(HW_GPU, "Upscale fallback for program {:#x}: {}", program,
                 known->second ? "decodes sRGB like the program" : "plain copy");
    }
    std::array<s32, 4> src_rect{0, 0, static_cast<s32>(input->Width()), static_cast<s32>(input->Height())};
    std::array<s32, 4> dst_rect{0, 0, static_cast<s32>(output->Width()), static_cast<s32>(output->Height())};
    bool partial_rect = false;
    bool decoded_regions = false;
    if (compact_parameters && cbuf.size.Value() >= 0x30 &&
        launch_description.block_dim_y == 1 && launch_description.block_dim_z == 1) {
        std::array<u32, 12> parameters{};
        memory_manager.ReadBlock(cbuf_address, parameters.data(), sizeof(parameters));
        const auto regions = DecodeNativeUpscaleRegions(
            parameters,
            {launch_description.block_dim_x.Value(), launch_description.grid_dim_x.Value(),
             launch_description.grid_dim_y.Value(), launch_description.grid_dim_z.Value()},
            {input->Width(), input->Height()}, {output->Width(), output->Height()});
        if (regions) {
            src_rect = {static_cast<s32>(regions->source[0]), static_cast<s32>(regions->source[1]),
                        static_cast<s32>(regions->source[2]), static_cast<s32>(regions->source[3])};
            dst_rect = {static_cast<s32>(regions->destination[0]),
                        static_cast<s32>(regions->destination[1]),
                        static_cast<s32>(regions->destination[2]),
                        static_cast<s32>(regions->destination[3])};
            partial_rect = true;
            decoded_regions = true;
        }
    }
    if (!decoded_regions) {
    if (std::vector<u32> words; ReadConstBufferWords(0, words) && words.size() >= 12) {
        const auto rect = [&](size_t first, const Texture::TICEntry& tic) -> std::optional<std::array<s32, 4>> {
            const u32 x0 = words[first], y0 = words[first + 1], x1 = words[first + 2], y1 = words[first + 3];
            if (x0 > x1 || y0 > y1 || x1 >= tic.Width() || y1 >= tic.Height()) return std::nullopt;
            return std::array<s32, 4>{static_cast<s32>(x0), static_cast<s32>(y0), static_cast<s32>(x1 + 1),
                                      static_cast<s32>(y1 + 1)};
        };
        const auto from = rect(4, *input), to = rect(8, *output);
        if (from && to) {
            const u64 from_w = u64((*from)[2] - (*from)[0]), from_h = u64((*from)[3] - (*from)[1]);
            const u64 to_w = u64((*to)[2] - (*to)[0]), to_h = u64((*to)[3] - (*to)[1]);
            const u64 cross_a = to_w * from_h, cross_b = to_h * from_w;
            const bool partial = to_w < output->Width() || to_h < output->Height() ||
                                 from_w < input->Width() || from_h < input->Height();
            if (partial && from_w >= 64 && to_w >= from_w && to_w <= from_w * 4 && to_h >= from_h &&
                to_h <= from_h * 4 &&
                (cross_a > cross_b ? cross_a - cross_b : cross_b - cross_a) * 32 <= cross_a) {
                src_rect = *from;
                dst_rect = *to;
                partial_rect = true;
            }
        }
    }
    }
    const Fermi2D::Config config{
        .operation = (shared_exponent_input && output->format == Texture::TextureFormat::B10G11R11)
                         ? Fermi2D::Operation::SrcCopySquare
                     : known->second ? Fermi2D::Operation::SrcCopySrgbToLinear
                                     : Fermi2D::Operation::SrcCopy,
        .filter = Fermi2D::Filter::Bilinear,
        .must_accelerate = true,
        .dst_x0 = dst_rect[0],
        .dst_y0 = dst_rect[1],
        .dst_x1 = dst_rect[2],
        .dst_y1 = dst_rect[3],
        .src_x0 = src_rect[0],
        .src_y0 = src_rect[1],
        .src_x1 = src_rect[2],
        .src_y1 = src_rect[3],
    };
    static const u32 sample_at = [] {
        const char* value = Common::Switch::Get("EDEN_NX2_SAMPLE_AT");
        return value ? static_cast<u32>(std::strtoul(value, nullptr, 10)) : ~0U;
    }();
    if (static u32 sampled{}; sample_at != ~0U && sampled++ == sample_at) {
        const auto sample = [&](const Texture::TICEntry& tic) {
            const u64 size = u64{tic.Width()} * tic.Height() * 4;
            if (const auto device = memory_manager.GpuToCpuAddress(tic.Address())) {
                rasterizer->FlushRegion(*device, size, VideoCommon::CacheType::All);
            }
            u32 nonzero{}, samples{};
            u64 sum{};
            for (u64 offset = 0; offset < size; offset += 4096 + 4) {
                const u32 word = memory_manager.Read<u32>(tic.Address() + offset);
                ++samples;
                nonzero += word != 0;
                sum += (word & 0x3ff) + ((word >> 10) & 0x3ff) + ((word >> 20) & 0x3ff);
            }
            LOG_INFO(HW_GPU, "Upscale fallback image {:#x}: {}/{} sampled words non-zero, mean channel {}",
                     tic.Address(), nonzero, samples, samples ? sum / (samples * 3) : 0);
        };
        sample(*input);
        sample(*output);
        for (const GPUVAddr address : {0x8116a03000ULL, 0x8117ae5000ULL, 0x8114b62000ULL,
                                       0x8115a63000ULL, 0x8117904000ULL, 0x8114a02000ULL}) {
            Texture::TICEntry fake = *input;
            const u64 size = 2560ULL * 1440 * 4;
            if (const auto device = memory_manager.GpuToCpuAddress(address)) {
                rasterizer->FlushRegion(*device, size, VideoCommon::CacheType::All);
            }
            u32 nonzero{}, samples{}, distinct{};
            u32 last{};
            for (u64 offset = 0; offset < size; offset += 4096 + 4) {
                const u32 word = memory_manager.Read<u32>(address + offset);
                ++samples;
                nonzero += word != 0;
                distinct += word != last;
                last = word;
            }
            LOG_INFO(HW_GPU, "Upscale fallback target {:#x}: {}/{} non-zero, {} changes", address, nonzero,
                     samples, distinct);
            (void)fake;
        }
    }
    auto source = surface(*input);
    if (shared_exponent_input) {
        source.format = RTFormat::B10G11R11_FLOAT;
    }
    if (static const u64 override_source = [] {
            const char* value = Common::Switch::Get("EDEN_NX2_UPSCALE_SOURCE");
            return value ? std::strtoull(value, nullptr, 16) : 0ULL;
        }();
        override_source != 0) {
        source.addr_upper = static_cast<u32>(override_source >> 32);
        source.addr_lower = static_cast<u32>(override_source);
        if (const char* value = Common::Switch::Get("EDEN_NX2_UPSCALE_SOURCE_FORMAT")) {
            source.format = static_cast<RTFormat>(std::strtoul(value, nullptr, 16));
        }
    }
    const auto upscale_temporally = [&] {
        static const bool enabled = [] {
            const char* value = Common::Switch::Get("EDEN_NX2_TEMPORAL_UPSCALE");
            return value == nullptr || std::string_view{value} != "0";
        }();
        if (!fortunes_weave || !enabled || !dlss_motion_vectors ||
            dlss_motion_color != input->Address())
            return false;
        Fermi2D::Surface motion = surface(*dlss_motion_vectors);
        motion.format = dlss_motion_vectors->format == Texture::TextureFormat::R16G16
                            ? RTFormat::R16G16_FLOAT
                            : RTFormat::R16G16B16A16_FLOAT;
        const f32 motion_scale = IsXenobladeDlss() ? 0.5f : 1.0f;
        return rasterizer->AccelerateTemporalUpscale(source, surface(*output), motion,
                                                     dlss_depth ? &*dlss_depth : nullptr,
                                                     dlss_jitter, {motion_scale, motion_scale});
    };
    if (shared_exponent_input) {
        VideoCommon::g_blit_source_format = VideoCore::Surface::PixelFormat::E5B9G9R9_FLOAT;
    }
    if (partial_rect) {
        rasterizer->ResetTemporalUpscaleHistory();
    }
    const bool temporal = !partial_rect && upscale_temporally();
    const bool done = temporal || rasterizer->AccelerateSurfaceCopy(source, surface(*output), config);
    VideoCommon::g_blit_source_format.reset();
    if (static u32 checked{}; checked++ == sample_at) {
        const u64 size = u64{output->Width()} * output->Height() * 4;
        if (const auto device = memory_manager.GpuToCpuAddress(output->Address())) {
            rasterizer->FlushRegion(*device, size, VideoCommon::CacheType::All);
        }
        u32 nonzero{}, samples{}, changes{}, last{};
        for (u64 offset = 0; offset < size; offset += 4096 + 4) {
            const u32 word = memory_manager.Read<u32>(output->Address() + offset);
            ++samples;
            nonzero += word != 0;
            changes += word != last;
            last = word;
        }
        LOG_INFO(HW_GPU, "Upscale fallback output after blit: {}/{} non-zero, {} changes", nonzero, samples,
                 changes);
    }
    static const u32 trace_at = [] {
        const char* value = Common::Switch::Get("EDEN_NX2_TRACE_AFTER_UPSCALE");
        return value ? static_cast<u32>(std::strtoul(value, nullptr, 10)) : 30U;
    }();
    if (static u32 count{}; ++count == trace_at) g_nx2_trace_draws_after_upscale = 40;
    static std::set<std::tuple<GPUVAddr, GPUVAddr, GPUVAddr>> logged;
    if (logged.emplace(program, input->Address(), output->Address()).second && logged.size() <= 64) {
        LOG_INFO(HW_GPU, "Upscale fallback {:#x}: {:#x} {}x{} block {}/{}/{} -> {:#x} {}x{} block {}/{}/{} levels {}: {}",
                 program, input->Address(), input->Width(), input->Height(), input->block_width.Value(),
                 input->block_height.Value(), input->block_depth.Value(), output->Address(),
                 output->Width(), output->Height(), output->block_width.Value(),
                 output->block_height.Value(), output->block_depth.Value(), output->max_mip_level.Value(),
                 temporal ? std::string{"temporal upscale of the full image"}
                 : done   ? fmt::format("blitted {},{}-{},{} -> {},{}-{},{}", src_rect[0], src_rect[1],
                                        src_rect[2], src_rect[3], dst_rect[0], dst_rect[1], dst_rect[2],
                                        dst_rect[3])
                          : std::string{"not accelerated"});
    }
    return done;
}

bool KeplerCompute::ReadConstBufferWords(u32 slot, std::vector<u32>& words) const {
    words.clear();
    const auto& cbuf = launch_description.const_buffer_config[slot];
    const GPUVAddr address = (GPUVAddr{cbuf.address_high} << 32) | cbuf.address_low;
    const u32 size = (std::min)(static_cast<u32>(cbuf.size.Value()), 0x2000U);
    if (address == 0 || size < sizeof(u32) || !memory_manager.IsFullyMappedRange(address, size)) {
        return false;
    }
    words.resize(size / sizeof(u32));
    memory_manager.ReadBlockUnsafe(address, words.data(), words.size() * sizeof(u32));
    return true;
}

namespace {
bool PhotoUpscaleEnabled() {
    static const bool enabled = [] {
        const char* value = Common::Switch::Get("EDEN_NX2_PHOTO_UPSCALE");
        return value == nullptr || value[0] != '0';
    }();
    return enabled;
}

std::optional<Tegra::RenderTargetFormat> ColorRenderFormat(Texture::TextureFormat format) {
    using RTFormat = Tegra::RenderTargetFormat;
    switch (format) {
    case Texture::TextureFormat::A2B10G10R10: return RTFormat::A2B10G10R10_UNORM;
    case Texture::TextureFormat::A8B8G8R8: return RTFormat::A8B8G8R8_UNORM;
    case Texture::TextureFormat::B10G11R11: return RTFormat::B10G11R11_FLOAT;
    case Texture::TextureFormat::R16G16B16A16: return RTFormat::R16G16B16A16_FLOAT;
    default: return std::nullopt;
    }
}

Fermi2D::Surface BlockLinearSurface(const Texture::TICEntry& tic, Tegra::RenderTargetFormat format) {
    Fermi2D::Surface result{};
    result.format = format;
    result.linear = Fermi2D::MemoryLayout::BlockLinear;
    result.block_width.Assign(tic.block_width);
    result.block_height.Assign(tic.block_height);
    result.block_depth.Assign(tic.block_depth);
    result.depth = 1;
    result.width = tic.Width();
    result.height = tic.Height();
    result.addr_upper = static_cast<u32>(tic.Address() >> 32);
    result.addr_lower = static_cast<u32>(tic.Address());
    return result;
}

constexpr u32 PHOTO_UPSCALE_WATCH_DISPATCHES = 64;
}

void KeplerCompute::FollowPhotoUpscale() {
    if (PhotoUpscaleEnabled() && photo_upscale.window_left == 0) {
        photo_upscale.window_left = PHOTO_UPSCALE_WATCH_DISPATCHES;
        ++photo_upscale.evaluations;
    }
}

bool KeplerCompute::UpscaleFromConstBuffers() {
    auto& watch = photo_upscale;
    if (!PhotoUpscaleEnabled() || watch.window_left == 0) {
        return false;
    }
    const GPUVAddr program = regs.code_loc.Address();
    const bool known = watch.output_program != 0;
    if ((known && program != watch.output_program) || (!known && watch.evaluations > 6)) {
        return false;
    }
    --watch.window_left;
    struct Image {
        Texture::TICEntry tic;
        u32 slot;
        u32 offset;
    };
    std::vector<Image> images;
    std::vector<u32> words;
    const auto add = [&](u32 slot, u32 offset, u32 word) {
        const u32 tic_index = word & 0xfffff;
        if (word == 0 || tic_index == 0 || tic_index > regs.tic.limit) {
            return;
        }
        const auto tic = GetTICEntry(tic_index);
        const bool plain_2d = tic.texture_type == Texture::TextureType::Texture2D ||
                              tic.texture_type == Texture::TextureType::Texture2DNoMipmap;
        if (!plain_2d || tic.Address() == 0 || !tic.IsBlockLinear() || tic.Width() < 1280 ||
            !ColorRenderFormat(tic.format) ||
            std::ranges::any_of(images, [&](const auto& image) {
                return image.tic.Address() == tic.Address();
            })) {
            return;
        }
        images.push_back({tic, slot, offset});
    };
    if (known) {
        if (ReadConstBufferWords(watch.slot, words)) {
            for (const u32 offset : {watch.input_offset, watch.output_offset}) {
                if (offset / sizeof(u32) < words.size()) {
                    add(watch.slot, offset, words[offset / sizeof(u32)]);
                }
            }
        }
    } else {
        std::unordered_set<u32> tried;
        for (u32 slot = 0; slot < NumConstBuffers; ++slot) {
            if (!ReadConstBufferWords(slot, words)) {
                continue;
            }
            for (u32 i = 0; i < words.size(); ++i) {
                if (tried.insert(words[i]).second) {
                    add(slot, i * sizeof(u32), words[i]);
                }
            }
        }
    }
    for (const auto& from : images) {
        for (const auto& to : images) {
            if (to.tic.Width() * 2 != from.tic.Width() * 3 ||
                to.tic.Height() * 2 != from.tic.Height() * 3) {
                continue;
            }
            const Fermi2D::Config config{
                .operation = Fermi2D::Operation::SrcCopy,
                .filter = Fermi2D::Filter::Bilinear,
                .must_accelerate = true,
                .dst_x0 = 0,
                .dst_y0 = 0,
                .dst_x1 = static_cast<s32>(to.tic.Width()),
                .dst_y1 = static_cast<s32>(to.tic.Height()),
                .src_x0 = 0,
                .src_y0 = 0,
                .src_x1 = static_cast<s32>(from.tic.Width()),
                .src_y1 = static_cast<s32>(from.tic.Height()),
            };
            const bool done = rasterizer->AccelerateSurfaceCopy(
                BlockLinearSurface(from.tic, *ColorRenderFormat(from.tic.format)),
                BlockLinearSurface(to.tic, *ColorRenderFormat(to.tic.format)), config);
            if (from.tic.Address() != watch.last_input || to.tic.Address() != watch.last_output) {
                watch.last_input = from.tic.Address();
                watch.last_output = to.tic.Address();
                LOG_INFO(HW_GPU,
                         "Photo upscale: program {:#x} cbuf{}+{:#x} {:#x} {}x{} format {:#x} "
                         "-> cbuf{}+{:#x} {:#x} {}x{} format {:#x}: {}",
                         program, from.slot, from.offset,
                         from.tic.Address(), from.tic.Width(), from.tic.Height(),
                         static_cast<u32>(from.tic.format.Value()), to.slot, to.offset,
                         to.tic.Address(), to.tic.Width(), to.tic.Height(),
                         static_cast<u32>(to.tic.format.Value()), done ? "blitted" : "not accelerated");
            }
            if (done) {
                if (!known && from.slot == to.slot) {
                    watch.output_program = program;
                    watch.slot = from.slot;
                    watch.input_offset = from.offset;
                    watch.output_offset = to.offset;
                }
                watch.window_left = 0;
                return true;
            }
        }
    }
    return false;
}

bool KeplerCompute::CopySceneForStarFoxCutsceneNetwork() {
    if (Settings::GetCurrentProgramID() != Common::GameIds::StarFoxProgramId) {
        return false;
    }
    if (!(launch_description.const_buffer_enable_mask & 1)) {
        return false;
    }
    const GPUVAddr scene_address = g_nx2_scene_target.load(std::memory_order_relaxed);
    const u64 scene_size = g_nx2_scene_target_size.load(std::memory_order_relaxed);
    const u32 scene_width = static_cast<u32>(scene_size >> 32);
    const u32 scene_height = static_cast<u32>(scene_size);
    if (scene_address == 0 || scene_width < 1280) {
        return false;
    }
    std::vector<u32> words;
    if (!ReadConstBufferWords(0, words)) {
        return false;
    }
    const auto tic_of = [&](u32 word) -> std::optional<Texture::TICEntry> {
        const u32 tic_index = word & 0xfffff;
        if (word == 0 || tic_index == 0 || tic_index > regs.tic.limit) return std::nullopt;
        return GetTICEntry(tic_index);
    };
    const auto [reads, stores] = NativeImageHandles(regs.code_loc.Address());
    for (const auto* handles : {&reads, &stores}) {
        for (const u32 offset : *handles) {
            if (offset / sizeof(u32) >= words.size()) continue;
            const auto tic = tic_of(words[offset / sizeof(u32)]);
            if (tic && (tic->Width() > scene_width || tic->Height() > scene_height)) {
                return false;
            }
        }
    }
    std::vector<Texture::TICEntry> outputs;
    for (const u32 word : words) {
        const auto found = tic_of(word);
        if (!found) continue;
        const auto& tic = *found;
        const bool plain_2d = tic.texture_type == Texture::TextureType::Texture2D ||
                              tic.texture_type == Texture::TextureType::Texture2DNoMipmap;
        if (!plain_2d || tic.Address() == 0 || !tic.IsBlockLinear()) continue;
        if (tic.format == Texture::TextureFormat::R16G16B16A16 && tic.Width() == scene_width &&
            tic.Height() == scene_height && tic.Address() != scene_address &&
            std::ranges::none_of(outputs, [&](const auto& other) { return other.Address() == tic.Address(); })) {
            outputs.push_back(tic);
        }
    }
    if (outputs.empty()) {
        return false;
    }
    static GPUVAddr cached_address{};
    static u32 cached_index{};
    std::optional<Texture::TICEntry> scene;
    const auto matches = [&](const Texture::TICEntry& tic) {
        return tic.Address() == scene_address && tic.IsBlockLinear() &&
               tic.Width() == scene_width && tic.Height() == scene_height &&
               ColorRenderFormat(tic.format).has_value();
    };
    if (cached_address == scene_address && cached_index != 0 && cached_index <= regs.tic.limit) {
        if (const auto tic = GetTICEntry(cached_index); matches(tic)) scene = tic;
    }
    for (u32 index = 1; !scene && index <= regs.tic.limit && index < 0x10000; ++index) {
        if (const auto tic = GetTICEntry(index); matches(tic)) {
            scene = tic;
            cached_address = scene_address;
            cached_index = index;
        }
    }
    if (!scene) {
        return false;
    }
    const Fermi2D::Config config{
        .operation = Fermi2D::Operation::SrcCopy,
        .filter = Fermi2D::Filter::Point,
        .must_accelerate = true,
        .dst_x0 = 0,
        .dst_y0 = 0,
        .dst_x1 = static_cast<s32>(scene_width),
        .dst_y1 = static_cast<s32>(scene_height),
        .src_x0 = 0,
        .src_y0 = 0,
        .src_x1 = static_cast<s32>(scene_width),
        .src_y1 = static_cast<s32>(scene_height),
    };
    const auto source = BlockLinearSurface(*scene, *ColorRenderFormat(scene->format));
    bool done = true;
    for (const auto& output : outputs) {
        const bool copied = rasterizer->AccelerateSurfaceCopy(
            source, BlockLinearSurface(output, *ColorRenderFormat(output.format)), config);
        done = done && copied;
        static std::set<std::pair<GPUVAddr, GPUVAddr>> logged;
        if (logged.emplace(regs.code_loc.Address(), output.Address()).second && logged.size() <= 32) {
            LOG_INFO(HW_GPU, "Star Fox cutscene network {:#x}: scene {:#x} {}x{} -> {:#x}: {}",
                     regs.code_loc.Address(), scene_address, scene_width, scene_height,
                     output.Address(), copied ? "copied" : "not accelerated");
        }
    }
    return done;
}

void KeplerCompute::ProcessLaunch() {
    const GPUVAddr launch_desc_loc = regs.launch_desc_loc.Address();
    memory_manager.ReadBlockUnsafe(launch_desc_loc, &launch_description,
                                   LaunchParams::NUM_LAUNCH_PARAMETERS * sizeof(u32));
    try {
        rasterizer->DispatchCompute();
    } catch (const Shader::Exception& error) {
        LOG_DEBUG(HW_GPU, "Skipping rejected compute dispatch at {:#x}: {}",
                  regs.code_loc.Address(), error.what());
    }
}

Texture::TICEntry KeplerCompute::GetTICEntry(u32 tic_index) const {
    const GPUVAddr tic_address_gpu{regs.tic.Address() + tic_index * sizeof(Texture::TICEntry)};

    Texture::TICEntry tic_entry;
    memory_manager.ReadBlockUnsafe(tic_address_gpu, &tic_entry, sizeof(Texture::TICEntry));
    return tic_entry;
}

Texture::TSCEntry KeplerCompute::GetTSCEntry(u32 tsc_index) const {
    const GPUVAddr tsc_address_gpu{regs.tsc.Address() + tsc_index * sizeof(Texture::TSCEntry)};

    Texture::TSCEntry tsc_entry;
    memory_manager.ReadBlockUnsafe(tsc_address_gpu, &tsc_entry, sizeof(Texture::TSCEntry));
    return tsc_entry;
}

struct KeplerCompute::FrontState {
    std::array<u32, 0x1000> registers{};
    std::optional<u32> executing_macro;
    std::vector<u32> parameters;
    bool compute_uploaded{};
    NativeMacroStarts starts{};
    u32 bind_pointer{};
    MacroEngine* macro{};
};

KeplerCompute::KeplerCompute(MemoryManager& memory_manager_)
    : memory_manager{memory_manager_}
    , upload_state{memory_manager, regs.upload}
{
    if (Common::Switch::Get("EDEN_NX2_QMD_TRACE")) {
        native_qmd.trace = [this](std::string_view event, u64 address, s32 value) {
            LOG_INFO(HW_GPU, "QMD trace {} {:#x} {} (engine {} as {})", event, address, value,
                     fmt::ptr(this), memory_manager.GetID());
        };
    }
    native_qmd.skipped_release = [](u64 address, std::size_t slot, std::span<const u32, 4> words) {
        static std::unordered_set<u32> logged;
        if (!logged.insert(words[1]).second) return;
        LOG_WARNING(HW_GPU, "Native QMD {:#x} skipped release slot {} with unsupported format, words={:08x}",
                    address, slot, fmt::join(words, ","));
    };
    execution_mask.reset();
    execution_mask[KEPLER_COMPUTE_REG_INDEX(exec_upload)] = true;
    execution_mask[KEPLER_COMPUTE_REG_INDEX(data_upload)] = true;
    execution_mask[KEPLER_COMPUTE_REG_INDEX(launch)] = true;
    native_plain_methods.set();
    for (const u32 method : {0x45U, 0x46U, 0x47U, 0x48U, 0xaeU, 0xafU, 0xb0U, 0x107U, 0x6c3U,
                             static_cast<u32>(KEPLER_COMPUTE_REG_INDEX(exec_upload)),
                             static_cast<u32>(KEPLER_COMPUTE_REG_INDEX(data_upload))}) {
        native_plain_methods[method] = false;
    }
    if (Common::Switch::Get("EDEN_NATIVE_DRAW_DIAGNOSTICS") != nullptr) {
        native_plain_methods[0x5a] = false;
        for (u32 method = 0xc6; method <= 0x108; ++method) {
            native_plain_methods[method] = false;
        }
    }
}


KeplerCompute::~KeplerCompute() = default;

KeplerCompute::FrontState& KeplerCompute::Front(VideoCommon::GpuSplit& split) {
    if (!front) [[unlikely]] {
        split.Drain(VideoCommon::DrainSite::FrontStart);
        front = std::make_unique<FrontState>();
        front->registers = native_registers;
        front->executing_macro = native_executing_macro;
        front->parameters = std::move(native_parameters);
        native_parameters.clear();
        native_executing_macro.reset();
        front->compute_uploaded = native_compute_uploaded;
        front->starts = native_starts;
        front->bind_pointer = native_bind_pointer;
        front->macro = native_macro;
        ClearQmdTracking();
        front_macros = true;
    }
    return *front;
}

bool KeplerCompute::SaveStateNative(std::array<u32, 0x1000>& registers, u32& bind_pointer,
                                    bool& compute_uploaded, NativeMacroStarts& starts) const {
    if (native_executing_macro || !native_parameters.empty()) {
        return false;
    }
    registers = native_registers;
    bind_pointer = native_bind_pointer;
    compute_uploaded = native_compute_uploaded;
    starts = native_starts;
    if (front) {
        if (front->executing_macro || !front->parameters.empty()) {
            return false;
        }
        registers = front->registers;
        bind_pointer = front->bind_pointer;
        compute_uploaded = front->compute_uploaded;
        starts = front->starts;
    }
    return true;
}

void KeplerCompute::ReleaseFront() {
    native_executing_macro = front->executing_macro;
    native_parameters = std::move(front->parameters);
    native_compute_uploaded = front->compute_uploaded;
    native_starts = front->starts;
    native_bind_pointer = front->bind_pointer;
    native_macro = front->macro;
    front.reset();
    ClearQmdTracking();
    front_macros = false;
    LOG_INFO(HW_GPU, "GPU thread split stopped: compute macros back on the engine");
}

void KeplerCompute::FrontApply(FrontState& fs, u32 method, u32 argument) {
    if (method == 0x45) {
        fs.compute_uploaded = true;
    }
    fs.registers[method] = argument;
    switch (method) {
    case 0x45:
        FrontMacroEngine(fs).ClearCode(argument);
        break;
    case 0x46:
        FrontMacroEngine(fs).AddCode(0, argument);
        break;
    case 0x47:
        fs.bind_pointer = argument;
        break;
    case 0x48:
        if (fs.bind_pointer < fs.starts.starts.size()) {
            BindNativeMacroStart(fs.starts, fs.bind_pointer++, argument);
        } else {
            LOG_ERROR(HW_GPU, "Native compute macro bind out of bounds");
        }
        break;
    default:
        break;
    }
}

MacroEngine& KeplerCompute::FrontMacroEngine(FrontState& fs) {
    if (native_context) {
        return fs.compute_uploaded ? native_context->compute_engine : native_context->engine;
    }
    return *fs.macro;
}

u32 KeplerCompute::NativeMacroStart(const NativeMacroStarts& starts, bool compute_uploaded,
                                    size_t index) const {
    index %= starts.starts.size();
    if (starts.bound[index] != 0) {
        return starts.starts[index];
    }
    if (native_context) {
        return compute_uploaded ? native_context->compute_positions[index]
                                : native_context->positions[index];
    }
    return index < native_macro_positions.size() ? native_macro_positions[index] : 0;
}

void KeplerCompute::BindNativeMacroStart(NativeMacroStarts& starts, u32 index, u32 start) {
    starts.starts[index] = start;
    starts.bound[index] = 1;
    if (native_context) {
        native_context->compute_positions[index] = start;
    } else if (index < native_macro_positions.size()) {
        native_macro_positions[index] = start;
    }
}

void KeplerCompute::RunMacroDma(VideoCommon::GpuSplit* split, std::span<const u32> registers,
                                std::vector<u32>& fifo, u32 method, u32 value) {
    if (!native_data_ram) {
        return;
    }
    const std::span<u32> data_ram{*native_data_ram};
    const GPUVAddr address =
        MmeDma::Address(registers[MmeDma::AddressHigh], registers[MmeDma::AddressLow]);
    const u32 ram = registers[MmeDma::DataRamAddress];
    if (MmeDma::IsRead(method)) {
        MmeDma::RunRead(split, memory_manager, data_ram, fifo, address, ram, method, value);
    } else {
        MmeDma::RunWrite(split, memory_manager, *rasterizer, data_ram, address, ram, method,
                         value);
    }
}


namespace {
bool KnownStorageImageFormat(const Texture::TICEntry& tic) {
    using Component = Texture::ComponentType;
    using Format = Texture::TextureFormat;
    const Component comp = tic.r_type.Value();
    if (comp != tic.g_type.Value() || comp != tic.b_type.Value() ||
        comp != tic.a_type.Value()) {
        return false;
    }
    const bool srgb = tic.srgb_conversion.Value();
    const auto allowed = [comp](std::initializer_list<Component> values) {
        for (const Component value : values) {
            if (value == comp) {
                return true;
            }
        }
        return false;
    };
    switch (tic.format.Value()) {
    case Format::A8B8G8R8:
        if (srgb) {
            return comp == Component::UNORM;
        }
        return allowed({Component::UNORM, Component::SNORM, Component::UINT, Component::SINT});
    case Format::B5G6R5:
    case Format::A1B5G5R5:
    case Format::A4B4G4R4:
    case Format::G4R4:
    case Format::A5B5G5R1:
        return !srgb && comp == Component::UNORM;
    case Format::A2B10G10R10:
        return !srgb && (comp == Component::UNORM || comp == Component::UINT);
    case Format::R8:
    case Format::G8R8:
        return !srgb && allowed({Component::UNORM, Component::SNORM, Component::UINT,
                                 Component::SINT});
    case Format::R16G16B16A16:
    case Format::R16G16:
    case Format::R16:
        return !srgb && allowed({Component::FLOAT, Component::UNORM, Component::SNORM,
                                 Component::UINT, Component::SINT});
    case Format::B10G11R11:
    case Format::R32G32B32:
    case Format::E5B9G9R9:
        return !srgb && comp == Component::FLOAT;
    case Format::R32G32B32A32:
    case Format::R32G32:
    case Format::R32:
        return !srgb && allowed({Component::FLOAT, Component::UINT, Component::SINT});
    default:
        return false;
    }
}

int ComputeImageWriteRange(const Texture::TICEntry& tic, GPUVAddr& address, u64& size) {
    using TextureType = Texture::TextureType;
    if (tic.Address() == 0 || tic.Address() >= (u64{1} << 40)) {
        return 1;
    }
    if (tic.is_sparse.Value() != 0 || static_cast<u32>(tic.msaa_mode.Value()) != 0) {
        return 2;
    }
    const u32 header = static_cast<u32>(tic.header_version.Value());
    if (header > 4) {
        return 4;
    }
    const u32 raw_type = static_cast<u32>(tic.texture_type.Value());
    if (raw_type > static_cast<u32>(TextureType::TextureCubeArray)) {
        return 5;
    }
    const TextureType type = static_cast<TextureType>(raw_type);
    if (type == TextureType::Texture1DBuffer) {
        if (header != static_cast<u32>(Texture::TICHeaderVersion::OneDBuffer)) {
            return 6;
        }
    } else if (header == static_cast<u32>(Texture::TICHeaderVersion::OneDBuffer)) {
        return 7;
    }
    if (tic.IsPitchLinear() && type != TextureType::Texture2D &&
        type != TextureType::Texture2DNoMipmap) {
        return 8;
    }
    if ((type == TextureType::Texture2D || type == TextureType::Texture2DNoMipmap ||
         type == TextureType::TextureCubemap) &&
        tic.Depth() != 1) {
        return 9;
    }
    if (!KnownStorageImageFormat(tic)) {
        return 10;
    }
    const u64 width = tic.Width();
    const u64 height = tic.Height();
    const u64 depth = tic.Depth();
    if (width == 0 || height == 0 || depth == 0 || width > 16384 || height > 16384 ||
        depth > 256) {
        return 11;
    }
    if (width * height * depth > (u64{1} << 24)) {
        return 12;
    }
    if (tic.IsPitchLinear() && tic.BaseLayer() != 0) {
        return 16;
    }
    const VideoCommon::ImageInfo info(tic);
    if (info.format == VideoCore::Surface::PixelFormat::Invalid) {
        return 13;
    }
    const u64 guest_size = VideoCommon::CalculateGuestSizeInBytes(info);
    if (guest_size == 0 || guest_size > (u64{1} << 31)) {
        return 14;
    }
    const u64 layer_offset = u64{tic.BaseLayer()} * info.layer_stride;
    if (layer_offset > tic.Address()) {
        return 15;
    }
    const GPUVAddr base = tic.Address() - layer_offset;
    if (base + guest_size < base) {
        return 15;
    }
    address = base;
    size = guest_size;
    return 0;
}
}

void KeplerCompute::ClearQmdTracking() {
    qmd_states.clear();
    upload_shadow = {};
    upload_cache = {};
    upload_cache_next = 0;
    qmd_mirror_unknown = NativeQmdScheduler::RestoredMirrorUnknown();
    qmd_restore_epoch = NativeQmdScheduler::StateEpoch();
}

void KeplerCompute::RefreshQmdTracking() {
    const u64 epoch = NativeQmdScheduler::StateEpoch();
    if (qmd_restore_epoch != epoch) {
        qmd_states.clear();
        qmd_mirror_unknown =
            qmd_mirror_unknown || NativeQmdScheduler::RestoredMirrorUnknown();
        qmd_restore_epoch = epoch;
    }
}

bool KeplerCompute::CanPlaceFrontRange(const VideoCommon::GpuSplit& split, GPUVAddr address,
                                       u64 size) const {
    if (size == 0) {
        return true;
    }
    if (address + size < address || !split.MappingsSettled(split.ConsumedNow())) {
        return false;
    }
    if (address < Tegra::g_nx2_sparse_high.load(std::memory_order_relaxed) &&
        Tegra::g_nx2_sparse_low.load(std::memory_order_relaxed) < address + size) {
        return false;
    }
    GPUVAddr current = address;
    u64 remaining = size;
    while (remaining != 0) {
        const size_t request = static_cast<size_t>(
            (std::min)(remaining, static_cast<u64>((std::numeric_limits<size_t>::max)())));
        const size_t contiguous = memory_manager.MaxContinuousRange(current, request);
        if (contiguous == 0 || !memory_manager.GpuToCpuAddress(current)) {
            return false;
        }
        const size_t chunk = (std::min)(contiguous, request);
        current += chunk;
        remaining -= chunk;
    }
    return true;
}

bool KeplerCompute::FrontRangeClean(const VideoCommon::GpuSplit& split, GPUVAddr address,
                                    size_t size, u64 epoch) const {
    if (size == 0) {
        return true;
    }
    if (address + size < address || !split.MappingsSettled(split.ConsumedNow())) {
        return false;
    }
    if (address < Tegra::g_nx2_sparse_high.load(std::memory_order_relaxed) &&
        Tegra::g_nx2_sparse_low.load(std::memory_order_relaxed) < address + size) {
        return false;
    }
    GPUVAddr current = address;
    size_t remaining = size;
    while (remaining != 0) {
        const GPUVAddr page = current & ~GPUVAddr{0xfff};
        const size_t chunk =
            (std::min)(remaining, static_cast<size_t>(0x1000 - (current & 0xfff)));
        const auto device = memory_manager.GpuToCpuAddress(current);
        if (!device) {
            return false;
        }
        const DAddr device_page = *device & ~DAddr{0xfff};
        if (Tegra::Nx2IsGpuWrittenRegion(device_page) || Tegra::Nx2IsGpuWritten(device_page)) {
            return false;
        }
        const u64 target =
            VideoCommon::Nx2Perf::On(VideoCommon::Nx2Perf::Opt::MacroReadWriterSet)
                ? split.Writes().WriterReadTarget(*device, *device + chunk)
                : split.ReadTarget(*device, *device + chunk);
        if (target > epoch) {
            return false;
        }
        current += chunk;
        remaining -= chunk;
        (void)page;
    }
    return true;
}

bool KeplerCompute::ReadStableFrontRange(const VideoCommon::GpuSplit& split, GPUVAddr address,
                                         size_t size, void* out) const {
    if (size == 0) {
        return true;
    }
    if (!FrontRangeClean(split, address, size, split.ConsumedNow())) {
        return false;
    }
    auto* dst = static_cast<u8*>(out);
    GPUVAddr current = address;
    size_t remaining = size;
    while (remaining != 0) {
        const size_t chunk =
            (std::min)(remaining, static_cast<size_t>(0x1000 - (current & 0xfff)));
        memory_manager.ReadBlockUnsafe(current, dst, chunk);
        current += chunk;
        dst += chunk;
        remaining -= chunk;
    }
    return true;
}

bool KeplerCompute::ReadFrontRange(const VideoCommon::GpuSplit& split, GPUVAddr address,
                                   size_t size, void* out) const {
    if (ReadStableFrontRange(split, address, size, out)) {
        return true;
    }
    if (size == 0) {
        return true;
    }
    for (const auto& entry : upload_cache) {
        if (!entry.valid || entry.memory_id != memory_manager.GetID() ||
            entry.map_serial != memory_manager.GetMapSerial() || address < entry.dest ||
            address + size < address || address + size - entry.dest > entry.covered ||
            entry.bytes.size() < entry.covered) {
            continue;
        }
        if (!FrontRangeClean(split, address, size, entry.bytes_epoch)) {
            continue;
        }
        std::memcpy(out, entry.bytes.data() + (address - entry.dest), size);
        return true;
    }
    return false;
}

bool KeplerCompute::LoadQmdDescriptor(VideoCommon::GpuSplit& split, GPUVAddr address,
                                      FrontQmdState& state, std::array<u32, 64>& qmd) {
    const size_t memory_id = memory_manager.GetID();
    const u64 map_serial = memory_manager.GetMapSerial();
    if (state.bytes_valid && state.bytes_memory_id == memory_id &&
        state.bytes_map_serial == map_serial &&
        FrontRangeClean(split, address, sizeof(qmd), state.bytes_epoch)) {
        qmd = state.descriptor;
        return true;
    }
    if (!ReadStableFrontRange(split, address, sizeof(qmd), qmd.data())) {
        bool uploaded = false;
        for (const auto& entry : upload_cache) {
            if (!entry.valid || entry.memory_id != memory_id ||
                entry.map_serial != map_serial || address < entry.dest ||
                address + sizeof(qmd) < address ||
                address + sizeof(qmd) - entry.dest > entry.covered ||
                entry.bytes.size() < entry.covered) {
                continue;
            }
            const bool usable = FrontRangeClean(split, address, sizeof(qmd), entry.bytes_epoch);
            if (!usable) {
                continue;
            }
            std::memcpy(qmd.data(), entry.bytes.data() + (address - entry.dest),
                        sizeof(qmd));
            state.bytes_valid = true;
            state.descriptor = qmd;
            state.bytes_epoch = entry.bytes_epoch;
            state.bytes_memory_id = memory_id;
            state.bytes_map_serial = map_serial;
            uploaded = true;
            break;
        }
        if (!uploaded) {
            return false;
        }
        return true;
    }
    state.bytes_valid = true;
    state.descriptor = qmd;
    state.bytes_epoch = split.WritePosition();
    state.bytes_memory_id = memory_id;
    state.bytes_map_serial = map_serial;
    return true;
}

bool KeplerCompute::AddDescriptorRanges(VideoCommon::GpuSplit& split,
                                        const std::array<u32, 64>& qmd,
                                        const std::array<u32, 0x1000>& registers,
                                        WritePlan& plan) {
    if (Tegra::g_nx2_compute_mapping_sized.load(std::memory_order_relaxed)) {
        return false;
    }
    if ((qmd[18] & 0xff) != 0x30 || (qmd[4] & 0x100) != 0) {
        return false;
    }
    const auto add = [&](GPUVAddr address, u64 size) {
        if (size == 0) {
            return true;
        }
        if (plan.count == plan.writes.size() || !CanPlaceFrontRange(split, address, size)) {
            return false;
        }
        plan.writes[plan.count++] = {address, size};
        return true;
    };
    for (const u32 base : {24U, 28U, 52U}) {
        const u32 flags = qmd[base + 1];
        if ((flags & (1U << 23)) == 0) {
            continue;
        }
        if (!NativeQmdScheduler::IsDecodableRelease(flags)) {
            return false;
        }
        const GPUVAddr destination = (GPUVAddr{flags & 0xff} << 32) | qmd[base];
        const u64 size = (flags >> 30) == 0 ? 16 : 4;
        if (!memory_manager.IsFullyMappedRange(destination, size) ||
            !add(destination, size)) {
            return false;
        }
    }
    const bool grid = qmd[12] != 0 && (qmd[13] & 0xffff) != 0 && (qmd[14] & 0xffff) != 0;
    const bool block = (qmd[18] >> 16) != 0 && (qmd[19] & 0xffff) != 0 &&
                       (qmd[19] >> 16) != 0;
    bool cbuf_ok = true;
    for (u32 slot = 0; slot < NumConstBuffers; ++slot) {
        if ((qmd[33 + slot * 2] & 0x1ff00) != 0) {
            cbuf_ok = false;
            break;
        }
    }
    if (grid && block && cbuf_ok) {
        const GPUVAddr tic_base =
            (GPUVAddr{registers[0x55d]} << 32) | GPUVAddr{registers[0x55e]};
        const u32 tic_limit = registers[0x55f];
        const u32 cbuf0_size = ((qmd[33] >> 19) & 0x1fff) << 4;
        if (cbuf0_size >= 0x294) {
            const GPUVAddr cbuf0 = (GPUVAddr{qmd[33] & 0xff} << 32) | qmd[32];
            const auto front_tic = [&](u32 raw, Texture::TICEntry& tic) -> bool {
                const u32 index = raw & 0xfffff;
                if (index > tic_limit) {
                    return false;
                }
                return ReadFrontRange(split, tic_base + u64{index} * sizeof(tic), sizeof(tic),
                                      &tic);
            };
            bool potential = true;
            u32 color_raw{}, motion_raw{};
            Texture::TICEntry color{}, motion{};
            if (ReadFrontRange(split, cbuf0 + 0x278, sizeof(color_raw), &color_raw) &&
                ReadFrontRange(split, cbuf0 + 0x290, sizeof(motion_raw), &motion_raw)) {
                const bool color_ok = front_tic(color_raw, color);
                const bool motion_ok = front_tic(motion_raw, motion);
                if (!color_ok || !motion_ok) {
                    potential = true;
                } else {
                    potential = color.format == Texture::TextureFormat::B10G11R11 &&
                                (motion.format == Texture::TextureFormat::R16G16 ||
                                 (IsXenobladeDlss() &&
                                  motion.format == Texture::TextureFormat::R16G16B16A16)) &&
                                motion.Address() != 0 &&
                                motion.Width() == color.Width() &&
                                motion.Height() == color.Height() && motion.IsBlockLinear();
                }
            }
            if (potential) {
                return false;
            }
        }
        const GPUVAddr code_addr = (GPUVAddr{qmd[49] & 0x1ffff} << 32) | qmd[48];
        VideoCommon::Nx2ComputeWrites::Schema schema;
        const bool found = VideoCommon::Nx2ComputeWrites::Lookup(
            memory_manager.GetID(), code_addr, memory_manager.GetMapSerial(), schema);
        if (!found || !schema.placeable) {
            return false;
        }
        const u32 cbuf_mask = qmd[20] & 0xff;
        for (u32 i = 0; i < schema.count; ++i) {
            const auto& slot = schema.slots[i];
            if (((cbuf_mask >> slot.cbuf_index) & 1U) == 0) {
                continue;
            }
            const u32 high = qmd[33 + slot.cbuf_index * 2];
            const GPUVAddr cbuf =
                (GPUVAddr{high & 0xff} << 32) | qmd[32 + slot.cbuf_index * 2];
            GPUVAddr pointer_address = cbuf + slot.cbuf_offset;
            const bool table_pointer = slot.indirect_offset != ~0U;
            if (table_pointer) {
                u64 holder{};
                if (!ReadFrontRange(split, pointer_address, sizeof(holder), &holder)) {
                    return false;
                }
                if (holder == 0) {
                    continue;
                }
                pointer_address = GPUVAddr{holder} + slot.indirect_offset;
            }
            std::array<u64, 2> descriptor{};
            if (!ReadFrontRange(split, pointer_address, sizeof(descriptor),
                                   descriptor.data())) {
                return false;
            }
            const GPUVAddr buffer = descriptor[0];
            if (buffer == 0) {
                continue;
            }
            const size_t layout = memory_manager.GetMemoryLayoutSize(buffer);
            const u32 layout_size = static_cast<u32>((std::min<u64>)(
                layout, (std::numeric_limits<u32>::max)()));
            u64 size = VideoCommon::StorageBufferSize(layout_size, descriptor[1], false,
                                                      table_pointer, true);
            if (table_pointer && size != 0) {
                size = memory_manager.MaxContinuousRange(buffer, static_cast<size_t>(size));
            }
            if (size == 0) {
                continue;
            }
            if (!add(buffer, size)) {
                return false;
            }
        }
        const bool via_header = (qmd[11] & (1U << 30)) != 0;
        const bool byte_offsets = Tegra::Texture::UsesHeaderByteOffsetHandles(
            memory_manager.UsesNativeTiling());
        const u32 image_cbuf_mask = qmd[20] & 0xff;
        for (u32 i = 0; i < schema.image_count; ++i) {
            const auto& slot = schema.images[i];
            if (((image_cbuf_mask >> slot.cbuf_index) & 1U) == 0) {
                return false;
            }
            const u32 high = qmd[33 + slot.cbuf_index * 2];
            const GPUVAddr cbuf =
                (GPUVAddr{high & 0xff} << 32) | qmd[32 + slot.cbuf_index * 2];
            u32 raw_handle{};
            if (!ReadFrontRange(split, cbuf + slot.cbuf_offset, sizeof(raw_handle),
                                &raw_handle)) {
                return false;
            }
            const u32 view_index = via_header ? raw_handle : (raw_handle & 0xfffff);
            const u32 tic_index =
                Tegra::Texture::TextureHeaderIndex(view_index, tic_limit, byte_offsets);
            if (tic_index > tic_limit) {
                return false;
            }
            const GPUVAddr tic_addr = tic_base + u64{tic_index} * sizeof(Texture::TICEntry);
            Texture::TICEntry tic{};
            if (!ReadFrontRange(split, tic_addr, sizeof(tic), &tic)) {
                bool retried = false;
                if (const auto dev = memory_manager.GpuToCpuAddress(tic_addr)) {
                    const u64 target =
                        split.Writes().WriterReadTarget(*dev, *dev + sizeof(tic));
                    if (split.Active() && target > split.ConsumedNow()) {
                        VideoCommon::Nx2Profile::Scope wait_scope{
                            VideoCommon::Nx2Profile::Zone::SplitDrain};
                        split.WaitUntil(target, VideoCommon::DrainSite::Other);
                        retried = ReadFrontRange(split, tic_addr, sizeof(tic), &tic);
                    }
                }
                if (!retried) {
                    return false;
                }
            }
            GPUVAddr image_address{};
            u64 image_size{};
            if (const int reason = ComputeImageWriteRange(tic, image_address, image_size);
                reason != 0) {
                return false;
            }
            if (Tegra::Nx2InSparseRegionUnion(image_address, image_size)) {
                continue;
            }
            if (!add(image_address, image_size)) {
                return false;
            }
        }
    }
    return true;
}

bool KeplerCompute::SimulateQmdSignal(VideoCommon::GpuSplit& split, GPUVAddr address, u32 action,
                                      u32 count, const std::array<u32, 64>* initial_descriptor,
                                      const std::array<u32, 0x1000>& registers, WritePlan& plan) {
    struct Pending {
        GPUVAddr address;
        u32 action;
        u32 count;
    };
    std::array<Pending, 256> pending{};
    size_t pending_count = 1;
    pending[0] = {address, action, count};
    bool ranges_failed = false;
    for (size_t i = 0; i < pending_count; ++i) {
        const Pending request = pending[i];
        auto [it, inserted] = qmd_states.try_emplace(request.address);
        FrontQmdState& state = it->second;
        const bool use_initial = i == 0 && initial_descriptor != nullptr &&
                                 (request.action == 3 || request.action == 2);
        if (state.unknown && !(request.action == 3 || (request.action == 2 && !state.loaded))) {
            return false;
        }
        std::array<u32, 64> qmd{};
        bool just_loaded = false;
        if (request.action == 3 || request.action == 2) {
            if (request.action == 3 || !state.loaded) {
                if (use_initial) {
                    qmd = *initial_descriptor;
                } else if (!LoadQmdDescriptor(split, request.address, state, qmd)) {
                    state.unknown = true;
                    return false;
                }
                if ((qmd[18] & 0xff) != 0x30 || (qmd[4] & 0x100) != 0) {
                    state.unknown = true;
                    return false;
                }
                just_loaded = true;
                state.dependencies =
                    static_cast<s32>((qmd[4] >> 14) & 0xffff) + state.deferred;
                state.deferred = 0;
                state.loaded = true;
                state.completed = false;
                state.unknown = false;
            }
            state.scheduled = true;
        } else if (request.action == 7 || request.action == 12) {
            const s32 delta =
                request.action == 7 ? -static_cast<s32>(request.count)
                                    : static_cast<s32>(request.count);
            if (!state.loaded || state.completed) {
                state.deferred += delta;
                continue;
            }
            state.dependencies += delta;
        } else if (request.action == 0 || request.action == 1) {
            continue;
        } else {
            state.unknown = true;
            return false;
        }
        if (!state.loaded || !state.scheduled || state.completed || state.dependencies > 0) {
            continue;
        }
        if (state.dependencies < 0) {
            state.unknown = true;
            return false;
        }
        if (!just_loaded) {
            if (!LoadQmdDescriptor(split, request.address, state, qmd)) {
                state.unknown = true;
                return false;
            }
            if ((qmd[18] & 0xff) != 0x30 || (qmd[4] & 0x100) != 0) {
                state.unknown = true;
                return false;
            }
        }
        state.completed = true;
        if (!ranges_failed) {
            if (!AddDescriptorRanges(split, qmd, registers, plan)) {
                ranges_failed = true;
                plan.count = 0;
            }
        }
        if ((qmd[16] & (1U << 5)) != 0) {
            state.unknown = true;
            return false;
        }
        if (qmd[16] & 1) {
            const u32 chain_action = (qmd[16] >> 1) & 7;
            if (chain_action != 4 && chain_action != 3 && chain_action != 1) {
                state.unknown = true;
                return false;
            }
            if (pending_count == pending.size()) {
                state.unknown = true;
                return false;
            }
            pending[pending_count++] = {GPUVAddr{qmd[15]} << 8,
                                        chain_action == 4 ? 7U
                                        : chain_action == 3 ? 3U
                                                            : 2U,
                                        1};
        }
    }
    if (ranges_failed) {
        plan.count = 0;
        return false;
    }
    return true;
}

bool KeplerCompute::PlanFrontWrites(VideoCommon::GpuSplit& split,
                                    const std::array<u32, 0x1000>& registers, u32 method,
                                    u32 argument, WritePlan& plan) {
    plan = {};
    RefreshQmdTracking();
    if (Tegra::g_nx2_compute_mapping_sized.load(std::memory_order_relaxed)) {
        return false;
    }
    if (method == 0x107) {
        const GPUVAddr qmd_address = ((GPUVAddr{registers[0xc6]} << 32) | registers[0xc7]) << 8;
        if (!CanPlaceFrontRange(split, qmd_address, 256)) {
            return false;
        }
        plan.qmd_write = true;
        plan.qmd_address = qmd_address;
        const u32 control = registers[0xa7];
        const bool launch = (control & (1U << 24)) != 0 ||
                            (registers[0xcc] & (1U << 12)) == 0;
        if (!launch) {
            plan.placeable = true;
            return true;
        }
        if (qmd_mirror_unknown) {
            return false;
        }
        std::array<u32, 64> qmd{};
        std::memcpy(qmd.data(), registers.data() + 0xc8, 256);
        if (!SimulateQmdSignal(split, qmd_address, 3, 1, &qmd, registers, plan)) {
            plan.count = 0;
            return false;
        }
        plan.placeable = true;
        return true;
    }
    if (method == 0xae || method == 0xaf || method == 0xb0) {
        if (!SignalsQmd(method, argument)) {
            plan.placeable = true;
            return true;
        }
        if (qmd_mirror_unknown) {
            return false;
        }
        const GPUVAddr qmd_address = GPUVAddr{registers[0xad]} << 8;
        const u32 action = argument & 15;
        const u32 count = ((argument >> 14) & 0x3ff) + 1;
        if (!SimulateQmdSignal(split, qmd_address, action, count, nullptr, registers, plan)) {
            plan.count = 0;
            return false;
        }
        plan.placeable = true;
        return true;
    }
    return false;
}

void KeplerCompute::FrontUploadExec(const std::array<u32, 0x1000>& registers, u64 position) {
    (void)position;
    Upload::Registers upload;
    std::memcpy(&upload, registers.data() + KEPLER_COMPUTE_REG_INDEX(upload), sizeof(upload));
    const bool linear = (registers[KEPLER_COMPUTE_REG_INDEX(exec_upload)] & 1) != 0;
    const u64 size = u64{upload.line_length_in} * upload.line_count;
    upload_shadow.valid = true;
    upload_shadow.dest = upload.dest.Address();
    upload_shadow.copy_size = size > (std::numeric_limits<u32>::max)() ? 0
                                                                       : static_cast<u32>(size);
    upload_shadow.write_offset = 0;
    upload_shadow.byte_shadow = linear && upload.line_count == 1 && upload.line_length_in != 0;
    for (auto& entry : upload_cache) {
        if (entry.valid && entry.dest == upload_shadow.dest) {
            entry = {};
        }
    }
}

void KeplerCompute::FrontUploadData(const std::array<u32, 0x1000>& registers,
                                    const u32* words, u32 count, u64 position) {
    (void)registers;
    if (!upload_shadow.valid || !upload_shadow.byte_shadow || upload_shadow.copy_size == 0) {
        return;
    }
    const u32 remaining = upload_shadow.copy_size - upload_shadow.write_offset;
    const u32 bytes = (std::min)(count * static_cast<u32>(sizeof(u32)), remaining);
    if (bytes == 0) {
        return;
    }
    const GPUVAddr dest = upload_shadow.dest;
    const u32 offset = upload_shadow.write_offset;
    UploadCacheEntry* entry = nullptr;
    for (auto& candidate : upload_cache) {
        if (candidate.valid && candidate.dest == dest &&
            candidate.memory_id == memory_manager.GetID() &&
            candidate.map_serial == memory_manager.GetMapSerial()) {
            entry = &candidate;
            break;
        }
    }
    if (entry == nullptr) {
        entry = &upload_cache[upload_cache_next++ & (upload_cache.size() - 1)];
        entry->valid = true;
        entry->dest = dest;
        entry->memory_id = memory_manager.GetID();
        entry->map_serial = memory_manager.GetMapSerial();
        entry->bytes_epoch = position;
        entry->covered = 0;
        entry->bytes.assign(upload_shadow.copy_size, 0);
    }
    if (entry->bytes.size() < upload_shadow.copy_size) {
        entry->bytes.resize(upload_shadow.copy_size, 0);
    }
    std::memcpy(entry->bytes.data() + offset, words, bytes);
    entry->covered = (std::max)(entry->covered, offset + bytes);
    entry->bytes_epoch = entry->covered == offset + bytes && offset == 0
                             ? position
                             : (std::min)(entry->bytes_epoch, position);
    upload_shadow.write_offset += bytes;
}

void KeplerCompute::FrontUploadSingleData(const std::array<u32, 0x1000>& registers,
                                          u64 position) {
    (void)registers;
    (void)position;
    if (!upload_shadow.valid) {
        return;
    }
    upload_shadow.byte_shadow = false;
}

KeplerCompute::UploadPlan KeplerCompute::PlanUploadWrite(
    const VideoCommon::GpuSplit& split, const std::array<u32, 0x1000>& registers) const {
    UploadPlan plan{};
    Upload::Registers upload;
    std::memcpy(&upload, registers.data() + KEPLER_COMPUTE_REG_INDEX(upload), sizeof(upload));
    const bool linear = (registers[KEPLER_COMPUTE_REG_INDEX(exec_upload)] & 1) != 0;
    const u64 length = upload.line_length_in;
    const u64 lines = upload.line_count;
    if (length == 0 || lines == 0) {
        plan.known = true;
        return plan;
    }
    u64 extent = 0;
    if (linear) {
        const u64 pitch = upload.dest.pitch;
        if (lines > 1 && pitch > (std::numeric_limits<u64>::max() - length) / (lines - 1)) {
            return plan;
        }
        extent = (lines - 1) * pitch + length;
    } else {
        u32 width = upload.dest.width;
        u32 x_elements = upload.line_length_in;
        u32 x_offset = upload.dest.x;
        const u32 bpp_shift = Common::FoldRight(
            4U, [](u32 x, u32 y) { return (std::min)(x, static_cast<u32>(std::countr_zero(y))); },
            width, x_elements, x_offset, static_cast<u32>(upload.dest.Address()));
        width >>= bpp_shift;
        x_elements >>= bpp_shift;
        const u32 bytes_per_pixel = 1U << bpp_shift;
        const u32 depth = upload.dest.depth == 0 ? 1 : upload.dest.depth;
        extent = Tegra::Texture::CalculateSize(true, bytes_per_pixel, width, upload.dest.height,
                                               depth, upload.dest.BlockHeight(),
                                               upload.dest.BlockDepth());
    }
    const GPUVAddr address = upload.dest.Address();
    if (extent == 0) {
        plan.known = true;
        return plan;
    }
    if (!CanPlaceFrontRange(split, address, extent)) {
        return plan;
    }
    plan.known = true;
    plan.address = address;
    plan.size = extent;
    return plan;
}

void KeplerCompute::ApplyUploadPlan(VideoCommon::GpuSplit& split, const UploadPlan& plan) {
    if (!plan.known) {
        split.NoteUnknownWrite();
        return;
    }
    if (plan.size != 0 && !split.NotePlacedWriter(memory_manager, plan.address, plan.size)) {
        split.NoteUnknownWrite();
    }
}

bool KeplerCompute::ApplyFrontPlan(VideoCommon::GpuSplit& split, const WritePlan& plan) {
    for (u32 i = 0; i < plan.count; ++i) {
        if (!split.NotePlacedWriter(memory_manager, plan.writes[i].address,
                                    plan.writes[i].size)) {
            return false;
        }
    }
    return true;
}

void KeplerCompute::FrontCallMethod(Core::System& system, VideoCommon::GpuSplit& split,
                                    u32 method, u32 argument, bool is_last_call,
                                    const GPUVAddr* segment) {
    auto& fs = Front(split);
    if (method >= fs.registers.size()) {
        split.Method(this, method, argument, is_last_call, segment);
        return;
    }
    if (method >= 0xe00) {
        if (!fs.executing_macro) {
            if (method & 1) {
                LOG_ERROR(HW_GPU, "Native compute macro starts on argument method");
                return;
            }
            fs.executing_macro = method;
        }
        fs.parameters.push_back(argument);
        if (is_last_call) {
            FrontRunMacro(system, split, fs);
        }
        return;
    }
    FrontApply(fs, method, argument);
    const bool writer = MayWriteMemory(method);
    WritePlan plan{};
    bool planned = false;
    UploadPlan upload{};
    const bool data_upload_method =
        method == static_cast<u32>(KEPLER_COMPUTE_REG_INDEX(data_upload));
    const bool exec_upload_method =
        method == static_cast<u32>(KEPLER_COMPUTE_REG_INDEX(exec_upload));
    if (data_upload_method) {
        upload = PlanUploadWrite(split, fs.registers);
        planned = upload.known;
    } else if (writer && (method == 0x107 || method == 0xae || method == 0xaf || method == 0xb0)) {
        planned = PlanFrontWrites(split, fs.registers, method, argument, plan);
    }
    const auto effect = planned ? VideoCommon::SplitWriteTracker::Effect::None
                                : FrontEffect(method, argument);
    split.Method(this, method, argument, is_last_call, segment, effect);
    if (data_upload_method) {
        ApplyUploadPlan(split, upload);
        FrontUploadSingleData(fs.registers, split.WritePosition());
    } else if (exec_upload_method) {
        FrontUploadExec(fs.registers, split.WritePosition());
    } else {
        FrontNoteWrites(split, fs, method, &plan);
    }
}

VideoCommon::SplitWriteTracker::Effect KeplerCompute::FrontEffect(u32 method, u32 argument) const {
    using Effect = VideoCommon::SplitWriteTracker::Effect;
    if (method < native_plain_methods.size() && native_plain_methods[method]) {
        return Effect::None;
    }
    switch (method) {
    case 0x45:
    case 0x46:
    case 0x47:
    case 0x48:
    case static_cast<u32>(KEPLER_COMPUTE_REG_INDEX(exec_upload)):
    case MmeDma::AddressHigh:
    case MmeDma::AddressLow:
    case MmeDma::DataRamAddress:
    case MmeDma::Read:
    case MmeDma::ReadFifoed:
    case MmeDma::Write:
    case MmeDma::Reduction:
    case MmeDma::SysmemBarrier:
    case MmeDma::Sync:
        return Effect::None;
    case static_cast<u32>(KEPLER_COMPUTE_REG_INDEX(data_upload)):
        return Effect::Unknown;
    case 0xae:
    case 0xaf:
    case 0xb0:
        return SignalsQmd(method, argument) ? Effect::Gpu : Effect::None;
    case 0x107:
        return Effect::Gpu;
    case 0x6c3:
        return VideoCommon::GpuSplit::AcquireKnownReleaseEnabled() ? Effect::None : Effect::Gpu;
    default:
        return Effect::Unknown;
    }
}

void KeplerCompute::FrontNoteWrites(VideoCommon::GpuSplit& split, FrontState& fs, u32 method,
                                    const WritePlan* plan) {
    if (method == 0x107) {
        const GPUVAddr qmd = ((GPUVAddr{fs.registers[0xc6]} << 32) | fs.registers[0xc7]) << 8;
        if (plan == nullptr || !plan->placeable) {
            split.NoteWrite(memory_manager, qmd, 256, VideoCommon::GpuSplit::WriteKind::Other);
            if (plan != nullptr && plan->qmd_write) {
                auto [it, inserted] = qmd_states.try_emplace(qmd);
                FrontQmdState& state = it->second;
                if (inserted) {
                    state = {};
                }
                state.bytes_valid = true;
                std::memcpy(state.descriptor.data(), fs.registers.data() + 0xc8, 256);
                state.bytes_epoch = split.WritePosition();
                state.bytes_memory_id = memory_manager.GetID();
                state.bytes_map_serial = memory_manager.GetMapSerial();
            }
            return;
        }
        bool ok = true;
        if (plan->qmd_write) {
            ok = split.NotePlacedWriter(memory_manager, plan->qmd_address, 256);
        }
        if (!ok) {
            split.NoteUnplacedWrite();
        }
        if (!ApplyFrontPlan(split, *plan)) {
            split.NoteUnplacedWrite();
        }
        auto [it, inserted] = qmd_states.try_emplace(qmd);
        FrontQmdState& state = it->second;
        if (state.unknown && inserted) {
            state = {};
        }
        state.bytes_valid = true;
        std::memcpy(state.descriptor.data(), fs.registers.data() + 0xc8, 256);
        state.bytes_epoch = split.WritePosition();
        state.bytes_memory_id = memory_manager.GetID();
        state.bytes_map_serial = memory_manager.GetMapSerial();
        return;
    }
    if (method == 0x6c3) {
        const GPUVAddr address =
            (GPUVAddr{fs.registers[0x6c0] & 0x1ffffff} << 32) | fs.registers[0x6c1];
        const u32 control = fs.registers[0x6c3];
        if (address == 0 || ((control & 3) != 0 && (control & 3) != 2)) {
            return;
        }
        if (!VideoCommon::GpuSplit::AcquireKnownReleaseEnabled()) {
            split.NoteWrite(memory_manager, address, 16, VideoCommon::GpuSplit::WriteKind::Other);
            return;
        }
        const u32 operation = control & 3;
        const bool payload = (operation == 0 || operation == 2) &&
                             (control & (1U << 3)) == 0;
        split.NoteRelease(memory_manager, address, (control & (1U << 28)) != 0 ? 4 : 16,
                          fs.registers[0x6c2],
                          payload && VideoCommon::GpuSplit::PayloadReleaseSynchronous(
                                         (control & (1U << 28)) != 0));
        return;
    }
    if (plan == nullptr || !plan->placeable) {
        return;
    }
    if (!ApplyFrontPlan(split, *plan)) {
        split.NoteUnplacedWrite();
    }
}

void KeplerCompute::FrontCallMultiMethod(Core::System& system, VideoCommon::GpuSplit& split,
                                         u32 method, const u32* base_start, u32 amount,
                                         u32 methods_pending, const GPUVAddr* segment) {
    auto& fs = Front(split);
    if (method >= 0xe00 && method < fs.registers.size()) {
        if (!fs.executing_macro) {
            if (method & 1) {
                LOG_ERROR(HW_GPU, "Native compute macro starts on argument method");
                return;
            }
            fs.executing_macro = method;
        }
        fs.parameters.insert(fs.parameters.end(), base_start, base_start + amount);
        if (amount >= methods_pending) {
            FrontRunMacro(system, split, fs);
        }
        return;
    }
    if (method >= fs.registers.size() || amount == 0) {
        split.MultiMethod(this, method, base_start, amount, methods_pending, segment);
        return;
    }
    for (u32 i = 0; i < amount; ++i) {
        FrontApply(fs, method, base_start[i]);
    }
    const bool writer = MayWriteMemory(method);
    WritePlan plan{};
    bool planned = false;
    UploadPlan upload{};
    const bool data_upload_method = method == static_cast<u32>(KEPLER_COMPUTE_REG_INDEX(data_upload));
    const bool exec_upload_method = method == static_cast<u32>(KEPLER_COMPUTE_REG_INDEX(exec_upload));
    if (data_upload_method) {
        upload = PlanUploadWrite(split, fs.registers);
        planned = upload.known;
    } else if (writer && amount == 1 &&
        (method == 0x107 || method == 0xae || method == 0xaf || method == 0xb0)) {
        planned = PlanFrontWrites(split, fs.registers, method, base_start[0], plan);
    }
    VideoCommon::SplitWriteTracker::Effect effect;
    if (planned) {
        effect = VideoCommon::SplitWriteTracker::Effect::None;
    } else if (data_upload_method) {
        effect = VideoCommon::SplitWriteTracker::Effect::Unknown;
    } else if (amount == 1) {
        effect = FrontEffect(method, base_start[0]);
    } else if (method == 0xaf || method == 0xb0) {
        bool signals = false;
        for (u32 i = 0; i < amount && !signals; ++i) {
            signals = SignalsQmd(method, base_start[i]);
        }
        effect = signals ? VideoCommon::SplitWriteTracker::Effect::Gpu
                         : VideoCommon::SplitWriteTracker::Effect::None;
    } else if (method == 0xae) {
        effect = VideoCommon::SplitWriteTracker::Effect::None;
    } else {
        effect = FrontEffect(method, 0);
    }
    split.MultiMethod(this, method, base_start, amount, methods_pending, segment, effect);
    if (data_upload_method) {
        ApplyUploadPlan(split, upload);
        FrontUploadData(fs.registers, base_start, amount, split.WritePosition());
    } else if (exec_upload_method) {
        FrontUploadExec(fs.registers, split.WritePosition());
    } else {
        FrontNoteWrites(split, fs, method, &plan);
    }
    if (method == 0x6c3 && amount > 1 &&
        VideoCommon::GpuSplit::AcquireKnownReleaseEnabled()) {
        const GPUVAddr address =
            (GPUVAddr{fs.registers[0x6c0] & 0x1ffffff} << 32) | fs.registers[0x6c1];
        if (const auto device = memory_manager.GpuToCpuAddress(address)) {
            split.NoteAsyncWrite(*device, 16);
        }
    }
}

void KeplerCompute::FrontRunMacro(Core::System& system, VideoCommon::GpuSplit& split,
                                  FrontState& fs) {
#ifdef ARCHITECTURE_x86_64
    const u32 start = NativeMacroStart(fs.starts, fs.compute_uploaded,
                                       (*fs.executing_macro - 0xe00) / 2);
    fs.executing_macro.reset();
    auto& macro = FrontMacroEngine(fs);
    if (native_data_ram) {
        macro.native_interpreter.active_dram = native_data_ram;
    }
    VideoCommon::Nx2Profile::Scope profile_scope{VideoCommon::Nx2Profile::Zone::Macro};
    const auto read = [&fs](u32 address) {
        return address < fs.registers.size() ? fs.registers[address] : 0U;
    };
    constexpr u32 data_upload = KEPLER_COMPUTE_REG_INDEX(data_upload);
    boost::container::small_vector<u32, 64> upload_batch;
    const auto flush_upload_batch = [&] {
        if (upload_batch.empty()) {
            return;
        }
        const u32 count = static_cast<u32>(upload_batch.size());
        const UploadPlan upload = PlanUploadWrite(split, fs.registers);
        split.MultiMethod(this, data_upload, upload_batch.data(), count, count, nullptr,
                          upload.known ? VideoCommon::SplitWriteTracker::Effect::None
                                       : VideoCommon::SplitWriteTracker::Effect::Unknown);
        ApplyUploadPlan(split, upload);
        FrontUploadData(fs.registers, upload_batch.data(), count, split.WritePosition());
        upload_batch.clear();
    };
    const auto emit = [&](u32 address, u32 value) {
        if (address >= 0xe00) {
            flush_upload_batch();
            return false;
        }
        if (address == data_upload) {
            FrontApply(fs, address, value);
            upload_batch.push_back(value);
            return true;
        }
        flush_upload_batch();
        FrontApply(fs, address, value);
        const bool writer = MayWriteMemory(address);
        WritePlan plan{};
        bool planned = false;
        if (writer && (address == 0x107 || address == 0xae || address == 0xaf ||
                       address == 0xb0)) {
            planned = PlanFrontWrites(split, fs.registers, address, value, plan);
        }
        const auto effect = planned ? VideoCommon::SplitWriteTracker::Effect::None
                                    : FrontEffect(address, value);
        split.MacroWrite(this, address, value, effect);
        if (address == KEPLER_COMPUTE_REG_INDEX(exec_upload)) {
            FrontUploadExec(fs.registers, split.WritePosition());
        } else {
            FrontNoteWrites(split, fs, address, &plan);
        }
        if (MmeDma::IsDma(address)) [[unlikely]] {
            RunMacroDma(&split, fs.registers, fs.parameters, address, value);
        }
        return true;
    };
    if (!macro.native_jit) {
        macro.native_jit = std::make_shared<TuringMacroJit>();
    }
    static constexpr bool batch_macros = true;
    macro.native_jit->Prepare(macro.native_code, macro.native_code_generation, batch_macros);
    const TuringMacroJit::Options jit_options{.batch_emits = batch_macros,
                                             .keep_state = batch_macros};
    const auto result = macro.native_jit->Execute(
        start, fs.parameters, {}, std::span<u32>{*macro.native_interpreter.active_dram}, read, emit,
        jit_options);
    flush_upload_batch();
    if (!result.success) {
        macro.native_execution_failed = true;
        LOG_ERROR(HW_GPU, "Native MME (JIT, split front) failed: compute start={:#x}, consumed={}, error={}",
                  start, result.consumed, result.error);
    }
#else
    (void)system;
    (void)split;
    fs.executing_macro.reset();
#endif
    fs.parameters.clear();
}

}
