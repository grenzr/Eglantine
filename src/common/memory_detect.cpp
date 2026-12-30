// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#ifdef _WIN32
// clang-format off
#include <windows.h>
#include <sysinfoapi.h>
// clang-format on
#elif defined(__linux__)
#include <cstdlib>
#include <fstream>
#include <string>
#include <sys/sysinfo.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#include <mach/vm_statistics.h>
#include <sys/sysctl.h>
#elif defined(__FreeBSD__)
#include <sys/sysctl.h>
#include <sys/types.h>
#else
#include <unistd.h>
#endif

#include "common/memory_detect.h"

namespace Common {

static MemoryInfo Detect() {
    MemoryInfo mem_info{};

#ifdef _WIN32
    MEMORYSTATUSEX memorystatus;
    memorystatus.dwLength = sizeof(memorystatus);
    GlobalMemoryStatusEx(&memorystatus);
    mem_info.TotalPhysicalMemory = memorystatus.ullTotalPhys;
    mem_info.AvailablePhysicalMemory = memorystatus.ullAvailPhys;
    mem_info.TotalSwapMemory = memorystatus.ullTotalPageFile - mem_info.TotalPhysicalMemory;
    mem_info.CommitLimitMemory = memorystatus.ullTotalPageFile;
    mem_info.CommitUsedMemory =
        memorystatus.ullTotalPageFile > memorystatus.ullAvailPageFile
            ? memorystatus.ullTotalPageFile - memorystatus.ullAvailPageFile
            : 0;
#elif defined(__APPLE__)
    u64 ramsize;
    struct xsw_usage vmusage;
    std::size_t sizeof_ramsize = sizeof(ramsize);
    std::size_t sizeof_vmusage = sizeof(vmusage);
    sysctlbyname("hw.memsize", &ramsize, &sizeof_ramsize, nullptr, 0);
    sysctlbyname("vm.swapusage", &vmusage, &sizeof_vmusage, nullptr, 0);
    mem_info.TotalPhysicalMemory = ramsize;
    mem_info.TotalSwapMemory = vmusage.xsu_total;
    vm_statistics64_data_t vmstat{};
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
    vm_size_t page_size = 0;
    const mach_port_t host = mach_host_self();
    if (host_page_size(host, &page_size) == KERN_SUCCESS &&
        host_statistics64(host, HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&vmstat),
                          &count) == KERN_SUCCESS) {
        mem_info.AvailablePhysicalMemory =
            static_cast<u64>(vmstat.free_count + vmstat.inactive_count) * page_size;
    }
#elif defined(__FreeBSD__)
    u_long physmem, swap_total;
    std::size_t sizeof_u_long = sizeof(u_long);
    sysctlbyname("hw.physmem", &physmem, &sizeof_u_long, nullptr, 0);
    sysctlbyname("vm.swap_total", &swap_total, &sizeof_u_long, nullptr, 0);
    mem_info.TotalPhysicalMemory = physmem;
    mem_info.TotalSwapMemory = swap_total;
    u_int free_count = 0, inactive_count = 0;
    std::size_t counter_size = sizeof(u_int);
    sysctlbyname("vm.stats.vm.v_free_count", &free_count, &counter_size, nullptr, 0);
    counter_size = sizeof(u_int);
    sysctlbyname("vm.stats.vm.v_inactive_count", &inactive_count, &counter_size, nullptr, 0);
    long page_size = 0;
    std::size_t page_size_len = sizeof(page_size);
    sysctlbyname("hw.pagesize", &page_size, &page_size_len, nullptr, 0);
    mem_info.AvailablePhysicalMemory =
        static_cast<u64>(free_count + inactive_count) * static_cast<u64>(page_size);
#elif defined(__linux__)
    struct sysinfo meminfo;
    sysinfo(&meminfo);
    const u64 unit = meminfo.mem_unit != 0 ? meminfo.mem_unit : 1;
    mem_info.TotalPhysicalMemory = static_cast<u64>(meminfo.totalram) * unit;
    mem_info.TotalSwapMemory = static_cast<u64>(meminfo.totalswap) * unit;
    mem_info.AvailablePhysicalMemory = static_cast<u64>(meminfo.freeram) * unit;
    std::ifstream meminfo_file("/proc/meminfo");
    for (std::string line; std::getline(meminfo_file, line);) {
        if (!line.starts_with("MemAvailable:")) {
            continue;
        }
        const std::size_t first_digit = line.find_first_of("0123456789");
        if (first_digit != std::string::npos) {
            char* end = nullptr;
            const unsigned long long kib =
                std::strtoull(line.c_str() + first_digit, &end, 10);
            if (end != line.c_str() + first_digit) {
                mem_info.AvailablePhysicalMemory = static_cast<u64>(kib) * 1024;
            }
        }
        break;
    }
#else
    const long page_size = sysconf(_SC_PAGE_SIZE);
    mem_info.TotalPhysicalMemory = sysconf(_SC_PHYS_PAGES) * page_size;
    mem_info.AvailablePhysicalMemory = sysconf(_SC_AVPHYS_PAGES) * page_size;
    mem_info.TotalSwapMemory = 0;
#endif

    return mem_info;
}

const MemoryInfo& GetMemInfo() {
    static MemoryInfo mem_info = Detect();
    return mem_info;
}

}
