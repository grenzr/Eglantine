// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

#include <algorithm>
#include <numeric>
#include <vector>

#include "common/logging.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/file_sys/common_funcs.h"
#include "core/file_sys/content_archive.h"
#include "core/file_sys/control_metadata.h"
#include "core/file_sys/nca_metadata.h"
#include "core/file_sys/patch_manager.h"
#include "core/file_sys/registered_cache.h"
#include "core/file_sys/romfs_factory.h"
#include "core/hle/kernel/k_event.h"
#include "core/hle/service/am.h"
#include "core/hle/service/aoc.h"
#include "core/hle/service/cmif_serialization.h"
#include "core/hle/service/ipc_helpers.h"
#include "core/hle/service/server_manager.h"
#include "core/hle/service/xspe/aocsrv.h"
#include "core/hle/service/xspe/ec.h"
#include "core/loader/loader.h"

namespace Service::AOC {

static bool CheckAOCTitleIDMatchesBase(u64 title_id, u64 base) {
    return FileSys::GetBaseTitleID(title_id) == base;
}

static u64 GetCallerAOCBaseTitleID(Core::System& system, const ClientProcessId& process_id) {
    const u64 program_id = system.ResolveCallerProgramId(*process_id);
    if (FileSys::GetBaseTitleID(program_id) ==
        FileSys::GetBaseTitleID(system.GetApplicationProcessProgramID())) {
        FileSys::NACP control;
        if (system.GetAppLoader().ReadControlData(control) == Loader::ResultStatus::Success &&
            control.GetDLCBaseTitleId() != 0) {
            return control.GetDLCBaseTitleId();
        }
    }
    const FileSys::PatchManager pm{program_id, system.GetFileSystemController(),
                                   system.GetContentProvider()};
    const auto metadata = pm.GetControlMetadata();
    return metadata.first && metadata.first->GetDLCBaseTitleId() != 0
               ? metadata.first->GetDLCBaseTitleId()
               : FileSys::GetAOCBaseTitleID(program_id);
}

static u64 GetCallerBaseTitleID(Core::System& system, const ClientProcessId& process_id) {
    return FileSys::GetBaseTitleID(GetCallerAOCBaseTitleID(system, process_id));
}

static std::vector<u64> AccumulateAOCTitleIDs(Core::System& system) {
    std::vector<u64> add_on_content;
    const auto& rcu = system.GetContentProvider();
    const auto list =
        rcu.ListEntriesFilter(FileSys::TitleType::AOC, FileSys::ContentRecordType::Data);
    std::transform(list.begin(), list.end(), std::back_inserter(add_on_content),
                   [](const FileSys::ContentProviderEntry& rce) { return rce.title_id; });
    add_on_content.erase(
        std::remove_if(
            add_on_content.begin(), add_on_content.end(),
            [&rcu](u64 tid) {
                return rcu.GetEntry(tid, FileSys::ContentRecordType::Data)->GetStatus() !=
                       Loader::ResultStatus::Success;
            }),
        add_on_content.end());
    for (const u64 tid : FileSys::GetLooseAOCTitleIDs()) {
        if (std::find(add_on_content.begin(), add_on_content.end(), tid) == add_on_content.end()) {
            add_on_content.push_back(tid);
        }
    }
    return add_on_content;
}

IAddOnContentManager::IAddOnContentManager(Core::System& system_)
    : ServiceFramework{system_, "aoc:u"}, add_on_content{AccumulateAOCTitleIDs(system)},
      service_context{system_, "aoc:u"} {
    // clang-format off
    static const HandlerBinding functions[] = {
        {2, D<&IAddOnContentManager::CountAddOnContent>},
        {3, D<&IAddOnContentManager::ListAddOnContent>},
        {5, D<&IAddOnContentManager::GetAddOnContentBaseId>},
        {7, D<&IAddOnContentManager::PrepareAddOnContent>},
        {8, D<&IAddOnContentManager::GetAddOnContentListChangedEvent>},
        {9, &IAddOnContentManager::StubReplyZeroed},
        {10, D<&IAddOnContentManager::GetAddOnContentListChangedEventWithProcessId>},
        {11, D<&IAddOnContentManager::NotifyMountAddOnContent>},
        {12, D<&IAddOnContentManager::NotifyUnmountAddOnContent>},
        {13, &IAddOnContentManager::StubReplyZeroed},
        {50, D<&IAddOnContentManager::CheckAddOnContentMountStatus>},
        {100, D<&IAddOnContentManager::CreateEcPurchasedEventManager>},
        {101, D<&IAddOnContentManager::CreatePermanentEcPurchasedEventManager>},
        {110, &IAddOnContentManager::StubReplyInterface},
        {200, &IAddOnContentManager::StubReplyZeroed},
        {300, &IAddOnContentManager::StubReplyZeroed},
        {301, &IAddOnContentManager::StubReplyZeroed},
        {302, &IAddOnContentManager::StubReplyZeroed},
    };
    // clang-format on

    RegisterHandlers(Xspe::nn::aocsrv::detail::IAddOnContentManager, functions);

    aoc_change_event = service_context.CreateEvent("GetAddOnContentListChanged:Event");
}

IAddOnContentManager::~IAddOnContentManager() {
    service_context.CloseEvent(aoc_change_event);
}

Result IAddOnContentManager::CountAddOnContent(Out<u32> out_count, ClientProcessId process_id) {
    LOG_DEBUG(Service_AOC, "called. process_id={}", process_id.pid);

    const auto current = GetCallerBaseTitleID(system, process_id);

    const auto& disabled = Settings::values.disabled_addons[
        FileSys::GetBaseTitleID(system.ResolveCallerProgramId(*process_id))];
    if (std::find(disabled.begin(), disabled.end(), "DLC") != disabled.end()) {
        *out_count = 0;
        R_SUCCEED();
    }

    add_on_content = AccumulateAOCTitleIDs(system);
    *out_count = static_cast<u32>(
        std::count_if(add_on_content.begin(), add_on_content.end(),
                      [current](u64 tid) { return CheckAOCTitleIDMatchesBase(tid, current); }));

    R_SUCCEED();
}

Result IAddOnContentManager::ListAddOnContent(Out<u32> out_count,
                                              OutBuffer<BufferAttr_HipcMapAlias> out_addons,
                                              u32 offset, u32 count, ClientProcessId process_id) {
    LOG_DEBUG(Service_AOC, "called with offset={}, count={}, process_id={}", offset, count,
              process_id.pid);

    const auto current = GetCallerBaseTitleID(system, process_id);

    std::vector<u32> out;
    const auto& disabled = Settings::values.disabled_addons[
        FileSys::GetBaseTitleID(system.ResolveCallerProgramId(*process_id))];
    if (std::find(disabled.begin(), disabled.end(), "DLC") == disabled.end()) {
        add_on_content = AccumulateAOCTitleIDs(system);
        for (u64 content_id : add_on_content) {
            if (FileSys::GetBaseTitleID(content_id) != current) {
                continue;
            }

            out.push_back(static_cast<u32>(FileSys::GetAOCID(content_id)));
        }
    }

    R_UNLESS(out.size() >= offset, AM::ResultApplicationRecordNotFound);

    *out_count = static_cast<u32>(std::min<size_t>(out.size() - offset, count));
    std::rotate(out.begin(), out.begin() + offset, out.end());

    std::memcpy(out_addons.data(), out.data(), *out_count * sizeof(u32));

    R_SUCCEED();
}

Result IAddOnContentManager::GetAddOnContentBaseId(Out<u64> out_title_id,
                                                   ClientProcessId process_id) {
    LOG_DEBUG(Service_AOC, "called. process_id={}", process_id.pid);

    *out_title_id = GetCallerAOCBaseTitleID(system, process_id);

    R_SUCCEED();
}

Result IAddOnContentManager::PrepareAddOnContent(s32 addon_index, ClientProcessId process_id) {
    LOG_WARNING(Service_AOC, "(STUBBED) called with addon_index={}, process_id={}", addon_index,
                process_id.pid);

    R_SUCCEED();
}

Result IAddOnContentManager::GetAddOnContentListChangedEvent(
    OutCopyHandle<Kernel::KReadableEvent> out_event) {
    LOG_WARNING(Service_AOC, "(STUBBED) called");

    *out_event = &aoc_change_event->GetReadableEvent();

    R_SUCCEED();
}

Result IAddOnContentManager::GetAddOnContentListChangedEventWithProcessId(
    OutCopyHandle<Kernel::KReadableEvent> out_event, ClientProcessId process_id) {
    LOG_WARNING(Service_AOC, "(STUBBED) called");

    *out_event = &aoc_change_event->GetReadableEvent();

    R_SUCCEED();
}

Result IAddOnContentManager::NotifyMountAddOnContent() {
    LOG_WARNING(Service_AOC, "(STUBBED) called");

    R_SUCCEED();
}

Result IAddOnContentManager::NotifyUnmountAddOnContent() {
    LOG_WARNING(Service_AOC, "(STUBBED) called");

    R_SUCCEED();
}

Result IAddOnContentManager::CheckAddOnContentMountStatus() {
    LOG_WARNING(Service_AOC, "(STUBBED) called");

    R_SUCCEED();
}

Result IAddOnContentManager::CreateEcPurchasedEventManager(
    OutInterface<IPurchaseEventManager> out_interface) {
    LOG_WARNING(Service_AOC, "(STUBBED) called");

    *out_interface = std::make_shared<IPurchaseEventManager>(system);

    R_SUCCEED();
}

Result IAddOnContentManager::CreatePermanentEcPurchasedEventManager(
    OutInterface<IPurchaseEventManager> out_interface) {
    LOG_WARNING(Service_AOC, "(STUBBED) called");

    *out_interface = std::make_shared<IPurchaseEventManager>(system);

    R_SUCCEED();
}

void LoopProcess(Core::System& system) {
    auto server_manager = std::make_unique<ServerManager>(system);
    server_manager->RegisterNamedService("aoc:u", std::make_shared<IAddOnContentManager>(system));
    ServerManager::RunServer(std::move(server_manager));
}

}

namespace Service::AOC {

#include "core/hle/results/aoc_cpp.inc"

IPurchaseEventManager::IPurchaseEventManager(Core::System& system_)
    : ServiceFramework{system_, "IPurchaseEventManager"}, service_context{system,
                                                                          "IPurchaseEventManager"} {
    // clang-format off
        static const HandlerBinding functions[] = {
            {0, D<&IPurchaseEventManager::SetDefaultDeliveryTarget>},
            {1, D<&IPurchaseEventManager::SetDeliveryTarget>},
            {2, D<&IPurchaseEventManager::GetPurchasedEvent>},
            {3, D<&IPurchaseEventManager::PopPurchasedProductInfo>},
            {4, D<&IPurchaseEventManager::PopPurchasedProductInfoWithUid>},
        };
    // clang-format on

    RegisterHandlers(Xspe::nn::ec::IPurchaseEventManager, functions);

    purchased_event = service_context.CreateEvent("IPurchaseEventManager:PurchasedEvent");
}

IPurchaseEventManager::~IPurchaseEventManager() {
    service_context.CloseEvent(purchased_event);
}

Result IPurchaseEventManager::SetDefaultDeliveryTarget(
    ClientProcessId process_id, InBuffer<BufferAttr_HipcMapAlias> in_buffer) {
    LOG_WARNING(Service_AOC, "(STUBBED) called, process_id={}", process_id.pid);

    R_SUCCEED();
}

Result IPurchaseEventManager::SetDeliveryTarget(u64 unknown,
                                                InBuffer<BufferAttr_HipcMapAlias> in_buffer) {
    LOG_WARNING(Service_AOC, "(STUBBED) called, unknown={}", unknown);

    R_SUCCEED();
}

Result IPurchaseEventManager::GetPurchasedEvent(OutCopyHandle<Kernel::KReadableEvent> out_event) {
    LOG_WARNING(Service_AOC, "called");

    *out_event = &purchased_event->GetReadableEvent();

    R_SUCCEED();
}

Result IPurchaseEventManager::PopPurchasedProductInfo() {
    LOG_DEBUG(Service_AOC, "(STUBBED) called");

    R_RETURN(ResultNoPurchasedProductInfoAvailable);
}

Result IPurchaseEventManager::PopPurchasedProductInfoWithUid() {
    LOG_DEBUG(Service_AOC, "(STUBBED) called");

    R_RETURN(ResultNoPurchasedProductInfoAvailable);
}

}
