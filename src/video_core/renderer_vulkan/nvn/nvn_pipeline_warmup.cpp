// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <mutex>
#include <optional>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "common/loading_signal.h"
#include "common/logging.h"
#include "common/scope_exit.h"
#include "video_core/renderer_vulkan/nvn/nvn_debug.h"
#include "video_core/renderer_vulkan/nvn/nvn_memory_policy.h"
#include "video_core/renderer_vulkan/nvn/nvn_pipeline_impl.h"

namespace Vulkan::Nvn {

namespace {
bool LibraryMemoryFull(const Device& device, const Device::DeviceMemoryPressure& memory) {
    const bool limited =
        MemoryPolicy::Limited(device.GetMainHeapSize(), memory.budget, false);
    return MemoryPolicy::Pressure(memory.budget, memory.occupied, memory.replay_allocator_slack,
                                  limited)
               .excess != 0;
}
}

bool AllowSpeculativeLibraryWarmup(const Device& device) {
    return device.GetMainHeapSize() > MemoryPolicy::LIMITED_ENTER ||
           !LibraryMemoryFull(device, device.GetDeviceMemoryPressure());
}

namespace {
struct WarmupChoiceTimes {
    std::atomic<u64> total_ns{};
    std::atomic<u64> longest_ns{};
};
WarmupChoiceTimes warmup_choice_times;

constexpr std::chrono::milliseconds SLOW_WARMUP{100};

class BufferFetchOracle final : public TextureOracle {
public:
    TextureInfo Query(u32 stage, const VC::NvnHandleRecord& record) const override {
        TextureInfo info;
        if (!fetches || std::ranges::any_of(*fetches, [&](const TextureQuery& fetch) {
                return fetch.stage == stage && fetch.record.bank == record.bank &&
                       fetch.record.offset == record.offset;
            })) {
            info.type = Shader::TextureType::Buffer;
        }
        return info;
    }

    template <typename Stages>
    [[nodiscard]] bool LimitToFetches(const Stages& stages) {
        std::vector<TextureQuery> found;
        bool other_types = false;
        for (const auto& stage : stages) {
            if (!stage.record) {
                continue;
            }
            for (const TextureQuery& query : stage.record->queries) {
                if ((query.reads & VC::TextureRead::IsBuffer) != 0) {
                    found.push_back(query);
                } else if ((query.reads & VC::TextureRead::Type) != 0) {
                    other_types = true;
                }
            }
        }
        if (!other_types) {
            return false;
        }
        fetches = std::move(found);
        return true;
    }

private:
    std::optional<std::vector<TextureQuery>> fetches;
};

template <typename Input, typename Output, typename Translate>
bool TranslateWithGuessedTextures(Input input, Output& translated, Translate&& translate) {
    BufferFetchOracle oracle;
    input.oracle = &oracle;
    if (!translate(input, translated)) {
        return false;
    }
    if (!oracle.LimitToFetches(translated.stages)) {
        return true;
    }
    translated = {};
    return translate(input, translated);
}

s64 Milliseconds(std::chrono::steady_clock::duration time) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(time).count();
}

void ReportFirstUses(std::mutex& mutex, Detail::ProgramWarmup& warmup,
                     Detail::ProgramWarmup::Inbox& inbox,
                     const Detail::ProgramWarmup::Activity& activity,
                     const GraphicsPipelineLibraryCache& libraries) {
    std::unique_lock lock{mutex, std::try_to_lock};
    if (!lock) {
        return;
    }
    inbox.Deliver(warmup);
    if (!warmup.TakeChanged()) {
        return;
    }
    const auto uses = warmup.Uses();
    const auto backlog = warmup.Backlog();
    const auto late_uses = warmup.TakeLateUses();
    const auto slow_uses = warmup.TakeSlowUses();
    lock.unlock();
    LOG_INFO(Render_Vulkan,
             "[nvn] first use of programs after creation: {} within 0.1 s, {} within 1 s, {} "
             "within 5 s, {} within 20 s, {} later, {} not announced; prepared with the same "
             "recipe {}, with an alternate {}, with another recipe {}, not prepared {} ({} of them "
             "within 1 s, {} later); prepared {} recipes and {} alternates, {} vertex type guesses corrected from the program; {} deleted before they were "
             "prepared; still to prepare: {} matched or new, {} guesses, {} alternates, {} very large",
             uses.ages[0], uses.ages[1], uses.ages[2], uses.ages[3], uses.ages[4],
             uses.unannounced, uses.same_recipe, uses.alternate_recipe, uses.other_recipe,
             uses.unprepared, uses.unprepared_ages[0] + uses.unprepared_ages[1],
             uses.unprepared_ages[2] + uses.unprepared_ages[3] + uses.unprepared_ages[4],
             uses.recipes_prepared, uses.alternates_prepared, uses.corrected, uses.released, backlog.pending,
             backlog.guesses, backlog.alternates, backlog.large);
    for (const auto& late : late_uses) {
        LOG_INFO(Render_Vulkan,
                 "[nvn] program drawn before it was prepared: {:016x} {:016x}, {} ms after its "
                 "creation, {} library programs started in between",
                 late.geometry, late.fragment, late.age_ms, late.library_started);
    }
    for (const auto& slow_use : slow_uses) {
        LOG_INFO(Render_Vulkan,
                 "[nvn] slow program {:016x} {:016x} first drawn {} ms after it was finished",
                 slow_use.geometry, slow_use.fragment, Milliseconds(slow_use.after));
    }
    constexpr u64 MS = 1'000'000;
    const auto parts = libraries.WaitsForWarmParts();
    const auto slow = libraries.SlowDrawParts();
    LOG_INFO(Render_Vulkan,
             "[nvn] program warmup: draws waited {} times, {} ms in total (longest {} ms) for a "
             "part in the warmup and {} times, {} ms (longest {} ms) for a translation in another "
             "thread; draws compiled {} parts of 2 ms or more themselves, {} ms (longest {} ms); the "
             "warmup workers stood back {} ms for live compiles and spent {} ms on translation and {} "
             "ms on pipeline parts",
             parts.count, parts.total_ns / MS, parts.longest_ns / MS, activity.hold_waits.load(),
             activity.hold_wait_ns.load() / MS, activity.hold_wait_longest_ns.load() / MS,
             slow.count, slow.total_ns / MS, slow.longest_ns / MS,
             activity.yielded_ns.load() / MS, activity.translate_ns.load() / MS,
             activity.build_ns.load() / MS);
    const auto notes = inbox.Times();
    LOG_INFO(Render_Vulkan,
             "[nvn] program warmup notes: {} left by draws and program creation, {} us in total "
             "(longest {} us); workers chose their next program in {} us in total (longest {} us)",
             notes.count, notes.total_ns / 1000, notes.longest_ns / 1000,
             warmup_choice_times.total_ns.load() / 1000,
             warmup_choice_times.longest_ns.load() / 1000);
}
}

void PipelineCache::Impl::OnPresent() {
    constexpr u64 REPORT_INTERVAL = 600;
    const u64 present = present_counter.fetch_add(1, std::memory_order_relaxed);
    if (warm_workers && present % REPORT_INTERVAL == REPORT_INTERVAL - 1) {
        ReportFirstUses(warmup_mutex, program_warmup, warmup_inbox, warmup_activity,
                        *library_cache);
        warmup_ready = true;
        LOG_INFO(Render_Vulkan,
                 "[nvn] compute compiles that joined one in flight: {}, waited {} us",
                 stat_compute_joined.load(), stat_compute_joined_ns.load() / 1000);
        const std::array<u64, 5> library{
            stat_library_compiled.load(), stat_library_used.load(),
            stat_library_used_other.load(), stat_library_asked.load(),
            stat_library_left_out.load(),
        };
        if (std::exchange(reported_library, library) != library) {
            ReportLibraryPrograms();
        }
        const std::array<u64, 5> sets{
            stat_gpl_reused.load(),          stat_sets_other_state.load(),
            stat_set_misses_new.load(),      stat_set_misses_state.load(),
            stat_set_misses_textures.load(),
        };
        if (std::exchange(reported_sets, sets) != sets) {
            LOG_INFO(Render_Vulkan,
                     "[nvn] shader sets for draws: {} found translated ({} of them for a state that "
                     "differs only where the shaders do not look); translated by the draw: {} new "
                     "programs, {} for another state, {} for other textures",
                     sets[0], sets[1], sets[2], sets[3], sets[4]);
        }
    }
    QueueProgramWarmup();
}

void PipelineCache::Impl::ObserveProgram(const GraphicsRequest& request) {
    if (GplEnabled() && options.prefetch_graphics) {
        warmup_inbox.Observe(request);
        QueueProgramWarmup();
    }
}

bool PipelineCache::Impl::DrawPipelinesMissing() const {
    return async_outstanding.load() > movie_outstanding.load();
}

bool PipelineCache::Impl::WarmupMustYield() const {
    return stopping.load() || DrawPipelinesMissing() ||
           live_recipe_compiles.load() >= warm_worker_limit;
}

bool PipelineCache::Impl::WarmupBudgetExhausted() const {
    return warm_attempts.load(std::memory_order_relaxed) >= MAX_WARMED_PROGRAM_SETS;
}

size_t PipelineCache::Impl::WarmWorkerLimit() const {
    if (!Common::Loading::Active()) {
        if (Common::Loading::LightFrames()) {
            return light_warm_worker_limit;
        }
        const bool large = library_running != 0 || LargeLibraryProgramWaits();
        return warm_worker_limit -
               LiveLibraryWorkerShare(warm_worker_limit, large);
    }
    const bool shared = library_running != 0 || LibraryWorkReady();
    return loading_warm_worker_limit - (shared ? library_share : 0);
}

bool PipelineCache::Impl::MayWarmPrograms() const {
    return warm_workers && options.prefetch_graphics &&
           (loader_done.load() || loaded_recipes_done.load()) && !stopping.load() &&
           AllowSpeculativeLibraryWarmup(device) && !ShaderLog::Enabled() &&
           Debug::Get().dump_spirv.empty();
}

bool PipelineCache::Impl::WarmComputePromptly(const StageProgram& program,
                                              const std::shared_ptr<const void>& owner) {
    if (!prompt_workers || !owner || !program.hash || !program.code || !program.control ||
        !MayWarmPrograms()) {
        return false;
    }
    {
        std::scoped_lock lock{gpl_mutex};
        if (prompt_seen.contains(program.hash)) {
            return true;
        }
        if (warmups_paused || prompt_running >= prompt_threads) {
            return false;
        }
        prompt_seen.insert(program.hash);
        ++prompt_running;
        ++gpl_outstanding;
    }
    const auto done = [this] {
        {
            std::scoped_lock lock{gpl_mutex};
            --prompt_running;
            --gpl_outstanding;
        }
        gpl_cv.notify_all();
    };
    try {
        prompt_workers->QueueWork(
            [this, done,
             work = ProgramWarmup::ComputeWork{program, owner, ProgramWarmup::Clock::now()}] {
                SCOPE_EXIT { done(); };
                if (stopping.load()) {
                    return;
                }
                try {
                    WarmCompute(work);
                } catch (const std::exception& e) {
                    LOG_DEBUG(Render_Vulkan, "[nvn] skipped compute warmup: {}", e.what());
                }
            });
    } catch (...) {
        done();
        throw;
    }
    return true;
}

void PipelineCache::Impl::QueueProgramWarmup() {
    if (!MayWarmPrograms() || WarmupBudgetExhausted()) {
        return;
    }
    {
        std::scoped_lock lock{gpl_mutex};
        if (warmups_paused || warming_programs >= WarmWorkerLimit() ||
            !(warmup_inbox.Waiting() || warmup_ready.load())) {
            return;
        }
        ++warming_programs;
        ++gpl_outstanding;
    }
    const auto done = [this] {
        {
            std::scoped_lock lock{gpl_mutex};
            --warming_programs;
            --gpl_outstanding;
        }
        gpl_cv.notify_all();
    };
    try {
        warm_workers->QueueWork([this, done] {
            SCOPE_EXIT { done(); };
            if (ShaderLog::Enabled() || !Debug::Get().dump_spirv.empty()) {
                return;
            }
            warming_thread = true;
            SCOPE_EXIT { warming_thread = false; };
            auto& activity = warmup_activity;
            while (!stopping.load()) {
                if (WarmupBudgetExhausted()) {
                    return;
                }
                {
                    std::scoped_lock lock{gpl_mutex};
                    if (warming_programs > WarmWorkerLimit()) {
                        return;
                    }
                }
                if (WarmupMustYield()) {
                    const auto start = std::chrono::steady_clock::now();
                    std::this_thread::sleep_for(std::chrono::milliseconds{1});
                    activity.yielded_ns += NanosecondsSince(start);
                    continue;
                }
                try {
                    std::optional<ProgramWarmup::ComputeWork> compute_work;
                    std::optional<ProgramWarmup::Work> work;
                    bool more = false;
                    {
                        std::scoped_lock lock{warmup_mutex};
                        const auto start = std::chrono::steady_clock::now();
                        warmup_inbox.Deliver(program_warmup);
                        compute_work = program_warmup.NextCompute();
                        if (!compute_work) {
                            work = program_warmup.Next();
                        }
                        const bool ready = program_warmup.Ready();
                        warmup_ready = ready;
                        const auto backlog = program_warmup.Backlog();
                        warmup_backlog = backlog.pending + backlog.guesses;
                        more = !compute_work && !work && (ready || warmup_inbox.Waiting());
                        const u64 ns = NanosecondsSince(start);
                        warmup_choice_times.total_ns += ns;
                        if (ns > warmup_choice_times.longest_ns.load()) {
                            warmup_choice_times.longest_ns = ns;
                        }
                    }
                    if (more) {
                        continue;
                    }
                    if (compute_work) {
                        WarmCompute(*compute_work);
                        continue;
                    }
                    if (!work) {
                        return;
                    }
                    SCOPE_EXIT {
                        if (work->large) {
                            std::scoped_lock lock{warmup_mutex};
                            program_warmup.FinishLarge();
                            warmup_ready = true;
                        }
                    };
                    const auto began = std::chrono::steady_clock::now();
                    const bool warmed = WarmProgram(*work);
                    const auto finished = std::chrono::steady_clock::now();
                    if (warmed && finished - began >= SLOW_WARMUP) {
                        std::optional<std::chrono::steady_clock::time_point> first_used;
                        {
                            std::scoped_lock lock{warmup_mutex};
                            first_used = program_warmup.FinishSlow(work->stages, finished);
                        }
                        const bool mesh = work->stages[STAGE_MESH].hash != 0;
                        LOG_INFO(Render_Vulkan,
                                 "[nvn] slow program {:016x} {:016x} prepared: started {} ms after "
                                 "its creation, took {} ms, {}",
                                 work->stages[mesh ? STAGE_MESH : STAGE_VERTEX].hash,
                                 work->stages[STAGE_FRAGMENT].hash,
                                 work->created ? Milliseconds(began - *work->created) : -1,
                                 Milliseconds(finished - began),
                                 first_used ? fmt::format("first drawn {} ms before it was finished",
                                                          Milliseconds(finished - *first_used))
                                            : std::string{"not drawn yet"});
                    }
                } catch (const std::exception& e) {
                    LOG_DEBUG(Render_Vulkan, "[nvn] skipped program warmup: {}", e.what());
                }
            }
        });
    } catch (...) {
        done();
        throw;
    }
}

void PipelineCache::Impl::WarmCompute(const ProgramWarmup::ComputeWork& work) {
    const auto began = std::chrono::steady_clock::now();
    if (CompileComputeAhead(work.program)) {
        ++stat_compute_warmed;
        NoteSlowCompute(work.program.hash, began, work.created);
    }
}

void PipelineCache::Impl::NoteSlowCompute(
    u64 hash, std::chrono::steady_clock::time_point began,
    std::optional<std::chrono::steady_clock::time_point> created) {
    const auto finished = std::chrono::steady_clock::now();
    if (finished - began < SLOW_WARMUP) {
        return;
    }
    LOG_INFO(Render_Vulkan, "[nvn] slow compute program {:016x} compiled early: {}, took {} ms",
             hash,
             created ? fmt::format("started {} ms after its creation", Milliseconds(began - *created))
                     : std::string{"from the game's shader library"},
             Milliseconds(finished - began));
    std::scoped_lock lock{library_early_mutex};
    slow_compute.insert_or_assign(hash, finished);
}

std::optional<Disk::ContentId> PipelineCache::Impl::CompileComputeAhead(
    const StageProgram& program) {
    const ComputeKey key{.hash = program.hash, .try_switch_hash = TrySwitchesHash()};
    {
        std::scoped_lock lock{pipeline_mutex};
        if (compute.contains(key) || pending_compute.contains(key)) {
            return std::nullopt;
        }
    }
    const VC::NvnEnvironmentOptions environment{};
    TranslateInput input;
    input.purpose = TranslateInput::Purpose::ProgramHint;
    input.environment = &environment;
    input.programs[STAGE_COMPUTE] = &program;
    TranslateOutput translated;
    if (!TranslateWithGuessedTextures(
            input, translated,
            [this](const TranslateInput& in, TranslateOutput& out) { return Translate(in, out); }) ||
        stopping.load()) {
        return std::nullopt;
    }
    const StageArtifact& stage = translated.stages[STAGE_COMPUTE];
    if (!AssembleCompute(stage, translated.compute_layout, false)) {
        return std::nullopt;
    }
    ++new_since_vk_write;
    return stage.record->id;
}

void PipelineCache::Impl::StartLibraryPrograms() {
    if (!options.library_programs || !options.prefetch_graphics) {
        return;
    }
    library_share = LibraryWorkerShare(loading_warm_worker_limit);
    LOG_INFO(Render_Vulkan,
             "[nvn] compute programs of the game's shader libraries are compiled early; {} of {} "
             "workers are kept for them while loading",
             library_share, loading_warm_worker_limit);
    library_workers.reset(new Common::ThreadWorker(loading_warm_worker_limit, "NvnLibraryWarm", {},
                                                   Common::ThreadPlacement::Background));
    library_workers->QueueWork([this] { ReadLibraryPrograms(); });
}

void PipelineCache::Impl::ReadLibraryPrograms() {
    auto programs = options.library_programs(library_stop.get_token());
    std::scoped_lock lock{gpl_mutex};
    if (stopping.load()) {
        return;
    }
    for (auto& program : programs.compute) {
        library_queue.push_back(std::move(program));
    }
    if (library_queue.empty()) {
        return;
    }
    for (size_t index = 0; index < loading_warm_worker_limit; ++index) {
        library_workers->QueueWork([this, index] { CompileLibraryPrograms(index); });
    }
}

bool PipelineCache::Impl::LibraryWorkWaits() const {
    return !library_paused.load() && !library_queue.empty();
}

bool PipelineCache::Impl::LargeLibraryProgramWaits() const {
    return !library_paused.load() && !library_queue.empty() &&
           VideoCommon::ShaderWarm::IsLargeLibraryProgram(library_queue.front().code.size());
}

bool PipelineCache::Impl::LibraryWorkReady() const {
    return LibraryWorkWaits() &&
           (LargeLibraryProgramWaits() || !warmup_ready.load() || warmup_backlog.load() == 0);
}

bool PipelineCache::Impl::MayCompileLibraryProgram(size_t index) const {
    if (warmups_paused || DrawPipelinesMissing() || !LibraryWorkReady() || !MayWarmPrograms()) {
        return false;
    }
    const size_t running = library_running + warming_programs + prompt_running;
    if (Common::Loading::Active()) {
        return !WarmupMustYield() &&
               (library_running < library_share || running < loading_warm_worker_limit);
    }
    if (index != 0) {
        return false;
    }
    const size_t share = LiveLibraryWorkerShare(warm_worker_limit,
                                                LargeLibraryProgramWaits());
    if (library_running < share && running < warm_worker_limit && !WarmupMustYield()) {
        return true;
    }
    return live_recipe_compiles.load() == 0 && running == 0;
}

void PipelineCache::Impl::CheckLibraryMemory() {
    const auto memory = device.GetDeviceMemoryPressure();
    const bool full = LibraryMemoryFull(device, memory);
    if (library_paused.exchange(full) == full) {
        return;
    }
    if (full) {
        ++stat_library_pauses;
    }
    LOG_INFO(Render_Vulkan, "[nvn] library programs: {}, {} of {} MiB of video memory in use",
             full ? "paused" : "resumed", memory.occupied >> 20, memory.budget >> 20);
}

void PipelineCache::Impl::CompileLibraryPrograms(size_t index) {
    const auto retry = std::chrono::milliseconds{index == 0 ? 50 : 100};
    while (!stopping.load()) {
        if (index == 0 || Common::Loading::Active()) {
            CheckLibraryMemory();
        }
        VideoCommon::ShaderWarm::LibraryProgram program;
        bool first = false;
        {
            std::unique_lock lock{gpl_mutex};
            if (library_queue.empty()) {
                return;
            }
            if (!MayCompileLibraryProgram(index)) {
                library_cv.wait_for(lock, retry);
                continue;
            }
            program = std::move(library_queue.front());
            library_queue.pop_front();
            first = !std::exchange(library_measured, true);
            ++library_running;
            ++gpl_outstanding;
        }
        SCOPE_EXIT {
            bool finished = false;
            {
                std::scoped_lock lock{gpl_mutex};
                --library_running;
                finished = library_running == 0 && library_queue.empty();
            }
            if (finished && !stopping.load()) {
                LogDriverCacheSize("finished");
                ReportLibraryPrograms();
            }
            {
                std::scoped_lock lock{gpl_mutex};
                --gpl_outstanding;
            }
            gpl_cv.notify_all();
        };
        if (first) {
            LogDriverCacheSize("started");
        }
        try {
            CompileLibraryProgram(program);
        } catch (const std::exception& e) {
            ++stat_library_left_out;
            LOG_DEBUG(Render_Vulkan, "[nvn] skipped library program: {}", e.what());
        }
    }
}

void PipelineCache::Impl::CompileLibraryProgram(
    const VideoCommon::ShaderWarm::LibraryProgram& program) {
    const u64 hash = HashProgramStage(program.control, program.code);
    {
        std::scoped_lock lock{lowered_mutex};
        if (lowered.contains(hash)) {
            ++stat_library_asked;
            return;
        }
    }
    const auto start = std::chrono::steady_clock::now();
    const auto shader = CompileComputeAhead({hash, &program.control, &program.code});
    stat_library_ns += NanosecondsSince(start);
    {
        std::scoped_lock lock{lowered_mutex};
        lowered.erase(hash);
    }
    {
        std::scoped_lock lock{warmup_mutex};
        program_warmup.CountLibraryCompute();
    }
    if (!shader) {
        ++stat_library_left_out;
        return;
    }
    ++stat_library_compiled;
    NoteSlowCompute(hash, start, {});
    std::scoped_lock lock{library_early_mutex};
    library_early.insert_or_assign(hash, *shader);
}

void PipelineCache::Impl::NoteLibraryUse(u64 hash, const Disk::ContentId& shader) {
    std::scoped_lock lock{library_early_mutex};
    if (const auto slow = slow_compute.find(hash); slow != slow_compute.end()) {
        LOG_INFO(Render_Vulkan,
                 "[nvn] slow compute program {:016x} first needed {} ms after it was finished", hash,
                 Milliseconds(std::chrono::steady_clock::now() - slow->second));
        slow_compute.erase(slow);
    }
    const auto it = library_early.find(hash);
    if (it == library_early.end()) {
        return;
    }
    ++(it->second == shader ? stat_library_used : stat_library_used_other);
    library_early.erase(it);
}

void PipelineCache::Impl::ReportLibraryPrograms() const {
    LOG_INFO(Render_Vulkan,
             "[nvn] library compute programs: {} compiled early in {} ms of worker time; used "
             "later: {} with the same shader, {} with a different one; {} left to the game, which "
             "had asked for them already, {} not compiled; the library work paused {} times for "
             "video memory",
             stat_library_compiled.load(), stat_library_ns.load() / 1'000'000,
             stat_library_used.load(), stat_library_used_other.load(), stat_library_asked.load(),
             stat_library_left_out.load(), stat_library_pauses.load());
}

void PipelineCache::Impl::LogDriverCacheSize(std::string_view moment) {
    size_t size = 0;
    if (vk_cache.Read(&size, nullptr) == VK_SUCCESS) {
        LOG_INFO(Render_Vulkan, "[nvn] library programs: list {}, driver pipeline cache {} KiB",
                 moment, size / 1024);
    }
}

bool PipelineCache::Impl::WarmProgram(const ProgramWarmup::Work& work, bool may_correct) {
    if (warm_attempts.fetch_add(1, std::memory_order_relaxed) >= MAX_WARMED_PROGRAM_SETS) {
        return false;
    }
    const auto& [state, targets] = work.recipe;
    auto translation =
        MakeTranslationState(state, targets, vertex_input_mode, must_emulate_scaled_formats);
    if (vertex_input_mode == VertexInputMode::Dynamic && work.stages[STAGE_VERTEX].hash) {
        const auto vertex = GetLowered(work.stages[STAGE_VERTEX], STAGE_VERTEX).program;
        if (vertex && vertex->error.empty()) {
            for (u32 location = 0; location < MAX_VERTEX_ATTRIBUTES; ++location) {
                if ((vertex->attributes_read_mask & (1U << location)) == 0) {
                    translation.vertex_types[location] =
                        static_cast<u8>(Shader::AttributeType::Disabled);
                }
            }
        }
    }
    TranslateInput input;
    input.purpose = TranslateInput::Purpose::ProgramHint;
    input.translation = &translation;
    for (u32 stage = 0; stage < GRAPHICS_STAGE_COUNT; ++stage) {
        if (work.stages[stage].hash) {
            input.programs[stage] = &work.stages[stage];
        }
    }

    TranslationKey key;
    for (u32 stage = 0; stage < GRAPHICS_STAGE_COUNT; ++stage) {
        key.hashes[stage] = work.stages[stage].hash;
    }
    key.state = translation;
    key.try_switch_hash = TrySwitchesHash();
    key.Finalize();
    std::shared_ptr<ShaderSet> set;
    ProgramWarmup::Recipe corrected = work.recipe;
    InputUse use;
    bool wrong_guess = false;
    {
        const TranslationHold hold{*this, key};
        set = [&]() -> std::shared_ptr<ShaderSet> {
            std::scoped_lock lock{translation_mutex};
            const auto it = translations.find(key);
            if (it == translations.end()) {
                return nullptr;
            }
            const auto found = std::ranges::find_if(it->second, [&](const auto& candidate) {
                BufferFetchOracle guess;
                (void)guess.LimitToFetches(candidate->translated.stages);
                return candidate->StateMatches(key.state) && candidate->QueriesMatch(guess);
            });
            return found == it->second.end() ? nullptr : *found;
        }();
        if (!set) {
            TranslateOutput translated;
            const auto start = std::chrono::steady_clock::now();
            const bool translates = TranslateWithGuessedTextures(
                input, translated, [this](const TranslateInput& in, TranslateOutput& out) {
                    return Translate(in, out);
                });
            warmup_activity.translate_ns += NanosecondsSince(start);
            if (!translates || stopping.load()) {
                return false;
            }
            use = translated.stages[STAGE_VERTEX].input_use;
            wrong_guess = may_correct && use.Correct(corrected.state.vertex_types);
            if (!wrong_guess) {
                set = AddShaderSet(key, std::move(translated));
                if (feed_missing_inputs && (use.integers & ~use.floats) != 0) {
                    warmup_inbox.Correct(work, work.recipe, use);
                }
            }
        }
    }
    if (wrong_guess) {
        warmup_inbox.Correct(work, corrected, use);
        return WarmProgram({work.stages, work.owner, corrected}, false);
    }
    std::array<const StageArtifact*, GRAPHICS_STAGE_COUNT> stages{};
    for (u32 stage = 0; stage < GRAPHICS_STAGE_COUNT; ++stage) {
        if (set->translated.stages[stage].record) {
            stages[stage] = &set->translated.stages[stage];
        }
    }
    const auto start = std::chrono::steady_clock::now();
    AssembleGraphics(state, targets, stages, set, Assembly::WarmParts);
    warmup_activity.build_ns += NanosecondsSince(start);
    return true;
}

void PipelineCache::Impl::PrepareProgram(const std::array<StageProgram, STAGE_COUNT>& stages,
                                         std::shared_ptr<const void> owner) {
    if (!prepare_workers || !owner || stopping.load(std::memory_order_relaxed)) {
        return;
    }
    if (GplEnabled() && options.prefetch_graphics) {
        warmup_inbox.Enqueue(stages, owner);
        QueueProgramWarmup();
    }
    constexpr size_t MAX_STAGES = 128;
    constexpr size_t MAX_BYTES = 8U << 20;
    size_t bytes = 0;
    for (const auto& stage : stages) {
        if (stage.code && stage.control) {
            bytes += stage.code->size() + stage.control->size();
        }
    }
    u32 mask = 0;
    {
        std::scoped_lock lock{lowered_mutex};
        if (preparation_stages >= MAX_STAGES || bytes > MAX_BYTES - preparation_bytes) {
            return;
        }
        for (u32 i = 0; i < stages.size(); ++i) {
            const auto& stage = stages[i];
            if (stage.hash && stage.code && stage.control && !lowered.contains(stage.hash)) {
                lowered.emplace(stage.hash, std::make_shared<Lowering>());
                mask |= 1U << i;
                if (preparation_stages + std::popcount(mask) == MAX_STAGES) {
                    break;
                }
            }
        }
        if (!mask) {
            return;
        }
        preparation_stages += std::popcount(mask);
        preparation_bytes += bytes;
    }
    {
        std::scoped_lock lock{gpl_mutex};
        ++gpl_outstanding;
    }
    const auto done = [this, mask, bytes] {
        {
            std::scoped_lock lock{lowered_mutex};
            preparation_stages -= std::popcount(mask);
            preparation_bytes -= bytes;
        }
        {
            std::scoped_lock lock{gpl_mutex};
            --gpl_outstanding;
        }
        gpl_cv.notify_all();
    };
    try {
        prepare_workers->QueueWork([this, stages, mask, done, owner = std::move(owner)] {
            SCOPE_EXIT { done(); };
            try {
                for (u32 i = 0; i < stages.size() && !stopping.load(); ++i) {
                    if (mask & (1U << i)) {
                        (void)GetLowered(stages[i], i, true);
                    }
                }
            } catch (const std::exception& e) {
                LOG_WARNING(Render_Vulkan, "[nvn] background shader preparation failed: {}", e.what());
            }
        });
    } catch (...) {
        done();
        throw;
    }
}

}
