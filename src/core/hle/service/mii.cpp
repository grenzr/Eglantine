// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-FileCopyrightText: Ryujinx Team and Contributors
// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later AND MIT

#include <memory>

#include "common/assert.h"
#include "common/fs/file.h"
#include "common/fs/fs.h"
#include "common/fs/path_util.h"
#include "common/logging.h"
#include "common/string_util.h"
#include "core/hle/service/cmif_serialization.h"
#include "core/hle/service/ipc_helpers.h"
#include "core/hle/service/mii.h"
#include "core/hle/service/server_manager.h"
#include "core/hle/service/set.h"
#include "core/hle/service/sm.h"
#include "core/hle/service/xspe/mii.h"

namespace Service::Mii {

class IDatabaseService final : public ServiceFramework<IDatabaseService> {
public:
    explicit IDatabaseService(Core::System& system_, std::shared_ptr<MiiManager> mii_manager,
                              bool is_system_)
        : ServiceFramework{system_, "IDatabaseService"}, manager{mii_manager}, is_system{
                                                                                   is_system_} {
        // clang-format off
        static const HandlerBinding functions[] = {
            {0, D<&IDatabaseService::IsUpdated>},
            {1, D<&IDatabaseService::IsFullDatabase>},
            {2, D<&IDatabaseService::GetCount>},
            {3, D<&IDatabaseService::Get>},
            {4, D<&IDatabaseService::Get1>},
            {5, D<&IDatabaseService::UpdateLatest>},
            {6, D<&IDatabaseService::BuildRandom>},
            {7, D<&IDatabaseService::BuildDefault>},
            {8, D<&IDatabaseService::Get2>},
            {9, D<&IDatabaseService::Get3>},
            {10, D<&IDatabaseService::UpdateLatest1>},
            {11, D<&IDatabaseService::FindIndex>},
            {12, D<&IDatabaseService::Move>},
            {13, D<&IDatabaseService::AddOrReplace>},
            {14, D<&IDatabaseService::Delete>},
            {15, D<&IDatabaseService::DestroyFile>},
            {16, D<&IDatabaseService::DeleteFile>},
            {17, D<&IDatabaseService::Format>},
            {18, &IDatabaseService::StubReplyZeroed},
            {19, &IDatabaseService::StubReplyZeroed},
            {20, D<&IDatabaseService::IsBrokenDatabaseWithClearFlag>},
            {21, D<&IDatabaseService::GetIndex>},
            {22, D<&IDatabaseService::SetInterfaceVersion>},
            {23, D<&IDatabaseService::Convert>},
            {24, D<&IDatabaseService::ConvertCoreDataToCharInfo>},
            {25, D<&IDatabaseService::ConvertCharInfoToCoreData>},
            {26, D<&IDatabaseService::Append>},
            {27, &IDatabaseService::StubReplyZeroed},
            {28, &IDatabaseService::StubReplyZeroed},
        };
        // clang-format on

        RegisterHandlers(Xspe::nn::mii::detail::IDatabaseService, functions);

        m_set_sys = system.ServiceManager().GetService<Service::Set::ISystemSettingsServer>(
            "set:sys", true);
        manager->Initialize(metadata);
    }

private:
    Result IsUpdated(Out<bool> out_is_updated, SourceFlag source_flag) {
        LOG_DEBUG(Service_Mii, "called with source_flag={}", source_flag);

        *out_is_updated = manager->IsUpdated(metadata, source_flag);

        R_SUCCEED();
    }

    Result IsFullDatabase(Out<bool> out_is_full_database) {
        LOG_DEBUG(Service_Mii, "called");

        *out_is_full_database = manager->IsFullDatabase();

        R_SUCCEED();
    }

    Result GetCount(Out<u32> out_mii_count, SourceFlag source_flag) {
        *out_mii_count = manager->GetCount(metadata, source_flag);

        LOG_DEBUG(Service_Mii, "called with source_flag={}, mii_count={}", source_flag,
                  *out_mii_count);

        R_SUCCEED();
    }

    Result Get(Out<u32> out_mii_count, SourceFlag source_flag,
               OutArray<CharInfoElement, BufferAttr_HipcMapAlias> char_info_element_buffer) {
        const auto result =
            manager->Get(metadata, char_info_element_buffer, *out_mii_count, source_flag);

        LOG_INFO(Service_Mii, "called with source_flag={}, mii_count={}", source_flag,
                 *out_mii_count);

        R_RETURN(result);
    }

    Result Get1(Out<u32> out_mii_count, SourceFlag source_flag,
                OutArray<CharInfo, BufferAttr_HipcMapAlias> char_info_buffer) {
        const auto result = manager->Get(metadata, char_info_buffer, *out_mii_count, source_flag);

        LOG_INFO(Service_Mii, "called with source_flag={}, mii_count={}", source_flag,
                 *out_mii_count);

        R_RETURN(result);
    }

    Result UpdateLatest(Out<CharInfo> out_char_info, const CharInfo& char_info,
                        SourceFlag source_flag) {
        LOG_INFO(Service_Mii, "called with source_flag={}", source_flag);

        R_RETURN(manager->UpdateLatest(metadata, *out_char_info, char_info, source_flag));
    }

    Result BuildRandom(Out<CharInfo> out_char_info, u32 age, u32 gender, u32 race) {
        LOG_DEBUG(Service_Mii, "called with age={}, gender={}, race={}", age, gender, race);

        R_UNLESS(age <= static_cast<u32>(Age::All), ResultInvalidArgument);
        R_UNLESS(gender <= static_cast<u32>(Gender::All), ResultInvalidArgument);
        R_UNLESS(race <= static_cast<u32>(Race::All), ResultInvalidArgument);

        manager->BuildRandom(*out_char_info, static_cast<Age>(age), static_cast<Gender>(gender),
                             static_cast<Race>(race));

        R_SUCCEED();
    }

    Result BuildDefault(Out<CharInfo> out_char_info, s32 index) {
        LOG_DEBUG(Service_Mii, "called with index={}", index);
        R_UNLESS(index < static_cast<s32>(RawData::DefaultMii.size()), ResultInvalidArgument);

        manager->BuildDefault(*out_char_info, index);

        R_SUCCEED();
    }

    Result Get2(Out<u32> out_mii_count, SourceFlag source_flag,
                OutArray<StoreDataElement, BufferAttr_HipcMapAlias> store_data_element_buffer) {
        const auto result =
            manager->Get(metadata, store_data_element_buffer, *out_mii_count, source_flag);

        LOG_INFO(Service_Mii, "called with source_flag={}, mii_count={}", source_flag,
                 *out_mii_count);

        R_RETURN(result);
    }

    Result Get3(Out<u32> out_mii_count, SourceFlag source_flag,
                OutArray<StoreData, BufferAttr_HipcMapAlias> store_data_buffer) {
        const auto result = manager->Get(metadata, store_data_buffer, *out_mii_count, source_flag);

        LOG_INFO(Service_Mii, "called with source_flag={}, mii_count={}", source_flag,
                 *out_mii_count);

        R_RETURN(result);
    }

    Result UpdateLatest1(Out<StoreData> out_store_data, const StoreData& store_data,
                         SourceFlag source_flag) {
        LOG_INFO(Service_Mii, "called with source_flag={}", source_flag);
        R_UNLESS(is_system, ResultPermissionDenied);

        R_RETURN(manager->UpdateLatest(metadata, *out_store_data, store_data, source_flag));
    }

    Result FindIndex(Out<s32> out_index, Common::UUID create_id, bool is_special) {
        LOG_INFO(Service_Mii, "called with create_id={}, is_special={}",
                 create_id.FormattedString(), is_special);

        *out_index = manager->FindIndex(create_id, is_special);

        R_SUCCEED();
    }

    Result Move(Common::UUID create_id, s32 new_index) {
        LOG_INFO(Service_Mii, "called with create_id={}, new_index={}", create_id.FormattedString(),
                 new_index);
        R_UNLESS(is_system, ResultPermissionDenied);

        const u32 count = manager->GetCount(metadata, SourceFlag::Database);

        R_UNLESS(new_index >= 0 && new_index < static_cast<s32>(count), ResultInvalidArgument);

        R_RETURN(manager->Move(metadata, new_index, create_id));
    }

    Result AddOrReplace(const StoreData& store_data) {
        LOG_INFO(Service_Mii, "called");
        R_UNLESS(is_system, ResultPermissionDenied);

        const auto result = manager->AddOrReplace(metadata, store_data);

        R_RETURN(result);
    }

    Result Delete(Common::UUID create_id) {
        LOG_INFO(Service_Mii, "called, create_id={}", create_id.FormattedString());
        R_UNLESS(is_system, ResultPermissionDenied);

        R_RETURN(manager->Delete(metadata, create_id));
    }

    Result DestroyFile() {
        bool is_db_test_mode_enabled{};
        m_set_sys->GetSettingsItemValueImpl(is_db_test_mode_enabled, "mii",
                                            "is_db_test_mode_enabled");

        LOG_INFO(Service_Mii, "called is_db_test_mode_enabled={}", is_db_test_mode_enabled);
        R_UNLESS(is_db_test_mode_enabled, ResultTestModeOnly);

        R_RETURN(manager->DestroyFile(metadata));
    }

    Result DeleteFile() {
        bool is_db_test_mode_enabled{};
        m_set_sys->GetSettingsItemValueImpl(is_db_test_mode_enabled, "mii",
                                            "is_db_test_mode_enabled");

        LOG_INFO(Service_Mii, "called is_db_test_mode_enabled={}", is_db_test_mode_enabled);
        R_UNLESS(is_db_test_mode_enabled, ResultTestModeOnly);

        R_RETURN(manager->DeleteFile());
    }

    Result Format() {
        bool is_db_test_mode_enabled{};
        m_set_sys->GetSettingsItemValueImpl(is_db_test_mode_enabled, "mii",
                                            "is_db_test_mode_enabled");

        LOG_INFO(Service_Mii, "called is_db_test_mode_enabled={}", is_db_test_mode_enabled);
        R_UNLESS(is_db_test_mode_enabled, ResultTestModeOnly);

        R_RETURN(manager->Format(metadata));
    }

    Result IsBrokenDatabaseWithClearFlag(Out<bool> out_is_broken_with_clear_flag) {
        LOG_DEBUG(Service_Mii, "called");
        R_UNLESS(is_system, ResultPermissionDenied);

        *out_is_broken_with_clear_flag = manager->IsBrokenWithClearFlag(metadata);

        R_SUCCEED();
    }

    Result GetIndex(Out<s32> out_index, const CharInfo& char_info) {
        LOG_DEBUG(Service_Mii, "called");

        R_RETURN(manager->GetIndex(metadata, char_info, *out_index));
    }

    Result SetInterfaceVersion(u32 interface_version) {
        LOG_INFO(Service_Mii, "called, interface_version={:08X}", interface_version);

        manager->SetInterfaceVersion(metadata, interface_version);

        R_SUCCEED();
    }

    Result Convert(Out<CharInfo> out_char_info, const Ver3StoreData& mii_v3) {
        LOG_INFO(Service_Mii, "called");

        R_RETURN(manager->ConvertV3ToCharInfo(*out_char_info, mii_v3));
    }

    Result ConvertCoreDataToCharInfo(Out<CharInfo> out_char_info, const CoreData& core_data) {
        LOG_INFO(Service_Mii, "called");

        R_RETURN(manager->ConvertCoreDataToCharInfo(*out_char_info, core_data));
    }

    Result ConvertCharInfoToCoreData(Out<CoreData> out_core_data, const CharInfo& char_info) {
        LOG_INFO(Service_Mii, "called");

        R_RETURN(manager->ConvertCharInfoToCoreData(*out_core_data, char_info));
    }

    Result Append(const CharInfo& char_info) {
        LOG_INFO(Service_Mii, "called");

        R_RETURN(manager->Append(metadata, char_info));
    }

    std::shared_ptr<MiiManager> manager = nullptr;
    DatabaseSessionMetadata metadata{};
    bool is_system{};

    std::shared_ptr<Service::Set::ISystemSettingsServer> m_set_sys;
};

IStaticService::~IStaticService() = default;

Result IStaticService::GetDatabaseService(
    Out<SharedPointer<IDatabaseService>> out_database_service) {
    LOG_DEBUG(Service_Mii, "called");

    *out_database_service = std::make_shared<IDatabaseService>(system, manager, is_system);

    R_SUCCEED();
}

std::shared_ptr<MiiManager> IStaticService::GetMiiManager() {
    return manager;
}

class IImageDatabaseService final : public ServiceFramework<IImageDatabaseService> {
public:
    explicit IImageDatabaseService(Core::System& system_);

private:
    Result Initialize() {
        LOG_INFO(Service_Mii, "called");

        R_SUCCEED();
    }

    Result GetCount(Out<u32> out_count) {
        LOG_DEBUG(Service_Mii, "called");

        *out_count = 0;

        R_SUCCEED();
    }
};

void LoopProcess(Core::System& system) {
    auto server_manager = std::make_unique<ServerManager>(system);
    std::shared_ptr<MiiManager> manager = std::make_shared<MiiManager>();

    server_manager->RegisterNamedService("mii:e", std::make_shared<IStaticService>(system, "mii:e", manager, true));
    server_manager->RegisterNamedService("mii:u", std::make_shared<IStaticService>(system, "mii:u", manager, false));
    server_manager->RegisterNamedService("miiimg", std::make_shared<IImageDatabaseService>(system));
    ServerManager::RunServer(std::move(server_manager));
}

}

namespace Service::Mii {

u8 NintendoFigurineDatabase::GetDatabaseLength() const {
    return database_length;
}

bool NintendoFigurineDatabase::IsFull() const {
    return database_length >= MaxDatabaseLength;
}

StoreData NintendoFigurineDatabase::Get(std::size_t index) const {
    StoreData store_data = miis.at(index);

    store_data.SetDeviceChecksum();

    return store_data;
}

u32 NintendoFigurineDatabase::GetCount(const DatabaseSessionMetadata& metadata) const {
    if (magic == MiiMagic) {
        return GetDatabaseLength();
    }

    u32 mii_count{};
    for (std::size_t index = 0; index < mii_count; ++index) {
        const auto& store_data = Get(index);
        if (!store_data.IsSpecial()) {
            mii_count++;
        }
    }

    return mii_count;
}

bool NintendoFigurineDatabase::GetIndexByCreatorId(u32& out_index,
                                                   const Common::UUID& create_id) const {
    for (std::size_t index = 0; index < database_length; ++index) {
        if (miis[index].GetCreateId() == create_id) {
            out_index = static_cast<u32>(index);
            return true;
        }
    }

    return false;
}

Result NintendoFigurineDatabase::Move(u32 current_index, u32 new_index) {
    if (current_index == new_index) {
        return ResultNotUpdated;
    }

    const StoreData store_data = miis[current_index];

    if (new_index > current_index) {
        const u32 index_diff = new_index - current_index;
        for (std::size_t i = 0; i < index_diff; i++) {
            miis[current_index + i] = miis[current_index + i + 1];
        }
    } else {
        const u32 index_diff = current_index - new_index;
        for (std::size_t i = 0; i < index_diff; i++) {
            miis[current_index - i] = miis[current_index - i - 1];
        }
    }

    miis[new_index] = store_data;
    crc = GenerateDatabaseCrc();
    return ResultSuccess;
}

void NintendoFigurineDatabase::Replace(u32 index, const StoreData& store_data) {
    miis[index] = store_data;
    crc = GenerateDatabaseCrc();
}

void NintendoFigurineDatabase::Add(const StoreData& store_data) {
    miis[database_length] = store_data;
    database_length++;
    crc = GenerateDatabaseCrc();
}

void NintendoFigurineDatabase::Delete(u32 index) {
    const s32 new_database_size = database_length - 1;
    if (static_cast<s32>(index) < new_database_size) {
        for (std::size_t i = index; i < static_cast<std::size_t>(new_database_size); i++) {
            miis[i] = miis[i + 1];
        }
    }

    database_length = static_cast<u8>(new_database_size);
    crc = GenerateDatabaseCrc();
}

void NintendoFigurineDatabase::CleanDatabase() {
    miis = {};
    version = 1;
    magic = DatabaseMagic;
    database_length = 0;
    crc = GenerateDatabaseCrc();
}

void NintendoFigurineDatabase::CorruptCrc() {
    crc = GenerateDatabaseCrc();
    crc = static_cast<u16>(~crc);
}

Result NintendoFigurineDatabase::CheckIntegrity() {
    if (magic != DatabaseMagic) {
        return ResultInvalidDatabaseSignature;
    }

    if (version != 1) {
        return ResultInvalidDatabaseVersion;
    }

    if (crc != GenerateDatabaseCrc()) {
        return ResultInvalidDatabaseChecksum;
    }

    if (database_length >= MaxDatabaseLength) {
        return ResultInvalidDatabaseLength;
    }

    return ResultSuccess;
}

u16 NintendoFigurineDatabase::GenerateDatabaseCrc() {
    return MiiUtil::CalculateCrc16(&magic, sizeof(NintendoFigurineDatabase) - sizeof(crc));
}

}

namespace Service::Mii {
const char* DbFileName = "MiiDatabase.dat";

DatabaseManager::DatabaseManager() {}

Result DatabaseManager::MountSaveData() {
    if (!is_save_data_mounted) {
        system_save_dir =
            Common::FS::GetEdenPath(Common::FS::EdenPath::NANDDir) / "system/save/8000000000000030";
        if (is_test_db) {
            system_save_dir = Common::FS::GetEdenPath(Common::FS::EdenPath::NANDDir) /
                              "system/save/8000000000000031";
        }


        if (!Common::FS::CreateDirs(system_save_dir)) {
            return ResultUnknown;
        }
    }

    is_save_data_mounted = true;
    return ResultSuccess;
}

Result DatabaseManager::Initialize(DatabaseSessionMetadata& metadata, bool& is_database_broken) {
    is_database_broken = false;
    if (!is_save_data_mounted) {
        return ResultInvalidArgument;
    }

    database.CleanDatabase();
    update_counter++;
    metadata.update_counter = update_counter;

    const Common::FS::IOFile db_file{system_save_dir / DbFileName, Common::FS::FileAccessMode::Read,
                                     Common::FS::FileType::BinaryFile};

    if (!db_file.IsOpen()) {
        return SaveDatabase();
    }

    if (Common::FS::GetSize(system_save_dir / DbFileName) != sizeof(NintendoFigurineDatabase)) {
        is_database_broken = true;
    }

    if (db_file.Read(database) != 1) {
        is_database_broken = true;
    }

    if (is_database_broken) {
        LOG_ERROR(Service_Mii, "Mii database is corrupted");
        database.CleanDatabase();
        return ResultUnknown;
    }

    const auto result = database.CheckIntegrity();

    if (result.IsError()) {
        LOG_ERROR(Service_Mii, "Mii database is corrupted {:#0x}", result.raw);
        database.CleanDatabase();
        return ResultSuccess;
    }

    LOG_INFO(Service_Mii, "Successfully loaded mii database. size={}",
             database.GetDatabaseLength());
    return ResultSuccess;
}

bool DatabaseManager::IsFullDatabase() const {
    return database.GetDatabaseLength() == MaxDatabaseLength;
}

bool DatabaseManager::IsModified() const {
    return is_moddified;
}

u64 DatabaseManager::GetUpdateCounter() const {
    return update_counter;
}

u32 DatabaseManager::GetCount(const DatabaseSessionMetadata& metadata) const {
    const u32 database_size = database.GetDatabaseLength();
    if (metadata.magic == MiiMagic) {
        return database_size;
    }


    u32 mii_count{};
    for (std::size_t index = 0; index < database_size; ++index) {
        const auto& store_data = database.Get(index);
        if (store_data.IsSpecial()) {
            continue;
        }
        mii_count++;
    }

    return mii_count;
}

void DatabaseManager::Get(StoreData& out_store_data, std::size_t index,
                          const DatabaseSessionMetadata& metadata) const {
    if (metadata.magic == MiiMagic) {
        out_store_data = database.Get(index);
        return;
    }


    u32 virtual_index = 0;
    const u32 database_size = database.GetDatabaseLength();
    for (std::size_t i = 0; i < database_size; ++i) {
        const auto& store_data = database.Get(i);
        if (store_data.IsSpecial()) {
            continue;
        }
        if (virtual_index == index) {
            out_store_data = store_data;
            return;
        }
        virtual_index++;
    }

    out_store_data = database.Get(0);
}

Result DatabaseManager::FindIndex(s32& out_index, const Common::UUID& create_id,
                                  bool is_special) const {
    u32 index{};
    const bool is_found = database.GetIndexByCreatorId(index, create_id);

    if (!is_found) {
        return ResultNotFound;
    }

    if (is_special) {
        out_index = index;
        return ResultSuccess;
    }

    if (database.Get(index).IsSpecial()) {
        return ResultNotFound;
    }

    out_index = 0;

    if (index < 1) {
        return ResultSuccess;
    }

    for (std::size_t i = 0; i < index; ++i) {
        if (database.Get(i).IsSpecial()) {
            continue;
        }
        out_index++;
    }
    return ResultSuccess;
}

Result DatabaseManager::FindIndex(const DatabaseSessionMetadata& metadata, u32& out_index,
                                  const Common::UUID& create_id) const {
    u32 index{};
    const bool is_found = database.GetIndexByCreatorId(index, create_id);

    if (!is_found) {
        return ResultNotFound;
    }

    if (metadata.magic == MiiMagic) {
        out_index = index;
        return ResultSuccess;
    }

    if (database.Get(index).IsSpecial()) {
        return ResultNotFound;
    }

    out_index = 0;

    if (index < 1) {
        return ResultSuccess;
    }


    for (std::size_t i = 0; i <= index; ++i) {
        const auto& store_data = database.Get(i);
        if (store_data.IsSpecial()) {
            continue;
        }
        out_index++;
    }
    return ResultSuccess;
}

Result DatabaseManager::FindMoveIndex(u32& out_index, u32 new_index,
                                      const Common::UUID& create_id) const {
    const auto database_size = database.GetDatabaseLength();

    if (database_size >= 1) {
        u32 virtual_index{};
        for (std::size_t i = 0; i < database_size; ++i) {
            const StoreData& store_data = database.Get(i);
            if (store_data.IsSpecial()) {
                continue;
            }
            if (virtual_index == new_index) {
                const bool is_found = database.GetIndexByCreatorId(out_index, create_id);
                if (!is_found) {
                    return ResultNotFound;
                }
                if (store_data.IsSpecial()) {
                    return ResultInvalidOperation;
                }
                return ResultSuccess;
            }
            virtual_index++;
        }
    }

    const bool is_found = database.GetIndexByCreatorId(out_index, create_id);
    if (!is_found) {
        return ResultNotFound;
    }
    const StoreData& store_data = database.Get(out_index);
    if (store_data.IsSpecial()) {
        return ResultInvalidOperation;
    }
    return ResultSuccess;
}

Result DatabaseManager::Move(DatabaseSessionMetadata& metadata, u32 new_index,
                             const Common::UUID& create_id) {
    u32 current_index{};
    if (metadata.magic == MiiMagic) {
        const bool is_found = database.GetIndexByCreatorId(current_index, create_id);
        if (!is_found) {
            return ResultNotFound;
        }
    } else {
        const auto result = FindMoveIndex(current_index, new_index, create_id);
        if (result.IsError()) {
            return result;
        }
    }

    const auto result = database.Move(current_index, new_index);
    if (result.IsFailure()) {
        return result;
    }

    is_moddified = true;
    update_counter++;
    metadata.update_counter = update_counter;
    return ResultSuccess;
}

Result DatabaseManager::AddOrReplace(DatabaseSessionMetadata& metadata,
                                     const StoreData& store_data) {
    if (store_data.IsValid() != ValidationResult::NoErrors) {
        return ResultInvalidStoreData;
    }
    if (metadata.magic != MiiMagic && store_data.IsSpecial()) {
        return ResultInvalidOperation;
    }

    u32 index{};
    const bool is_found = database.GetIndexByCreatorId(index, store_data.GetCreateId());
    if (is_found) {
        const StoreData& old_store_data = database.Get(index);

        if (store_data.IsSpecial() != old_store_data.IsSpecial()) {
            return ResultInvalidOperation;
        }

        database.Replace(index, store_data);
    } else {
        if (database.IsFull()) {
            return ResultDatabaseFull;
        }

        database.Add(store_data);
    }

    is_moddified = true;
    update_counter++;
    metadata.update_counter = update_counter;
    return ResultSuccess;
}

Result DatabaseManager::Delete(DatabaseSessionMetadata& metadata, const Common::UUID& create_id) {
    u32 index{};
    const bool is_found = database.GetIndexByCreatorId(index, create_id);
    if (!is_found) {
        return ResultNotFound;
    }

    if (metadata.magic != MiiMagic) {
        const auto& store_data = database.Get(index);
        if (store_data.IsSpecial()) {
            return ResultInvalidOperation;
        }
    }

    database.Delete(index);

    is_moddified = true;
    update_counter++;
    metadata.update_counter = update_counter;
    return ResultSuccess;
}

Result DatabaseManager::Append(DatabaseSessionMetadata& metadata, const CharInfo& char_info) {
    if (char_info.Verify() != ValidationResult::NoErrors) {
        return ResultInvalidCharInfo2;
    }
    if (char_info.GetType() == 1) {
        return ResultInvalidCharInfoType;
    }

    u32 index{};
    StoreData store_data{};

    do {
        store_data.BuildWithCharInfo(char_info);
    } while (database.GetIndexByCreatorId(index, store_data.GetCreateId()));

    const Result result = store_data.Restore();

    if (result.IsSuccess() || result == ResultNotUpdated) {
        return AddOrReplace(metadata, store_data);
    }

    return result;
}

Result DatabaseManager::DestroyFile(DatabaseSessionMetadata& metadata) {
    database.CorruptCrc();

    is_moddified = true;
    update_counter++;
    metadata.update_counter = update_counter;

    const auto result = SaveDatabase();
    database.CleanDatabase();

    return result;
}

Result DatabaseManager::DeleteFile() {
    const bool result = Common::FS::RemoveFile(system_save_dir / DbFileName);
    return result ? ResultSuccess : ResultUnknown;
}

void DatabaseManager::Format(DatabaseSessionMetadata& metadata) {
    database.CleanDatabase();
    is_moddified = true;
    update_counter++;
    metadata.update_counter = update_counter;
}

Result DatabaseManager::SaveDatabase() {

    if (!Common::FS::Exists(system_save_dir / DbFileName)) {
        if (!Common::FS::NewFile(system_save_dir / DbFileName)) {
            LOG_ERROR(Service_Mii, "Failed to create mii database");
            return ResultUnknown;
        }
    }

    const auto file_size = Common::FS::GetSize(system_save_dir / DbFileName);
    if (file_size != 0 && file_size != sizeof(NintendoFigurineDatabase)) {
        if (!Common::FS::RemoveFile(system_save_dir / DbFileName)) {
            LOG_ERROR(Service_Mii, "Failed to delete mii database");
            return ResultUnknown;
        }
        if (!Common::FS::NewFile(system_save_dir / DbFileName)) {
            LOG_ERROR(Service_Mii, "Failed to create mii database");
            return ResultUnknown;
        }
    }

    const Common::FS::IOFile db_file{system_save_dir / DbFileName,
                                     Common::FS::FileAccessMode::ReadWrite,
                                     Common::FS::FileType::BinaryFile};

    if (db_file.Write(database) != 1) {
        LOG_ERROR(Service_Mii, "Failed to save mii database");
        return ResultUnknown;
    }

    is_moddified = false;
    return ResultSuccess;
}

}

namespace Service::Mii {
constexpr std::size_t DefaultMiiCount{RawData::DefaultMii.size()};

MiiManager::MiiManager() {}

Result MiiManager::Initialize(DatabaseSessionMetadata& metadata) {
    database_manager.MountSaveData();
    database_manager.Initialize(metadata, is_broken_with_clear_flag);
    return ResultSuccess;
}

void MiiManager::BuildDefault(CharInfo& out_char_info, u32 index) const {
    StoreData store_data{};
    store_data.BuildDefault(index);
    out_char_info.SetFromStoreData(store_data);
}

void MiiManager::BuildBase(CharInfo& out_char_info, Gender gender) const {
    StoreData store_data{};
    store_data.BuildBase(gender);
    out_char_info.SetFromStoreData(store_data);
}

void MiiManager::BuildRandom(CharInfo& out_char_info, Age age, Gender gender, Race race) const {
    StoreData store_data{};
    store_data.BuildRandom(age, gender, race);
    out_char_info.SetFromStoreData(store_data);
}

bool MiiManager::IsFullDatabase() const {
    return database_manager.IsFullDatabase();
}

void MiiManager::SetInterfaceVersion(DatabaseSessionMetadata& metadata, u32 version) const {
    metadata.interface_version = version;
}

bool MiiManager::IsUpdated(DatabaseSessionMetadata& metadata, SourceFlag source_flag) const {
    if ((source_flag & SourceFlag::Database) == SourceFlag::None) {
        return false;
    }

    const u64 metadata_update_counter = metadata.update_counter;
    const u64 database_update_counter = database_manager.GetUpdateCounter();
    metadata.update_counter = database_update_counter;
    return metadata_update_counter != database_update_counter;
}

u32 MiiManager::GetCount(const DatabaseSessionMetadata& metadata, SourceFlag source_flag) const {
    u32 mii_count{};
    if ((source_flag & SourceFlag::Default) != SourceFlag::None) {
        mii_count += DefaultMiiCount;
    }
    if ((source_flag & SourceFlag::Database) != SourceFlag::None) {
        mii_count += database_manager.GetCount(metadata);
    }
    return mii_count;
}

Result MiiManager::Move(DatabaseSessionMetadata& metadata, u32 index,
                        const Common::UUID& create_id) {
    const auto result = database_manager.Move(metadata, index, create_id);

    if (result.IsFailure()) {
        return result;
    }

    if (!database_manager.IsModified()) {
        return ResultNotUpdated;
    }

    return database_manager.SaveDatabase();
}

Result MiiManager::AddOrReplace(DatabaseSessionMetadata& metadata, const StoreData& store_data) {
    const auto result = database_manager.AddOrReplace(metadata, store_data);

    if (result.IsFailure()) {
        return result;
    }

    if (!database_manager.IsModified()) {
        return ResultNotUpdated;
    }

    return database_manager.SaveDatabase();
}

Result MiiManager::Delete(DatabaseSessionMetadata& metadata, const Common::UUID& create_id) {
    const auto result = database_manager.Delete(metadata, create_id);

    if (result.IsFailure()) {
        return result;
    }

    if (!database_manager.IsModified()) {
        return ResultNotUpdated;
    }

    return database_manager.SaveDatabase();
}

s32 MiiManager::FindIndex(const Common::UUID& create_id, bool is_special) const {
    s32 index{};
    const auto result = database_manager.FindIndex(index, create_id, is_special);
    if (result.IsError()) {
        index = -1;
    }
    return index;
}

Result MiiManager::GetIndex(const DatabaseSessionMetadata& metadata, const CharInfo& char_info,
                            s32& out_index) const {
    if (char_info.Verify() != ValidationResult::NoErrors) {
        return ResultInvalidCharInfo;
    }

    s32 index{};
    const bool is_special = metadata.magic == MiiMagic;
    const auto result = database_manager.FindIndex(index, char_info.GetCreateId(), is_special);

    if (result.IsError()) {
        index = -1;
    }

    if (index == -1) {
        return ResultNotFound;
    }

    out_index = index;
    return ResultSuccess;
}

Result MiiManager::Append(DatabaseSessionMetadata& metadata, const CharInfo& char_info) {
    const auto result = database_manager.Append(metadata, char_info);

    if (result.IsError()) {
        return ResultNotFound;
    }

    if (!database_manager.IsModified()) {
        return ResultNotUpdated;
    }

    return database_manager.SaveDatabase();
}

bool MiiManager::IsBrokenWithClearFlag(DatabaseSessionMetadata& metadata) {
    const bool is_broken = is_broken_with_clear_flag;
    if (is_broken_with_clear_flag) {
        is_broken_with_clear_flag = false;
        database_manager.Format(metadata);
        database_manager.SaveDatabase();
    }
    return is_broken;
}

Result MiiManager::DestroyFile(DatabaseSessionMetadata& metadata) {
    is_broken_with_clear_flag = true;
    return database_manager.DestroyFile(metadata);
}

Result MiiManager::DeleteFile() {
    return database_manager.DeleteFile();
}

Result MiiManager::Format(DatabaseSessionMetadata& metadata) {
    database_manager.Format(metadata);

    if (!database_manager.IsModified()) {
        return ResultNotUpdated;
    }
    return database_manager.SaveDatabase();
}

Result MiiManager::ConvertV3ToCharInfo(CharInfo& out_char_info, const Ver3StoreData& mii_v3) const {
    if (!mii_v3.IsValid()) {
        return ResultInvalidCharInfo;
    }

    StoreData store_data{};
    mii_v3.BuildToStoreData(store_data);
    const auto name = store_data.GetNickname();
    if (!MiiUtil::IsFontRegionValid(store_data.GetFontRegion(), name.data)) {
        store_data.SetInvalidName();
    }

    out_char_info.SetFromStoreData(store_data);
    return ResultSuccess;
}

Result MiiManager::ConvertCoreDataToCharInfo(CharInfo& out_char_info,
                                             const CoreData& core_data) const {
    if (core_data.IsValid() != ValidationResult::NoErrors) {
        return ResultInvalidCharInfo;
    }

    StoreData store_data{};
    store_data.BuildWithCoreData(core_data);
    const auto name = store_data.GetNickname();
    if (!MiiUtil::IsFontRegionValid(store_data.GetFontRegion(), name.data)) {
        store_data.SetInvalidName();
    }

    out_char_info.SetFromStoreData(store_data);
    return ResultSuccess;
}

Result MiiManager::ConvertCharInfoToCoreData(CoreData& out_core_data,
                                             const CharInfo& char_info) const {
    if (char_info.Verify() != ValidationResult::NoErrors) {
        return ResultInvalidCharInfo;
    }

    out_core_data.BuildFromCharInfo(char_info);
    const auto name = out_core_data.GetNickname();
    if (!MiiUtil::IsFontRegionValid(out_core_data.GetFontRegion(), name.data)) {
        out_core_data.SetNickname(out_core_data.GetInvalidNickname());
    }

    return ResultSuccess;
}

Result MiiManager::UpdateLatest(const DatabaseSessionMetadata& metadata, CharInfo& out_char_info,
                                const CharInfo& char_info, SourceFlag source_flag) const {
    if ((source_flag & SourceFlag::Database) == SourceFlag::None) {
        return ResultNotFound;
    }

    if (metadata.IsInterfaceVersionSupported(1)) {
        if (char_info.Verify() != ValidationResult::NoErrors) {
            return ResultInvalidCharInfo;
        }
    }

    u32 index{};
    Result result = database_manager.FindIndex(metadata, index, char_info.GetCreateId());

    if (result.IsError()) {
        return result;
    }

    StoreData store_data{};
    database_manager.Get(store_data, index, metadata);

    if (store_data.GetType() != char_info.GetType()) {
        return ResultNotFound;
    }

    out_char_info.SetFromStoreData(store_data);

    if (char_info == out_char_info) {
        return ResultNotUpdated;
    }

    return ResultSuccess;
}

Result MiiManager::UpdateLatest(const DatabaseSessionMetadata& metadata, StoreData& out_store_data,
                                const StoreData& store_data, SourceFlag source_flag) const {
    if ((source_flag & SourceFlag::Database) == SourceFlag::None) {
        return ResultNotFound;
    }

    if (metadata.IsInterfaceVersionSupported(1)) {
        if (store_data.IsValid() != ValidationResult::NoErrors) {
            return ResultInvalidCharInfo;
        }
    }

    u32 index{};
    Result result = database_manager.FindIndex(metadata, index, store_data.GetCreateId());

    if (result.IsError()) {
        return result;
    }

    database_manager.Get(out_store_data, index, metadata);

    if (out_store_data.GetType() != store_data.GetType()) {
        return ResultNotFound;
    }

    if (store_data == out_store_data) {
        return ResultNotUpdated;
    }

    return ResultSuccess;
}

Result MiiManager::Get(const DatabaseSessionMetadata& metadata,
                       std::span<CharInfoElement> out_elements, u32& out_count,
                       SourceFlag source_flag) const {
    if ((source_flag & SourceFlag::Database) == SourceFlag::None) {
        return BuildDefault(out_elements, out_count, source_flag);
    }

    const auto mii_count = database_manager.GetCount(metadata);

    for (std::size_t index = 0; index < mii_count; ++index) {
        if (out_elements.size() <= static_cast<std::size_t>(out_count)) {
            return ResultInvalidArgumentSize;
        }

        StoreData store_data{};
        database_manager.Get(store_data, index, metadata);

        out_elements[out_count].source = Source::Database;
        out_elements[out_count].char_info.SetFromStoreData(store_data);
        out_count++;
    }

    return BuildDefault(out_elements, out_count, source_flag);
}

Result MiiManager::Get(const DatabaseSessionMetadata& metadata, std::span<CharInfo> out_char_info,
                       u32& out_count, SourceFlag source_flag) const {
    if ((source_flag & SourceFlag::Database) == SourceFlag::None) {
        return BuildDefault(out_char_info, out_count, source_flag);
    }

    const auto mii_count = database_manager.GetCount(metadata);

    for (std::size_t index = 0; index < mii_count; ++index) {
        if (out_char_info.size() <= static_cast<std::size_t>(out_count)) {
            return ResultInvalidArgumentSize;
        }

        StoreData store_data{};
        database_manager.Get(store_data, index, metadata);

        out_char_info[out_count].SetFromStoreData(store_data);
        out_count++;
    }

    return BuildDefault(out_char_info, out_count, source_flag);
}

Result MiiManager::Get(const DatabaseSessionMetadata& metadata,
                       std::span<StoreDataElement> out_elements, u32& out_count,
                       SourceFlag source_flag) const {
    if ((source_flag & SourceFlag::Database) == SourceFlag::None) {
        return BuildDefault(out_elements, out_count, source_flag);
    }

    const auto mii_count = database_manager.GetCount(metadata);

    for (std::size_t index = 0; index < mii_count; ++index) {
        if (out_elements.size() <= static_cast<std::size_t>(out_count)) {
            return ResultInvalidArgumentSize;
        }

        StoreData store_data{};
        database_manager.Get(store_data, index, metadata);

        out_elements[out_count].store_data = store_data;
        out_elements[out_count].source = Source::Database;
        out_count++;
    }

    return BuildDefault(out_elements, out_count, source_flag);
}

Result MiiManager::Get(const DatabaseSessionMetadata& metadata, std::span<StoreData> out_store_data,
                       u32& out_count, SourceFlag source_flag) const {
    if ((source_flag & SourceFlag::Database) == SourceFlag::None) {
        return BuildDefault(out_store_data, out_count, source_flag);
    }

    const auto mii_count = database_manager.GetCount(metadata);

    for (std::size_t index = 0; index < mii_count; ++index) {
        if (out_store_data.size() <= static_cast<std::size_t>(out_count)) {
            return ResultInvalidArgumentSize;
        }

        StoreData store_data{};
        database_manager.Get(store_data, index, metadata);

        out_store_data[out_count] = store_data;
        out_count++;
    }

    return BuildDefault(out_store_data, out_count, source_flag);
}
Result MiiManager::BuildDefault(std::span<CharInfoElement> out_elements, u32& out_count,
                                SourceFlag source_flag) const {
    if ((source_flag & SourceFlag::Default) == SourceFlag::None) {
        return ResultSuccess;
    }

    StoreData store_data{};

    for (std::size_t index = 0; index < DefaultMiiCount; ++index) {
        if (out_elements.size() <= static_cast<std::size_t>(out_count)) {
            return ResultInvalidArgumentSize;
        }

        store_data.BuildDefault(static_cast<u32>(index));

        out_elements[out_count].source = Source::Default;
        out_elements[out_count].char_info.SetFromStoreData(store_data);
        out_count++;
    }

    return ResultSuccess;
}

Result MiiManager::BuildDefault(std::span<CharInfo> out_char_info, u32& out_count,
                                SourceFlag source_flag) const {
    if ((source_flag & SourceFlag::Default) == SourceFlag::None) {
        return ResultSuccess;
    }

    StoreData store_data{};

    for (std::size_t index = 0; index < DefaultMiiCount; ++index) {
        if (out_char_info.size() <= static_cast<std::size_t>(out_count)) {
            return ResultInvalidArgumentSize;
        }

        store_data.BuildDefault(static_cast<u32>(index));

        out_char_info[out_count].SetFromStoreData(store_data);
        out_count++;
    }

    return ResultSuccess;
}

Result MiiManager::BuildDefault(std::span<StoreDataElement> out_elements, u32& out_count,
                                SourceFlag source_flag) const {
    if ((source_flag & SourceFlag::Default) == SourceFlag::None) {
        return ResultSuccess;
    }

    for (std::size_t index = 0; index < DefaultMiiCount; ++index) {
        if (out_elements.size() <= static_cast<std::size_t>(out_count)) {
            return ResultInvalidArgumentSize;
        }

        out_elements[out_count].store_data.BuildDefault(static_cast<u32>(index));
        out_elements[out_count].source = Source::Default;
        out_count++;
    }

    return ResultSuccess;
}

Result MiiManager::BuildDefault(std::span<StoreData> out_char_info, u32& out_count,
                                SourceFlag source_flag) const {
    if ((source_flag & SourceFlag::Default) == SourceFlag::None) {
        return ResultSuccess;
    }

    for (std::size_t index = 0; index < DefaultMiiCount; ++index) {
        if (out_char_info.size() <= static_cast<std::size_t>(out_count)) {
            return ResultInvalidArgumentSize;
        }

        out_char_info[out_count].BuildDefault(static_cast<u32>(index));
        out_count++;
    }

    return ResultSuccess;
}

}

namespace Service::Mii {

void CharInfo::SetFromStoreData(const StoreData& store_data) {
    name = store_data.GetNickname();
    null_terminator = '\0';
    create_id = store_data.GetCreateId();
    font_region = store_data.GetFontRegion();
    favorite_color = store_data.GetFavoriteColor();
    gender = store_data.GetGender();
    height = store_data.GetHeight();
    build = store_data.GetBuild();
    type = store_data.GetType();
    region_move = store_data.GetRegionMove();
    faceline_type = store_data.GetFacelineType();
    faceline_color = store_data.GetFacelineColor();
    faceline_wrinkle = store_data.GetFacelineWrinkle();
    faceline_make = store_data.GetFacelineMake();
    hair_type = store_data.GetHairType();
    hair_color = store_data.GetHairColor();
    hair_flip = store_data.GetHairFlip();
    eye_type = store_data.GetEyeType();
    eye_color = store_data.GetEyeColor();
    eye_scale = store_data.GetEyeScale();
    eye_aspect = store_data.GetEyeAspect();
    eye_rotate = store_data.GetEyeRotate();
    eye_x = store_data.GetEyeX();
    eye_y = store_data.GetEyeY();
    eyebrow_type = store_data.GetEyebrowType();
    eyebrow_color = store_data.GetEyebrowColor();
    eyebrow_scale = store_data.GetEyebrowScale();
    eyebrow_aspect = store_data.GetEyebrowAspect();
    eyebrow_rotate = store_data.GetEyebrowRotate();
    eyebrow_x = store_data.GetEyebrowX();
    eyebrow_y = store_data.GetEyebrowY() + 3;
    nose_type = store_data.GetNoseType();
    nose_scale = store_data.GetNoseScale();
    nose_y = store_data.GetNoseY();
    mouth_type = store_data.GetMouthType();
    mouth_color = store_data.GetMouthColor();
    mouth_scale = store_data.GetMouthScale();
    mouth_aspect = store_data.GetMouthAspect();
    mouth_y = store_data.GetMouthY();
    beard_color = store_data.GetBeardColor();
    beard_type = store_data.GetBeardType();
    mustache_type = store_data.GetMustacheType();
    mustache_scale = store_data.GetMustacheScale();
    mustache_y = store_data.GetMustacheY();
    glass_type = store_data.GetGlassType();
    glass_color = store_data.GetGlassColor();
    glass_scale = store_data.GetGlassScale();
    glass_y = store_data.GetGlassY();
    mole_type = store_data.GetMoleType();
    mole_scale = store_data.GetMoleScale();
    mole_x = store_data.GetMoleX();
    mole_y = store_data.GetMoleY();
    padding = '\0';
}

ValidationResult CharInfo::Verify() const {
    if (!create_id.IsValid()) {
        return ValidationResult::InvalidCreateId;
    }
    if (!name.IsValid()) {
        return ValidationResult::InvalidName;
    }
    if (font_region > FontRegion::Max) {
        return ValidationResult::InvalidFont;
    }
    if (favorite_color > FavoriteColor::Max) {
        return ValidationResult::InvalidColor;
    }
    if (gender > Gender::Max) {
        return ValidationResult::InvalidGender;
    }
    if (height > MaxHeight) {
        return ValidationResult::InvalidHeight;
    }
    if (build > MaxBuild) {
        return ValidationResult::InvalidBuild;
    }
    if (type > MaxType) {
        return ValidationResult::InvalidType;
    }
    if (region_move > MaxRegionMove) {
        return ValidationResult::InvalidRegionMove;
    }
    if (faceline_type > FacelineType::Max) {
        return ValidationResult::InvalidFacelineType;
    }
    if (faceline_color > FacelineColor::Max) {
        return ValidationResult::InvalidFacelineColor;
    }
    if (faceline_wrinkle > FacelineWrinkle::Max) {
        return ValidationResult::InvalidFacelineWrinkle;
    }
    if (faceline_make > FacelineMake::Max) {
        return ValidationResult::InvalidFacelineMake;
    }
    if (hair_type > HairType::Max) {
        return ValidationResult::InvalidHairType;
    }
    if (hair_color > CommonColor::Max) {
        return ValidationResult::InvalidHairColor;
    }
    if (hair_flip > HairFlip::Max) {
        return ValidationResult::InvalidHairFlip;
    }
    if (eye_type > EyeType::Max) {
        return ValidationResult::InvalidEyeType;
    }
    if (eye_color > CommonColor::Max) {
        return ValidationResult::InvalidEyeColor;
    }
    if (eye_scale > MaxEyeScale) {
        return ValidationResult::InvalidEyeScale;
    }
    if (eye_aspect > MaxEyeAspect) {
        return ValidationResult::InvalidEyeAspect;
    }
    if (eye_rotate > MaxEyeX) {
        return ValidationResult::InvalidEyeRotate;
    }
    if (eye_x > MaxEyeX) {
        return ValidationResult::InvalidEyeX;
    }
    if (eye_y > MaxEyeY) {
        return ValidationResult::InvalidEyeY;
    }
    if (eyebrow_type > EyebrowType::Max) {
        return ValidationResult::InvalidEyebrowType;
    }
    if (eyebrow_color > CommonColor::Max) {
        return ValidationResult::InvalidEyebrowColor;
    }
    if (eyebrow_scale > MaxEyebrowScale) {
        return ValidationResult::InvalidEyebrowScale;
    }
    if (eyebrow_aspect > MaxEyebrowAspect) {
        return ValidationResult::InvalidEyebrowAspect;
    }
    if (eyebrow_rotate > MaxEyebrowRotate) {
        return ValidationResult::InvalidEyebrowRotate;
    }
    if (eyebrow_x > MaxEyebrowX) {
        return ValidationResult::InvalidEyebrowX;
    }
    if (eyebrow_y - 3 > MaxEyebrowY) {
        return ValidationResult::InvalidEyebrowY;
    }
    if (nose_type > NoseType::Max) {
        return ValidationResult::InvalidNoseType;
    }
    if (nose_scale > MaxNoseScale) {
        return ValidationResult::InvalidNoseScale;
    }
    if (nose_y > MaxNoseY) {
        return ValidationResult::InvalidNoseY;
    }
    if (mouth_type > MouthType::Max) {
        return ValidationResult::InvalidMouthType;
    }
    if (mouth_color > CommonColor::Max) {
        return ValidationResult::InvalidMouthColor;
    }
    if (mouth_scale > MaxMouthScale) {
        return ValidationResult::InvalidMouthScale;
    }
    if (mouth_aspect > MaxMoutAspect) {
        return ValidationResult::InvalidMouthAspect;
    }
    if (mouth_y > MaxMouthY) {
        return ValidationResult::InvalidMoleY;
    }
    if (beard_color > CommonColor::Max) {
        return ValidationResult::InvalidBeardColor;
    }
    if (beard_type > BeardType::Max) {
        return ValidationResult::InvalidBeardType;
    }
    if (mustache_type > MustacheType::Max) {
        return ValidationResult::InvalidMustacheType;
    }
    if (mustache_scale > MaxMustacheScale) {
        return ValidationResult::InvalidMustacheScale;
    }
    if (mustache_y > MaxMustacheY) {
        return ValidationResult::InvalidMustacheY;
    }
    if (glass_type > GlassType::Max) {
        return ValidationResult::InvalidGlassType;
    }
    if (glass_color > CommonColor::Max) {
        return ValidationResult::InvalidGlassColor;
    }
    if (glass_scale > MaxGlassScale) {
        return ValidationResult::InvalidGlassScale;
    }
    if (glass_y > MaxGlassY) {
        return ValidationResult::InvalidGlassY;
    }
    if (mole_type > MoleType::Max) {
        return ValidationResult::InvalidMoleType;
    }
    if (mole_scale > MaxMoleScale) {
        return ValidationResult::InvalidMoleScale;
    }
    if (mole_x > MaxMoleX) {
        return ValidationResult::InvalidMoleX;
    }
    if (mole_y > MaxMoleY) {
        return ValidationResult::InvalidMoleY;
    }
    return ValidationResult::NoErrors;
}

Common::UUID CharInfo::GetCreateId() const {
    return create_id;
}

Nickname CharInfo::GetNickname() const {
    return name;
}

FontRegion CharInfo::GetFontRegion() const {
    return font_region;
}

FavoriteColor CharInfo::GetFavoriteColor() const {
    return favorite_color;
}

Gender CharInfo::GetGender() const {
    return gender;
}

u8 CharInfo::GetHeight() const {
    return height;
}

u8 CharInfo::GetBuild() const {
    return build;
}

u8 CharInfo::GetType() const {
    return type;
}

u8 CharInfo::GetRegionMove() const {
    return region_move;
}

FacelineType CharInfo::GetFacelineType() const {
    return faceline_type;
}

FacelineColor CharInfo::GetFacelineColor() const {
    return faceline_color;
}

FacelineWrinkle CharInfo::GetFacelineWrinkle() const {
    return faceline_wrinkle;
}

FacelineMake CharInfo::GetFacelineMake() const {
    return faceline_make;
}

HairType CharInfo::GetHairType() const {
    return hair_type;
}

CommonColor CharInfo::GetHairColor() const {
    return hair_color;
}

HairFlip CharInfo::GetHairFlip() const {
    return hair_flip;
}

EyeType CharInfo::GetEyeType() const {
    return eye_type;
}

CommonColor CharInfo::GetEyeColor() const {
    return eye_color;
}

u8 CharInfo::GetEyeScale() const {
    return eye_scale;
}

u8 CharInfo::GetEyeAspect() const {
    return eye_aspect;
}

u8 CharInfo::GetEyeRotate() const {
    return eye_rotate;
}

u8 CharInfo::GetEyeX() const {
    return eye_x;
}

u8 CharInfo::GetEyeY() const {
    return eye_y;
}

EyebrowType CharInfo::GetEyebrowType() const {
    return eyebrow_type;
}

CommonColor CharInfo::GetEyebrowColor() const {
    return eyebrow_color;
}

u8 CharInfo::GetEyebrowScale() const {
    return eyebrow_scale;
}

u8 CharInfo::GetEyebrowAspect() const {
    return eyebrow_aspect;
}

u8 CharInfo::GetEyebrowRotate() const {
    return eyebrow_rotate;
}

u8 CharInfo::GetEyebrowX() const {
    return eyebrow_x;
}

u8 CharInfo::GetEyebrowY() const {
    return eyebrow_y;
}

NoseType CharInfo::GetNoseType() const {
    return nose_type;
}

u8 CharInfo::GetNoseScale() const {
    return nose_scale;
}

u8 CharInfo::GetNoseY() const {
    return nose_y;
}

MouthType CharInfo::GetMouthType() const {
    return mouth_type;
}

CommonColor CharInfo::GetMouthColor() const {
    return mouth_color;
}

u8 CharInfo::GetMouthScale() const {
    return mouth_scale;
}

u8 CharInfo::GetMouthAspect() const {
    return mouth_aspect;
}

u8 CharInfo::GetMouthY() const {
    return mouth_y;
}

CommonColor CharInfo::GetBeardColor() const {
    return beard_color;
}

BeardType CharInfo::GetBeardType() const {
    return beard_type;
}

MustacheType CharInfo::GetMustacheType() const {
    return mustache_type;
}

u8 CharInfo::GetMustacheScale() const {
    return mustache_scale;
}

u8 CharInfo::GetMustacheY() const {
    return mustache_y;
}

GlassType CharInfo::GetGlassType() const {
    return glass_type;
}

CommonColor CharInfo::GetGlassColor() const {
    return glass_color;
}

u8 CharInfo::GetGlassScale() const {
    return glass_scale;
}

u8 CharInfo::GetGlassY() const {
    return glass_y;
}

MoleType CharInfo::GetMoleType() const {
    return mole_type;
}

u8 CharInfo::GetMoleScale() const {
    return mole_scale;
}

u8 CharInfo::GetMoleX() const {
    return mole_x;
}

u8 CharInfo::GetMoleY() const {
    return mole_y;
}

bool CharInfo::operator==(const CharInfo& info) {
    bool is_identical = info.Verify() == ValidationResult::NoErrors;
    is_identical &= name.data == info.GetNickname().data;
    is_identical &= create_id == info.GetCreateId();
    is_identical &= font_region == info.GetFontRegion();
    is_identical &= favorite_color == info.GetFavoriteColor();
    is_identical &= gender == info.GetGender();
    is_identical &= height == info.GetHeight();
    is_identical &= build == info.GetBuild();
    is_identical &= type == info.GetType();
    is_identical &= region_move == info.GetRegionMove();
    is_identical &= faceline_type == info.GetFacelineType();
    is_identical &= faceline_color == info.GetFacelineColor();
    is_identical &= faceline_wrinkle == info.GetFacelineWrinkle();
    is_identical &= faceline_make == info.GetFacelineMake();
    is_identical &= hair_type == info.GetHairType();
    is_identical &= hair_color == info.GetHairColor();
    is_identical &= hair_flip == info.GetHairFlip();
    is_identical &= eye_type == info.GetEyeType();
    is_identical &= eye_color == info.GetEyeColor();
    is_identical &= eye_scale == info.GetEyeScale();
    is_identical &= eye_aspect == info.GetEyeAspect();
    is_identical &= eye_rotate == info.GetEyeRotate();
    is_identical &= eye_x == info.GetEyeX();
    is_identical &= eye_y == info.GetEyeY();
    is_identical &= eyebrow_type == info.GetEyebrowType();
    is_identical &= eyebrow_color == info.GetEyebrowColor();
    is_identical &= eyebrow_scale == info.GetEyebrowScale();
    is_identical &= eyebrow_aspect == info.GetEyebrowAspect();
    is_identical &= eyebrow_rotate == info.GetEyebrowRotate();
    is_identical &= eyebrow_x == info.GetEyebrowX();
    is_identical &= eyebrow_y == info.GetEyebrowY();
    is_identical &= nose_type == info.GetNoseType();
    is_identical &= nose_scale == info.GetNoseScale();
    is_identical &= nose_y == info.GetNoseY();
    is_identical &= mouth_type == info.GetMouthType();
    is_identical &= mouth_color == info.GetMouthColor();
    is_identical &= mouth_scale == info.GetMouthScale();
    is_identical &= mouth_aspect == info.GetMouthAspect();
    is_identical &= mouth_y == info.GetMouthY();
    is_identical &= beard_color == info.GetBeardColor();
    is_identical &= beard_type == info.GetBeardType();
    is_identical &= mustache_type == info.GetMustacheType();
    is_identical &= mustache_scale == info.GetMustacheScale();
    is_identical &= mustache_y == info.GetMustacheY();
    is_identical &= glass_type == info.GetGlassType();
    is_identical &= glass_color == info.GetGlassColor();
    is_identical &= glass_scale == info.GetGlassScale();
    is_identical &= glass_y == info.GetGlassY();
    is_identical &= mole_type == info.GetMoleType();
    is_identical &= mole_scale == info.GetMoleScale();
    is_identical &= mole_x == info.GetMoleX();
    is_identical &= mole_y == info.GetMoleY();
    return is_identical;
}

}

namespace Service::Mii {

void CoreData::SetDefault() {
    data = {};
    name = GetDefaultNickname();
}

void CoreData::BuildRandom(Age age, Gender gender, Race race) {
    if (gender == Gender::All) {
        gender = MiiUtil::GetRandomValue(Gender::Max);
    }

    if (age == Age::All) {
        const auto random{MiiUtil::GetRandomValue<int>(10)};
        if (random >= 8) {
            age = Age::Old;
        } else if (random >= 4) {
            age = Age::Normal;
        } else {
            age = Age::Young;
        }
    }

    if (race == Race::All) {
        const auto random{MiiUtil::GetRandomValue<int>(10)};
        if (random >= 8) {
            race = Race::Black;
        } else if (random >= 4) {
            race = Race::White;
        } else {
            race = Race::Asian;
        }
    }

    SetDefault();
    SetGender(gender);
    SetFavoriteColor(MiiUtil::GetRandomValue(FavoriteColor::Max));
    SetRegionMove(0);
    SetFontRegion(FontRegion::Standard);
    SetType(0);
    SetHeight(64);
    SetBuild(64);

    u32 axis_y{};
    if (gender == Gender::Female && age == Age::Young) {
        axis_y = MiiUtil::GetRandomValue<u32>(3);
    }

    const std::size_t index{9 * static_cast<std::size_t>(gender) +
                            3 * static_cast<std::size_t>(race) + static_cast<std::size_t>(age)};

    const auto& faceline_type_info{RawData::RandomMiiFaceline.at(index)};
    const auto& faceline_color_info{RawData::RandomMiiFacelineColor.at(
        3 * static_cast<std::size_t>(gender) + static_cast<std::size_t>(race))};
    const auto& faceline_wrinkle_info{RawData::RandomMiiFacelineWrinkle.at(index)};
    const auto& faceline_makeup_info{RawData::RandomMiiFacelineMakeup.at(index)};
    const auto& hair_type_info{RawData::RandomMiiHairType.at(index)};
    const auto& hair_color_info{RawData::RandomMiiHairColor.at(3 * static_cast<std::size_t>(race) +
                                                               static_cast<std::size_t>(age))};
    const auto& eye_type_info{RawData::RandomMiiEyeType.at(index)};
    const auto& eye_color_info{RawData::RandomMiiEyeColor.at(static_cast<std::size_t>(race))};
    const auto& eyebrow_type_info{RawData::RandomMiiEyebrowType.at(index)};
    const auto& nose_type_info{RawData::RandomMiiNoseType.at(index)};
    const auto& mouth_type_info{RawData::RandomMiiMouthType.at(index)};
    const auto& glasses_type_info{RawData::RandomMiiGlassType.at(static_cast<std::size_t>(age))};

    data.faceline_type.Assign(
        faceline_type_info
            .values[MiiUtil::GetRandomValue<std::size_t>(faceline_type_info.values_count)]);
    data.faceline_color.Assign(
        faceline_color_info
            .values[MiiUtil::GetRandomValue<std::size_t>(faceline_color_info.values_count)]);
    data.faceline_wrinkle.Assign(
        faceline_wrinkle_info
            .values[MiiUtil::GetRandomValue<std::size_t>(faceline_wrinkle_info.values_count)]);
    data.faceline_makeup.Assign(
        faceline_makeup_info
            .values[MiiUtil::GetRandomValue<std::size_t>(faceline_makeup_info.values_count)]);

    data.hair_type.Assign(
        hair_type_info.values[MiiUtil::GetRandomValue<std::size_t>(hair_type_info.values_count)]);
    SetHairColor(RawData::GetHairColorFromVer3(
        hair_color_info
            .values[MiiUtil::GetRandomValue<std::size_t>(hair_color_info.values_count)]));
    SetHairFlip(MiiUtil::GetRandomValue(HairFlip::Max));

    data.eye_type.Assign(
        eye_type_info.values[MiiUtil::GetRandomValue<std::size_t>(eye_type_info.values_count)]);

    const auto eye_rotate_1{gender != Gender::Male ? 4 : 2};
    const auto eye_rotate_2{gender != Gender::Male ? 3 : 4};
    const auto eye_rotate_offset{32 - RawData::EyeRotateLookup[eye_rotate_1] + eye_rotate_2};
    const auto eye_rotate{32 - RawData::EyeRotateLookup[data.eye_type]};

    SetEyeColor(RawData::GetEyeColorFromVer3(
        eye_color_info.values[MiiUtil::GetRandomValue<std::size_t>(eye_color_info.values_count)]));
    SetEyeScale(4);
    SetEyeAspect(3);
    SetEyeRotate(static_cast<u8>(eye_rotate_offset - eye_rotate));
    SetEyeX(2);
    SetEyeY(static_cast<u8>(axis_y + 12));

    data.eyebrow_type.Assign(
        eyebrow_type_info
            .values[MiiUtil::GetRandomValue<std::size_t>(eyebrow_type_info.values_count)]);

    const auto eyebrow_rotate_1{race == Race::Asian ? 6 : 0};
    const auto eyebrow_y{race == Race::Asian ? 6 : 7};
    const auto eyebrow_rotate_offset{32 - RawData::EyebrowRotateLookup[eyebrow_rotate_1] + 6};
    const auto eyebrow_rotate{
        32 - RawData::EyebrowRotateLookup[static_cast<std::size_t>(data.eyebrow_type.Value())]};

    SetEyebrowColor(GetHairColor());
    SetEyebrowScale(4);
    SetEyebrowAspect(3);
    SetEyebrowRotate(static_cast<u8>(eyebrow_rotate_offset - eyebrow_rotate));
    SetEyebrowX(2);
    SetEyebrowY(static_cast<u8>(axis_y + eyebrow_y));

    data.nose_type.Assign(
        nose_type_info.values[MiiUtil::GetRandomValue<std::size_t>(nose_type_info.values_count)]);
    SetNoseScale(gender == Gender::Female ? 3 : 4);
    SetNoseY(static_cast<u8>(axis_y + 9));

    const auto mouth_color{gender == Gender::Female ? MiiUtil::GetRandomValue<int>(4) : 0};

    data.mouth_type.Assign(
        mouth_type_info.values[MiiUtil::GetRandomValue<std::size_t>(mouth_type_info.values_count)]);
    SetMouthColor(RawData::GetMouthColorFromVer3(mouth_color));
    SetMouthScale(4);
    SetMouthAspect(3);
    SetMouthY(static_cast<u8>(axis_y + 13));

    SetBeardColor(GetHairColor());
    SetMustacheScale(4);

    if (gender == Gender::Male && age != Age::Young && MiiUtil::GetRandomValue<int>(10) < 2) {
        const auto mustache_and_beard_flag{MiiUtil::GetRandomValue(BeardAndMustacheFlag::All)};

        auto beard_type{BeardType::None};
        auto mustache_type{MustacheType::None};

        if ((mustache_and_beard_flag & BeardAndMustacheFlag::Beard) ==
            BeardAndMustacheFlag::Beard) {
            beard_type = MiiUtil::GetRandomValue(BeardType::Min, BeardType::Max);
        }

        if ((mustache_and_beard_flag & BeardAndMustacheFlag::Mustache) ==
            BeardAndMustacheFlag::Mustache) {
            mustache_type = MiiUtil::GetRandomValue(MustacheType::Min, MustacheType::Max);
        }

        SetMustacheType(mustache_type);
        SetBeardType(beard_type);
        SetMustacheY(10);
    } else {
        SetMustacheType(MustacheType::None);
        SetBeardType(BeardType::None);
        SetMustacheY(static_cast<u8>(axis_y + 10));
    }

    const auto glasses_type_start{MiiUtil::GetRandomValue<std::size_t>(100)};
    u8 glasses_type{};
    while (glasses_type_start < glasses_type_info.values[glasses_type]) {
        if (++glasses_type >= glasses_type_info.values_count) {
            glasses_type = 0;
            break;
        }
    }

    SetGlassType(static_cast<GlassType>(glasses_type));
    SetGlassColor(RawData::GetGlassColorFromVer3(0));
    SetGlassScale(4);
    SetGlassY(static_cast<u8>(axis_y + 10));

    SetMoleType(MoleType::None);
    SetMoleScale(4);
    SetMoleX(2);
    SetMoleY(20);
}

void CoreData::BuildFromCharInfo(const CharInfo& char_info) {
    name = char_info.GetNickname();
    SetFontRegion(char_info.GetFontRegion());
    SetFavoriteColor(char_info.GetFavoriteColor());
    SetGender(char_info.GetGender());
    SetHeight(char_info.GetHeight());
    SetBuild(char_info.GetBuild());
    SetType(char_info.GetType());
    SetRegionMove(char_info.GetRegionMove());
    SetFacelineType(char_info.GetFacelineType());
    SetFacelineColor(char_info.GetFacelineColor());
    SetFacelineWrinkle(char_info.GetFacelineWrinkle());
    SetFacelineMake(char_info.GetFacelineMake());
    SetHairType(char_info.GetHairType());
    SetHairColor(char_info.GetHairColor());
    SetHairFlip(char_info.GetHairFlip());
    SetEyeType(char_info.GetEyeType());
    SetEyeColor(char_info.GetEyeColor());
    SetEyeScale(char_info.GetEyeScale());
    SetEyeAspect(char_info.GetEyeAspect());
    SetEyeRotate(char_info.GetEyeRotate());
    SetEyeX(char_info.GetEyeX());
    SetEyeY(char_info.GetEyeY());
    SetEyebrowType(char_info.GetEyebrowType());
    SetEyebrowColor(char_info.GetEyebrowColor());
    SetEyebrowScale(char_info.GetEyebrowScale());
    SetEyebrowAspect(char_info.GetEyebrowAspect());
    SetEyebrowRotate(char_info.GetEyebrowRotate());
    SetEyebrowX(char_info.GetEyebrowX());
    SetEyebrowY(char_info.GetEyebrowY() - 3);
    SetNoseType(char_info.GetNoseType());
    SetNoseScale(char_info.GetNoseScale());
    SetNoseY(char_info.GetNoseY());
    SetMouthType(char_info.GetMouthType());
    SetMouthColor(char_info.GetMouthColor());
    SetMouthScale(char_info.GetMouthScale());
    SetMouthAspect(char_info.GetMouthAspect());
    SetMouthY(char_info.GetMouthY());
    SetBeardColor(char_info.GetBeardColor());
    SetBeardType(char_info.GetBeardType());
    SetMustacheType(char_info.GetMustacheType());
    SetMustacheScale(char_info.GetMustacheScale());
    SetMustacheY(char_info.GetMustacheY());
    SetGlassType(char_info.GetGlassType());
    SetGlassColor(char_info.GetGlassColor());
    SetGlassScale(char_info.GetGlassScale());
    SetGlassY(char_info.GetGlassY());
    SetMoleType(char_info.GetMoleType());
    SetMoleScale(char_info.GetMoleScale());
    SetMoleX(char_info.GetMoleX());
    SetMoleY(char_info.GetMoleY());
}

ValidationResult CoreData::IsValid() const {
    if (!name.IsValid()) {
        return ValidationResult::InvalidName;
    }
    if (GetFontRegion() > FontRegion::Max) {
        return ValidationResult::InvalidFont;
    }
    if (GetFavoriteColor() > FavoriteColor::Max) {
        return ValidationResult::InvalidColor;
    }
    if (GetGender() > Gender::Max) {
        return ValidationResult::InvalidGender;
    }
    if (GetHeight() > MaxHeight) {
        return ValidationResult::InvalidHeight;
    }
    if (GetBuild() > MaxBuild) {
        return ValidationResult::InvalidBuild;
    }
    if (GetType() > MaxType) {
        return ValidationResult::InvalidType;
    }
    if (GetRegionMove() > MaxRegionMove) {
        return ValidationResult::InvalidRegionMove;
    }
    if (GetFacelineType() > FacelineType::Max) {
        return ValidationResult::InvalidFacelineType;
    }
    if (GetFacelineColor() > FacelineColor::Max) {
        return ValidationResult::InvalidFacelineColor;
    }
    if (GetFacelineWrinkle() > FacelineWrinkle::Max) {
        return ValidationResult::InvalidFacelineWrinkle;
    }
    if (GetFacelineMake() > FacelineMake::Max) {
        return ValidationResult::InvalidFacelineMake;
    }
    if (GetHairType() > HairType::Max) {
        return ValidationResult::InvalidHairType;
    }
    if (GetHairColor() > CommonColor::Max) {
        return ValidationResult::InvalidHairColor;
    }
    if (GetHairFlip() > HairFlip::Max) {
        return ValidationResult::InvalidHairFlip;
    }
    if (GetEyeType() > EyeType::Max) {
        return ValidationResult::InvalidEyeType;
    }
    if (GetEyeColor() > CommonColor::Max) {
        return ValidationResult::InvalidEyeColor;
    }
    if (GetEyeScale() > MaxEyeScale) {
        return ValidationResult::InvalidEyeScale;
    }
    if (GetEyeAspect() > MaxEyeAspect) {
        return ValidationResult::InvalidEyeAspect;
    }
    if (GetEyeRotate() > MaxEyeRotate) {
        return ValidationResult::InvalidEyeRotate;
    }
    if (GetEyeX() > MaxEyeX) {
        return ValidationResult::InvalidEyeX;
    }
    if (GetEyeY() > MaxEyeY) {
        return ValidationResult::InvalidEyeY;
    }
    if (GetEyebrowType() > EyebrowType::Max) {
        return ValidationResult::InvalidEyebrowType;
    }
    if (GetEyebrowColor() > CommonColor::Max) {
        return ValidationResult::InvalidEyebrowColor;
    }
    if (GetEyebrowScale() > MaxEyebrowScale) {
        return ValidationResult::InvalidEyebrowScale;
    }
    if (GetEyebrowAspect() > MaxEyebrowAspect) {
        return ValidationResult::InvalidEyebrowAspect;
    }
    if (GetEyebrowRotate() > MaxEyebrowRotate) {
        return ValidationResult::InvalidEyebrowRotate;
    }
    if (GetEyebrowX() > MaxEyebrowX) {
        return ValidationResult::InvalidEyebrowX;
    }
    if (GetEyebrowY() > MaxEyebrowY) {
        return ValidationResult::InvalidEyebrowY;
    }
    if (GetNoseType() > NoseType::Max) {
        return ValidationResult::InvalidNoseType;
    }
    if (GetNoseScale() > MaxNoseScale) {
        return ValidationResult::InvalidNoseScale;
    }
    if (GetNoseY() > MaxNoseY) {
        return ValidationResult::InvalidNoseY;
    }
    if (GetMouthType() > MouthType::Max) {
        return ValidationResult::InvalidMouthType;
    }
    if (GetMouthColor() > CommonColor::Max) {
        return ValidationResult::InvalidMouthColor;
    }
    if (GetMouthScale() > MaxMouthScale) {
        return ValidationResult::InvalidMouthScale;
    }
    if (GetMouthAspect() > MaxMoutAspect) {
        return ValidationResult::InvalidMouthAspect;
    }
    if (GetMouthY() > MaxMouthY) {
        return ValidationResult::InvalidMouthY;
    }
    if (GetBeardColor() > CommonColor::Max) {
        return ValidationResult::InvalidBeardColor;
    }
    if (GetBeardType() > BeardType::Max) {
        return ValidationResult::InvalidBeardType;
    }
    if (GetMustacheType() > MustacheType::Max) {
        return ValidationResult::InvalidMustacheType;
    }
    if (GetMustacheScale() > MaxMustacheScale) {
        return ValidationResult::InvalidMustacheScale;
    }
    if (GetMustacheY() > MaxMustacheY) {
        return ValidationResult::InvalidMustacheY;
    }
    if (GetGlassType() > GlassType::Max) {
        return ValidationResult::InvalidGlassType;
    }
    if (GetGlassColor() > CommonColor::Max) {
        return ValidationResult::InvalidGlassColor;
    }
    if (GetGlassScale() > MaxGlassScale) {
        return ValidationResult::InvalidGlassScale;
    }
    if (GetGlassY() > MaxGlassY) {
        return ValidationResult::InvalidGlassY;
    }
    if (GetMoleType() > MoleType::Max) {
        return ValidationResult::InvalidMoleType;
    }
    if (GetMoleScale() > MaxMoleScale) {
        return ValidationResult::InvalidMoleScale;
    }
    if (GetMoleX() > MaxMoleX) {
        return ValidationResult::InvalidMoleX;
    }
    if (GetMoleY() > MaxMoleY) {
        return ValidationResult::InvalidMoleY;
    }
    return ValidationResult::NoErrors;
}

void CoreData::SetFontRegion(FontRegion value) {
    data.font_region.Assign(static_cast<u32>(value));
}

void CoreData::SetFavoriteColor(FavoriteColor value) {
    data.favorite_color.Assign(static_cast<u32>(value));
}

void CoreData::SetGender(Gender value) {
    data.gender.Assign(static_cast<u32>(value));
}

void CoreData::SetHeight(u8 value) {
    data.height.Assign(value);
}

void CoreData::SetBuild(u8 value) {
    data.build.Assign(value);
}

void CoreData::SetType(u8 value) {
    data.type.Assign(value);
}

void CoreData::SetRegionMove(u8 value) {
    data.region_move.Assign(value);
}

void CoreData::SetFacelineType(FacelineType value) {
    data.faceline_type.Assign(static_cast<u32>(value));
}

void CoreData::SetFacelineColor(FacelineColor value) {
    data.faceline_color.Assign(static_cast<u32>(value));
}

void CoreData::SetFacelineWrinkle(FacelineWrinkle value) {
    data.faceline_wrinkle.Assign(static_cast<u32>(value));
}

void CoreData::SetFacelineMake(FacelineMake value) {
    data.faceline_makeup.Assign(static_cast<u32>(value));
}

void CoreData::SetHairType(HairType value) {
    data.hair_type.Assign(static_cast<u32>(value));
}

void CoreData::SetHairColor(CommonColor value) {
    data.hair_color.Assign(static_cast<u32>(value));
}

void CoreData::SetHairFlip(HairFlip value) {
    data.hair_flip.Assign(static_cast<u32>(value));
}

void CoreData::SetEyeType(EyeType value) {
    data.eye_type.Assign(static_cast<u32>(value));
}

void CoreData::SetEyeColor(CommonColor value) {
    data.eye_color.Assign(static_cast<u32>(value));
}

void CoreData::SetEyeScale(u8 value) {
    data.eye_scale.Assign(value);
}

void CoreData::SetEyeAspect(u8 value) {
    data.eye_aspect.Assign(value);
}

void CoreData::SetEyeRotate(u8 value) {
    data.eye_rotate.Assign(value);
}

void CoreData::SetEyeX(u8 value) {
    data.eye_x.Assign(value);
}

void CoreData::SetEyeY(u8 value) {
    data.eye_y.Assign(value);
}

void CoreData::SetEyebrowType(EyebrowType value) {
    data.eyebrow_type.Assign(static_cast<u32>(value));
}

void CoreData::SetEyebrowColor(CommonColor value) {
    data.eyebrow_color.Assign(static_cast<u32>(value));
}

void CoreData::SetEyebrowScale(u8 value) {
    data.eyebrow_scale.Assign(value);
}

void CoreData::SetEyebrowAspect(u8 value) {
    data.eyebrow_aspect.Assign(value);
}

void CoreData::SetEyebrowRotate(u8 value) {
    data.eyebrow_rotate.Assign(value);
}

void CoreData::SetEyebrowX(u8 value) {
    data.eyebrow_x.Assign(value);
}

void CoreData::SetEyebrowY(u8 value) {
    data.eyebrow_y.Assign(value);
}

void CoreData::SetNoseType(NoseType value) {
    data.nose_type.Assign(static_cast<u32>(value));
}

void CoreData::SetNoseScale(u8 value) {
    data.nose_scale.Assign(value);
}

void CoreData::SetNoseY(u8 value) {
    data.nose_y.Assign(value);
}

void CoreData::SetMouthType(MouthType value) {
    data.mouth_type.Assign(static_cast<u32>(value));
}

void CoreData::SetMouthColor(CommonColor value) {
    data.mouth_color.Assign(static_cast<u32>(value));
}

void CoreData::SetMouthScale(u8 value) {
    data.mouth_scale.Assign(value);
}

void CoreData::SetMouthAspect(u8 value) {
    data.mouth_aspect.Assign(value);
}

void CoreData::SetMouthY(u8 value) {
    data.mouth_y.Assign(value);
}

void CoreData::SetBeardColor(CommonColor value) {
    data.beard_color.Assign(static_cast<u32>(value));
}

void CoreData::SetBeardType(BeardType value) {
    data.beard_type.Assign(static_cast<u32>(value));
}

void CoreData::SetMustacheType(MustacheType value) {
    data.mustache_type.Assign(static_cast<u32>(value));
}

void CoreData::SetMustacheScale(u8 value) {
    data.mustache_scale.Assign(value);
}

void CoreData::SetMustacheY(u8 value) {
    data.mustache_y.Assign(value);
}

void CoreData::SetGlassType(GlassType value) {
    data.glasses_type.Assign(static_cast<u32>(value));
}

void CoreData::SetGlassColor(CommonColor value) {
    data.glasses_color.Assign(static_cast<u32>(value));
}

void CoreData::SetGlassScale(u8 value) {
    data.glasses_scale.Assign(value);
}

void CoreData::SetGlassY(u8 value) {
    data.glasses_y.Assign(value);
}

void CoreData::SetMoleType(MoleType value) {
    data.mole_type.Assign(static_cast<u32>(value));
}

void CoreData::SetMoleScale(u8 value) {
    data.mole_scale.Assign(value);
}

void CoreData::SetMoleX(u8 value) {
    data.mole_x.Assign(value);
}

void CoreData::SetMoleY(u8 value) {
    data.mole_y.Assign(value);
}

void CoreData::SetNickname(Nickname nickname) {
    name = nickname;
}

FontRegion CoreData::GetFontRegion() const {
    return static_cast<FontRegion>(data.font_region.Value());
}

FavoriteColor CoreData::GetFavoriteColor() const {
    return static_cast<FavoriteColor>(data.favorite_color.Value());
}

Gender CoreData::GetGender() const {
    return static_cast<Gender>(data.gender.Value());
}

u8 CoreData::GetHeight() const {
    return static_cast<u8>(data.height.Value());
}

u8 CoreData::GetBuild() const {
    return static_cast<u8>(data.build.Value());
}

u8 CoreData::GetType() const {
    return static_cast<u8>(data.type.Value());
}

u8 CoreData::GetRegionMove() const {
    return static_cast<u8>(data.region_move.Value());
}

FacelineType CoreData::GetFacelineType() const {
    return static_cast<FacelineType>(data.faceline_type.Value());
}

FacelineColor CoreData::GetFacelineColor() const {
    return static_cast<FacelineColor>(data.faceline_color.Value());
}

FacelineWrinkle CoreData::GetFacelineWrinkle() const {
    return static_cast<FacelineWrinkle>(data.faceline_wrinkle.Value());
}

FacelineMake CoreData::GetFacelineMake() const {
    return static_cast<FacelineMake>(data.faceline_makeup.Value());
}

HairType CoreData::GetHairType() const {
    return static_cast<HairType>(data.hair_type.Value());
}

CommonColor CoreData::GetHairColor() const {
    return static_cast<CommonColor>(data.hair_color.Value());
}

HairFlip CoreData::GetHairFlip() const {
    return static_cast<HairFlip>(data.hair_flip.Value());
}

EyeType CoreData::GetEyeType() const {
    return static_cast<EyeType>(data.eye_type.Value());
}

CommonColor CoreData::GetEyeColor() const {
    return static_cast<CommonColor>(data.eye_color.Value());
}

u8 CoreData::GetEyeScale() const {
    return static_cast<u8>(data.eye_scale.Value());
}

u8 CoreData::GetEyeAspect() const {
    return static_cast<u8>(data.eye_aspect.Value());
}

u8 CoreData::GetEyeRotate() const {
    return static_cast<u8>(data.eye_rotate.Value());
}

u8 CoreData::GetEyeX() const {
    return static_cast<u8>(data.eye_x.Value());
}

u8 CoreData::GetEyeY() const {
    return static_cast<u8>(data.eye_y.Value());
}

EyebrowType CoreData::GetEyebrowType() const {
    return static_cast<EyebrowType>(data.eyebrow_type.Value());
}

CommonColor CoreData::GetEyebrowColor() const {
    return static_cast<CommonColor>(data.eyebrow_color.Value());
}

u8 CoreData::GetEyebrowScale() const {
    return static_cast<u8>(data.eyebrow_scale.Value());
}

u8 CoreData::GetEyebrowAspect() const {
    return static_cast<u8>(data.eyebrow_aspect.Value());
}

u8 CoreData::GetEyebrowRotate() const {
    return static_cast<u8>(data.eyebrow_rotate.Value());
}

u8 CoreData::GetEyebrowX() const {
    return static_cast<u8>(data.eyebrow_x.Value());
}

u8 CoreData::GetEyebrowY() const {
    return static_cast<u8>(data.eyebrow_y.Value());
}

NoseType CoreData::GetNoseType() const {
    return static_cast<NoseType>(data.nose_type.Value());
}

u8 CoreData::GetNoseScale() const {
    return static_cast<u8>(data.nose_scale.Value());
}

u8 CoreData::GetNoseY() const {
    return static_cast<u8>(data.nose_y.Value());
}

MouthType CoreData::GetMouthType() const {
    return static_cast<MouthType>(data.mouth_type.Value());
}

CommonColor CoreData::GetMouthColor() const {
    return static_cast<CommonColor>(data.mouth_color.Value());
}

u8 CoreData::GetMouthScale() const {
    return static_cast<u8>(data.mouth_scale.Value());
}

u8 CoreData::GetMouthAspect() const {
    return static_cast<u8>(data.mouth_aspect.Value());
}

u8 CoreData::GetMouthY() const {
    return static_cast<u8>(data.mouth_y.Value());
}

CommonColor CoreData::GetBeardColor() const {
    return static_cast<CommonColor>(data.beard_color.Value());
}

BeardType CoreData::GetBeardType() const {
    return static_cast<BeardType>(data.beard_type.Value());
}

MustacheType CoreData::GetMustacheType() const {
    return static_cast<MustacheType>(data.mustache_type.Value());
}

u8 CoreData::GetMustacheScale() const {
    return static_cast<u8>(data.mustache_scale.Value());
}

u8 CoreData::GetMustacheY() const {
    return static_cast<u8>(data.mustache_y.Value());
}

GlassType CoreData::GetGlassType() const {
    return static_cast<GlassType>(data.glasses_type.Value());
}

CommonColor CoreData::GetGlassColor() const {
    return static_cast<CommonColor>(data.glasses_color.Value());
}

u8 CoreData::GetGlassScale() const {
    return static_cast<u8>(data.glasses_scale.Value());
}

u8 CoreData::GetGlassY() const {
    return static_cast<u8>(data.glasses_y.Value());
}

MoleType CoreData::GetMoleType() const {
    return static_cast<MoleType>(data.mole_type.Value());
}

u8 CoreData::GetMoleScale() const {
    return static_cast<u8>(data.mole_scale.Value());
}

u8 CoreData::GetMoleX() const {
    return static_cast<u8>(data.mole_x.Value());
}

u8 CoreData::GetMoleY() const {
    return static_cast<u8>(data.mole_y.Value());
}

Nickname CoreData::GetNickname() const {
    return name;
}

Nickname CoreData::GetDefaultNickname() const {
    return {u'n', u'o', u' ', u'n', u'a', u'm', u'e'};
}

Nickname CoreData::GetInvalidNickname() const {
    return {u'?', u'?', u'?'};
}

}

namespace Service::Mii::RawData {

constexpr std::array<u8, static_cast<u8>(FacelineColor::Count)> FromVer3FacelineColorTable{
    0x0, 0x1, 0x2, 0x3, 0x4, 0x5, 0x0, 0x1, 0x5, 0x5,
};

constexpr std::array<u8, static_cast<u8>(CommonColor::Count)> FromVer3HairColorTable{
    0x0, 0x1, 0x2, 0x3, 0x4, 0x5, 0x6, 0x7, 0x0, 0x4, 0x3, 0x5, 0x4, 0x4, 0x6, 0x2, 0x0,
    0x6, 0x4, 0x3, 0x2, 0x2, 0x7, 0x3, 0x2, 0x2, 0x2, 0x2, 0x2, 0x2, 0x2, 0x2, 0x2, 0x2,
    0x2, 0x2, 0x2, 0x2, 0x2, 0x2, 0x2, 0x4, 0x4, 0x4, 0x4, 0x4, 0x4, 0x4, 0x0, 0x0, 0x4,
    0x4, 0x4, 0x4, 0x4, 0x4, 0x0, 0x0, 0x0, 0x4, 0x4, 0x4, 0x4, 0x4, 0x4, 0x5, 0x5, 0x5,
    0x4, 0x4, 0x4, 0x4, 0x4, 0x4, 0x4, 0x5, 0x7, 0x5, 0x7, 0x7, 0x7, 0x7, 0x7, 0x6, 0x7,
    0x7, 0x7, 0x7, 0x7, 0x3, 0x7, 0x7, 0x7, 0x7, 0x7, 0x0, 0x4, 0x4, 0x4, 0x4,
};

constexpr std::array<u8, static_cast<u8>(CommonColor::Count)> FromVer3EyeColorTable{
    0x0, 0x2, 0x2, 0x2, 0x1, 0x3, 0x2, 0x3, 0x0, 0x1, 0x2, 0x3, 0x4, 0x5, 0x2, 0x2, 0x4,
    0x2, 0x1, 0x2, 0x2, 0x2, 0x2, 0x2, 0x2, 0x2, 0x2, 0x2, 0x2, 0x2, 0x2, 0x2, 0x2, 0x2,
    0x2, 0x2, 0x2, 0x2, 0x0, 0x0, 0x4, 0x4, 0x4, 0x4, 0x4, 0x4, 0x4, 0x1, 0x0, 0x4, 0x4,
    0x4, 0x4, 0x4, 0x4, 0x4, 0x0, 0x5, 0x5, 0x5, 0x5, 0x5, 0x5, 0x5, 0x5, 0x5, 0x5, 0x5,
    0x5, 0x5, 0x5, 0x5, 0x5, 0x5, 0x5, 0x3, 0x3, 0x3, 0x3, 0x3, 0x3, 0x3, 0x3, 0x2, 0x2,
    0x3, 0x3, 0x3, 0x3, 0x2, 0x2, 0x2, 0x2, 0x2, 0x1, 0x1, 0x1, 0x1, 0x1, 0x1,
};

constexpr std::array<u8, static_cast<u8>(CommonColor::Count)> FromVer3MouthlineColorTable{
    0x4, 0x4, 0x4, 0x4, 0x4, 0x4, 0x4, 0x3, 0x4, 0x4, 0x4, 0x4, 0x4, 0x4, 0x4, 0x1, 0x4,
    0x4, 0x4, 0x0, 0x1, 0x2, 0x3, 0x4, 0x4, 0x2, 0x3, 0x3, 0x4, 0x4, 0x4, 0x4, 0x1, 0x4,
    0x4, 0x2, 0x3, 0x3, 0x4, 0x4, 0x4, 0x4, 0x4, 0x4, 0x4, 0x3, 0x3, 0x3, 0x4, 0x4, 0x4,
    0x3, 0x3, 0x3, 0x3, 0x3, 0x4, 0x4, 0x4, 0x4, 0x4, 0x3, 0x3, 0x3, 0x3, 0x4, 0x4, 0x4,
    0x4, 0x3, 0x3, 0x3, 0x3, 0x3, 0x3, 0x4, 0x4, 0x3, 0x3, 0x3, 0x3, 0x3, 0x3, 0x4, 0x3,
    0x3, 0x3, 0x3, 0x3, 0x4, 0x0, 0x3, 0x3, 0x3, 0x3, 0x4, 0x3, 0x3, 0x3, 0x3,
};

constexpr std::array<u8, static_cast<u8>(CommonColor::Count)> FromVer3GlassColorTable{
    0x0, 0x1, 0x1, 0x1, 0x5, 0x1, 0x1, 0x4, 0x0, 0x5, 0x1, 0x1, 0x3, 0x5, 0x1, 0x2, 0x3,
    0x4, 0x5, 0x4, 0x2, 0x2, 0x4, 0x4, 0x2, 0x2, 0x2, 0x2, 0x2, 0x2, 0x2, 0x2, 0x2, 0x2,
    0x2, 0x2, 0x2, 0x2, 0x3, 0x3, 0x3, 0x3, 0x3, 0x3, 0x3, 0x3, 0x3, 0x3, 0x3, 0x3, 0x3,
    0x3, 0x3, 0x3, 0x3, 0x3, 0x0, 0x0, 0x0, 0x5, 0x5, 0x5, 0x5, 0x5, 0x5, 0x0, 0x5, 0x5,
    0x5, 0x5, 0x5, 0x5, 0x5, 0x5, 0x5, 0x5, 0x5, 0x5, 0x5, 0x5, 0x5, 0x5, 0x5, 0x1, 0x4,
    0x4, 0x4, 0x4, 0x4, 0x4, 0x4, 0x4, 0x4, 0x4, 0x5, 0x5, 0x5, 0x5, 0x5, 0x5,
};

constexpr std::array<u8, static_cast<u8>(GlassType::Count)> FromVer3GlassTypeTable{
    0x0, 0x1, 0x2, 0x3, 0x4, 0x5, 0x6, 0x7, 0x8, 0x1,
    0x2, 0x1, 0x3, 0x7, 0x7, 0x6, 0x7, 0x8, 0x7, 0x7,
};

constexpr std::array<u8, 8> Ver3FacelineColorTable{
    0x0, 0x1, 0x2, 0x3, 0x4, 0x5,
};

constexpr std::array<u8, 8> Ver3HairColorTable{
    0x8, 0x1, 0x2, 0x3, 0x4, 0x5, 0x6, 0x7,
};

constexpr std::array<u8, 6> Ver3EyeColorTable{
    0x8, 0x9, 0xa, 0xb, 0xc, 0xd,
};

constexpr std::array<u8, 5> Ver3MouthColorTable{
    0x13, 0x14, 0x15, 0x16, 0x17,
};

constexpr std::array<u8, 7> Ver3GlassColorTable{
    0x8, 0xe, 0xf, 0x10, 0x11, 0x12, 0x0,
};

const std::array<u8, 62> EyeRotateLookup{
    0x03, 0x04, 0x04, 0x04, 0x03, 0x04, 0x04, 0x04, 0x03, 0x04, 0x04, 0x04, 0x04, 0x03, 0x03, 0x04,
    0x04, 0x04, 0x03, 0x03, 0x04, 0x03, 0x04, 0x03, 0x03, 0x04, 0x03, 0x04, 0x04, 0x03, 0x04, 0x04,
    0x04, 0x03, 0x03, 0x03, 0x04, 0x04, 0x03, 0x03, 0x03, 0x04, 0x04, 0x03, 0x03, 0x03, 0x03, 0x03,
    0x03, 0x03, 0x03, 0x03, 0x04, 0x04, 0x04, 0x04, 0x03, 0x04, 0x04, 0x03, 0x04, 0x04,
};

const std::array<u8, 24> EyebrowRotateLookup{
    0x06, 0x06, 0x05, 0x07, 0x06, 0x07, 0x06, 0x07, 0x04, 0x07, 0x06, 0x08,
    0x05, 0x05, 0x06, 0x06, 0x07, 0x07, 0x06, 0x06, 0x05, 0x06, 0x07, 0x05,
};

const std::array<Service::Mii::DefaultMii, 2> BaseMii{
    Service::Mii::DefaultMii{
        .face_type = 0,
        .face_color = 0,
        .face_wrinkle = 0,
        .face_makeup = 0,
        .hair_type = 33,
        .hair_color = 1,
        .hair_flip = 0,
        .eye_type = 2,
        .eye_color = 0,
        .eye_scale = 4,
        .eye_aspect = 3,
        .eye_rotate = 4,
        .eye_x = 2,
        .eye_y = 12,
        .eyebrow_type = 6,
        .eyebrow_color = 1,
        .eyebrow_scale = 4,
        .eyebrow_aspect = 3,
        .eyebrow_rotate = 6,
        .eyebrow_x = 2,
        .eyebrow_y = 10,
        .nose_type = 1,
        .nose_scale = 4,
        .nose_y = 9,
        .mouth_type = 23,
        .mouth_color = 0,
        .mouth_scale = 4,
        .mouth_aspect = 3,
        .mouth_y = 13,
        .mustache_type = 0,
        .beard_type = 0,
        .beard_color = 0,
        .mustache_scale = 4,
        .mustache_y = 10,
        .glasses_type = 0,
        .glasses_color = 0,
        .glasses_scale = 4,
        .glasses_y = 10,
        .mole_type = 0,
        .mole_scale = 4,
        .mole_x = 2,
        .mole_y = 20,
        .height = 64,
        .weight = 64,
        .gender = 0,
        .favorite_color = 0,
        .region_move = 0,
        .font_region = 0,
        .type = 0,
        .nickname = {u'n', u'o', u' ', u'n', u'a', u'm', u'e'},
    },
    Service::Mii::DefaultMii{
        .face_type = 0,
        .face_color = 0,
        .face_wrinkle = 0,
        .face_makeup = 0,
        .hair_type = 12,
        .hair_color = 1,
        .hair_flip = 0,
        .eye_type = 4,
        .eye_color = 0,
        .eye_scale = 4,
        .eye_aspect = 3,
        .eye_rotate = 3,
        .eye_x = 2,
        .eye_y = 12,
        .eyebrow_type = 0,
        .eyebrow_color = 1,
        .eyebrow_scale = 4,
        .eyebrow_aspect = 3,
        .eyebrow_rotate = 6,
        .eyebrow_x = 2,
        .eyebrow_y = 10,
        .nose_type = 1,
        .nose_scale = 4,
        .nose_y = 9,
        .mouth_type = 23,
        .mouth_color = 0,
        .mouth_scale = 4,
        .mouth_aspect = 3,
        .mouth_y = 13,
        .mustache_type = 0,
        .beard_type = 0,
        .beard_color = 0,
        .mustache_scale = 4,
        .mustache_y = 10,
        .glasses_type = 0,
        .glasses_color = 0,
        .glasses_scale = 4,
        .glasses_y = 10,
        .mole_type = 0,
        .mole_scale = 4,
        .mole_x = 2,
        .mole_y = 20,
        .height = 64,
        .weight = 64,
        .gender = 1,
        .favorite_color = 0,
        .region_move = 0,
        .font_region = 0,
        .type = 0,
        .nickname = {u'n', u'o', u' ', u'n', u'a', u'm', u'e'},
    },
};

const std::array<Service::Mii::DefaultMii, 6> DefaultMii{
    Service::Mii::DefaultMii{
        .face_type = 0,
        .face_color = 4,
        .face_wrinkle = 0,
        .face_makeup = 0,
        .hair_type = 68,
        .hair_color = 0,
        .hair_flip = 0,
        .eye_type = 2,
        .eye_color = 0,
        .eye_scale = 4,
        .eye_aspect = 3,
        .eye_rotate = 4,
        .eye_x = 2,
        .eye_y = 12,
        .eyebrow_type = 6,
        .eyebrow_color = 0,
        .eyebrow_scale = 4,
        .eyebrow_aspect = 3,
        .eyebrow_rotate = 6,
        .eyebrow_x = 2,
        .eyebrow_y = 10,
        .nose_type = 1,
        .nose_scale = 4,
        .nose_y = 9,
        .mouth_type = 23,
        .mouth_color = 0,
        .mouth_scale = 4,
        .mouth_aspect = 3,
        .mouth_y = 13,
        .mustache_type = 0,
        .beard_type = 0,
        .beard_color = 0,
        .mustache_scale = 4,
        .mustache_y = 10,
        .glasses_type = 0,
        .glasses_color = 0,
        .glasses_scale = 4,
        .glasses_y = 10,
        .mole_type = 0,
        .mole_scale = 4,
        .mole_x = 2,
        .mole_y = 20,
        .height = 64,
        .weight = 64,
        .gender = 0,
        .favorite_color = 4,
        .region_move = 0,
        .font_region = 0,
        .type = 0,
        .nickname = {u'n', u'o', u' ', u'n', u'a', u'm', u'e'},
    },
    Service::Mii::DefaultMii{
        .face_type = 0,
        .face_color = 0,
        .face_wrinkle = 0,
        .face_makeup = 0,
        .hair_type = 55,
        .hair_color = 6,
        .hair_flip = 0,
        .eye_type = 2,
        .eye_color = 4,
        .eye_scale = 4,
        .eye_aspect = 3,
        .eye_rotate = 4,
        .eye_x = 2,
        .eye_y = 12,
        .eyebrow_type = 6,
        .eyebrow_color = 6,
        .eyebrow_scale = 4,
        .eyebrow_aspect = 3,
        .eyebrow_rotate = 6,
        .eyebrow_x = 2,
        .eyebrow_y = 10,
        .nose_type = 1,
        .nose_scale = 4,
        .nose_y = 9,
        .mouth_type = 23,
        .mouth_color = 0,
        .mouth_scale = 4,
        .mouth_aspect = 3,
        .mouth_y = 13,
        .mustache_type = 0,
        .beard_type = 0,
        .beard_color = 0,
        .mustache_scale = 4,
        .mustache_y = 10,
        .glasses_type = 0,
        .glasses_color = 0,
        .glasses_scale = 4,
        .glasses_y = 10,
        .mole_type = 0,
        .mole_scale = 4,
        .mole_x = 2,
        .mole_y = 20,
        .height = 64,
        .weight = 64,
        .gender = 0,
        .favorite_color = 5,
        .region_move = 0,
        .font_region = 0,
        .type = 0,
        .nickname = {u'n', u'o', u' ', u'n', u'a', u'm', u'e'},
    },
    Service::Mii::DefaultMii{
        .face_type = 0,
        .face_color = 1,
        .face_wrinkle = 0,
        .face_makeup = 0,
        .hair_type = 33,
        .hair_color = 1,
        .hair_flip = 0,
        .eye_type = 2,
        .eye_color = 0,
        .eye_scale = 4,
        .eye_aspect = 3,
        .eye_rotate = 4,
        .eye_x = 2,
        .eye_y = 12,
        .eyebrow_type = 6,
        .eyebrow_color = 1,
        .eyebrow_scale = 4,
        .eyebrow_aspect = 3,
        .eyebrow_rotate = 6,
        .eyebrow_x = 2,
        .eyebrow_y = 10,
        .nose_type = 1,
        .nose_scale = 4,
        .nose_y = 9,
        .mouth_type = 23,
        .mouth_color = 0,
        .mouth_scale = 4,
        .mouth_aspect = 3,
        .mouth_y = 13,
        .mustache_type = 0,
        .beard_type = 0,
        .beard_color = 0,
        .mustache_scale = 4,
        .mustache_y = 10,
        .glasses_type = 0,
        .glasses_color = 0,
        .glasses_scale = 4,
        .glasses_y = 10,
        .mole_type = 0,
        .mole_scale = 4,
        .mole_x = 2,
        .mole_y = 20,
        .height = 64,
        .weight = 64,
        .gender = 0,
        .favorite_color = 0,
        .region_move = 0,
        .font_region = 0,
        .type = 0,
        .nickname = {u'n', u'o', u' ', u'n', u'a', u'm', u'e'},
    },
    Service::Mii::DefaultMii{
        .face_type = 0,
        .face_color = 2,
        .face_wrinkle = 0,
        .face_makeup = 0,
        .hair_type = 24,
        .hair_color = 0,
        .hair_flip = 0,
        .eye_type = 4,
        .eye_color = 0,
        .eye_scale = 4,
        .eye_aspect = 3,
        .eye_rotate = 3,
        .eye_x = 2,
        .eye_y = 12,
        .eyebrow_type = 0,
        .eyebrow_color = 0,
        .eyebrow_scale = 4,
        .eyebrow_aspect = 3,
        .eyebrow_rotate = 6,
        .eyebrow_x = 2,
        .eyebrow_y = 10,
        .nose_type = 1,
        .nose_scale = 4,
        .nose_y = 9,
        .mouth_type = 23,
        .mouth_color = 0,
        .mouth_scale = 4,
        .mouth_aspect = 3,
        .mouth_y = 13,
        .mustache_type = 0,
        .beard_type = 0,
        .beard_color = 0,
        .mustache_scale = 4,
        .mustache_y = 10,
        .glasses_type = 0,
        .glasses_color = 0,
        .glasses_scale = 4,
        .glasses_y = 10,
        .mole_type = 0,
        .mole_scale = 4,
        .mole_x = 2,
        .mole_y = 20,
        .height = 64,
        .weight = 64,
        .gender = 1,
        .favorite_color = 2,
        .region_move = 0,
        .font_region = 0,
        .type = 0,
        .nickname = {u'n', u'o', u' ', u'n', u'a', u'm', u'e'},
    },
    Service::Mii::DefaultMii{
        .face_type = 0,
        .face_color = 0,
        .face_wrinkle = 0,
        .face_makeup = 0,
        .hair_type = 14,
        .hair_color = 7,
        .hair_flip = 0,
        .eye_type = 4,
        .eye_color = 5,
        .eye_scale = 4,
        .eye_aspect = 3,
        .eye_rotate = 3,
        .eye_x = 2,
        .eye_y = 12,
        .eyebrow_type = 0,
        .eyebrow_color = 7,
        .eyebrow_scale = 4,
        .eyebrow_aspect = 3,
        .eyebrow_rotate = 6,
        .eyebrow_x = 2,
        .eyebrow_y = 10,
        .nose_type = 1,
        .nose_scale = 4,
        .nose_y = 9,
        .mouth_type = 23,
        .mouth_color = 0,
        .mouth_scale = 4,
        .mouth_aspect = 3,
        .mouth_y = 13,
        .mustache_type = 0,
        .beard_type = 0,
        .beard_color = 0,
        .mustache_scale = 4,
        .mustache_y = 10,
        .glasses_type = 0,
        .glasses_color = 0,
        .glasses_scale = 4,
        .glasses_y = 10,
        .mole_type = 0,
        .mole_scale = 4,
        .mole_x = 2,
        .mole_y = 20,
        .height = 64,
        .weight = 64,
        .gender = 1,
        .favorite_color = 6,
        .region_move = 0,
        .font_region = 0,
        .type = 0,
        .nickname = {u'n', u'o', u' ', u'n', u'a', u'm', u'e'},
    },
    Service::Mii::DefaultMii{
        .face_type = 0,
        .face_color = 0,
        .face_wrinkle = 0,
        .face_makeup = 0,
        .hair_type = 12,
        .hair_color = 1,
        .hair_flip = 0,
        .eye_type = 4,
        .eye_color = 0,
        .eye_scale = 4,
        .eye_aspect = 3,
        .eye_rotate = 3,
        .eye_x = 2,
        .eye_y = 12,
        .eyebrow_type = 0,
        .eyebrow_color = 1,
        .eyebrow_scale = 4,
        .eyebrow_aspect = 3,
        .eyebrow_rotate = 6,
        .eyebrow_x = 2,
        .eyebrow_y = 10,
        .nose_type = 1,
        .nose_scale = 4,
        .nose_y = 9,
        .mouth_type = 23,
        .mouth_color = 0,
        .mouth_scale = 4,
        .mouth_aspect = 3,
        .mouth_y = 13,
        .mustache_type = 0,
        .beard_type = 0,
        .beard_color = 0,
        .mustache_scale = 4,
        .mustache_y = 10,
        .glasses_type = 0,
        .glasses_color = 0,
        .glasses_scale = 4,
        .glasses_y = 10,
        .mole_type = 0,
        .mole_scale = 4,
        .mole_x = 2,
        .mole_y = 20,
        .height = 64,
        .weight = 64,
        .gender = 1,
        .favorite_color = 7,
        .region_move = 0,
        .font_region = 0,
        .type = 0,
        .nickname = {u'n', u'o', u' ', u'n', u'a', u'm', u'e'},
    },

};

const std::array<RandomMiiData4, 18> RandomMiiFaceline{
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Black),
        .values_count = 10,
        .values = {0, 0, 1, 1, 2, 3, 4, 5, 9, 9},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Black),
        .values_count = 10,
        .values = {0, 0, 1, 1, 2, 3, 4, 5, 9, 9},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Black),
        .values_count = 10,
        .values = {0, 0, 1, 1, 2, 3, 4, 5, 9, 9},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::White),
        .values_count = 12,
        .values = {0, 0, 1, 2, 2, 3, 4, 5, 6, 7, 10, 11},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::White),
        .values_count = 13,
        .values = {0, 1, 2, 2, 3, 4, 5, 6, 6, 7, 7, 10, 11},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::White),
        .values_count = 12,
        .values = {0, 0, 1, 2, 2, 3, 4, 5, 6, 7, 10, 11},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 12,
        .values = {0, 0, 1, 2, 2, 3, 4, 5, 6, 7, 10, 11},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 13,
        .values = {0, 1, 2, 2, 3, 4, 5, 6, 6, 7, 7, 10, 11},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 12,
        .values = {0, 0, 1, 2, 2, 3, 4, 5, 6, 7, 10, 11},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Black),
        .values_count = 10,
        .values = {0, 0, 1, 1, 2, 3, 4, 5, 9, 9},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Black),
        .values_count = 10,
        .values = {0, 0, 1, 1, 2, 3, 4, 5, 9, 9},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Black),
        .values_count = 10,
        .values = {0, 0, 1, 1, 2, 3, 4, 5, 9, 9},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::White),
        .values_count = 12,
        .values = {0, 0, 0, 1, 1, 1, 2, 3, 4, 5, 8, 10},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::White),
        .values_count = 12,
        .values = {0, 0, 0, 1, 1, 1, 2, 3, 4, 5, 8, 10},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::White),
        .values_count = 12,
        .values = {0, 0, 0, 1, 1, 1, 2, 3, 4, 5, 8, 10},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 12,
        .values = {0, 0, 0, 1, 1, 1, 2, 3, 4, 5, 8, 10},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 12,
        .values = {0, 0, 0, 1, 1, 1, 2, 3, 4, 5, 8, 10},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 12,
        .values = {0, 0, 0, 1, 1, 1, 2, 3, 4, 5, 8, 10},
    },
};

const std::array<RandomMiiData3, 6> RandomMiiFacelineColor{
    RandomMiiData3{
        .arg_1 = 0,
        .arg_2 = 0,
        .values_count = 10,
        .values = {2, 2, 4, 4, 4, 4, 5, 5, 5, 5},
    },
    RandomMiiData3{
        .arg_1 = 0,
        .arg_2 = 1,
        .values_count = 10,
        .values = {0, 0, 0, 0, 1, 1, 2, 3, 3, 3},
    },
    RandomMiiData3{
        .arg_1 = 0,
        .arg_2 = 2,
        .values_count = 10,
        .values = {0, 0, 1, 1, 1, 1, 1, 1, 1, 2},
    },
    RandomMiiData3{
        .arg_1 = 1,
        .arg_2 = 0,
        .values_count = 10,
        .values = {2, 2, 4, 4, 4, 4, 5, 5, 5, 5},
    },
    RandomMiiData3{
        .arg_1 = 1,
        .arg_2 = 1,
        .values_count = 10,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 1, 3},
    },
    RandomMiiData3{
        .arg_1 = 1,
        .arg_2 = 2,
        .values_count = 10,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1},
    },
};

const std::array<RandomMiiData4, 18> RandomMiiFacelineWrinkle{
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Black),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Black),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Black),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8, 8},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::White),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 2, 3, 4, 5, 6, 7, 8, 8, 9},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::White),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 2, 3, 4, 5, 6, 7, 8, 8, 9},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::White),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 20,
        .values = {9, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 20,
        .values = {9, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 20,
        .values = {9, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Black),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Black),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Black),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::White),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 3, 4, 4, 8, 8},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::White),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 3, 4, 4, 8, 8},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::White),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 3, 4, 4},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 20,
        .values = {9, 9, 9, 9, 9, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 11, 11, 11, 11, 11},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 20,
        .values = {9, 9, 9, 9, 9, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 11, 11, 11, 11, 11},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 20,
        .values = {9, 9, 9, 9, 9, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 11, 11, 11, 11, 11},
    },
};

const std::array<RandomMiiData4, 18> RandomMiiFacelineMakeup{
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Black),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Black),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 9, 9, 9, 9},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Black),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 9, 9},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::White),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 9, 9, 9},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::White),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 9, 9, 9},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::White),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 9, 9, 9},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 9, 9, 9},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 9, 9, 9},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 9, 9, 9},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Black),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 2, 2},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Black),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 9, 9},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Black),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 9, 9},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::White),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 2, 3, 3, 4, 5, 5, 6, 7, 8, 9},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::White),
        .values_count = 20,
        .values = {0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::White),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 6, 7, 8, 9, 9},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9},
    },
};

const std::array<RandomMiiData4, 18> RandomMiiHairType{
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Black),
        .values_count = 30,
        .values = {13, 23, 30, 31, 32, 33, 34, 35, 36, 37, 38, 40, 43, 44, 45,
                   47, 48, 49, 50, 51, 52, 54, 56, 57, 64, 66, 75, 76, 86, 89},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Black),
        .values_count = 31,
        .values = {13, 23, 30, 31, 32, 33, 34, 35, 36, 37, 38, 40, 43, 44, 45, 47,
                   48, 49, 50, 51, 52, 54, 56, 57, 64, 66, 73, 75, 81, 86, 87},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Black),
        .values_count = 31,
        .values = {13, 23, 30, 31, 32, 33, 34, 35, 36, 37, 38, 40, 43, 44, 45, 47,
                   48, 49, 50, 51, 52, 54, 56, 57, 64, 66, 73, 75, 81, 86, 87},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::White),
        .values_count = 38,
        .values = {13, 23, 30, 31, 32, 33, 34, 36, 37, 38, 40, 42, 43, 44, 45, 47, 48, 49, 50,
                   51, 52, 53, 54, 55, 56, 58, 59, 60, 64, 65, 66, 67, 68, 70, 75, 76, 86, 89},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::White),
        .values_count = 39,
        .values = {13, 23, 30, 31, 32, 33, 34, 36, 37, 38, 39, 40, 43, 44, 45, 47, 48, 49, 50, 51,
                   52, 53, 54, 55, 56, 58, 59, 60, 64, 65, 66, 67, 68, 70, 73, 75, 81, 86, 87},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::White),
        .values_count = 39,
        .values = {13, 23, 30, 31, 32, 33, 34, 36, 37, 38, 39, 40, 43, 44, 45, 47, 48, 49, 50, 51,
                   52, 53, 54, 55, 56, 58, 59, 60, 64, 65, 66, 67, 68, 70, 73, 75, 81, 86, 87},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 18,
        .values = {13, 23, 30, 36, 37, 41, 45, 47, 51, 53, 54, 55, 58, 59, 65, 67, 86, 88},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 19,
        .values = {13, 23, 30, 36, 37, 39, 41, 45, 47, 51, 53, 54, 55, 58, 59, 65, 67, 86, 88},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 19,
        .values = {13, 23, 30, 36, 37, 39, 41, 45, 47, 51, 53, 54, 55, 58, 59, 65, 67, 86, 88},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Black),
        .values_count = 39,
        .values = {0,  1,  2,  3,  4,  5,  6,  8,  9,  10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20,
                   21, 22, 24, 25, 26, 28, 46, 50, 61, 62, 63, 64, 69, 76, 77, 79, 80, 83, 85},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Black),
        .values_count = 42,
        .values = {0,  1,  2,  3,  4,  5,  6,  8,  9,  10, 11, 12, 13, 14,
                   15, 16, 17, 18, 19, 20, 21, 22, 24, 25, 26, 28, 46, 50,
                   61, 62, 63, 64, 69, 72, 74, 77, 78, 82, 83, 84, 85, 87},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Black),
        .values_count = 42,
        .values = {0,  1,  2,  3,  4,  5,  6,  8,  9,  10, 11, 12, 13, 14,
                   15, 16, 17, 18, 19, 20, 21, 22, 24, 25, 26, 28, 46, 50,
                   61, 62, 63, 64, 69, 72, 74, 77, 78, 82, 83, 84, 85, 87},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::White),
        .values_count = 44,
        .values = {0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12, 13, 14,
                   15, 16, 17, 18, 19, 20, 21, 22, 24, 25, 26, 27, 29, 42, 50,
                   58, 60, 62, 63, 64, 69, 71, 76, 79, 80, 81, 82, 83, 86},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::White),
        .values_count = 44,
        .values = {0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12, 13, 14,
                   15, 16, 17, 18, 19, 20, 21, 22, 24, 25, 26, 27, 29, 50, 58,
                   60, 62, 63, 64, 69, 71, 72, 74, 79, 81, 82, 83, 84, 85},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::White),
        .values_count = 44,
        .values = {0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12, 13, 14,
                   15, 16, 17, 18, 19, 20, 21, 22, 24, 25, 26, 27, 29, 50, 58,
                   60, 62, 63, 64, 69, 71, 72, 74, 79, 81, 82, 83, 84, 85},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 24,
        .values = {0,  1,  2,  3,  4,  5,  6,  10, 11, 12, 13, 14,
                   16, 17, 18, 20, 21, 24, 25, 58, 62, 69, 76, 83},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 27,
        .values = {0,  1,  2,  3,  4,  5,  6,  10, 11, 12, 13, 14, 16, 17,
                   18, 20, 21, 24, 25, 58, 62, 69, 74, 76, 81, 83, 85},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 27,
        .values = {0,  1,  2,  3,  4,  5,  6,  10, 11, 12, 13, 14, 16, 17,
                   18, 20, 21, 24, 25, 58, 62, 69, 74, 76, 81, 83, 85},
    },
};

const std::array<RandomMiiData3, 9> RandomMiiHairColor{
    RandomMiiData3{
        .arg_1 = 0,
        .arg_2 = 0,
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    },
    RandomMiiData3{
        .arg_1 = 0,
        .arg_2 = 1,
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    },
    RandomMiiData3{
        .arg_1 = 0,
        .arg_2 = 2,
        .values_count = 20,
        .values = {0, 0, 0, 0, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4},
    },
    RandomMiiData3{
        .arg_1 = 1,
        .arg_2 = 0,
        .values_count = 20,
        .values = {2, 3, 3, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 7, 7, 7, 7, 7, 7, 7},
    },
    RandomMiiData3{
        .arg_1 = 1,
        .arg_2 = 1,
        .values_count = 20,
        .values = {2, 3, 3, 3, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 7, 7, 7, 7, 7, 7},
    },
    RandomMiiData3{
        .arg_1 = 1,
        .arg_2 = 2,
        .values_count = 20,
        .values = {2, 3, 3, 4, 4, 4, 4, 4, 4, 5, 6, 6, 6, 6, 7, 7, 7, 7, 7, 7},
    },
    RandomMiiData3{
        .arg_1 = 2,
        .arg_2 = 0,
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1},
    },
    RandomMiiData3{
        .arg_1 = 2,
        .arg_2 = 1,
        .values_count = 20,
        .values = {0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 2, 3, 3, 3, 3, 3},
    },
    RandomMiiData3{
        .arg_1 = 2,
        .arg_2 = 2,
        .values_count = 20,
        .values = {4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4},
    },
};

const std::array<RandomMiiData4, 18> RandomMiiEyeType{
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Black),
        .values_count = 26,
        .values = {2,  3,  5,  7,  8,  9,  11, 12, 13, 15, 16, 18, 27,
                   29, 32, 34, 36, 38, 39, 41, 43, 47, 49, 51, 53, 57},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Black),
        .values_count = 26,
        .values = {2,  3,  5,  7,  8,  9,  11, 12, 13, 15, 16, 18, 27,
                   29, 32, 34, 36, 38, 39, 41, 43, 47, 49, 51, 53, 57},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Black),
        .values_count = 27,
        .values = {2,  3,  5,  7,  8,  9,  11, 12, 13, 15, 16, 18, 26, 27,
                   29, 32, 34, 36, 38, 39, 41, 43, 47, 48, 49, 53, 57},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::White),
        .values_count = 35,
        .values = {2,  3,  5,  6,  7,  8,  9,  11, 12, 13, 15, 16, 17, 18, 21, 22, 27, 29,
                   31, 32, 34, 36, 37, 38, 39, 41, 43, 44, 47, 49, 51, 53, 55, 56, 57},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::White),
        .values_count = 35,
        .values = {2,  3,  5,  6,  7,  8,  9,  11, 12, 13, 15, 16, 17, 18, 21, 22, 27, 29,
                   31, 32, 34, 36, 37, 38, 39, 41, 43, 44, 47, 49, 51, 53, 55, 56, 57},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::White),
        .values_count = 35,
        .values = {2,  3,  5,  6,  7,  8,  9,  11, 12, 13, 15, 16, 18, 21, 22, 26, 27, 29,
                   31, 32, 34, 36, 37, 38, 39, 41, 43, 44, 47, 48, 49, 50, 53, 56, 57},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 30,
        .values = {2,  3,  5,  7,  8,  9,  11, 12, 13, 14, 15, 16, 17, 18, 21,
                   22, 31, 32, 34, 36, 37, 39, 41, 44, 49, 51, 53, 55, 56, 57},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 30,
        .values = {2,  3,  5,  7,  8,  9,  11, 12, 13, 14, 15, 16, 17, 18, 21,
                   22, 31, 32, 34, 36, 37, 39, 41, 44, 49, 51, 53, 55, 56, 57},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 30,
        .values = {2,  3,  5,  7,  8,  9,  11, 12, 13, 14, 15, 16, 18, 21, 22,
                   26, 31, 32, 34, 36, 37, 39, 41, 44, 48, 49, 50, 51, 53, 57},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Black),
        .values_count = 39,
        .values = {0,  1,  2,  4,  5,  7,  8,  9,  10, 11, 12, 13, 15, 16, 18, 19, 23, 24, 25, 27,
                   28, 29, 32, 33, 34, 35, 38, 39, 40, 41, 42, 45, 46, 47, 48, 53, 54, 57, 59},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Black),
        .values_count = 39,
        .values = {0,  1,  2,  4,  5,  7,  8,  9,  10, 11, 12, 13, 15, 16, 18, 19, 23, 24, 25, 27,
                   28, 29, 32, 33, 34, 35, 38, 39, 40, 41, 42, 45, 46, 47, 48, 53, 54, 57, 59},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Black),
        .values_count = 40,
        .values = {0,  1,  2,  4,  5,  7,  8,  9,  10, 11, 12, 13, 15, 16, 18, 19, 23, 24, 25, 26,
                   27, 28, 29, 32, 33, 34, 35, 38, 39, 40, 41, 42, 45, 46, 47, 48, 53, 54, 57, 59},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::White),
        .values_count = 46,
        .values = {0,  1,  2,  4,  5,  6,  7,  8,  9,  10, 11, 12, 13, 15, 16, 17,
                   18, 19, 20, 21, 23, 24, 25, 27, 28, 29, 30, 32, 33, 34, 35, 37,
                   38, 39, 40, 41, 42, 45, 46, 47, 48, 53, 54, 57, 58, 59},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::White),
        .values_count = 46,
        .values = {0,  1,  2,  4,  5,  6,  7,  8,  9,  10, 11, 12, 13, 15, 16, 17,
                   18, 19, 20, 21, 23, 24, 25, 27, 28, 29, 30, 32, 33, 34, 35, 37,
                   38, 39, 40, 41, 42, 45, 46, 47, 48, 53, 54, 57, 58, 59},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::White),
        .values_count = 46,
        .values = {0,  1,  2,  4,  5,  6,  7,  8,  9,  10, 11, 12, 13, 15, 16, 18,
                   19, 20, 21, 23, 24, 25, 26, 27, 28, 29, 30, 32, 33, 34, 35, 37,
                   38, 39, 40, 41, 42, 45, 46, 47, 48, 53, 54, 57, 58, 59},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 34,
        .values = {0,  1,  2,  4,  5,  7,  8,  9,  10, 11, 12, 13, 15, 16, 18, 19, 23,
                   24, 25, 27, 28, 29, 32, 33, 34, 35, 38, 39, 40, 41, 42, 45, 46, 47},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 34,
        .values = {0,  1,  2,  4,  5,  7,  8,  9,  10, 11, 12, 13, 15, 16, 18, 19, 23,
                   24, 25, 27, 28, 29, 32, 33, 34, 35, 38, 39, 40, 41, 42, 45, 46, 47},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 35,
        .values = {0,  1,  2,  4,  5,  7,  8,  9,  10, 11, 12, 13, 15, 16, 18, 19, 23, 24,
                   25, 26, 27, 28, 29, 32, 33, 34, 35, 38, 39, 40, 41, 42, 45, 46, 47},
    },
};

const std::array<RandomMiiData2, 3> RandomMiiEyeColor{
    RandomMiiData2{
        .arg_1 = 0,
        .values_count = 10,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 1},
    },
    RandomMiiData2{
        .arg_1 = 1,
        .values_count = 10,
        .values = {0, 1, 1, 2, 3, 3, 4, 4, 4, 5},
    },
    RandomMiiData2{
        .arg_1 = 2,
        .values_count = 10,
        .values = {0, 0, 0, 0, 0, 0, 0, 0, 0, 1},
    },
};

const std::array<RandomMiiData4, 18> RandomMiiEyebrowType{
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Black),
        .values_count = 18,
        .values = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 17, 18, 20},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Black),
        .values_count = 18,
        .values = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 17, 18, 20},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Black),
        .values_count = 18,
        .values = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 17, 18, 20},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::White),
        .values_count = 23,
        .values = {0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11,
                   12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::White),
        .values_count = 23,
        .values = {0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11,
                   12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::White),
        .values_count = 23,
        .values = {0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11,
                   12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 21,
        .values = {0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 20, 21, 22},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 21,
        .values = {0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 20, 21, 22},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 21,
        .values = {0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 20, 21, 22},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Black),
        .values_count = 9,
        .values = {0, 1, 3, 7, 8, 9, 10, 11, 13},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Black),
        .values_count = 9,
        .values = {0, 1, 3, 7, 8, 9, 10, 11, 13},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Black),
        .values_count = 9,
        .values = {0, 1, 3, 7, 8, 9, 10, 11, 13},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::White),
        .values_count = 11,
        .values = {0, 1, 3, 7, 8, 9, 10, 11, 13, 15, 19},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::White),
        .values_count = 11,
        .values = {0, 1, 3, 7, 8, 9, 10, 11, 13, 15, 19},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::White),
        .values_count = 11,
        .values = {0, 1, 3, 7, 8, 9, 10, 11, 13, 15, 19},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 9,
        .values = {0, 3, 7, 8, 9, 10, 11, 13, 15},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 9,
        .values = {0, 3, 7, 8, 9, 10, 11, 13, 15},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 9,
        .values = {0, 3, 7, 8, 9, 10, 11, 13, 15},
    },
};

const std::array<RandomMiiData4, 18> RandomMiiNoseType{
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Black),
        .values_count = 11,
        .values = {0, 1, 2, 3, 4, 5, 7, 8, 10, 13, 14},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Black),
        .values_count = 11,
        .values = {0, 1, 2, 3, 4, 5, 7, 8, 10, 13, 14},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Black),
        .values_count = 11,
        .values = {0, 1, 2, 3, 4, 5, 7, 8, 10, 13, 14},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::White),
        .values_count = 18,
        .values = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::White),
        .values_count = 18,
        .values = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::White),
        .values_count = 15,
        .values = {0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 14, 16},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 18,
        .values = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 18,
        .values = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 15,
        .values = {0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 14, 16},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Black),
        .values_count = 8,
        .values = {0, 1, 3, 4, 8, 10, 13, 14},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Black),
        .values_count = 8,
        .values = {0, 1, 3, 4, 8, 10, 13, 14},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Black),
        .values_count = 8,
        .values = {0, 1, 3, 4, 8, 10, 13, 14},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::White),
        .values_count = 12,
        .values = {0, 1, 3, 4, 6, 8, 9, 10, 11, 13, 14, 15},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::White),
        .values_count = 11,
        .values = {0, 1, 3, 4, 6, 8, 9, 10, 11, 13, 15},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::White),
        .values_count = 10,
        .values = {0, 1, 3, 4, 6, 8, 10, 11, 13, 14},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 12,
        .values = {0, 1, 3, 4, 6, 8, 9, 10, 11, 13, 14, 15},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 11,
        .values = {0, 1, 3, 4, 6, 8, 9, 10, 11, 13, 15},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 10,
        .values = {0, 1, 3, 4, 6, 8, 10, 11, 13, 14},
    },
};

const std::array<RandomMiiData4, 18> RandomMiiMouthType{
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Black),
        .values_count = 25,
        .values = {0,  2,  3,  6,  7,  8,  9,  10, 12, 14, 15, 17, 18,
                   19, 21, 22, 23, 25, 26, 28, 30, 32, 33, 34, 35},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Black),
        .values_count = 27,
        .values = {0,  2,  3,  6,  7,  8,  9,  10, 11, 12, 13, 14, 15, 17,
                   18, 19, 21, 22, 23, 25, 26, 28, 30, 32, 33, 34, 35},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Black),
        .values_count = 28,
        .values = {0,  2,  3,  6,  7,  8,  9,  10, 11, 12, 13, 14, 15, 17,
                   18, 19, 21, 22, 23, 25, 26, 28, 30, 31, 32, 33, 34, 35},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::White),
        .values_count = 24,
        .values = {0,  2,  3,  6,  7,  8,  9,  10, 12, 14, 15, 16,
                   17, 18, 19, 20, 21, 22, 23, 30, 31, 33, 34, 35},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::White),
        .values_count = 26,
        .values = {0,  2,  3,  6,  7,  8,  9,  10, 11, 12, 13, 14, 15,
                   16, 17, 18, 19, 20, 21, 22, 23, 30, 31, 33, 34, 35},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::White),
        .values_count = 26,
        .values = {0,  2,  3,  6,  7,  8,  9,  10, 11, 12, 13, 14, 15,
                   16, 17, 18, 19, 20, 21, 22, 23, 30, 31, 33, 34, 35},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 24,
        .values = {0,  2,  3,  6,  7,  8,  9,  10, 12, 14, 15, 16,
                   17, 18, 19, 20, 21, 22, 23, 30, 31, 33, 34, 35},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 26,
        .values = {0,  2,  3,  6,  7,  8,  9,  10, 11, 12, 13, 14, 15,
                   16, 17, 18, 19, 20, 21, 22, 23, 30, 31, 33, 34, 35},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Male),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 26,
        .values = {0,  2,  3,  6,  7,  8,  9,  10, 11, 12, 13, 14, 15,
                   16, 17, 18, 19, 20, 21, 22, 23, 30, 31, 33, 34, 35},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Black),
        .values_count = 25,
        .values = {0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  12, 14, 15,
                   17, 18, 19, 21, 22, 23, 25, 26, 30, 33, 34, 35},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Black),
        .values_count = 26,
        .values = {0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  12, 13, 14,
                   15, 17, 18, 19, 21, 22, 23, 25, 26, 30, 33, 34, 35},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Black),
        .values_count = 26,
        .values = {0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  12, 13, 14,
                   15, 17, 18, 19, 21, 22, 23, 25, 26, 30, 33, 34, 35},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::White),
        .values_count = 25,
        .values = {0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  12, 14, 15,
                   17, 18, 19, 21, 22, 23, 24, 26, 27, 29, 33, 35},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::White),
        .values_count = 26,
        .values = {0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  12, 13, 14,
                   15, 17, 18, 19, 21, 22, 23, 24, 26, 27, 29, 33, 35},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::White),
        .values_count = 25,
        .values = {0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  12, 13, 14,
                   15, 17, 18, 19, 21, 22, 23, 24, 25, 29, 33, 35},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Young),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 24,
        .values = {0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  12, 14,
                   15, 16, 17, 18, 19, 21, 22, 23, 25, 26, 29, 33},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Normal),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 25,
        .values = {0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  12, 13, 14,
                   15, 16, 17, 18, 19, 21, 22, 23, 25, 26, 29, 33},
    },
    RandomMiiData4{
        .gender = static_cast<u32>(Gender::Female),
        .age = static_cast<u32>(Age::Old),
        .race = static_cast<u32>(Race::Asian),
        .values_count = 25,
        .values = {0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  12, 13, 14,
                   15, 16, 17, 18, 19, 21, 22, 23, 25, 26, 29, 33},
    },
};

const std::array<RandomMiiData2, 3> RandomMiiGlassType{
    RandomMiiData2{
        .arg_1 = 0,
        .values_count = 4,
        .values = {90, 94, 96, 100},
    },
    RandomMiiData2{
        .arg_1 = 1,
        .values_count = 8,
        .values = {83, 86, 90, 93, 94, 96, 98, 100},
    },
    RandomMiiData2{
        .arg_1 = 2,
        .values_count = 8,
        .values = {78, 83, 0, 93, 0, 0, 98, 100},
    },
};

u8 FromVer3GetFacelineColor(u8 color) {
    return FromVer3FacelineColorTable[color];
}

u8 FromVer3GetHairColor(u8 color) {
    return FromVer3HairColorTable[color];
}

u8 FromVer3GetEyeColor(u8 color) {
    return FromVer3EyeColorTable[color];
}

u8 FromVer3GetMouthlineColor(u8 color) {
    return FromVer3MouthlineColorTable[color];
}

u8 FromVer3GetGlassColor(u8 color) {
    return FromVer3GlassColorTable[color];
}

u8 FromVer3GetGlassType(u8 type) {
    return FromVer3GlassTypeTable[type];
}

FacelineColor GetFacelineColorFromVer3(u32 color) {
    return static_cast<FacelineColor>(Ver3FacelineColorTable[color]);
}

CommonColor GetHairColorFromVer3(u32 color) {
    return static_cast<CommonColor>(Ver3HairColorTable[color]);
}

CommonColor GetEyeColorFromVer3(u32 color) {
    return static_cast<CommonColor>(Ver3EyeColorTable[color]);
}

CommonColor GetMouthColorFromVer3(u32 color) {
    return static_cast<CommonColor>(Ver3MouthColorTable[color]);
}

CommonColor GetGlassColorFromVer3(u32 color) {
    return static_cast<CommonColor>(Ver3GlassColorTable[color]);
}

}

namespace Service::Mii {

void StoreData::BuildDefault(u32 mii_index) {
    const auto& default_mii = RawData::DefaultMii[mii_index];
    core_data.SetDefault();

    core_data.SetFacelineType(static_cast<FacelineType>(default_mii.face_type));
    core_data.SetFacelineColor(
        RawData::GetFacelineColorFromVer3(static_cast<u8>(default_mii.face_color)));
    core_data.SetFacelineWrinkle(static_cast<FacelineWrinkle>(default_mii.face_wrinkle));
    core_data.SetFacelineMake(static_cast<FacelineMake>(default_mii.face_makeup));

    core_data.SetHairType(static_cast<HairType>(default_mii.hair_type));
    core_data.SetHairColor(RawData::GetHairColorFromVer3(static_cast<u8>(default_mii.hair_color)));
    core_data.SetHairFlip(static_cast<HairFlip>(default_mii.hair_flip));
    core_data.SetEyeType(static_cast<EyeType>(default_mii.eye_type));
    core_data.SetEyeColor(RawData::GetEyeColorFromVer3(static_cast<u8>(default_mii.eye_color)));
    core_data.SetEyeScale(static_cast<u8>(default_mii.eye_scale));
    core_data.SetEyeAspect(static_cast<u8>(default_mii.eye_aspect));
    core_data.SetEyeRotate(static_cast<u8>(default_mii.eye_rotate));
    core_data.SetEyeX(static_cast<u8>(default_mii.eye_x));
    core_data.SetEyeY(static_cast<u8>(default_mii.eye_y));

    core_data.SetEyebrowType(static_cast<EyebrowType>(default_mii.eyebrow_type));
    core_data.SetEyebrowColor(
        RawData::GetHairColorFromVer3(static_cast<u8>(default_mii.eyebrow_color)));
    core_data.SetEyebrowScale(static_cast<u8>(default_mii.eyebrow_scale));
    core_data.SetEyebrowAspect(static_cast<u8>(default_mii.eyebrow_aspect));
    core_data.SetEyebrowRotate(static_cast<u8>(default_mii.eyebrow_rotate));
    core_data.SetEyebrowX(static_cast<u8>(default_mii.eyebrow_x));
    core_data.SetEyebrowY(static_cast<u8>(default_mii.eyebrow_y - 3));

    core_data.SetNoseType(static_cast<NoseType>(default_mii.nose_type));
    core_data.SetNoseScale(static_cast<u8>(default_mii.nose_scale));
    core_data.SetNoseY(static_cast<u8>(default_mii.nose_y));

    core_data.SetMouthType(static_cast<MouthType>(default_mii.mouth_type));
    core_data.SetMouthColor(
        RawData::GetMouthColorFromVer3(static_cast<u8>(default_mii.mouth_color)));
    core_data.SetMouthScale(static_cast<u8>(default_mii.mouth_scale));
    core_data.SetMouthAspect(static_cast<u8>(default_mii.mouth_aspect));
    core_data.SetMouthY(static_cast<u8>(default_mii.mouth_y));

    core_data.SetMustacheType(static_cast<MustacheType>(default_mii.mustache_type));
    core_data.SetBeardType(static_cast<BeardType>(default_mii.beard_type));
    core_data.SetBeardColor(
        RawData::GetHairColorFromVer3(static_cast<u8>(default_mii.beard_color)));
    core_data.SetMustacheScale(static_cast<u8>(default_mii.mustache_scale));
    core_data.SetMustacheY(static_cast<u8>(default_mii.mustache_y));

    core_data.SetGlassType(static_cast<GlassType>(default_mii.glasses_type));
    core_data.SetGlassColor(
        RawData::GetGlassColorFromVer3(static_cast<u8>(default_mii.glasses_color)));
    core_data.SetGlassScale(static_cast<u8>(default_mii.glasses_scale));
    core_data.SetGlassY(static_cast<u8>(default_mii.glasses_y));

    core_data.SetMoleType(static_cast<MoleType>(default_mii.mole_type));
    core_data.SetMoleScale(static_cast<u8>(default_mii.mole_scale));
    core_data.SetMoleX(static_cast<u8>(default_mii.mole_x));
    core_data.SetMoleY(static_cast<u8>(default_mii.mole_y));

    core_data.SetHeight(static_cast<u8>(default_mii.height));
    core_data.SetBuild(static_cast<u8>(default_mii.weight));
    core_data.SetGender(static_cast<Gender>(default_mii.gender));
    core_data.SetFavoriteColor(static_cast<FavoriteColor>(default_mii.favorite_color));
    core_data.SetRegionMove(static_cast<u8>(default_mii.region_move));
    core_data.SetFontRegion(static_cast<FontRegion>(default_mii.font_region));
    core_data.SetType(static_cast<u8>(default_mii.type));
    core_data.SetNickname(default_mii.nickname);

    create_id = MiiUtil::MakeCreateId();
    SetChecksum();
}

void StoreData::BuildBase(Gender gender) {
    const auto& default_mii = RawData::BaseMii[gender == Gender::Female ? 1 : 0];
    core_data.SetDefault();

    core_data.SetFacelineType(static_cast<FacelineType>(default_mii.face_type));
    core_data.SetFacelineColor(
        RawData::GetFacelineColorFromVer3(static_cast<u8>(default_mii.face_color)));
    core_data.SetFacelineWrinkle(static_cast<FacelineWrinkle>(default_mii.face_wrinkle));
    core_data.SetFacelineMake(static_cast<FacelineMake>(default_mii.face_makeup));

    core_data.SetHairType(static_cast<HairType>(default_mii.hair_type));
    core_data.SetHairColor(RawData::GetHairColorFromVer3(static_cast<u8>(default_mii.hair_color)));
    core_data.SetHairFlip(static_cast<HairFlip>(default_mii.hair_flip));
    core_data.SetEyeType(static_cast<EyeType>(default_mii.eye_type));
    core_data.SetEyeColor(RawData::GetEyeColorFromVer3(static_cast<u8>(default_mii.eye_color)));
    core_data.SetEyeScale(static_cast<u8>(default_mii.eye_scale));
    core_data.SetEyeAspect(static_cast<u8>(default_mii.eye_aspect));
    core_data.SetEyeRotate(static_cast<u8>(default_mii.eye_rotate));
    core_data.SetEyeX(static_cast<u8>(default_mii.eye_x));
    core_data.SetEyeY(static_cast<u8>(default_mii.eye_y));

    core_data.SetEyebrowType(static_cast<EyebrowType>(default_mii.eyebrow_type));
    core_data.SetEyebrowColor(
        RawData::GetHairColorFromVer3(static_cast<u8>(default_mii.eyebrow_color)));
    core_data.SetEyebrowScale(static_cast<u8>(default_mii.eyebrow_scale));
    core_data.SetEyebrowAspect(static_cast<u8>(default_mii.eyebrow_aspect));
    core_data.SetEyebrowRotate(static_cast<u8>(default_mii.eyebrow_rotate));
    core_data.SetEyebrowX(static_cast<u8>(default_mii.eyebrow_x));
    core_data.SetEyebrowY(static_cast<u8>(default_mii.eyebrow_y - 3));

    core_data.SetNoseType(static_cast<NoseType>(default_mii.nose_type));
    core_data.SetNoseScale(static_cast<u8>(default_mii.nose_scale));
    core_data.SetNoseY(static_cast<u8>(default_mii.nose_y));

    core_data.SetMouthType(static_cast<MouthType>(default_mii.mouth_type));
    core_data.SetMouthColor(
        RawData::GetMouthColorFromVer3(static_cast<u8>(default_mii.mouth_color)));
    core_data.SetMouthScale(static_cast<u8>(default_mii.mouth_scale));
    core_data.SetMouthAspect(static_cast<u8>(default_mii.mouth_aspect));
    core_data.SetMouthY(static_cast<u8>(default_mii.mouth_y));

    core_data.SetMustacheType(static_cast<MustacheType>(default_mii.mustache_type));
    core_data.SetBeardType(static_cast<BeardType>(default_mii.beard_type));
    core_data.SetBeardColor(
        RawData::GetHairColorFromVer3(static_cast<u8>(default_mii.beard_color)));
    core_data.SetMustacheScale(static_cast<u8>(default_mii.mustache_scale));
    core_data.SetMustacheY(static_cast<u8>(default_mii.mustache_y));

    core_data.SetGlassType(static_cast<GlassType>(default_mii.glasses_type));
    core_data.SetGlassColor(
        RawData::GetGlassColorFromVer3(static_cast<u8>(default_mii.glasses_color)));
    core_data.SetGlassScale(static_cast<u8>(default_mii.glasses_scale));
    core_data.SetGlassY(static_cast<u8>(default_mii.glasses_y));

    core_data.SetMoleType(static_cast<MoleType>(default_mii.mole_type));
    core_data.SetMoleScale(static_cast<u8>(default_mii.mole_scale));
    core_data.SetMoleX(static_cast<u8>(default_mii.mole_x));
    core_data.SetMoleY(static_cast<u8>(default_mii.mole_y));

    core_data.SetHeight(static_cast<u8>(default_mii.height));
    core_data.SetBuild(static_cast<u8>(default_mii.weight));
    core_data.SetGender(static_cast<Gender>(default_mii.gender));
    core_data.SetFavoriteColor(static_cast<FavoriteColor>(default_mii.favorite_color));
    core_data.SetRegionMove(static_cast<u8>(default_mii.region_move));
    core_data.SetFontRegion(static_cast<FontRegion>(default_mii.font_region));
    core_data.SetType(static_cast<u8>(default_mii.type));
    core_data.SetNickname(default_mii.nickname);

    create_id = MiiUtil::MakeCreateId();
    SetChecksum();
}

void StoreData::BuildRandom(Age age, Gender gender, Race race) {
    core_data.BuildRandom(age, gender, race);
    create_id = MiiUtil::MakeCreateId();
    SetChecksum();
}

void StoreData::BuildWithCharInfo(const CharInfo& char_info) {
    core_data.BuildFromCharInfo(char_info);
    create_id = MiiUtil::MakeCreateId();
    SetChecksum();
}

void StoreData::BuildWithCoreData(const CoreData& in_core_data) {
    core_data = in_core_data;
    create_id = MiiUtil::MakeCreateId();
    SetChecksum();
}

Result StoreData::Restore() {
    return ResultNotUpdated;
}

ValidationResult StoreData::IsValid() const {
    if (core_data.IsValid() != ValidationResult::NoErrors) {
        return core_data.IsValid();
    }
    if (data_crc != MiiUtil::CalculateCrc16(&core_data, sizeof(CoreData) + sizeof(Common::UUID))) {
        return ValidationResult::InvalidChecksum;
    }
    const auto device_id = MiiUtil::GetDeviceId();
    if (device_crc != MiiUtil::CalculateDeviceCrc16(device_id, sizeof(StoreData))) {
        return ValidationResult::InvalidChecksum;
    }
    return ValidationResult::NoErrors;
}

bool StoreData::IsSpecial() const {
    return GetType() == 1;
}

void StoreData::SetFontRegion(FontRegion value) {
    core_data.SetFontRegion(value);
}

void StoreData::SetFavoriteColor(FavoriteColor value) {
    core_data.SetFavoriteColor(value);
}

void StoreData::SetGender(Gender value) {
    core_data.SetGender(value);
}

void StoreData::SetHeight(u8 value) {
    core_data.SetHeight(value);
}

void StoreData::SetBuild(u8 value) {
    core_data.SetBuild(value);
}

void StoreData::SetType(u8 value) {
    core_data.SetType(value);
}

void StoreData::SetRegionMove(u8 value) {
    core_data.SetRegionMove(value);
}

void StoreData::SetFacelineType(FacelineType value) {
    core_data.SetFacelineType(value);
}

void StoreData::SetFacelineColor(FacelineColor value) {
    core_data.SetFacelineColor(value);
}

void StoreData::SetFacelineWrinkle(FacelineWrinkle value) {
    core_data.SetFacelineWrinkle(value);
}

void StoreData::SetFacelineMake(FacelineMake value) {
    core_data.SetFacelineMake(value);
}

void StoreData::SetHairType(HairType value) {
    core_data.SetHairType(value);
}

void StoreData::SetHairColor(CommonColor value) {
    core_data.SetHairColor(value);
}

void StoreData::SetHairFlip(HairFlip value) {
    core_data.SetHairFlip(value);
}

void StoreData::SetEyeType(EyeType value) {
    core_data.SetEyeType(value);
}

void StoreData::SetEyeColor(CommonColor value) {
    core_data.SetEyeColor(value);
}

void StoreData::SetEyeScale(u8 value) {
    core_data.SetEyeScale(value);
}

void StoreData::SetEyeAspect(u8 value) {
    core_data.SetEyeAspect(value);
}

void StoreData::SetEyeRotate(u8 value) {
    core_data.SetEyeRotate(value);
}

void StoreData::SetEyeX(u8 value) {
    core_data.SetEyeX(value);
}

void StoreData::SetEyeY(u8 value) {
    core_data.SetEyeY(value);
}

void StoreData::SetEyebrowType(EyebrowType value) {
    core_data.SetEyebrowType(value);
}

void StoreData::SetEyebrowColor(CommonColor value) {
    core_data.SetEyebrowColor(value);
}

void StoreData::SetEyebrowScale(u8 value) {
    core_data.SetEyebrowScale(value);
}

void StoreData::SetEyebrowAspect(u8 value) {
    core_data.SetEyebrowAspect(value);
}

void StoreData::SetEyebrowRotate(u8 value) {
    core_data.SetEyebrowRotate(value);
}

void StoreData::SetEyebrowX(u8 value) {
    core_data.SetEyebrowX(value);
}

void StoreData::SetEyebrowY(u8 value) {
    core_data.SetEyebrowY(value);
}

void StoreData::SetNoseType(NoseType value) {
    core_data.SetNoseType(value);
}

void StoreData::SetNoseScale(u8 value) {
    core_data.SetNoseScale(value);
}

void StoreData::SetNoseY(u8 value) {
    core_data.SetNoseY(value);
}

void StoreData::SetMouthType(MouthType value) {
    core_data.SetMouthType(value);
}

void StoreData::SetMouthColor(CommonColor value) {
    core_data.SetMouthColor(value);
}

void StoreData::SetMouthScale(u8 value) {
    core_data.SetMouthScale(value);
}

void StoreData::SetMouthAspect(u8 value) {
    core_data.SetMouthAspect(value);
}

void StoreData::SetMouthY(u8 value) {
    core_data.SetMouthY(value);
}

void StoreData::SetBeardColor(CommonColor value) {
    core_data.SetBeardColor(value);
}

void StoreData::SetBeardType(BeardType value) {
    core_data.SetBeardType(value);
}

void StoreData::SetMustacheType(MustacheType value) {
    core_data.SetMustacheType(value);
}

void StoreData::SetMustacheScale(u8 value) {
    core_data.SetMustacheScale(value);
}

void StoreData::SetMustacheY(u8 value) {
    core_data.SetMustacheY(value);
}

void StoreData::SetGlassType(GlassType value) {
    core_data.SetGlassType(value);
}

void StoreData::SetGlassColor(CommonColor value) {
    core_data.SetGlassColor(value);
}

void StoreData::SetGlassScale(u8 value) {
    core_data.SetGlassScale(value);
}

void StoreData::SetGlassY(u8 value) {
    core_data.SetGlassY(value);
}

void StoreData::SetMoleType(MoleType value) {
    core_data.SetMoleType(value);
}

void StoreData::SetMoleScale(u8 value) {
    core_data.SetMoleScale(value);
}

void StoreData::SetMoleX(u8 value) {
    core_data.SetMoleX(value);
}

void StoreData::SetMoleY(u8 value) {
    core_data.SetMoleY(value);
}

void StoreData::SetNickname(Nickname value) {
    core_data.SetNickname(value);
}

void StoreData::SetInvalidName() {
    const auto& invalid_name = core_data.GetInvalidNickname();
    core_data.SetNickname(invalid_name);
    SetChecksum();
}

void StoreData::SetChecksum() {
    SetDataChecksum();
    SetDeviceChecksum();
}

void StoreData::SetDataChecksum() {
    data_crc = MiiUtil::CalculateCrc16(&core_data, sizeof(CoreData) + sizeof(Common::UUID));
}

void StoreData::SetDeviceChecksum() {
    const auto device_id = MiiUtil::GetDeviceId();
    device_crc = MiiUtil::CalculateDeviceCrc16(device_id, sizeof(StoreData));
}

Common::UUID StoreData::GetCreateId() const {
    return create_id;
}

FontRegion StoreData::GetFontRegion() const {
    return static_cast<FontRegion>(core_data.GetFontRegion());
}

FavoriteColor StoreData::GetFavoriteColor() const {
    return core_data.GetFavoriteColor();
}

Gender StoreData::GetGender() const {
    return core_data.GetGender();
}

u8 StoreData::GetHeight() const {
    return core_data.GetHeight();
}

u8 StoreData::GetBuild() const {
    return core_data.GetBuild();
}

u8 StoreData::GetType() const {
    return core_data.GetType();
}

u8 StoreData::GetRegionMove() const {
    return core_data.GetRegionMove();
}

FacelineType StoreData::GetFacelineType() const {
    return core_data.GetFacelineType();
}

FacelineColor StoreData::GetFacelineColor() const {
    return core_data.GetFacelineColor();
}

FacelineWrinkle StoreData::GetFacelineWrinkle() const {
    return core_data.GetFacelineWrinkle();
}

FacelineMake StoreData::GetFacelineMake() const {
    return core_data.GetFacelineMake();
}

HairType StoreData::GetHairType() const {
    return core_data.GetHairType();
}

CommonColor StoreData::GetHairColor() const {
    return core_data.GetHairColor();
}

HairFlip StoreData::GetHairFlip() const {
    return core_data.GetHairFlip();
}

EyeType StoreData::GetEyeType() const {
    return core_data.GetEyeType();
}

CommonColor StoreData::GetEyeColor() const {
    return core_data.GetEyeColor();
}

u8 StoreData::GetEyeScale() const {
    return core_data.GetEyeScale();
}

u8 StoreData::GetEyeAspect() const {
    return core_data.GetEyeAspect();
}

u8 StoreData::GetEyeRotate() const {
    return core_data.GetEyeRotate();
}

u8 StoreData::GetEyeX() const {
    return core_data.GetEyeX();
}

u8 StoreData::GetEyeY() const {
    return core_data.GetEyeY();
}

EyebrowType StoreData::GetEyebrowType() const {
    return core_data.GetEyebrowType();
}

CommonColor StoreData::GetEyebrowColor() const {
    return core_data.GetEyebrowColor();
}

u8 StoreData::GetEyebrowScale() const {
    return core_data.GetEyebrowScale();
}

u8 StoreData::GetEyebrowAspect() const {
    return core_data.GetEyebrowAspect();
}

u8 StoreData::GetEyebrowRotate() const {
    return core_data.GetEyebrowRotate();
}

u8 StoreData::GetEyebrowX() const {
    return core_data.GetEyebrowX();
}

u8 StoreData::GetEyebrowY() const {
    return core_data.GetEyebrowY();
}

NoseType StoreData::GetNoseType() const {
    return core_data.GetNoseType();
}

u8 StoreData::GetNoseScale() const {
    return core_data.GetNoseScale();
}

u8 StoreData::GetNoseY() const {
    return core_data.GetNoseY();
}

MouthType StoreData::GetMouthType() const {
    return core_data.GetMouthType();
}

CommonColor StoreData::GetMouthColor() const {
    return core_data.GetMouthColor();
}

u8 StoreData::GetMouthScale() const {
    return core_data.GetMouthScale();
}

u8 StoreData::GetMouthAspect() const {
    return core_data.GetMouthAspect();
}

u8 StoreData::GetMouthY() const {
    return core_data.GetMouthY();
}

CommonColor StoreData::GetBeardColor() const {
    return core_data.GetBeardColor();
}

BeardType StoreData::GetBeardType() const {
    return core_data.GetBeardType();
}

MustacheType StoreData::GetMustacheType() const {
    return core_data.GetMustacheType();
}

u8 StoreData::GetMustacheScale() const {
    return core_data.GetMustacheScale();
}

u8 StoreData::GetMustacheY() const {
    return core_data.GetMustacheY();
}

GlassType StoreData::GetGlassType() const {
    return core_data.GetGlassType();
}

CommonColor StoreData::GetGlassColor() const {
    return core_data.GetGlassColor();
}

u8 StoreData::GetGlassScale() const {
    return core_data.GetGlassScale();
}

u8 StoreData::GetGlassY() const {
    return core_data.GetGlassY();
}

MoleType StoreData::GetMoleType() const {
    return core_data.GetMoleType();
}

u8 StoreData::GetMoleScale() const {
    return core_data.GetMoleScale();
}

u8 StoreData::GetMoleX() const {
    return core_data.GetMoleX();
}

u8 StoreData::GetMoleY() const {
    return core_data.GetMoleY();
}

Nickname StoreData::GetNickname() const {
    return core_data.GetNickname();
}

bool StoreData::operator==(const StoreData& data) {
    bool is_identical = data.core_data.IsValid() == ValidationResult::NoErrors;
    is_identical &= core_data.GetNickname().data == data.core_data.GetNickname().data;
    is_identical &= GetCreateId() == data.GetCreateId();
    is_identical &= GetFontRegion() == data.GetFontRegion();
    is_identical &= GetFavoriteColor() == data.GetFavoriteColor();
    is_identical &= GetGender() == data.GetGender();
    is_identical &= GetHeight() == data.GetHeight();
    is_identical &= GetBuild() == data.GetBuild();
    is_identical &= GetType() == data.GetType();
    is_identical &= GetRegionMove() == data.GetRegionMove();
    is_identical &= GetFacelineType() == data.GetFacelineType();
    is_identical &= GetFacelineColor() == data.GetFacelineColor();
    is_identical &= GetFacelineWrinkle() == data.GetFacelineWrinkle();
    is_identical &= GetFacelineMake() == data.GetFacelineMake();
    is_identical &= GetHairType() == data.GetHairType();
    is_identical &= GetHairColor() == data.GetHairColor();
    is_identical &= GetHairFlip() == data.GetHairFlip();
    is_identical &= GetEyeType() == data.GetEyeType();
    is_identical &= GetEyeColor() == data.GetEyeColor();
    is_identical &= GetEyeScale() == data.GetEyeScale();
    is_identical &= GetEyeAspect() == data.GetEyeAspect();
    is_identical &= GetEyeRotate() == data.GetEyeRotate();
    is_identical &= GetEyeX() == data.GetEyeX();
    is_identical &= GetEyeY() == data.GetEyeY();
    is_identical &= GetEyebrowType() == data.GetEyebrowType();
    is_identical &= GetEyebrowColor() == data.GetEyebrowColor();
    is_identical &= GetEyebrowScale() == data.GetEyebrowScale();
    is_identical &= GetEyebrowAspect() == data.GetEyebrowAspect();
    is_identical &= GetEyebrowRotate() == data.GetEyebrowRotate();
    is_identical &= GetEyebrowX() == data.GetEyebrowX();
    is_identical &= GetEyebrowY() == data.GetEyebrowY();
    is_identical &= GetNoseType() == data.GetNoseType();
    is_identical &= GetNoseScale() == data.GetNoseScale();
    is_identical &= GetNoseY() == data.GetNoseY();
    is_identical &= GetMouthType() == data.GetMouthType();
    is_identical &= GetMouthColor() == data.GetMouthColor();
    is_identical &= GetMouthScale() == data.GetMouthScale();
    is_identical &= GetMouthAspect() == data.GetMouthAspect();
    is_identical &= GetMouthY() == data.GetMouthY();
    is_identical &= GetBeardColor() == data.GetBeardColor();
    is_identical &= GetBeardType() == data.GetBeardType();
    is_identical &= GetMustacheType() == data.GetMustacheType();
    is_identical &= GetMustacheScale() == data.GetMustacheScale();
    is_identical &= GetMustacheY() == data.GetMustacheY();
    is_identical &= GetGlassType() == data.GetGlassType();
    is_identical &= GetGlassColor() == data.GetGlassColor();
    is_identical &= GetGlassScale() == data.GetGlassScale();
    is_identical &= GetGlassY() == data.GetGlassY();
    is_identical &= GetMoleType() == data.GetMoleType();
    is_identical &= GetMoleScale() == data.GetMoleScale();
    is_identical &= GetMoleX() == data.GetMoleX();
    is_identical &= data.GetMoleY() == data.GetMoleY();
    return is_identical;
}

}

namespace Service::Mii {

void NfpStoreDataExtension::SetFromStoreData(const StoreData& store_data) {
    faceline_color = static_cast<u8>(store_data.GetFacelineColor()) & 0xf;
    hair_color = static_cast<u8>(store_data.GetHairColor()) & 0x7f;
    eye_color = static_cast<u8>(store_data.GetEyeColor()) & 0x7f;
    eyebrow_color = static_cast<u8>(store_data.GetEyebrowColor()) & 0x7f;
    mouth_color = static_cast<u8>(store_data.GetMouthColor()) & 0x7f;
    beard_color = static_cast<u8>(store_data.GetBeardColor()) & 0x7f;
    glass_color = static_cast<u8>(store_data.GetGlassColor()) & 0x7f;
    glass_type = static_cast<u8>(store_data.GetGlassType()) & 0x1f;
}

void Ver3StoreData::BuildToStoreData(StoreData& out_store_data) const {
    out_store_data.BuildBase(Gender::Male);

    out_store_data.SetGender(static_cast<Gender>(mii_information.gender.Value()));
    out_store_data.SetFavoriteColor(
        static_cast<FavoriteColor>(mii_information.favorite_color.Value()));
    out_store_data.SetHeight(height);
    out_store_data.SetBuild(build);

    out_store_data.SetNickname(mii_name);
    out_store_data.SetFontRegion(
        static_cast<FontRegion>(static_cast<u8>(region_information.font_region.Value())));

    out_store_data.SetFacelineType(
        static_cast<FacelineType>(appearance_bits1.faceline_type.Value()));
    out_store_data.SetFacelineColor(
        RawData::GetFacelineColorFromVer3(appearance_bits1.faceline_color.Value()));
    out_store_data.SetFacelineWrinkle(
        static_cast<FacelineWrinkle>(appearance_bits2.faceline_wrinkle.Value()));
    out_store_data.SetFacelineMake(
        static_cast<FacelineMake>(appearance_bits2.faceline_make.Value()));

    out_store_data.SetHairType(static_cast<HairType>(hair_type));
    out_store_data.SetHairColor(RawData::GetHairColorFromVer3(appearance_bits3.hair_color.Value()));
    out_store_data.SetHairFlip(static_cast<HairFlip>(appearance_bits3.hair_flip.Value()));

    out_store_data.SetEyeType(static_cast<EyeType>(appearance_bits4.eye_type.Value()));
    out_store_data.SetEyeColor(RawData::GetEyeColorFromVer3(appearance_bits4.eye_color.Value()));
    out_store_data.SetEyeScale(static_cast<u8>(appearance_bits4.eye_scale.Value()));
    out_store_data.SetEyeAspect(static_cast<u8>(appearance_bits4.eye_aspect.Value()));
    out_store_data.SetEyeRotate(static_cast<u8>(appearance_bits4.eye_rotate.Value()));
    out_store_data.SetEyeX(static_cast<u8>(appearance_bits4.eye_x.Value()));
    out_store_data.SetEyeY(static_cast<u8>(appearance_bits4.eye_y.Value()));

    out_store_data.SetEyebrowType(static_cast<EyebrowType>(appearance_bits5.eyebrow_type.Value()));
    out_store_data.SetEyebrowColor(
        RawData::GetHairColorFromVer3(appearance_bits5.eyebrow_color.Value()));
    out_store_data.SetEyebrowScale(static_cast<u8>(appearance_bits5.eyebrow_scale.Value()));
    out_store_data.SetEyebrowAspect(static_cast<u8>(appearance_bits5.eyebrow_aspect.Value()));
    out_store_data.SetEyebrowRotate(static_cast<u8>(appearance_bits5.eyebrow_rotate.Value()));
    out_store_data.SetEyebrowX(static_cast<u8>(appearance_bits5.eyebrow_x.Value()));
    out_store_data.SetEyebrowY(static_cast<u8>(appearance_bits5.eyebrow_y.Value() - 3));

    out_store_data.SetNoseType(static_cast<NoseType>(appearance_bits6.nose_type.Value()));
    out_store_data.SetNoseScale(static_cast<u8>(appearance_bits6.nose_scale.Value()));
    out_store_data.SetNoseY(static_cast<u8>(appearance_bits6.nose_y.Value()));

    out_store_data.SetMouthType(static_cast<MouthType>(appearance_bits7.mouth_type.Value()));
    out_store_data.SetMouthColor(
        RawData::GetMouthColorFromVer3(appearance_bits7.mouth_color.Value()));
    out_store_data.SetMouthScale(static_cast<u8>(appearance_bits7.mouth_scale.Value()));
    out_store_data.SetMouthAspect(static_cast<u8>(appearance_bits7.mouth_aspect.Value()));
    out_store_data.SetMouthY(static_cast<u8>(appearance_bits8.mouth_y.Value()));

    out_store_data.SetMustacheType(
        static_cast<MustacheType>(appearance_bits8.mustache_type.Value()));
    out_store_data.SetMustacheScale(static_cast<u8>(appearance_bits9.mustache_scale.Value()));
    out_store_data.SetMustacheY(static_cast<u8>(appearance_bits9.mustache_y.Value()));

    out_store_data.SetBeardType(static_cast<BeardType>(appearance_bits9.beard_type.Value()));
    out_store_data.SetBeardColor(
        RawData::GetHairColorFromVer3(appearance_bits9.beard_color.Value()));

    out_store_data.SetGlassType(static_cast<GlassType>(appearance_bits10.glass_type.Value()));
    out_store_data.SetGlassColor(
        RawData::GetGlassColorFromVer3(appearance_bits10.glass_color.Value()));
    out_store_data.SetGlassScale(static_cast<u8>(appearance_bits10.glass_scale.Value()));
    out_store_data.SetGlassY(static_cast<u8>(appearance_bits10.glass_y.Value()));

    out_store_data.SetMoleType(static_cast<MoleType>(appearance_bits11.mole_type.Value()));
    out_store_data.SetMoleScale(static_cast<u8>(appearance_bits11.mole_scale.Value()));
    out_store_data.SetMoleX(static_cast<u8>(appearance_bits11.mole_x.Value()));
    out_store_data.SetMoleY(static_cast<u8>(appearance_bits11.mole_y.Value()));

    out_store_data.SetChecksum();
}

void Ver3StoreData::BuildFromStoreData(const StoreData& store_data) {
    version = 3;
    mii_information.gender.Assign(static_cast<u8>(store_data.GetGender()));
    mii_information.favorite_color.Assign(static_cast<u8>(store_data.GetFavoriteColor()));
    height = store_data.GetHeight();
    build = store_data.GetBuild();

    mii_name = store_data.GetNickname();
    region_information.font_region.Assign(static_cast<u8>(store_data.GetFontRegion()));

    appearance_bits1.faceline_type.Assign(static_cast<u8>(store_data.GetFacelineType()));
    appearance_bits2.faceline_wrinkle.Assign(static_cast<u8>(store_data.GetFacelineWrinkle()));
    appearance_bits2.faceline_make.Assign(static_cast<u8>(store_data.GetFacelineMake()));

    hair_type = static_cast<u8>(store_data.GetHairType());
    appearance_bits3.hair_flip.Assign(static_cast<u8>(store_data.GetHairFlip()));

    appearance_bits4.eye_type.Assign(static_cast<u8>(store_data.GetEyeType()));
    appearance_bits4.eye_scale.Assign(store_data.GetEyeScale());
    appearance_bits4.eye_aspect.Assign(store_data.GetEyebrowAspect());
    appearance_bits4.eye_rotate.Assign(store_data.GetEyeRotate());
    appearance_bits4.eye_x.Assign(store_data.GetEyeX());
    appearance_bits4.eye_y.Assign(store_data.GetEyeY());

    appearance_bits5.eyebrow_type.Assign(static_cast<u8>(store_data.GetEyebrowType()));
    appearance_bits5.eyebrow_scale.Assign(store_data.GetEyebrowScale());
    appearance_bits5.eyebrow_aspect.Assign(store_data.GetEyebrowAspect());
    appearance_bits5.eyebrow_rotate.Assign(store_data.GetEyebrowRotate());
    appearance_bits5.eyebrow_x.Assign(store_data.GetEyebrowX());
    appearance_bits5.eyebrow_y.Assign(store_data.GetEyebrowY());

    appearance_bits6.nose_type.Assign(static_cast<u8>(store_data.GetNoseType()));
    appearance_bits6.nose_scale.Assign(store_data.GetNoseScale());
    appearance_bits6.nose_y.Assign(store_data.GetNoseY());

    appearance_bits7.mouth_type.Assign(static_cast<u8>(store_data.GetMouthType()));
    appearance_bits7.mouth_scale.Assign(store_data.GetMouthScale());
    appearance_bits7.mouth_aspect.Assign(store_data.GetMouthAspect());
    appearance_bits8.mouth_y.Assign(store_data.GetMouthY());

    appearance_bits8.mustache_type.Assign(static_cast<u8>(store_data.GetMustacheType()));
    appearance_bits9.mustache_scale.Assign(store_data.GetMustacheScale());
    appearance_bits9.mustache_y.Assign(store_data.GetMustacheY());

    appearance_bits9.beard_type.Assign(static_cast<u8>(store_data.GetBeardType()));

    appearance_bits10.glass_scale.Assign(store_data.GetGlassScale());
    appearance_bits10.glass_y.Assign(store_data.GetGlassY());

    appearance_bits11.mole_type.Assign(static_cast<u8>(store_data.GetMoleType()));
    appearance_bits11.mole_scale.Assign(store_data.GetMoleScale());
    appearance_bits11.mole_x.Assign(store_data.GetMoleX());
    appearance_bits11.mole_y.Assign(store_data.GetMoleY());

    appearance_bits1.faceline_color.Assign(
        RawData::FromVer3GetFacelineColor(static_cast<u8>(store_data.GetFacelineColor())));
    appearance_bits3.hair_color.Assign(
        RawData::FromVer3GetHairColor(static_cast<u8>(store_data.GetHairColor())));
    appearance_bits4.eye_color.Assign(
        RawData::FromVer3GetEyeColor(static_cast<u8>(store_data.GetEyeColor())));
    appearance_bits5.eyebrow_color.Assign(
        RawData::FromVer3GetHairColor(static_cast<u8>(store_data.GetEyebrowColor())));
    appearance_bits7.mouth_color.Assign(
        RawData::FromVer3GetMouthlineColor(static_cast<u8>(store_data.GetMouthColor())));
    appearance_bits9.beard_color.Assign(
        RawData::FromVer3GetHairColor(static_cast<u8>(store_data.GetBeardColor())));
    appearance_bits10.glass_color.Assign(
        RawData::FromVer3GetGlassColor(static_cast<u8>(store_data.GetGlassColor())));
    appearance_bits10.glass_type.Assign(
        RawData::FromVer3GetGlassType(static_cast<u8>(store_data.GetGlassType())));

    crc = MiiUtil::CalculateCrc16(&version, sizeof(Ver3StoreData) - sizeof(u16));
}

u32 Ver3StoreData::IsValid() const {
    bool is_valid = version == 0 || version == 3;

    is_valid = is_valid && (mii_name.data[0] != '\0');

    is_valid = is_valid && (mii_information.birth_month < 13);
    is_valid = is_valid && (mii_information.birth_day < 32);
    is_valid = is_valid && (mii_information.favorite_color <= static_cast<u8>(FavoriteColor::Max));
    is_valid = is_valid && (height <= MaxHeight);
    is_valid = is_valid && (build <= MaxBuild);

    is_valid = is_valid && (appearance_bits1.faceline_type <= static_cast<u8>(FacelineType::Max));
    is_valid = is_valid && (appearance_bits1.faceline_color <= MaxVer3CommonColor - 2);
    is_valid =
        is_valid && (appearance_bits2.faceline_wrinkle <= static_cast<u8>(FacelineWrinkle::Max));
    is_valid = is_valid && (appearance_bits2.faceline_make <= static_cast<u8>(FacelineMake::Max));

    is_valid = is_valid && (hair_type <= static_cast<u8>(HairType::Max));
    is_valid = is_valid && (appearance_bits3.hair_color <= MaxVer3CommonColor);

    is_valid = is_valid && (appearance_bits4.eye_type <= static_cast<u8>(EyeType::Max));
    is_valid = is_valid && (appearance_bits4.eye_color <= MaxVer3CommonColor - 2);
    is_valid = is_valid && (appearance_bits4.eye_scale <= MaxEyeScale);
    is_valid = is_valid && (appearance_bits4.eye_aspect <= MaxEyeAspect);
    is_valid = is_valid && (appearance_bits4.eye_rotate <= MaxEyeRotate);
    is_valid = is_valid && (appearance_bits4.eye_x <= MaxEyeX);
    is_valid = is_valid && (appearance_bits4.eye_y <= MaxEyeY);

    is_valid = is_valid && (appearance_bits5.eyebrow_type <= static_cast<u8>(EyebrowType::Max));
    is_valid = is_valid && (appearance_bits5.eyebrow_color <= MaxVer3CommonColor);
    is_valid = is_valid && (appearance_bits5.eyebrow_scale <= MaxEyebrowScale);
    is_valid = is_valid && (appearance_bits5.eyebrow_aspect <= MaxEyebrowAspect);
    is_valid = is_valid && (appearance_bits5.eyebrow_rotate <= MaxEyebrowRotate);
    is_valid = is_valid && (appearance_bits5.eyebrow_x <= MaxEyebrowX);
    is_valid = is_valid && (appearance_bits5.eyebrow_y <= MaxEyebrowY);

    is_valid = is_valid && (appearance_bits6.nose_type <= static_cast<u8>(NoseType::Max));
    is_valid = is_valid && (appearance_bits6.nose_scale <= MaxNoseScale);
    is_valid = is_valid && (appearance_bits6.nose_y <= MaxNoseY);

    is_valid = is_valid && (appearance_bits7.mouth_type <= static_cast<u8>(MouthType::Max));
    is_valid = is_valid && (appearance_bits7.mouth_color <= MaxVer3CommonColor - 3);
    is_valid = is_valid && (appearance_bits7.mouth_scale <= MaxMouthScale);
    is_valid = is_valid && (appearance_bits7.mouth_aspect <= MaxMoutAspect);
    is_valid = is_valid && (appearance_bits8.mouth_y <= MaxMouthY);

    is_valid = is_valid && (appearance_bits8.mustache_type <= static_cast<u8>(MustacheType::Max));
    is_valid = is_valid && (appearance_bits9.mustache_scale < MaxMustacheScale);
    is_valid = is_valid && (appearance_bits9.mustache_y <= MaxMustacheY);

    is_valid = is_valid && (appearance_bits9.beard_type <= static_cast<u8>(BeardType::Max));
    is_valid = is_valid && (appearance_bits9.beard_color <= MaxVer3CommonColor);

    is_valid = is_valid && (appearance_bits10.glass_type <= MaxVer3GlassType);
    is_valid = is_valid && (appearance_bits10.glass_color <= MaxVer3CommonColor - 2);
    is_valid = is_valid && (appearance_bits10.glass_scale <= MaxGlassScale);
    is_valid = is_valid && (appearance_bits10.glass_y <= MaxGlassY);

    is_valid = is_valid && (appearance_bits11.mole_type <= static_cast<u8>(MoleType::Max));
    is_valid = is_valid && (appearance_bits11.mole_scale <= MaxMoleScale);
    is_valid = is_valid && (appearance_bits11.mole_x <= MaxMoleX);
    is_valid = is_valid && (appearance_bits11.mole_y <= MaxMoleY);

    return is_valid;
}

}

#include "core/hle/service/mii_ctors.inc"
