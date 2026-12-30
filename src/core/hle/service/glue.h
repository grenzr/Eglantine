// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

#pragma once

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "common/common_types.h"
#include "common/uuid.h"
#include "core/file_sys/romfs_factory.h"
#include "core/file_sys/vfs/vfs_types.h"
#include "core/hle/kernel/k_event.h"
#include "core/hle/result.h"
#include "core/hle/service/cmif_types.h"
#include "core/hle/service/ipc_helpers.h"
#include "core/hle/service/kernel_helpers.h"
#include "core/hle/service/psc.h"
#include "core/hle/service/server_manager.h"
#include "core/hle/service/service.h"

namespace Service::Glue {

class ARPManager;
class IRegistrar;

class ARP_R final : public ServiceFramework<ARP_R> {
public:
    explicit ARP_R(Core::System& system_, const ARPManager& manager_);
    ~ARP_R() override;

private:
    void GetApplicationLaunchProperty(HLERequestContext& ctx);
    void GetApplicationLaunchPropertyWithApplicationId(HLERequestContext& ctx);
    void GetApplicationControlProperty(HLERequestContext& ctx);
    void GetApplicationControlPropertyWithApplicationId(HLERequestContext& ctx);

    const ARPManager& manager;
};

class ARP_W final : public ServiceFramework<ARP_W> {
public:
    explicit ARP_W(Core::System& system_, ARPManager& manager_);
    ~ARP_W() override;

private:
    void AcquireRegistrar(HLERequestContext& ctx);
    void UnregisterApplicationInstance(HLERequestContext& ctx);

    ARPManager& manager;
    std::shared_ptr<IRegistrar> registrar;
};

}

namespace Core {
class System;
}

namespace Service::Glue {

class BGTC_T final : public ServiceFramework<BGTC_T> {
public:
    explicit BGTC_T(Core::System& system_);
    ~BGTC_T() override;

    void OpenTaskService(HLERequestContext& ctx);
};

class ITaskService final : public ServiceFramework<ITaskService> {
public:
    explicit ITaskService(Core::System& system_);
    ~ITaskService() override;
};

class BGTC_SC final : public ServiceFramework<BGTC_SC> {
public:
    explicit BGTC_SC(Core::System& system_);
    ~BGTC_SC() override;
};

}

namespace Core {
class System;
}

namespace Service::Glue {

class ECTX_W final : public ServiceFramework<ECTX_W> {
public:
    explicit ECTX_W(Core::System& system_);
    ~ECTX_W() override;
};

class ECTX_R final : public ServiceFramework<ECTX_R> {
public:
    explicit ECTX_R(Core::System& system_);
    ~ECTX_R() override;
};

class ECTX_AW final : public ServiceFramework<ECTX_AW> {
public:
    explicit ECTX_AW(Core::System& system_);
    ~ECTX_AW() override;

private:
    void CreateContextRegistrar(HLERequestContext& ctx);
};

}

namespace Service::Glue {

#include "core/hle/results/glue.inc"

}

namespace Core {
class System;
}

namespace Service::Glue {

void LoopProcess(Core::System& system);

}

namespace Service::Glue {

struct ApplicationLaunchProperty {
    u64 title_id;
    u32 version;
    FileSys::StorageId base_game_storage_id;
    FileSys::StorageId update_storage_id;
    u8 program_index;
    u8 reserved;
};
static_assert(sizeof(ApplicationLaunchProperty) == 0x10,
              "ApplicationLaunchProperty has incorrect size.");

class ARPManager {
public:
    ARPManager();
    ~ARPManager();

    Result GetLaunchProperty(ApplicationLaunchProperty* out_launch_property, u64 title_id) const;

    Result GetControlProperty(std::vector<u8>* out_control_property, u64 title_id) const;

    Result Register(u64 title_id, ApplicationLaunchProperty launch, std::vector<u8> control);

    Result Unregister(u64 title_id);

    void ResetAll();

private:
    struct MapEntry;
    std::map<u64, MapEntry> entries;
};

}

namespace Core {
class System;
}

namespace Service::Glue {

using AlarmSettingId = u16;
static_assert(sizeof(AlarmSettingId) == 0x2, "AlarmSettingId is an invalid size");

using ApplicationParameter = std::array<u8, 0x400>;
static_assert(sizeof(ApplicationParameter) == 0x400, "ApplicationParameter is an invalid size");

struct DailyAlarmSetting {
    s8 hour;
    s8 minute;
};
static_assert(sizeof(DailyAlarmSetting) == 0x2, "DailyAlarmSetting is an invalid size");

struct WeeklyScheduleAlarmSetting {
    INSERT_PADDING_BYTES_NOINIT(0xA);
    std::array<DailyAlarmSetting, 0x7> day_of_week;
};
static_assert(sizeof(WeeklyScheduleAlarmSetting) == 0x18,
              "WeeklyScheduleAlarmSetting is an invalid size");

struct AlarmSetting {
    AlarmSettingId alarm_setting_id;
    u8 kind;
    u8 muted;
    INSERT_PADDING_BYTES_NOINIT(0x4);
    Common::UUID account_id;
    u64 application_id;
    INSERT_PADDING_BYTES_NOINIT(0x8);
    WeeklyScheduleAlarmSetting schedule;
};
static_assert(sizeof(AlarmSetting) == 0x40, "AlarmSetting is an invalid size");

enum class NotificationChannel : u8 {
    Unknown0 = 0,
};

struct NotificationPresentationSetting {
    INSERT_PADDING_BYTES_NOINIT(0x10);
};
static_assert(sizeof(NotificationPresentationSetting) == 0x10,
              "NotificationPresentationSetting is an invalid size");

class NotificationServiceImpl {
public:
    Result RegisterAlarmSetting(AlarmSettingId* out_alarm_setting_id,
                                const AlarmSetting& alarm_setting,
                                std::span<const u8> application_parameter);
    Result UpdateAlarmSetting(const AlarmSetting& alarm_setting,
                              std::span<const u8> application_parameter);
    Result ListAlarmSettings(s32* out_count, std::span<AlarmSetting> out_alarms);
    Result LoadApplicationParameter(u32* out_size, std::span<u8> out_application_parameter,
                                    AlarmSettingId alarm_setting_id);
    Result DeleteAlarmSetting(AlarmSettingId alarm_setting_id);
    Result Initialize(u64 aruid);

private:
    std::vector<AlarmSetting>::iterator GetAlarmFromId(AlarmSettingId alarm_setting_id);
    std::vector<AlarmSetting> alarms{};
    AlarmSettingId last_alarm_setting_id{};
};

class INotificationServicesForApplication final
    : public ServiceFramework<INotificationServicesForApplication> {
public:
    explicit INotificationServicesForApplication(Core::System& system_);
    ~INotificationServicesForApplication() override;

private:
    Result RegisterAlarmSetting(Out<AlarmSettingId> out_alarm_setting_id,
                                InLargeData<AlarmSetting, BufferAttr_HipcMapAlias> alarm_setting,
                                InBuffer<BufferAttr_HipcMapAlias> application_parameter);
    Result UpdateAlarmSetting(InLargeData<AlarmSetting, BufferAttr_HipcMapAlias> alarm_setting,
                              InBuffer<BufferAttr_HipcMapAlias> application_parameter);
    Result ListAlarmSettings(Out<s32> out_count,
                             OutArray<AlarmSetting, BufferAttr_HipcMapAlias> out_alarms);
    Result LoadApplicationParameter(Out<u32> out_size,
                                    OutBuffer<BufferAttr_HipcMapAlias> out_application_parameter,
                                    AlarmSettingId alarm_setting_id);
    Result DeleteAlarmSetting(AlarmSettingId alarm_setting_id);
    Result Initialize(ClientAppletResourceUserId aruid);

    NotificationServiceImpl impl;
};

class INotificationSystemEventAccessor;

class INotificationServices final : public ServiceFramework<INotificationServices> {
public:
    explicit INotificationServices(Core::System& system_);
    ~INotificationServices() override;

private:
    Result RegisterAlarmSetting(Out<AlarmSettingId> out_alarm_setting_id,
                                InLargeData<AlarmSetting, BufferAttr_HipcMapAlias> alarm_setting,
                                InBuffer<BufferAttr_HipcMapAlias> application_parameter);
    Result UpdateAlarmSetting(InLargeData<AlarmSetting, BufferAttr_HipcMapAlias> alarm_setting,
                              InBuffer<BufferAttr_HipcMapAlias> application_parameter);
    Result ListAlarmSettings(Out<s32> out_count,
                             OutArray<AlarmSetting, BufferAttr_HipcMapAlias> out_alarms);
    Result LoadApplicationParameter(Out<u32> out_size,
                                    OutBuffer<BufferAttr_HipcMapAlias> out_application_parameter,
                                    AlarmSettingId alarm_setting_id);
    Result DeleteAlarmSetting(AlarmSettingId alarm_setting_id);
    Result Initialize(ClientAppletResourceUserId aruid);
    Result OpenNotificationSystemEventAccessor(Out<SharedPointer<INotificationSystemEventAccessor>>
                                                   out_notification_system_event_accessor);
    Result GetNotificationPresentationSetting(
        Out<NotificationPresentationSetting> out_notification_presentation_setting,
        NotificationChannel notification_channel);

    NotificationServiceImpl impl;
};
}

namespace Core {
class System;
}

namespace Service::PSC::Time {
class ServiceManager;
}

namespace Service::Glue::Time {
class StandardSteadyClockResource;

class AlarmWorker {
public:
    explicit AlarmWorker(Core::System& system, StandardSteadyClockResource& steady_clock_resource);
    ~AlarmWorker();

    void Initialize(std::shared_ptr<Service::PSC::Time::ServiceManager> time_m);

    Kernel::KReadableEvent& GetEvent() {
        return *m_event;
    }

    Kernel::KEvent& GetTimerEvent() {
        return *m_timer_event;
    }

    void OnPowerStateChanged();

private:
    bool GetClosestAlarmInfo(Service::PSC::Time::AlarmInfo& out_alarm_info, s64& out_time);
    Result AttachToClosestAlarmEvent();

    Core::System& m_system;
    KernelHelpers::ServiceContext m_ctx;
    std::shared_ptr<Service::PSC::Time::ServiceManager> m_time_m;

    Kernel::KReadableEvent* m_event{};
    Kernel::KEvent* m_timer_event{};
    std::shared_ptr<Core::Timing::EventType> m_timer_timing_event;
    StandardSteadyClockResource& m_steady_clock_resource;
};

}

namespace Service::PSC::Time {
class SystemClock;
class TimeZoneService;
}

namespace Service::Glue::Time {

class FileTimestampWorker {
public:
    FileTimestampWorker() = default;

    void SetFilesystemPosixTime();

    std::shared_ptr<Service::PSC::Time::SystemClock> m_system_clock{};
    std::shared_ptr<Service::PSC::Time::TimeZoneService> m_time_zone{};
    bool m_initialized{};
};

}

namespace Core {
class System;
}

namespace Service::Glue::Time {
class StandardSteadyClockResource {
public:
    StandardSteadyClockResource(Core::System& system);

    void Initialize(Common::UUID* out_source_id, Common::UUID* external_source_id);

    s64 GetTime() const {
        return m_time;
    }

    bool GetResetDetected();
    Result SetCurrentTime();
    Result GetRtcTimeInSeconds(s64& out_time);
    void UpdateTime();

private:
    Core::System& m_system;

    std::mutex m_mutex;
    Service::PSC::Time::ClockSourceId m_clock_source_id{};
    s64 m_time{};
    Result m_set_time_result;
    bool m_rtc_reset;
};
}

namespace Core {
class System;
}

namespace Service::Glue::Time {

class TimeZoneBinary {
public:
    explicit TimeZoneBinary(Core::System& system_)
        : time_zone_scratch_space(0x2800, 0), system{system_} {}

    Result Mount();
    bool IsValid(const Service::PSC::Time::LocationName& name);
    u32 GetTimeZoneCount();
    Result GetTimeZoneVersion(Service::PSC::Time::RuleVersion& out_rule_version);
    Result GetTimeZoneRule(std::span<const u8>& out_rule, size_t& out_rule_size,
                           const Service::PSC::Time::LocationName& name);
    Result GetTimeZoneLocationList(u32& out_count,
                                   std::span<Service::PSC::Time::LocationName> out_names,
                                   size_t max_names, u32 index);

private:
    void Reset();
    Result Read(size_t& out_read_size, std::span<u8> out_buffer, size_t out_buffer_size,
                std::string_view path);
    void GetListPath(std::string& out_path);
    void GetVersionPath(std::string& out_path);
    void GetTimeZonePath(std::string& out_path, const Service::PSC::Time::LocationName& name);

    FileSys::VirtualDir time_zone_binary_romfs{};
    Result time_zone_binary_mount_result{ResultUnknown};
    std::vector<u8> time_zone_scratch_space;

    Core::System& system;
};

}

namespace Service::Glue::Time {
class AlarmWorker;

class PmStateChangeHandler {
public:
    explicit PmStateChangeHandler(AlarmWorker& alarm_worker);

    AlarmWorker& m_alarm_worker;
    s32 m_priority{};
};
}

namespace Service::Set {
class ISystemSettingsServer;
}

namespace Service::PSC::Time {
class StaticService;
class SystemClock;
}

namespace Service::Glue::Time {
class FileTimestampWorker;
class StandardSteadyClockResource;

class TimeWorker {
public:
    explicit TimeWorker(Core::System& system, StandardSteadyClockResource& steady_clock_resource,
                        FileTimestampWorker& file_timestamp_worker);
    ~TimeWorker();

    void Initialize(std::shared_ptr<Service::PSC::Time::StaticService> time_sm,
                    std::shared_ptr<Service::Set::ISystemSettingsServer> set_sys);

    void StartThread();

private:
    template <typename T>
    T GetSettingsItemValue(const std::string& category, const std::string& name);

    void ThreadFunc(std::stop_token stop_token);

    Core::System& m_system;
    KernelHelpers::ServiceContext m_ctx;
    std::shared_ptr<Service::Set::ISystemSettingsServer> m_set_sys;

    std::jthread m_thread;
    Kernel::KEvent* m_event{};
    std::shared_ptr<Service::PSC::Time::ServiceManager> m_time_m;
    std::shared_ptr<Service::PSC::Time::StaticService> m_time_sm;
    std::shared_ptr<Service::PSC::Time::SystemClock> m_network_clock;
    std::shared_ptr<Service::PSC::Time::SystemClock> m_local_clock;
    std::shared_ptr<Service::PSC::Time::SystemClock> m_ephemeral_clock;
    StandardSteadyClockResource& m_steady_clock_resource;
    FileTimestampWorker& m_file_timestamp_worker;
    Kernel::KReadableEvent* m_local_clock_event{};
    Kernel::KReadableEvent* m_network_clock_event{};
    Kernel::KReadableEvent* m_ephemeral_clock_event{};
    Kernel::KReadableEvent* m_standard_user_auto_correct_clock_event{};
    Kernel::KEvent* m_timer_steady_clock{};
    std::shared_ptr<Core::Timing::EventType> m_timer_steady_clock_timing_event;
    Kernel::KEvent* m_timer_file_system{};
    std::shared_ptr<Core::Timing::EventType> m_timer_file_system_timing_event;
    AlarmWorker m_alarm_worker;
    PmStateChangeHandler m_pm_state_change_handler;

    bool m_ig_report_network_clock_context_set{};
    Service::PSC::Time::SystemClockContext m_report_network_clock_context{};
    bool m_ig_report_ephemeral_clock_context_set{};
    Service::PSC::Time::SystemClockContext m_report_ephemeral_clock_context{};
};

}

namespace Core {
class System;
}

namespace Service::PSC::Time {
class ServiceManager;
class StaticService;
}

namespace Service::Glue::Time {
class TimeManager {
public:
    explicit TimeManager(Core::System& system);
    ~TimeManager() = default;

    std::shared_ptr<Service::Set::ISystemSettingsServer> m_set_sys;

    std::shared_ptr<Service::PSC::Time::ServiceManager> m_time_m{};
    std::shared_ptr<Service::PSC::Time::StaticService> m_time_sm{};
    StandardSteadyClockResource m_steady_clock_resource;
    FileTimestampWorker m_file_timestamp_worker;
    TimeZoneBinary m_time_zone_binary;
    TimeWorker m_worker;

private:
    Result SetupStandardSteadyClockCore();
    Result SetupTimeZoneServiceCore();
};
}

namespace Core {
class System;
}

namespace Tz {
struct Rule;
}

namespace Service::Set {
class ISystemSettingsServer;
}

namespace Service::PSC::Time {
class TimeZoneService;
}

namespace Service::Glue::Time {
class FileTimestampWorker;
class TimeZoneBinary;

class TimeZoneService final : public ServiceFramework<TimeZoneService> {
    using InRule = InLargeData<Tz::Rule, BufferAttr_HipcMapAlias>;
    using OutRule = OutLargeData<Tz::Rule, BufferAttr_HipcMapAlias>;

public:
    explicit TimeZoneService(
        Core::System& system, FileTimestampWorker& file_timestamp_worker,
        bool can_write_timezone_device_location, TimeZoneBinary& time_zone_binary,
        std::shared_ptr<Service::PSC::Time::TimeZoneService> time_zone_service);

    ~TimeZoneService() override;

    Result GetDeviceLocationName(Out<Service::PSC::Time::LocationName> out_location_name);
    Result SetDeviceLocationName(const Service::PSC::Time::LocationName& location_name);
    Result GetTotalLocationNameCount(Out<u32> out_count);
    Result LoadLocationNameList(
        Out<u32> out_count,
        OutArray<Service::PSC::Time::LocationName, BufferAttr_HipcMapAlias> out_names, u32 index);
    Result LoadTimeZoneRule(OutRule out_rule,
                            const Service::PSC::Time::LocationName& location_name);
    Result GetTimeZoneRuleVersion(Out<Service::PSC::Time::RuleVersion> out_rule_version);
    Result GetDeviceLocationNameAndUpdatedTime(
        Out<Service::PSC::Time::LocationName> location_name,
        Out<Service::PSC::Time::SteadyClockTimePoint> out_time_point);
    Result SetDeviceLocationNameWithTimeZoneRule(
        const Service::PSC::Time::LocationName& location_name,
        InBuffer<BufferAttr_HipcAutoSelect> binary);
    Result ParseTimeZoneBinary(OutRule out_rule, InBuffer<BufferAttr_HipcAutoSelect> binary);
    Result GetDeviceLocationNameOperationEventReadableHandle(
        OutCopyHandle<Kernel::KReadableEvent> out_event);
    Result ToCalendarTime(Out<Service::PSC::Time::CalendarTime> out_calendar_time,
                          Out<Service::PSC::Time::CalendarAdditionalInfo> out_additional_info,
                          s64 time, InRule rule);
    Result ToCalendarTimeWithMyRule(
        Out<Service::PSC::Time::CalendarTime> out_calendar_time,
        Out<Service::PSC::Time::CalendarAdditionalInfo> out_additional_info, s64 time);
    Result ToPosixTime(Out<u32> out_count, OutArray<s64, BufferAttr_HipcPointer> out_times,
                       const Service::PSC::Time::CalendarTime& calendar_time, InRule rule);
    Result ToPosixTimeWithMyRule(Out<u32> out_count,
                                 OutArray<s64, BufferAttr_HipcPointer> out_times,
                                 const Service::PSC::Time::CalendarTime& calendar_time);

private:
    std::shared_ptr<Service::Set::ISystemSettingsServer> m_set_sys;
    bool m_can_write_timezone_device_location;
    FileTimestampWorker& m_file_timestamp_worker;
    std::shared_ptr<Service::PSC::Time::TimeZoneService> m_wrapped_service;
    std::mutex m_mutex;
    bool operation_event_initialized{};
    Service::PSC::Time::OperationEvent m_operation_event;
    TimeZoneBinary& m_time_zone_binary;

    std::mutex m_list_mutex;
    Common::IntrusiveListBaseTraits<Service::PSC::Time::OperationEvent>::ListType m_list_nodes{};
};

}

namespace Core {
class System;
}

namespace Service::Set {
class ISystemSettingsServer;
}

namespace Service::PSC::Time {
class StaticService;
class SystemClock;
class SteadyClock;
class TimeZoneService;
class ServiceManager;
}

namespace Service::Glue::Time {
class FileTimestampWorker;
class StandardSteadyClockResource;

class StaticService final : public ServiceFramework<StaticService> {
    using InClockSnapshot = InLargeData<Service::PSC::Time::ClockSnapshot, BufferAttr_HipcPointer>;
    using OutClockSnapshot =
        OutLargeData<Service::PSC::Time::ClockSnapshot, BufferAttr_HipcPointer>;

public:
    explicit StaticService(Core::System& system,
                           Service::PSC::Time::StaticServiceSetupInfo setup_info,
                           std::shared_ptr<TimeManager> time, const char* name);

    ~StaticService() override = default;

    Result GetStandardUserSystemClock(OutInterface<Service::PSC::Time::SystemClock> out_service);
    Result GetStandardNetworkSystemClock(OutInterface<Service::PSC::Time::SystemClock> out_service);
    Result GetStandardSteadyClock(OutInterface<Service::PSC::Time::SteadyClock> out_service);
    Result GetTimeZoneService(OutInterface<TimeZoneService> out_service);
    Result GetStandardLocalSystemClock(OutInterface<Service::PSC::Time::SystemClock> out_service);
    Result GetEphemeralNetworkSystemClock(
        OutInterface<Service::PSC::Time::SystemClock> out_service);
    Result GetSharedMemoryNativeHandle(OutCopyHandle<Kernel::KSharedMemory> out_shared_memory);
    Result SetStandardSteadyClockInternalOffset(s64 offset_ns);
    Result GetStandardSteadyClockRtcValue(Out<s64> out_rtc_value);
    Result IsStandardUserSystemClockAutomaticCorrectionEnabled(Out<bool> out_is_enabled);
    Result SetStandardUserSystemClockAutomaticCorrectionEnabled(bool automatic_correction);
    Result GetStandardUserSystemClockInitialYear(Out<s32> out_year);
    Result IsStandardNetworkSystemClockAccuracySufficient(Out<bool> out_is_sufficient);
    Result GetStandardUserSystemClockAutomaticCorrectionUpdatedTime(
        Out<Service::PSC::Time::SteadyClockTimePoint> out_time_point);
    Result CalculateMonotonicSystemClockBaseTimePoint(
        Out<s64> out_time, const Service::PSC::Time::SystemClockContext& context);
    Result GetClockSnapshot(OutClockSnapshot out_snapshot, Service::PSC::Time::TimeType type);
    Result GetClockSnapshotFromSystemClockContext(
        Service::PSC::Time::TimeType type, OutClockSnapshot out_snapshot,
        const Service::PSC::Time::SystemClockContext& user_context,
        const Service::PSC::Time::SystemClockContext& network_context);
    Result CalculateStandardUserSystemClockDifferenceByUser(Out<s64> out_difference,
                                                            InClockSnapshot a, InClockSnapshot b);
    Result CalculateSpanBetween(Out<s64> out_time, InClockSnapshot a, InClockSnapshot b);

private:
    Core::System& m_system;

    std::shared_ptr<Service::Set::ISystemSettingsServer> m_set_sys;
    std::shared_ptr<Service::PSC::Time::ServiceManager> m_time_m;
    std::shared_ptr<Service::PSC::Time::StaticService> m_wrapped_service;

    Service::PSC::Time::StaticServiceSetupInfo m_setup_info;
    std::shared_ptr<Service::PSC::Time::StaticService> m_time_sm;
    std::shared_ptr<Service::PSC::Time::TimeZoneService> m_time_zone;
    FileTimestampWorker& m_file_timestamp_worker;
    StandardSteadyClockResource& m_standard_steady_clock_resource;
    TimeZoneBinary& m_time_zone_binary;
};
}
