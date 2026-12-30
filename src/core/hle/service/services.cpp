// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "core/hle/service/services.h"

#include <chrono>
#include <thread>

#include "common/logging.h"
#include "common/settings.h"
#include "core/hle/service/server_manager.h"

#include "core/hle/service/acc.h"
#include "core/hle/service/am.h"
#include "core/hle/service/aoc.h"
#include "core/hle/service/apm.h"
#include "core/hle/service/audio.h"
#include "core/hle/service/bcat.h"
#include "core/hle/service/bpc.h"
#include "core/hle/service/btdrv.h"
#include "core/hle/service/btm.h"
#include "core/hle/service/caps.h"
#include "core/hle/service/erpt.h"
#include "core/hle/service/es.h"
#include "core/hle/service/eupld.h"
#include "core/hle/service/fatal.h"
#include "core/hle/service/fgm.h"
#include "core/hle/service/filesystem_types.h"
#include "core/hle/service/friend.h"
#include "core/hle/service/glue.h"
#include "core/hle/service/grc.h"
#include "core/hle/service/gpio.h"
#include "core/hle/service/hid.h"
#include "core/hle/service/ipc_helpers.h"
#include "core/hle/service/i2c.h"
#include "core/hle/service/jit.h"
#include "core/hle/service/lbl.h"
#include "core/hle/service/ldn.h"
#include "core/hle/service/ldr.h"
#include "core/hle/service/lm.h"
#include "core/hle/service/mig.h"
#include "core/hle/service/mii.h"
#include "core/hle/service/mm.h"
#include "core/hle/service/mnpp.h"
#include "core/hle/service/ncm.h"
#include "core/hle/service/nfc.h"
#include "core/hle/service/nfp.h"
#include "core/hle/service/ngc.h"
#include "core/hle/service/nifm.h"
#include "core/hle/service/nim.h"
#include "core/hle/service/npns.h"
#include "core/hle/service/ns.h"
#include "core/hle/service/nvdrv.h"
#include "core/hle/service/nvnflinger.h"
#include "core/hle/service/olsc.h"
#include "core/hle/service/omm.h"
#include "core/hle/service/pcie.h"
#include "core/hle/service/pctl.h"
#include "core/hle/service/pcv.h"
#include "core/hle/service/pm.h"
#include "core/hle/service/prepo.h"
#include "core/hle/service/psc.h"
#include "core/hle/service/ptm.h"
#include "core/hle/service/ro.h"
#include "core/hle/service/service.h"
#include "core/hle/service/set.h"
#include "core/hle/service/sm.h"
#include "core/hle/service/sockets.h"
#include "core/hle/service/spl.h"
#include "core/hle/service/ssl.h"
#include "core/hle/service/wlan.h"
#include "core/hle/service/tma.h"
#include "core/hle/service/usb.h"
#include "core/hle/service/vi.h"

namespace Service {

Services::Services(std::shared_ptr<SM::ServiceManager>& sm, Core::System& system,
                   std::stop_token token) {
    auto& kernel = system.Kernel();

    system.GetFileSystemController().CreateFactories(*system.GetFilesystem(), false);

    kernel.RunOnHostCoreProcess("audio", [&system] { Audio::LoopProcess(system); }).detach();
    for (auto const& e : std::vector<std::pair<std::string_view, void (*)(Core::System&)>>{
        {"FS",         &FileSystem::LoopProcess},
        {"ldn",        &LDN::LoopProcess},
        {"nvservices", &Nvidia::LoopProcess},
        {"bsdsocket",  &Sockets::LoopProcess},
    }) {
        kernel
            .RunOnHostCoreProcess(std::string(e.first),
                                  [&system, f = e.second] { f(system); })
            .detach();
    }
    kernel.RunOnHostCoreProcess("vi", [&, token] { VI::LoopProcess(system, token); }).detach();
    for (auto const& e : std::vector<std::pair<std::string_view, void (*)(Core::System&)>>{
        {"sm",         &SM::LoopProcess},
        {"account",    &Account::LoopProcess},
        {"am",         &AM::LoopProcess},
        {"aoc",        &AOC::LoopProcess},
        {"apm",        &APM::LoopProcess},
        {"bcat",       &BCAT::LoopProcess},
        {"bpc",        &BPC::LoopProcess},
        {"btdrv",      &BtDrv::LoopProcess},
        {"btm",        &BTM::LoopProcess},
        {"capsrv",     &Capture::LoopProcess},
        {"erpt",       &ERPT::LoopProcess},
        {"es",         &ES::LoopProcess},
        {"eupld",      &EUPLD::LoopProcess},
        {"fatal",      &Fatal::LoopProcess},
        {"fgm",        &FGM::LoopProcess},
        {"friends",    &Friend::LoopProcess},
        {"settings",   &Set::LoopProcess},
        {"psc",        &PSC::LoopProcess},
        {"glue",       &Glue::LoopProcess},
        {"grc",        &GRC::LoopProcess},
        {"hid",        &HID::LoopProcess},
        {"jit",        &JIT::LoopProcess},
        {"lbl",        &LBL::LoopProcess},
        {"Loader",     &LDR::LoopProcess},
        {"LogManager.Prod", &LM::LoopProcess},
        {"mig",        &Migration::LoopProcess},
        {"mii",        &Mii::LoopProcess},
        {"mm",         &MM::LoopProcess},
        {"mnpp",       &MNPP::LoopProcess},
        {"NCM",        &NCM::LoopProcess},
        {"nfc",        &NFC::LoopProcess},
        {"nfp",        &NFP::LoopProcess},
        {"ngc",        &NGC::LoopProcess},
        {"nifm",       &NIFM::LoopProcess},
        {"nim",        &NIM::LoopProcess},
        {"nvnflinger", &Nvnflinger::LoopProcess},
        {"npns",       &NPNS::LoopProcess},
        {"ns",         &NS::LoopProcess},
        {"olsc",       &OLSC::LoopProcess},
        {"omm",        &OMM::LoopProcess},
        {"pcie",       &PCIe::LoopProcess},
        {"pctl",       &PCTL::LoopProcess},
        {"pcv",        &PCV::LoopProcess},
        {"prepo",      &PlayReport::LoopProcess},
        {"ProcessManager", &PM::LoopProcess},
        {"ptm",        &PTM::LoopProcess},
        {"ro",         &RO::LoopProcess},
        {"spl",        &SPL::LoopProcess},
        {"ssl",        &SSL::LoopProcess},
        {"wlan",       &WLAN::LoopProcess},
        {"tma",        &TMA::LoopProcess},
        {"usb",        &USB::LoopProcess},
        {"i2c",        &I2C::LoopProcess},
        {"gpio",        &GPIO::LoopProcess},
    })
        kernel.RunOnGuestCoreProcess(std::string(e.first), [&system, f = e.second] { f(system); });
}

}
