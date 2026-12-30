// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

#pragma once

#include <array>
#include <chrono>
#include <fmt/ranges.h>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <type_traits>
#include <tz/tz.h>

#include "common/bit_field.h"
#include "common/common_types.h"
#include "common/cpu_features.h"
#include "common/intrusive_list.h"
#include "common/uuid.h"
#include "core/hle/kernel/k_event.h"
#include "core/hle/result.h"
#include "core/hle/service/cmif_types.h"
#include "core/hle/service/ipc_helpers.h"
#include "core/hle/service/kernel_helpers.h"
#include "core/hle/service/server_manager.h"
#include "core/hle/service/service.h"
#include "core/hle/service/xspe/types.h"

namespace Service::PSC {

using OverlayNotification = std::array<u64, 0x10>;
static_assert(sizeof(OverlayNotification) == 0x80, "OverlayNotification has incorrect size");

union MessageFlags {
    u64 raw;
    BitField<0, 8, u64> message_type;
    BitField<8, 8, u64> queue_type;
};
static_assert(sizeof(MessageFlags) == 0x8, "MessageFlags has incorrect size");

struct SourceName {
    char name[0x16];

    const char* GetString() const {
        return name;
    }
};
;

}

namespace Kernel {
class KReadableEvent;
}

namespace Service::PSC {

class IReceiver final : public ServiceFramework<IReceiver> {
public:
    explicit IReceiver(Core::System& system_);
    ~IReceiver() override;

    IReceiver(const IReceiver&) = delete;
    IReceiver& operator=(const IReceiver&) = delete;

private:
    Result AddSource(SourceName source_name);
    Result RemoveSource(SourceName source_name);
    Result GetReceiveEventHandle(OutCopyHandle<Kernel::KReadableEvent> out_event);
    Result Receive(Out<OverlayNotification> out_notification, Out<MessageFlags> out_flags);
    Result ReceiveWithTick(Out<OverlayNotification> out_notification, Out<MessageFlags> out_flags,
                           Out<u64> out_tick);

    KernelHelpers::ServiceContext service_context;
    Kernel::KEvent* receive_event;

    std::map<std::string, std::vector<std::pair<OverlayNotification, MessageFlags>>> message_sources;
};

}

namespace Service::PSC {

class IReceiver;

class IReceiverService final : public ServiceFramework<IReceiverService> {
public:
    explicit IReceiverService(Core::System& system_);
    ~IReceiverService() override;

private:
    Result OpenReceiver(Out<SharedPointer<IReceiver>> out_receiver);
};

}

namespace Service::PSC {

class ISender final : public ServiceFramework<ISender> {
public:
    explicit ISender(Core::System& system_);
    ~ISender() override;

private:
    Result Send(const OverlayNotification& notification, MessageFlags flags);
};

}

namespace Service::PSC {

class ISender;

class ISenderService final : public ServiceFramework<ISenderService> {
public:
    explicit ISenderService(Core::System& system_);
    ~ISenderService() override;

private:
    Result OpenSender(Out<SharedPointer<ISender>> out_sender, u32 sender_id,
                      std::array<u64, 2> data);
};

}

namespace Service::PSC {

class IPmControl final : public ServiceFramework<IPmControl> {
public:
    explicit IPmControl(Core::System& system_);
    ~IPmControl() override;
};

}

namespace Service::PSC {

class IPmModule final : public ServiceFramework<IPmModule> {
public:
    explicit IPmModule(Core::System& system_);
    ~IPmModule() override;
};

}

namespace Service::PSC {

class IPmModule;

class IPmService final : public ServiceFramework<IPmService> {
public:
    explicit IPmService(Core::System& system_);
    ~IPmService() override;

private:
    Result GetPmModule(Out<SharedPointer<IPmModule>> out_module);
};

}

namespace Core {
class System;
}

namespace Service::PSC {

void LoopProcess(Core::System& system);

}

namespace Service::PSC::Time {

#include "core/hle/results/psc.inc"

}

namespace Core {
class System;
}

namespace Service::PSC::Time {
using ClockSourceId = Common::UUID;

enum class TimeType : u8 {
    UserSystemClock = 0,
    NetworkSystemClock = 1,
    LocalSystemClock = 2,
};

struct SteadyClockTimePoint {
    constexpr bool IdMatches(const SteadyClockTimePoint& other) const {
        return clock_source_id == other.clock_source_id;
    }
    bool operator==(const SteadyClockTimePoint& other) const = default;

    s64 time_point;
    ClockSourceId clock_source_id;
};
XSPE_LAYOUT(SteadyClockTimePoint, Service::Xspe::nn::time::SteadyClockTimePoint);
static_assert((std::is_trivially_default_constructible_v<ClockSourceId> &&
               std::is_trivially_copyable_v<ClockSourceId>));

struct SystemClockContext {
    bool operator==(const SystemClockContext& other) const = default;

    s64 offset;
    SteadyClockTimePoint steady_time_point;
};
XSPE_LAYOUT(SystemClockContext, Service::Xspe::nn::time::SystemClockContext);
static_assert((std::is_trivially_default_constructible_v<SystemClockContext> &&
               std::is_trivially_copyable_v<SystemClockContext>));

struct CalendarTime {
    s16 year;
    s8 month;
    s8 day;
    s8 hour;
    s8 minute;
    s8 second;
};
XSPE_LAYOUT(CalendarTime, Service::Xspe::nn::time::CalendarTime);

struct CalendarAdditionalInfo {
    s32 day_of_week;
    s32 day_of_year;
    std::array<char, 8> name;
    s32 is_dst;
    s32 ut_offset;
};
XSPE_LAYOUT(CalendarAdditionalInfo, Service::Xspe::nn::time::sf::CalendarAdditionalInfo);

using LocationName = std::array<char, 0x24>;
XSPE_LAYOUT(LocationName, Service::Xspe::nn::time::LocationName);

using RuleVersion = std::array<char, 0x10>;
static_assert(sizeof(RuleVersion) == 0x10, "RuleVersion has the wrong size!");

struct ClockSnapshot {
    SystemClockContext user_context;
    SystemClockContext network_context;
    s64 user_time;
    s64 network_time;
    CalendarTime user_calendar_time;
    CalendarTime network_calendar_time;
    CalendarAdditionalInfo user_calendar_additional_time;
    CalendarAdditionalInfo network_calendar_additional_time;
    SteadyClockTimePoint steady_clock_time_point;
    LocationName location_name;
    bool is_automatic_correction_enabled;
    TimeType type;
    u16 unk_CE;
};
static_assert(sizeof(ClockSnapshot) == 0xD0, "ClockSnapshot has the wrong size!");
static_assert((std::is_trivially_default_constructible_v<ClockSnapshot> &&
               std::is_trivially_copyable_v<ClockSnapshot>));

struct ContinuousAdjustmentTimePoint {
    s64 rtc_offset;
    s64 diff_scale;
    s64 shift_amount;
    s64 lower;
    s64 upper;
    ClockSourceId clock_source_id;
};
static_assert(sizeof(ContinuousAdjustmentTimePoint) == 0x38,
              "ContinuousAdjustmentTimePoint has the wrong size!");
static_assert((std::is_trivially_default_constructible_v<ContinuousAdjustmentTimePoint> &&
               std::is_trivially_copyable_v<ContinuousAdjustmentTimePoint>));

struct AlarmInfo {
    s64 alert_time;
    u32 priority;
};
static_assert(sizeof(AlarmInfo) == 0x10, "AlarmInfo has the wrong size!");

struct StaticServiceSetupInfo {
    bool can_write_local_clock;
    bool can_write_user_clock;
    bool can_write_network_clock;
    bool can_write_timezone_device_location;
    bool can_write_steady_clock;
    bool can_write_uninitialized_clock;
};
static_assert(sizeof(StaticServiceSetupInfo) == 0x6, "StaticServiceSetupInfo has the wrong size!");

struct OperationEvent : public Common::IntrusiveListBaseNode<OperationEvent> {
    using OperationEventList = Common::IntrusiveListBaseTraits<OperationEvent>::ListType;

    OperationEvent(Core::System& system);
    ~OperationEvent();

    KernelHelpers::ServiceContext m_ctx;
    Kernel::KEvent* m_event{};
};

inline std::chrono::nanoseconds ConvertToTimeSpan(s64 ticks) {
    constexpr auto one_second_ns{
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::seconds(1)).count()};

    const s64 frequency{static_cast<s64>(Common::g_wall_clock.GetGuestCNTFRQ())};
    const s64 max{frequency * ((std::numeric_limits<s64>::max)() / one_second_ns)};

    if (ticks > max) {
        return std::chrono::nanoseconds((std::numeric_limits<s64>::max)());
    } else if (ticks < -max) {
        return std::chrono::nanoseconds((std::numeric_limits<s64>::min)());
    }

    auto a{ticks / frequency * one_second_ns};
    auto b{((ticks % frequency) * one_second_ns) / frequency};

    return std::chrono::nanoseconds(a + b);
}

constexpr inline Result GetSpanBetweenTimePoints(s64* out_seconds, const SteadyClockTimePoint& a,
                                                 const SteadyClockTimePoint& b) {
    R_UNLESS(out_seconds, ResultInvalidArgument);
    R_UNLESS(a.IdMatches(b), ResultInvalidArgument);
    R_UNLESS(a.time_point >= 0 || b.time_point <= a.time_point + (std::numeric_limits<s64>::max)(),
             ResultOverflow);
    R_UNLESS(a.time_point < 0 || b.time_point >= a.time_point + (std::numeric_limits<s64>::min)(),
             ResultOverflow);

    *out_seconds = b.time_point - a.time_point;
    R_SUCCEED();
}

}

template <>
struct fmt::formatter<Service::PSC::Time::TimeType> : fmt::formatter<fmt::string_view> {
    template <typename FormatContext>
    auto format(Service::PSC::Time::TimeType type, FormatContext& ctx) const {
        const string_view name = [type] {
            using Service::PSC::Time::TimeType;
            switch (type) {
            case TimeType::UserSystemClock:
                return "UserSystemClock";
            case TimeType::NetworkSystemClock:
                return "NetworkSystemClock";
            case TimeType::LocalSystemClock:
                return "LocalSystemClock";
            }
            return "Invalid";
        }();
        return formatter<string_view>::format(name, ctx);
    }
};

template <>
struct fmt::formatter<Service::PSC::Time::SteadyClockTimePoint> : fmt::formatter<fmt::string_view> {
    template <typename FormatContext>
    auto format(const Service::PSC::Time::SteadyClockTimePoint& time_point,
                FormatContext& ctx) const {
        return fmt::format_to(ctx.out(), "[time_point={}]", time_point.time_point);
    }
};

template <>
struct fmt::formatter<Service::PSC::Time::SystemClockContext> : fmt::formatter<fmt::string_view> {
    template <typename FormatContext>
    auto format(const Service::PSC::Time::SystemClockContext& context, FormatContext& ctx) const {
        return fmt::format_to(ctx.out(), "[offset={} steady_time_point={}]", context.offset,
                              context.steady_time_point.time_point);
    }
};

template <>
struct fmt::formatter<Service::PSC::Time::CalendarTime> : fmt::formatter<fmt::string_view> {
    template <typename FormatContext>
    auto format(const Service::PSC::Time::CalendarTime& calendar, FormatContext& ctx) const {
        return fmt::format_to(ctx.out(), "[{:02}/{:02}/{:04} {:02}:{:02}:{:02}]", u8(calendar.day),
                              u8(calendar.month), u16(calendar.year), u8(calendar.hour), u8(calendar.minute),
                              u8(calendar.second));
    }
};

template <>
struct fmt::formatter<Service::PSC::Time::CalendarAdditionalInfo>
    : fmt::formatter<fmt::string_view> {
    template <typename FormatContext>
    auto format(const Service::PSC::Time::CalendarAdditionalInfo& additional,
                FormatContext& ctx) const {
        return fmt::format_to(ctx.out(), "[weekday={} yearday={} name={} is_dst={} ut_offset={}]",
                              additional.day_of_week, additional.day_of_year,
                              additional.name.data(), additional.is_dst, additional.ut_offset);
    }
};

template <>
struct fmt::formatter<Service::PSC::Time::LocationName> : fmt::formatter<fmt::string_view> {
    template <typename FormatContext>
    auto format(const Service::PSC::Time::LocationName& name, FormatContext& ctx) const {
        return fmt::formatter<string_view>::format(name.data(), ctx);
    }
};

template <>
struct fmt::formatter<Service::PSC::Time::RuleVersion> : fmt::formatter<fmt::string_view> {
    template <typename FormatContext>
    auto format(const Service::PSC::Time::RuleVersion& version, FormatContext& ctx) const {
        return fmt::formatter<string_view>::format(version.data(), ctx);
    }
};

template <>
struct fmt::formatter<Service::PSC::Time::ClockSnapshot> : fmt::formatter<fmt::string_view> {
    template <typename FormatContext>
    auto format(const Service::PSC::Time::ClockSnapshot& snapshot, FormatContext& ctx) const {
        return fmt::format_to(
            ctx.out(),
            "[user_context={} network_context={} user_time={} network_time={} "
            "user_calendar_time={} "
            "network_calendar_time={} user_calendar_additional_time={} "
            "network_calendar_additional_time={} steady_clock_time_point={} location={} "
            "is_automatic_correction_enabled={} type={}]",
            snapshot.user_context, snapshot.network_context, snapshot.user_time,
            snapshot.network_time, snapshot.user_calendar_time, snapshot.network_calendar_time,
            snapshot.user_calendar_additional_time, snapshot.network_calendar_additional_time,
            snapshot.steady_clock_time_point, snapshot.location_name,
            snapshot.is_automatic_correction_enabled, snapshot.type);
    }
};

template <>
struct fmt::formatter<Service::PSC::Time::ContinuousAdjustmentTimePoint>
    : fmt::formatter<fmt::string_view> {
    template <typename FormatContext>
    auto format(const Service::PSC::Time::ContinuousAdjustmentTimePoint& time_point,
                FormatContext& ctx) const {
        return fmt::format_to(ctx.out(),
                              "[rtc_offset={} diff_scale={} shift_amount={} lower={} upper={}]",
                              time_point.rtc_offset, time_point.diff_scale, time_point.shift_amount,
                              time_point.lower, time_point.upper);
    }
};

namespace Service::PSC::Time {

class SteadyClockCore {
public:
    SteadyClockCore() = default;
    virtual ~SteadyClockCore() = default;

    void SetInitialized() {
        m_initialized = true;
    }

    bool IsInitialized() const {
        return m_initialized;
    }

    void SetResetDetected() {
        m_reset_detected = true;
    }

    bool IsResetDetected() const {
        return m_reset_detected;
    }

    Result GetCurrentTimePoint(SteadyClockTimePoint& out_time_point) {
        R_TRY(GetCurrentTimePointImpl(out_time_point));

        auto one_second_ns{
            std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::seconds(1)).count()};
        out_time_point.time_point += GetTestOffsetImpl() / one_second_ns;
        out_time_point.time_point += GetInternalOffsetImpl() / one_second_ns;
        R_SUCCEED();
    }

    s64 GetTestOffset() const {
        return GetTestOffsetImpl();
    }

    void SetTestOffset(s64 offset) {
        SetTestOffsetImpl(offset);
    }

    s64 GetInternalOffset() const {
        return GetInternalOffsetImpl();
    }

    s64 GetRawTime() {
        return GetCurrentRawTimePointImpl() + GetTestOffsetImpl() + GetInternalOffsetImpl();
    }

    Result GetRtcValue(s64& out_value) {
        R_RETURN(GetRtcValueImpl(out_value));
    }

    Result GetSetupResultValue() {
        R_RETURN(GetSetupResultValueImpl());
    }

private:
    virtual Result GetCurrentTimePointImpl(SteadyClockTimePoint& out_time_point) = 0;
    virtual s64 GetCurrentRawTimePointImpl() = 0;
    virtual s64 GetTestOffsetImpl() const = 0;
    virtual void SetTestOffsetImpl(s64 offset) = 0;
    virtual s64 GetInternalOffsetImpl() const = 0;
    virtual void SetInternalOffsetImpl(s64 offset) = 0;
    virtual Result GetRtcValueImpl(s64& out_value) = 0;
    virtual Result GetSetupResultValueImpl() = 0;

    bool m_initialized{};
    bool m_reset_detected{};
};
}

namespace Core {
class System;
}

namespace Service::PSC::Time {
class StandardSteadyClockCore : public SteadyClockCore {
public:
    explicit StandardSteadyClockCore(Core::System& system) : m_system{system} {}
    ~StandardSteadyClockCore() override = default;

    void Initialize(ClockSourceId clock_source_id, s64 rtc_offset, s64 internal_offset,
                    s64 test_offset, bool is_rtc_reset_detected);

    void SetRtcOffset(s64 offset);
    void SetContinuousAdjustment(ClockSourceId clock_source_id, s64 time);
    void GetContinuousAdjustment(ContinuousAdjustmentTimePoint& out_time_point) const;
    void UpdateContinuousAdjustmentTime(s64 time);

    Result GetCurrentTimePointImpl(SteadyClockTimePoint& out_time_point) override;
    s64 GetCurrentRawTimePointImpl() override;
    s64 GetTestOffsetImpl() const override;
    void SetTestOffsetImpl(s64 offset) override;
    s64 GetInternalOffsetImpl() const override;
    void SetInternalOffsetImpl(s64 offset) override;

    Result GetRtcValueImpl(s64& out_value) override {
        R_RETURN(ResultNotImplemented);
    }

    Result GetSetupResultValueImpl() override {
        R_SUCCEED();
    }

private:
    Core::System& m_system;

    std::mutex m_mutex;
    s64 m_test_offset{};
    s64 m_internal_offset{};
    ClockSourceId m_clock_source_id{};
    s64 m_rtc_offset{};
    s64 m_cached_time_point{};
    ContinuousAdjustmentTimePoint m_continuous_adjustment_time_point{};
};
}

namespace Core {
class System;
}

namespace Service::PSC::Time {

class PowerStateRequestManager {
public:
    explicit PowerStateRequestManager(Core::System& system);
    ~PowerStateRequestManager();

    Kernel::KReadableEvent& GetReadableEvent() {
        return m_event->GetReadableEvent();
    }

    void UpdatePendingPowerStateRequestPriority(u32 priority);
    void SignalPowerStateRequestAvailability();
    bool GetAndClearPowerStateRequest(u32& out_priority);

private:
    Core::System& m_system;
    KernelHelpers::ServiceContext m_ctx;

    Kernel::KEvent* m_event{};
    bool m_has_pending_request{};
    u32 m_pending_request_priority{};
    bool m_has_available_request{};
    u32 m_available_request_priority{};
    std::mutex m_mutex;
};

}

namespace Core {
class System;
}

namespace Service::PSC::Time {
class TimeManager;

enum AlarmType : u32 {
    WakeupAlarm = 0,
    BackgroundTaskAlarm = 1,
};

struct Alarm : public Common::IntrusiveListBaseNode<Alarm> {
    using AlarmList = Common::IntrusiveListBaseTraits<Alarm>::ListType;

    Alarm(Core::System& system, KernelHelpers::ServiceContext& ctx, AlarmType type);
    ~Alarm();

    Kernel::KReadableEvent& GetEventHandle() {
        return m_event->GetReadableEvent();
    }

    s64 GetAlertTime() const {
        return m_alert_time;
    }

    void SetAlertTime(s64 time) {
        m_alert_time = time;
    }

    u32 GetPriority() const {
        return m_priority;
    }

    void Signal(Kernel::KernelCore& kernel) {
        m_event->Signal(kernel);
    }

    Result Lock() {
        R_SUCCEED();
    }

    KernelHelpers::ServiceContext& m_ctx;

    u32 m_priority;
    Kernel::KEvent* m_event{};
    s64 m_alert_time{};
};

class Alarms {
public:
    explicit Alarms(Core::System& system, StandardSteadyClockCore& steady_clock, PowerStateRequestManager& power_state_request_manager);
    ~Alarms();

    Kernel::KEvent& GetEvent() {
        return *m_event;
    }

    s64 GetRawTime() {
        return m_steady_clock.GetRawTime();
    }

    Result Enable(Kernel::KernelCore& kernel, Alarm& alarm, s64 time);
    void Disable(Kernel::KernelCore& kernel, Alarm& alarm);
    void CheckAndSignal(Kernel::KernelCore& kernel);
    bool GetClosestAlarm(Alarm** out_alarm);

private:
    void Insert(Kernel::KernelCore& kernel, Alarm& alarm);
    void Erase(Kernel::KernelCore& kernel, Alarm& alarm);
    Result UpdateClosestAndSignal(Kernel::KernelCore& kernel);

    Core::System& m_system;
    KernelHelpers::ServiceContext m_ctx;

    StandardSteadyClockCore& m_steady_clock;
    PowerStateRequestManager& m_power_state_request_manager;
    Alarm::AlarmList m_alarms;
    Kernel::KEvent* m_event{};
    Alarm* m_closest_alarm{};
    std::mutex m_mutex;
};

class IAlarmService final : public ServiceFramework<IAlarmService> {
public:
    explicit IAlarmService(Core::System& system, std::shared_ptr<TimeManager> manager);
    ~IAlarmService() override = default;

private:
    void CreateWakeupAlarm(HLERequestContext& ctx);
    void CreateBackgroundTaskAlarm(HLERequestContext& ctx);
    Alarms& m_alarms;
};

class ISteadyClockAlarm final : public ServiceFramework<ISteadyClockAlarm> {
public:
    explicit ISteadyClockAlarm(Core::System& system, Alarms& alarms, AlarmType type);
    ~ISteadyClockAlarm() override = default;

private:
    void GetAlarmEvent(HLERequestContext& ctx);
    void Enable(HLERequestContext& ctx);
    void Disable(HLERequestContext& ctx);
    void IsEnabled(HLERequestContext& ctx);

    KernelHelpers::ServiceContext m_ctx;

    Alarms& m_alarms;
    Alarm m_alarm;
};

}

namespace Service::PSC::Time {
class ContextWriter;

class SystemClockCore {
public:
    explicit SystemClockCore(SteadyClockCore& steady_clock) : m_steady_clock{steady_clock} {}
    virtual ~SystemClockCore() = default;

    SteadyClockCore& GetSteadyClock() {
        return m_steady_clock;
    }

    bool IsInitialized() const {
        return m_initialized;
    }

    void SetInitialized() {
        m_initialized = true;
    }

    void SetContextWriter(ContextWriter& context_writer) {
        m_context_writer = &context_writer;
    }

    bool CheckClockSourceMatches();

    Result GetCurrentTime(s64* out_time) const;
    Result SetCurrentTime(s64 time);

    Result GetCurrentTimePoint(SteadyClockTimePoint& out_time_point) {
        R_RETURN(m_steady_clock.GetCurrentTimePoint(out_time_point));
    }

    virtual Result GetContext(SystemClockContext& out_context) const;
    virtual Result SetContext(const SystemClockContext& context);
    Result SetContextAndWrite(const SystemClockContext& context);

    void LinkOperationEvent(OperationEvent& operation_event);

private:
    bool m_initialized{};
    ContextWriter* m_context_writer{};
    SteadyClockCore& m_steady_clock;
    SystemClockContext m_context{};
};
}

namespace Core {
class System;
}

namespace Kernel {
class KSharedMemory;
}

namespace Service::PSC::Time {

template <typename T>
struct LockFreeAtomicType {
    u32 m_counter;
    std::array<T, 2> m_value;
};

struct SharedMemoryStruct {
    LockFreeAtomicType<SteadyClockTimePoint> steady_time_points;
    LockFreeAtomicType<SystemClockContext> local_system_clock_contexts;
    LockFreeAtomicType<SystemClockContext> network_system_clock_contexts;
    LockFreeAtomicType<bool> automatic_corrections;
    LockFreeAtomicType<ContinuousAdjustmentTimePoint> continuous_adjustment_time_points;
    std::array<char, 0xEB8> pad0148;
};
static_assert(offsetof(SharedMemoryStruct, steady_time_points) == 0x0,
              "steady_time_points are in the wrong place!");
static_assert(offsetof(SharedMemoryStruct, local_system_clock_contexts) == 0x38,
              "local_system_clock_contexts are in the wrong place!");
static_assert(offsetof(SharedMemoryStruct, network_system_clock_contexts) == 0x80,
              "network_system_clock_contexts are in the wrong place!");
static_assert(offsetof(SharedMemoryStruct, automatic_corrections) == 0xC8,
              "automatic_corrections are in the wrong place!");
static_assert(offsetof(SharedMemoryStruct, continuous_adjustment_time_points) == 0xD0,
              "continuous_adjustment_time_points are in the wrong place!");
static_assert(sizeof(SharedMemoryStruct) == 0x1000,
              "Time's SharedMemoryStruct has the wrong size!");
static_assert((std::is_trivially_default_constructible_v<SharedMemoryStruct> &&
               std::is_trivially_copyable_v<SharedMemoryStruct>));

class SharedMemory {
public:
    explicit SharedMemory(Core::System& system);

    Kernel::KSharedMemory& GetKSharedMemory() {
        return m_k_shared_memory;
    }

    void SetLocalSystemContext(const SystemClockContext& context);
    void SetNetworkSystemContext(const SystemClockContext& context);
    void SetSteadyClockTimePoint(ClockSourceId clock_source_id, s64 time_diff);
    void SetContinuousAdjustment(const ContinuousAdjustmentTimePoint& time_point);
    void SetAutomaticCorrection(bool automatic_correction);
    void UpdateBaseTime(s64 time);

private:
    Core::System& m_system;
    Kernel::KSharedMemory& m_k_shared_memory;
    SharedMemoryStruct* m_shared_memory_ptr;
};

}

namespace Kernel {
class KernelCore;
}
namespace Core {
class System;
}

namespace Service::PSC::Time {

class ContextWriter {
private:
    using OperationEventList = Common::IntrusiveListBaseTraits<OperationEvent>::ListType;

public:
    virtual ~ContextWriter() = default;

    virtual Result Write(const SystemClockContext& context) = 0;
    void SignalAllNodes(Kernel::KernelCore& kernel);
    void Link(OperationEvent& operation_event);

private:
    OperationEventList m_operation_events;
    std::mutex m_mutex;
};

class LocalSystemClockContextWriter : public ContextWriter {
public:
    explicit LocalSystemClockContextWriter(Core::System& system, SharedMemory& shared_memory);

    Result Write(const SystemClockContext& context) override;

private:
    Core::System& m_system;

    SharedMemory& m_shared_memory;
    bool m_in_use{};
    SystemClockContext m_context{};
};

class NetworkSystemClockContextWriter : public ContextWriter {
public:
    explicit NetworkSystemClockContextWriter(Core::System& system, SharedMemory& shared_memory,
                                             SystemClockCore& system_clock);

    Result Write(const SystemClockContext& context) override;

private:
    Core::System& m_system;

    SharedMemory& m_shared_memory;
    bool m_in_use{};
    SystemClockContext m_context{};
    SystemClockCore& m_system_clock;
};

class EphemeralNetworkSystemClockContextWriter : public ContextWriter {
public:
    EphemeralNetworkSystemClockContextWriter(Core::System& system);

    Result Write(const SystemClockContext& context) override;

private:
    Core::System& m_system;

    bool m_in_use{};
    SystemClockContext m_context{};
};

}

namespace Service::PSC::Time {

class EphemeralNetworkSystemClockCore : public SystemClockCore {
public:
    explicit EphemeralNetworkSystemClockCore(SteadyClockCore& steady_clock)
        : SystemClockCore{steady_clock} {}
    ~EphemeralNetworkSystemClockCore() override = default;
};

}

namespace Service::PSC::Time {

class StandardLocalSystemClockCore : public SystemClockCore {
public:
    explicit StandardLocalSystemClockCore(SteadyClockCore& steady_clock)
        : SystemClockCore{steady_clock} {}
    ~StandardLocalSystemClockCore() override = default;

    void Initialize(const SystemClockContext& context, s64 time);
};

}

namespace Service::PSC::Time {

class StandardNetworkSystemClockCore : public SystemClockCore {
public:
    explicit StandardNetworkSystemClockCore(SteadyClockCore& steady_clock)
        : SystemClockCore{steady_clock} {}
    ~StandardNetworkSystemClockCore() override = default;

    void Initialize(const SystemClockContext& context, s64 accuracy);
    bool IsAccuracySufficient();

private:
    s64 m_sufficient_accuracy{
        std::chrono ::duration_cast<std::chrono::nanoseconds>(std::chrono::days(10)).count()};
};

}

namespace Core {
class System;
}

namespace Service::PSC::Time {

class StandardUserSystemClockCore : public SystemClockCore {
public:
    explicit StandardUserSystemClockCore(Core::System& system,
                                         StandardLocalSystemClockCore& local_clock,
                                         StandardNetworkSystemClockCore& network_clock);
    ~StandardUserSystemClockCore() override;

    Kernel::KEvent& GetEvent() {
        return *m_event;
    }

    bool GetAutomaticCorrection() const {
        return m_automatic_correction;
    }
    Result SetAutomaticCorrection(bool automatic_correction);

    Result GetContext(SystemClockContext& out_context) const override;
    Result SetContext(const SystemClockContext& context) override;

    Result GetTimePoint(SteadyClockTimePoint& out_time_point);
    void SetTimePointAndSignal(SteadyClockTimePoint& time_point);

private:
    Core::System& m_system;
    KernelHelpers::ServiceContext m_ctx;

    bool m_automatic_correction{};
    StandardLocalSystemClockCore& m_local_system_clock;
    StandardNetworkSystemClockCore& m_network_system_clock;
    SteadyClockTimePoint m_time_point{};
    Kernel::KEvent* m_event{};
};

}

namespace Core {
class System;
}

namespace Service::PSC::Time {
class TickBasedSteadyClockCore : public SteadyClockCore {
public:
    explicit TickBasedSteadyClockCore(Core::System& system) : m_system{system} {}
    ~TickBasedSteadyClockCore() override = default;

    Result GetCurrentTimePointImpl(SteadyClockTimePoint& out_time_point) override;
    s64 GetCurrentRawTimePointImpl() override;
    s64 GetTestOffsetImpl() const override;
    void SetTestOffsetImpl(s64 offset) override;
    s64 GetInternalOffsetImpl() const override;
    void SetInternalOffsetImpl(s64 offset) override;

    Result GetRtcValueImpl(s64& out_value) override {
        R_RETURN(ResultNotImplemented);
    }

    Result GetSetupResultValueImpl() override {
        R_SUCCEED();
    }

private:
    Core::System& m_system;

    ClockSourceId m_clock_source_id{Common::UUID::MakeRandom()};
};
}

namespace Service::PSC::Time {

class TimeZone {
public:
    TimeZone() = default;

    bool IsInitialized() const {
        return m_initialized;
    }

    void SetInitialized() {
        m_initialized = true;
    }

    void SetTimePoint(const SteadyClockTimePoint& time_point);
    void SetTotalLocationNameCount(u32 count);
    void SetRuleVersion(const RuleVersion& rule_version);
    Result GetLocationName(LocationName& out_name);
    Result GetTotalLocationCount(u32& out_count);
    Result GetRuleVersion(RuleVersion& out_rule_version);
    Result GetTimePoint(SteadyClockTimePoint& out_time_point);

    Result ToCalendarTime(CalendarTime& out_calendar_time,
                          CalendarAdditionalInfo& out_additional_info, s64 time,
                          const Tz::Rule& rule);
    Result ToCalendarTimeWithMyRule(CalendarTime& calendar_time,
                                    CalendarAdditionalInfo& calendar_additional, s64 time);
    Result ParseBinary(const LocationName& name, std::span<const u8> binary);
    Result ParseBinaryInto(Tz::Rule& out_rule, std::span<const u8> binary);
    Result ToPosixTime(u32& out_count, std::span<s64> out_times, size_t out_times_max_count,
                       const CalendarTime& calendar, const Tz::Rule& rule);
    Result ToPosixTimeWithMyRule(u32& out_count, std::span<s64> out_times,
                                 size_t out_times_max_count, const CalendarTime& calendar);

private:
    Result ParseBinaryImpl(Tz::Rule& out_rule, std::span<const u8> binary);
    Result ToCalendarTimeImpl(CalendarTime& out_calendar_time,
                              CalendarAdditionalInfo& out_additional_info, s64 time,
                              const Tz::Rule& rule);
    Result ToPosixTimeImpl(u32& out_count, std::span<s64> out_times, size_t out_times_max_count,
                           const CalendarTime& calendar, const Tz::Rule& rule, s32 is_dst);

    bool m_initialized{};
    std::recursive_mutex m_mutex;
    LocationName m_location{};
    Tz::Rule m_my_rule{};
    SteadyClockTimePoint m_steady_clock_time_point{};
    u32 m_total_location_name_count{};
    RuleVersion m_rule_version{};
};

}

namespace Core {
class System;
}

namespace Service::PSC::Time {
class TimeManager {
public:
    explicit TimeManager(Core::System& system)
        : m_system{system}, m_standard_steady_clock{system}, m_tick_based_steady_clock{m_system},
          m_standard_local_system_clock{m_standard_steady_clock},
          m_standard_network_system_clock{m_standard_steady_clock},
          m_standard_user_system_clock{m_system, m_standard_local_system_clock,
                                       m_standard_network_system_clock},
          m_ephemeral_network_clock{m_tick_based_steady_clock}, m_shared_memory{m_system},
          m_power_state_request_manager{m_system}, m_alarms{m_system, m_standard_steady_clock,
                                                            m_power_state_request_manager},
          m_local_system_clock_context_writer{m_system, m_shared_memory},
          m_network_system_clock_context_writer{m_system, m_shared_memory,
                                                m_standard_user_system_clock},
          m_ephemeral_network_clock_context_writer{m_system} {}

    Core::System& m_system;

    StandardSteadyClockCore m_standard_steady_clock;
    TickBasedSteadyClockCore m_tick_based_steady_clock;
    StandardLocalSystemClockCore m_standard_local_system_clock;
    StandardNetworkSystemClockCore m_standard_network_system_clock;
    StandardUserSystemClockCore m_standard_user_system_clock;
    EphemeralNetworkSystemClockCore m_ephemeral_network_clock;
    TimeZone m_time_zone;
    SharedMemory m_shared_memory;
    PowerStateRequestManager m_power_state_request_manager;
    Alarms m_alarms;
    LocalSystemClockContextWriter m_local_system_clock_context_writer;
    NetworkSystemClockContextWriter m_network_system_clock_context_writer;
    EphemeralNetworkSystemClockContextWriter m_ephemeral_network_clock_context_writer;
};

}

namespace Core {
class System;
}

namespace Service::PSC::Time {

class IPowerStateRequestHandler final : public ServiceFramework<IPowerStateRequestHandler> {
public:
    explicit IPowerStateRequestHandler(Core::System& system, PowerStateRequestManager& power_state_request_manager);
    ~IPowerStateRequestHandler() override = default;

    Result GetPowerStateRequestEventReadableHandle(OutCopyHandle<Kernel::KReadableEvent> out_event);
    Result GetAndClearPowerStateRequest(Out<bool> out_cleared, Out<u32> out_priority);

private:
    PowerStateRequestManager& m_power_state_request_manager;
};

}

namespace Core {
class System;
}

namespace Kernel {
class KReadableEvent;
}

namespace Service::PSC::Time {
class StaticService;

class ServiceManager final : public ServiceFramework<ServiceManager> {
public:
    explicit ServiceManager(Core::System& system, std::shared_ptr<TimeManager> time,
                            ServerManager* server_manager);
    ~ServiceManager() override = default;

    Result GetStaticServiceAsUser(OutInterface<StaticService> out_service);
    Result GetStaticServiceAsAdmin(OutInterface<StaticService> out_service);
    Result GetStaticServiceAsRepair(OutInterface<StaticService> out_service);
    Result GetStaticServiceAsServiceManager(OutInterface<StaticService> out_service);
    Result SetupStandardSteadyClockCore(bool is_rtc_reset_detected,
                                        const Common::UUID& clock_source_id, s64 rtc_offset,
                                        s64 internal_offset, s64 test_offset);
    Result SetupStandardLocalSystemClockCore(const SystemClockContext& context, s64 time);
    Result SetupStandardNetworkSystemClockCore(SystemClockContext context, s64 accuracy);
    Result SetupStandardUserSystemClockCore(bool automatic_correction,
                                            SteadyClockTimePoint time_point);
    Result SetupTimeZoneServiceCore(const LocationName& name, const RuleVersion& rule_version,
                                    u32 location_count, const SteadyClockTimePoint& time_point,
                                    InBuffer<BufferAttr_HipcAutoSelect> rule_buffer);
    Result SetupEphemeralNetworkSystemClockCore();
    Result GetStandardLocalClockOperationEvent(OutCopyHandle<Kernel::KReadableEvent> out_event);
    Result GetStandardNetworkClockOperationEventForServiceManager(
        OutCopyHandle<Kernel::KReadableEvent> out_event);
    Result GetEphemeralNetworkClockOperationEventForServiceManager(
        OutCopyHandle<Kernel::KReadableEvent> out_event);
    Result GetStandardUserSystemClockAutomaticCorrectionUpdatedEvent(
        OutCopyHandle<Kernel::KReadableEvent> out_event);
    Result SetStandardSteadyClockBaseTime(s64 base_time);
    Result GetClosestAlarmUpdatedEvent(OutCopyHandle<Kernel::KReadableEvent> out_event);
    Result CheckAndSignalAlarms();
    Result GetClosestAlarmInfo(Out<bool> out_is_valid, Out<AlarmInfo> out_info, Out<s64> out_time);

private:
    void CheckAndSetupServicesSAndP();
    void SetupSAndP();
    Result GetStaticService(OutInterface<StaticService> out_service, StaticServiceSetupInfo setup_info, const char* name);

    std::shared_ptr<TimeManager> m_time;
    ServerManager& m_server_manager;
    bool m_is_s_and_p_setup{};
    StandardLocalSystemClockCore& m_local_system_clock;
    StandardUserSystemClockCore& m_user_system_clock;
    StandardNetworkSystemClockCore& m_network_system_clock;
    StandardSteadyClockCore& m_steady_clock;
    TimeZone& m_time_zone;
    EphemeralNetworkSystemClockCore& m_ephemeral_network_clock;
    SharedMemory& m_shared_memory;
    Alarms& m_alarms;
    LocalSystemClockContextWriter& m_local_system_context_writer;
    NetworkSystemClockContextWriter& m_network_system_context_writer;
    EphemeralNetworkSystemClockContextWriter& m_ephemeral_system_context_writer;
    OperationEvent m_local_operation;
    OperationEvent m_network_operation;
    OperationEvent m_ephemeral_operation;
};

}

namespace Core {
class System;
}

namespace Kernel {
class KSharedMemory;
}

namespace Service::PSC::Time {
class TimeManager;
class StandardLocalSystemClockCore;
class StandardUserSystemClockCore;
class StandardNetworkSystemClockCore;
class TimeZone;
class SystemClock;
class SteadyClock;
class TimeZoneService;
class EphemeralNetworkSystemClockCore;
class SharedMemory;

class StaticService final : public ServiceFramework<StaticService> {
    using InClockSnapshot = InLargeData<ClockSnapshot, BufferAttr_HipcPointer>;
    using OutClockSnapshot = OutLargeData<ClockSnapshot, BufferAttr_HipcPointer>;

public:
    explicit StaticService(Core::System& system, StaticServiceSetupInfo setup_info,
                           std::shared_ptr<TimeManager> time, const char* name);

    ~StaticService() override = default;

    Result GetStandardUserSystemClock(OutInterface<SystemClock> out_service);
    Result GetStandardNetworkSystemClock(OutInterface<SystemClock> out_service);
    Result GetStandardSteadyClock(OutInterface<SteadyClock> out_service);
    Result GetTimeZoneService(OutInterface<TimeZoneService> out_service);
    Result GetStandardLocalSystemClock(OutInterface<SystemClock> out_service);
    Result GetEphemeralNetworkSystemClock(OutInterface<SystemClock> out_service);
    Result GetSharedMemoryNativeHandle(OutCopyHandle<Kernel::KSharedMemory> out_shared_memory);
    Result SetStandardSteadyClockInternalOffset(s64 offset_ns);
    Result GetStandardSteadyClockRtcValue(Out<s64> out_rtc_value);
    Result IsStandardUserSystemClockAutomaticCorrectionEnabled(Out<bool> out_is_enabled);
    Result SetStandardUserSystemClockAutomaticCorrectionEnabled(bool automatic_correction);
    Result GetStandardUserSystemClockInitialYear(Out<s32> out_year);
    Result IsStandardNetworkSystemClockAccuracySufficient(Out<bool> out_is_sufficient);
    Result GetStandardUserSystemClockAutomaticCorrectionUpdatedTime(
        Out<SteadyClockTimePoint> out_time_point);
    Result CalculateMonotonicSystemClockBaseTimePoint(Out<s64> out_time,
                                                      const SystemClockContext& context);
    Result GetClockSnapshot(OutClockSnapshot out_snapshot, TimeType type);
    Result GetClockSnapshotFromSystemClockContext(TimeType type, OutClockSnapshot out_snapshot,
                                                  const SystemClockContext& user_context,
                                                  const SystemClockContext& network_context);
    Result CalculateStandardUserSystemClockDifferenceByUser(Out<s64> out_difference,
                                                            InClockSnapshot a, InClockSnapshot b);
    Result CalculateSpanBetween(Out<s64> out_time, InClockSnapshot a, InClockSnapshot b);

private:
    Result GetClockSnapshotImpl(OutClockSnapshot out_snapshot,
                                const SystemClockContext& user_context,
                                const SystemClockContext& network_context, TimeType type);
    StaticServiceSetupInfo m_setup_info;
    std::shared_ptr<TimeManager> m_time;
    StandardLocalSystemClockCore& m_local_system_clock;
    StandardUserSystemClockCore& m_user_system_clock;
    StandardNetworkSystemClockCore& m_network_system_clock;
    TimeZone& m_time_zone;
    EphemeralNetworkSystemClockCore& m_ephemeral_network_clock;
    SharedMemory& m_shared_memory;
};

}

namespace Core {
class System;
}

namespace Service::PSC::Time {

class SteadyClock final : public ServiceFramework<SteadyClock> {
public:
    explicit SteadyClock(Core::System& system, std::shared_ptr<TimeManager> manager,
                         bool can_write_steady_clock, bool can_write_uninitialized_clock);

    ~SteadyClock() override = default;

    Result GetCurrentTimePoint(Out<SteadyClockTimePoint> out_time_point);
    Result GetTestOffset(Out<s64> out_test_offset);
    Result SetTestOffset(s64 test_offset);
    Result GetRtcValue(Out<s64> out_rtc_value);
    Result IsRtcResetDetected(Out<bool> out_is_detected);
    Result GetSetupResultValue(Out<Result> out_result);
    Result GetInternalOffset(Out<s64> out_internal_offset);

private:
    StandardSteadyClockCore& m_clock_core;
    bool m_can_write_steady_clock;
    bool m_can_write_uninitialized_clock;
};

}

namespace Core {
class System;
}

namespace Service::PSC::Time {

class SystemClock final : public ServiceFramework<SystemClock> {
public:
    explicit SystemClock(Core::System& system, SystemClockCore& system_clock_core, bool can_write_clock, bool can_write_uninitialized_clock);
    ~SystemClock() override = default;

    Result GetCurrentTime(Out<s64> out_time);
    Result SetCurrentTime(s64 time);
    Result GetSystemClockContext(Out<SystemClockContext> out_context);
    Result SetSystemClockContext(const SystemClockContext& context);
    Result GetOperationEventReadableHandle(OutCopyHandle<Kernel::KReadableEvent> out_event);

private:
    SystemClockCore& m_clock_core;
    bool m_can_write_clock;
    bool m_can_write_uninitialized_clock;
    std::unique_ptr<OperationEvent> m_operation_event{};
};

}

namespace Core {
class System;
}

namespace Tz {
struct Rule;
}

namespace Service::PSC::Time {

class TimeZoneService final : public ServiceFramework<TimeZoneService> {
    using InRule = InLargeData<Tz::Rule, BufferAttr_HipcMapAlias>;
    using OutRule = OutLargeData<Tz::Rule, BufferAttr_HipcMapAlias>;

public:
    explicit TimeZoneService(Core::System& system, StandardSteadyClockCore& clock_core,
                             TimeZone& time_zone, bool can_write_timezone_device_location);

    ~TimeZoneService() override = default;

    Result GetDeviceLocationName(Out<LocationName> out_location_name);
    Result SetDeviceLocationName(const LocationName& location_name);
    Result GetTotalLocationNameCount(Out<u32> out_count);
    Result LoadLocationNameList(Out<u32> out_count,
                                OutArray<LocationName, BufferAttr_HipcMapAlias> out_names,
                                u32 index);
    Result LoadTimeZoneRule(OutRule out_rule, const LocationName& location_name);
    Result GetTimeZoneRuleVersion(Out<RuleVersion> out_rule_version);
    Result GetDeviceLocationNameAndUpdatedTime(Out<LocationName> location_name,
                                               Out<SteadyClockTimePoint> out_time_point);
    Result SetDeviceLocationNameWithTimeZoneRule(const LocationName& location_name,
                                                 InBuffer<BufferAttr_HipcAutoSelect> binary);
    Result ParseTimeZoneBinary(OutRule out_rule, InBuffer<BufferAttr_HipcAutoSelect> binary);
    Result GetDeviceLocationNameOperationEventReadableHandle(
        OutCopyHandle<Kernel::KReadableEvent> out_event);
    Result ToCalendarTime(Out<CalendarTime> out_calendar_time,
                          Out<CalendarAdditionalInfo> out_additional_info, s64 time, InRule rule);
    Result ToCalendarTimeWithMyRule(Out<CalendarTime> out_calendar_time,
                                    Out<CalendarAdditionalInfo> out_additional_info, s64 time);
    Result ToPosixTime(Out<u32> out_count, OutArray<s64, BufferAttr_HipcPointer> out_times,
                       const CalendarTime& calendar_time, InRule rule);
    Result ToPosixTimeWithMyRule(Out<u32> out_count,
                                 OutArray<s64, BufferAttr_HipcPointer> out_times,
                                 const CalendarTime& calendar_time);

private:
    StandardSteadyClockCore& m_clock_core;
    TimeZone& m_time_zone;
    bool m_can_write_timezone_device_location;
};

}
