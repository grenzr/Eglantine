// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#ifdef __linux__

#include "platform/linux/sw2_linux_ble.h"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <strings.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#ifdef SW2_ENABLE_DBUS
#include <dbus/dbus.h>
#endif

#include "sw2_input_bridge.h"

namespace Sw2Bridge::Linux {
namespace {

constexpr int kAfBluetooth = 31;
constexpr int kBtProtoL2cap = 0;
constexpr int kSolBluetooth = 274;
constexpr int kBtSecurity = 4;
constexpr uint8_t kBtSecurityLow = 1;
constexpr uint8_t kBdAddrLePublic = 1;
constexpr uint8_t kBdAddrLeRandom = 2;
constexpr uint16_t kL2capCidAtt = 4;

struct Sw2BdAddr {
    uint8_t b[6];
};

struct Sw2SockAddrL2 {
    sa_family_t l2_family;
    uint16_t l2_psm;
    Sw2BdAddr l2_bdaddr;
    uint16_t l2_cid;
    uint8_t l2_bdaddr_type;
};

struct Sw2BtSecurity {
    uint8_t level;
    uint8_t key_size;
};

struct AttCharacteristic {
    uint16_t decl_handle{0};
    uint8_t properties{0};
    uint16_t value_handle{0};
    std::string uuid;
    uint16_t cccd_handle{0};
};

struct AttService {
    uint16_t start{0};
    uint16_t end{0};
    std::string uuid;
    std::vector<AttCharacteristic> characteristics;
};

uint64_t SteadyNowUs() noexcept {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

bool ParseMacString(const std::string& mac, Sw2BdAddr& out_bd, uint64_t& out_key) noexcept {
    unsigned int parts[6]{};
    if (std::sscanf(mac.c_str(), "%2x:%2x:%2x:%2x:%2x:%2x", &parts[5], &parts[4], &parts[3],
                    &parts[2], &parts[1], &parts[0]) != 6) {
        return false;
    }
    uint64_t k = 0;
    for (int i = 0; i < 6; ++i) {
        out_bd.b[i] = static_cast<uint8_t>(parts[i]);
        k |= static_cast<uint64_t>(out_bd.b[i]) << (i * 8);
    }
    out_key = k;
    return true;
}

#ifdef SW2_ENABLE_DBUS
bool ReadBluezAdapterAddress(Sw2BdAddr& out_bd);
#endif

bool ReadLocalAdapterAddress(Sw2BdAddr& out_bd) {
    for (const char* path : {"/sys/class/bluetooth/hci0/address",
                             "/sys/class/bluetooth/hci1/address",
                             "/sys/class/bluetooth/hci2/address"}) {
        FILE* file = std::fopen(path, "r");
        if (!file) {
            continue;
        }
        char text[32]{};
        const bool read_ok = std::fgets(text, sizeof(text), file) != nullptr;
        std::fclose(file);
        if (!read_ok) {
            continue;
        }
        uint64_t key = 0;
        if (ParseMacString(text, out_bd, key)) {
            return true;
        }
    }
#ifdef SW2_ENABLE_DBUS
    if (ReadBluezAdapterAddress(out_bd)) {
        return true;
    }
#endif
    return false;
}

bool SendAttWriteCmd(int fd, uint16_t handle, const uint8_t* data, size_t len) noexcept {
    if (fd < 0 || !data || len == 0 || len > 240) {
        return false;
    }
    std::array<uint8_t, 256> pdu{};
    pdu[0] = 0x52u;
    pdu[1] = static_cast<uint8_t>(handle & 0xFFu);
    pdu[2] = static_cast<uint8_t>((handle >> 8) & 0xFFu);
    std::memcpy(pdu.data() + 3, data, len);
    return ::send(fd, pdu.data(), 3 + len, MSG_NOSIGNAL) == static_cast<ssize_t>(3 + len);
}

bool SendCommandWait(int fd, uint16_t cmd_handle, uint16_t resp_handle, const uint8_t* data,
                     size_t len) {
    if (!SendAttWriteCmd(fd, cmd_handle, data, len)) {
        return false;
    }
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(1000);
    while (std::chrono::steady_clock::now() < deadline) {
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   deadline - std::chrono::steady_clock::now())
                                   .count();
        pollfd pfd{fd, POLLIN, 0};
        if (::poll(&pfd, 1, static_cast<int>(std::max<int64_t>(remaining, 1))) <= 0) {
            return false;
        }
        std::array<uint8_t, 512> buffer{};
        const ssize_t received = ::recv(fd, buffer.data(), buffer.size(), 0);
        if (received <= 0) {
            return false;
        }
        if (received >= 4 && buffer[0] == 0x1Bu) {
            const uint16_t handle =
                static_cast<uint16_t>(buffer[1] | (static_cast<uint16_t>(buffer[2]) << 8));
            if (handle == resp_handle) {
                return true;
            }
        }
    }
    return false;
}

bool SendAttWriteReq(int fd, uint16_t handle, const uint8_t* data, size_t len) noexcept {
    if (fd < 0 || !data || len == 0 || len > 240) {
        return false;
    }
    std::array<uint8_t, 256> pdu{};
    pdu[0] = 0x12u;
    pdu[1] = static_cast<uint8_t>(handle & 0xFFu);
    pdu[2] = static_cast<uint8_t>((handle >> 8) & 0xFFu);
    std::memcpy(pdu.data() + 3, data, len);
    return ::send(fd, pdu.data(), 3 + len, MSG_NOSIGNAL) == static_cast<ssize_t>(3 + len);
}

std::vector<uint8_t> AttRequest(int fd, const std::vector<uint8_t>& request, int timeout_ms) {
    if (fd < 0) {
        return {};
    }
    if (::send(fd, request.data(), request.size(), MSG_NOSIGNAL) !=
        static_cast<ssize_t>(request.size())) {
        return {};
    }
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (std::chrono::steady_clock::now() < deadline) {
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   deadline - std::chrono::steady_clock::now())
                                   .count();
        pollfd pfd{fd, POLLIN, 0};
        if (::poll(&pfd, 1, static_cast<int>(std::max<int64_t>(remaining, 1))) <= 0) {
            return {};
        }
        std::array<uint8_t, 512> buffer{};
        const ssize_t received = ::recv(fd, buffer.data(), buffer.size(), 0);
        if (received <= 0) {
            return {};
        }
        if (buffer[0] == 0x1Bu || buffer[0] == 0x1Du) {
            continue;
        }
        return {buffer.begin(), buffer.begin() + received};
    }
    return {};
}

std::string AttUuidToString(const uint8_t* raw, size_t len) {
    if (len == 2) {
        char text[8]{};
        std::snprintf(text, sizeof(text), "%04x",
                      static_cast<unsigned>(raw[0] | (raw[1] << 8)));
        return text;
    }
    if (len == 16) {
        std::array<uint8_t, 16> bytes{};
        for (size_t i = 0; i < 16; ++i) {
            bytes[i] = raw[15 - i];
        }
        char text[40]{};
        std::snprintf(text, sizeof(text),
                      "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                      bytes[0], bytes[1], bytes[2], bytes[3], bytes[4], bytes[5], bytes[6],
                      bytes[7], bytes[8], bytes[9], bytes[10], bytes[11], bytes[12], bytes[13],
                      bytes[14], bytes[15]);
        return text;
    }
    std::string text;
    text.reserve(len * 2);
    char part[4]{};
    for (size_t i = 0; i < len; ++i) {
        std::snprintf(part, sizeof(part), "%02x", raw[i]);
        text += part;
    }
    return text;
}

std::vector<AttService> DiscoverAttServices(int fd) {
    std::vector<AttService> services;
    uint16_t start = 0x0001;
    for (int guard = 0; guard < 64 && start <= 0xFFFF; ++guard) {
        const std::vector<uint8_t> request{
            0x10u,
            static_cast<uint8_t>(start & 0xFF),
            static_cast<uint8_t>((start >> 8) & 0xFF),
            0xFFu,
            0xFFu,
            0x00u,
            0x28u,
        };
        const auto response = AttRequest(fd, request, 1000);
        if (response.size() < 2 || response[0] != 0x11u) {
            break;
        }
        const size_t entry_len = response[1];
        if (entry_len < 6) {
            break;
        }
        uint16_t last_end = 0;
        for (size_t off = 2; off + entry_len <= response.size(); off += entry_len) {
            AttService service{};
            service.start = static_cast<uint16_t>(response[off] | (response[off + 1] << 8));
            service.end = static_cast<uint16_t>(response[off + 2] | (response[off + 3] << 8));
            service.uuid = AttUuidToString(response.data() + off + 4, entry_len - 4);
            last_end = service.end;
            services.push_back(std::move(service));
        }
        if (last_end == 0 || last_end >= 0xFFFF) {
            break;
        }
        start = static_cast<uint16_t>(last_end + 1);
    }
    return services;
}

void DiscoverAttCharacteristics(int fd, AttService& service) {
    uint16_t start = service.start;
    for (int guard = 0; guard < 128 && start <= service.end; ++guard) {
        const std::vector<uint8_t> request{
            0x08u,
            static_cast<uint8_t>(start & 0xFF),
            static_cast<uint8_t>((start >> 8) & 0xFF),
            static_cast<uint8_t>(service.end & 0xFF),
            static_cast<uint8_t>((service.end >> 8) & 0xFF),
            0x03u,
            0x28u,
        };
        const auto response = AttRequest(fd, request, 1000);
        if (response.size() < 2 || response[0] != 0x09u) {
            break;
        }
        const size_t entry_len = response[1];
        if (entry_len < 7) {
            break;
        }
        uint16_t last_decl = 0;
        for (size_t off = 2; off + entry_len <= response.size(); off += entry_len) {
            AttCharacteristic characteristic{};
            characteristic.decl_handle =
                static_cast<uint16_t>(response[off] | (response[off + 1] << 8));
            characteristic.properties = response[off + 2];
            characteristic.value_handle =
                static_cast<uint16_t>(response[off + 3] | (response[off + 4] << 8));
            characteristic.uuid = AttUuidToString(response.data() + off + 5, entry_len - 5);
            last_decl = characteristic.decl_handle;
            service.characteristics.push_back(std::move(characteristic));
        }
        if (last_decl == 0 || last_decl >= service.end) {
            break;
        }
        start = static_cast<uint16_t>(last_decl + 1);
    }
    for (size_t index = 0; index < service.characteristics.size(); ++index) {
        auto& characteristic = service.characteristics[index];
        uint16_t scan_start = static_cast<uint16_t>(characteristic.value_handle + 1);
        uint16_t scan_end =
            index + 1 < service.characteristics.size()
                ? static_cast<uint16_t>(service.characteristics[index + 1].decl_handle - 1)
                : service.end;
        if (scan_start > scan_end) {
            continue;
        }
        uint16_t handle = scan_start;
        for (int guard = 0; guard < 64 && handle <= scan_end; ++guard) {
            const std::vector<uint8_t> request{
                0x04u,
                static_cast<uint8_t>(handle & 0xFF),
                static_cast<uint8_t>((handle >> 8) & 0xFF),
                static_cast<uint8_t>(scan_end & 0xFF),
                static_cast<uint8_t>((scan_end >> 8) & 0xFF),
            };
            const auto response = AttRequest(fd, request, 1000);
            if (response.size() < 2 || response[0] != 0x05u) {
                break;
            }
            const size_t entry_len = response[1] == 0x01u ? 4 : 18;
            if (response.size() < 2 + entry_len) {
                break;
            }
            uint16_t last_handle = 0;
            for (size_t off = 2; off + entry_len <= response.size(); off += entry_len) {
                const uint16_t found_handle =
                    static_cast<uint16_t>(response[off] | (response[off + 1] << 8));
                const std::string uuid =
                    AttUuidToString(response.data() + off + 2, entry_len - 2);
                if (uuid == "2902") {
                    characteristic.cccd_handle = found_handle;
                }
                last_handle = found_handle;
            }
            if (last_handle == 0 || last_handle >= scan_end) {
                break;
            }
            handle = static_cast<uint16_t>(last_handle + 1);
        }
    }
}

struct DiscoveredBluezDevice {
    std::string mac;
    uint16_t pid{0};
    uint32_t kind{SW2_KIND_PRO_CONTROLLER2};
    bool is_random{false};
};

#ifdef SW2_ENABLE_DBUS
std::string FindBluezAdapterPath(DBusConnection* bus) {
    DBusError err{};
    dbus_error_init(&err);
    DBusMessage* msg = dbus_message_new_method_call(
        "org.bluez", "/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects");
    if (!msg) {
        return {};
    }
    DBusMessage* reply = dbus_connection_send_with_reply_and_block(bus, msg, 1500, &err);
    dbus_message_unref(msg);
    if (!reply || dbus_error_is_set(&err)) {
        if (dbus_error_is_set(&err)) {
            dbus_error_free(&err);
        }
        if (reply) {
            dbus_message_unref(reply);
        }
        return {};
    }
    std::string found;
    DBusMessageIter root{};
    if (dbus_message_iter_init(reply, &root) &&
        dbus_message_iter_get_arg_type(&root) == DBUS_TYPE_ARRAY) {
        DBusMessageIter obj_dict{};
        dbus_message_iter_recurse(&root, &obj_dict);
        while (!found.empty() || dbus_message_iter_get_arg_type(&obj_dict) == DBUS_TYPE_DICT_ENTRY) {
            if (dbus_message_iter_get_arg_type(&obj_dict) != DBUS_TYPE_DICT_ENTRY) {
                break;
            }
            DBusMessageIter obj_entry{};
            dbus_message_iter_recurse(&obj_dict, &obj_entry);
            const char* object_path = nullptr;
            if (dbus_message_iter_get_arg_type(&obj_entry) == DBUS_TYPE_OBJECT_PATH) {
                dbus_message_iter_get_basic(&obj_entry, &object_path);
            }
            dbus_message_iter_next(&obj_entry);
            if (object_path && dbus_message_iter_get_arg_type(&obj_entry) == DBUS_TYPE_ARRAY) {
                DBusMessageIter if_dict{};
                dbus_message_iter_recurse(&obj_entry, &if_dict);
                while (dbus_message_iter_get_arg_type(&if_dict) == DBUS_TYPE_DICT_ENTRY) {
                    DBusMessageIter if_entry{};
                    dbus_message_iter_recurse(&if_dict, &if_entry);
                    const char* if_name = nullptr;
                    if (dbus_message_iter_get_arg_type(&if_entry) == DBUS_TYPE_STRING) {
                        dbus_message_iter_get_basic(&if_entry, &if_name);
                    }
                    if (if_name && std::strcmp(if_name, "org.bluez.Adapter1") == 0) {
                        found = object_path;
                        break;
                    }
                    dbus_message_iter_next(&if_dict);
                }
            }
            if (!found.empty()) {
                break;
            }
            dbus_message_iter_next(&obj_dict);
        }
    }
    dbus_message_unref(reply);
    return found;
}

bool ParseSwitch2ManufacturerData(const std::vector<uint8_t>& bytes, uint16_t& out_pid) {
    const auto read_u16 = [&](size_t off) -> uint16_t {
        return static_cast<uint16_t>(bytes[off]) | (static_cast<uint16_t>(bytes[off + 1]) << 8);
    };
    if (bytes.size() >= 7 && read_u16(3) == SW2_NINTENDO_VID) {
        out_pid = read_u16(5);
        return true;
    }
    if (bytes.size() >= 9 && read_u16(0) == SW2_NINTENDO_BLE_COMPANY_ID &&
        read_u16(5) == SW2_NINTENDO_VID) {
        out_pid = read_u16(7);
        return true;
    }
    if (bytes.size() >= 9 && read_u16(5) == SW2_NINTENDO_VID) {
        out_pid = read_u16(7);
        return true;
    }
    return false;
}

bool SetBluezDiscoveryFilter(DBusConnection* bus, const std::string& adapter_path) {
    DBusError err{};
    dbus_error_init(&err);
    DBusMessage* msg = dbus_message_new_method_call(
        "org.bluez", adapter_path.c_str(), "org.bluez.Adapter1", "SetDiscoveryFilter");
    if (!msg) {
        return false;
    }
    DBusMessageIter args{};
    DBusMessageIter dict{};
    dbus_message_iter_init_append(msg, &args);
    dbus_message_iter_open_container(&args, DBUS_TYPE_ARRAY, "{sv}", &dict);
    const auto append_entry = [&](const char* key, const char* value) {
        DBusMessageIter entry{};
        DBusMessageIter variant{};
        dbus_message_iter_open_container(&dict, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
        dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &key);
        dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "s", &variant);
        dbus_message_iter_append_basic(&variant, DBUS_TYPE_STRING, &value);
        dbus_message_iter_close_container(&entry, &variant);
        dbus_message_iter_close_container(&dict, &entry);
    };
    append_entry("Transport", "le");
    {
        DBusMessageIter entry{};
        DBusMessageIter variant{};
        const char* key = "DuplicateData";
        dbus_bool_t value = 1;
        dbus_message_iter_open_container(&dict, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
        dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &key);
        dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "b", &variant);
        dbus_message_iter_append_basic(&variant, DBUS_TYPE_BOOLEAN, &value);
        dbus_message_iter_close_container(&entry, &variant);
        dbus_message_iter_close_container(&dict, &entry);
    }
    dbus_message_iter_close_container(&args, &dict);
    DBusMessage* reply = dbus_connection_send_with_reply_and_block(bus, msg, 1000, &err);
    dbus_message_unref(msg);
    if (reply) {
        dbus_message_unref(reply);
    }
    if (dbus_error_is_set(&err)) {
        dbus_error_free(&err);
        return false;
    }
    return true;
}

bool ReadBluezAdapterAddress(Sw2BdAddr& out_bd) {
    DBusError err{};
    dbus_error_init(&err);
    DBusConnection* bus = dbus_bus_get(DBUS_BUS_SYSTEM, &err);
    if (!bus || dbus_error_is_set(&err)) {
        if (dbus_error_is_set(&err)) {
            dbus_error_free(&err);
        }
        if (bus) {
            dbus_connection_unref(bus);
        }
        return false;
    }
    std::string adapter_path = FindBluezAdapterPath(bus);
    if (adapter_path.empty()) {
        adapter_path = "/org/bluez/hci0";
    }
    DBusMessage* msg = dbus_message_new_method_call(
        "org.bluez", adapter_path.c_str(), "org.freedesktop.DBus.Properties", "Get");
    if (!msg) {
        dbus_connection_unref(bus);
        return false;
    }
    DBusMessageIter args{};
    dbus_message_iter_init_append(msg, &args);
    const char* interface_name = "org.bluez.Adapter1";
    const char* property_name = "Address";
    dbus_message_iter_append_basic(&args, DBUS_TYPE_STRING, &interface_name);
    dbus_message_iter_append_basic(&args, DBUS_TYPE_STRING, &property_name);
    DBusMessage* reply = dbus_connection_send_with_reply_and_block(bus, msg, 1500, &err);
    dbus_message_unref(msg);
    bool found = false;
    if (reply != nullptr && !dbus_error_is_set(&err)) {
        DBusMessageIter result{};
        if (dbus_message_iter_init(reply, &result) &&
            dbus_message_iter_get_arg_type(&result) == DBUS_TYPE_VARIANT) {
            DBusMessageIter variant{};
            dbus_message_iter_recurse(&result, &variant);
            if (dbus_message_iter_get_arg_type(&variant) == DBUS_TYPE_STRING) {
                const char* address = nullptr;
                dbus_message_iter_get_basic(&variant, &address);
                if (address) {
                    uint64_t key = 0;
                    found = ParseMacString(address, out_bd, key);
                }
            }
        }
    }
    if (dbus_error_is_set(&err)) {
        dbus_error_free(&err);
    }
    if (reply) {
        dbus_message_unref(reply);
    }
    dbus_connection_unref(bus);
    return found;
}

void SetBluezDiscovery(bool start) {
    DBusError err{};
    dbus_error_init(&err);
    DBusConnection* bus = dbus_bus_get(DBUS_BUS_SYSTEM, &err);
    if (!bus || dbus_error_is_set(&err)) {
        if (dbus_error_is_set(&err)) {
            dbus_error_free(&err);
        }
        if (bus) {
            dbus_connection_unref(bus);
        }
        return;
    }
    std::string adapter_path = FindBluezAdapterPath(bus);
    if (adapter_path.empty()) {
        adapter_path = "/org/bluez/hci0";
    }
    if (start) {
        SetBluezDiscoveryFilter(bus, adapter_path);
    }
    DBusMessage* msg = dbus_message_new_method_call(
        "org.bluez", adapter_path.c_str(), "org.bluez.Adapter1",
        start ? "StartDiscovery" : "StopDiscovery");
    if (msg != nullptr) {
        DBusMessage* reply = dbus_connection_send_with_reply_and_block(bus, msg, 1000, &err);
        dbus_message_unref(msg);
        if (reply != nullptr) {
            dbus_message_unref(reply);
        }
    }
    if (dbus_error_is_set(&err)) {
        dbus_error_free(&err);
    }
    dbus_connection_unref(bus);
}

std::vector<DiscoveredBluezDevice> QueryBluezSwitch2Devices(std::string& diag_out) {
    std::vector<DiscoveredBluezDevice> out;
    DBusError err{};
    dbus_error_init(&err);
    DBusConnection* bus = dbus_bus_get(DBUS_BUS_SYSTEM, &err);
    if (!bus || dbus_error_is_set(&err)) {
        diag_out = "BlueZ system D-Bus unavailable — ensure bluetooth.service is running.";
        dbus_error_free(&err);
        return out;
    }
    DBusMessage* msg = dbus_message_new_method_call(
        "org.bluez", "/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects");
    if (!msg) {
        dbus_connection_unref(bus);
        return out;
    }
    DBusMessage* reply = dbus_connection_send_with_reply_and_block(bus, msg, 1500, &err);
    dbus_message_unref(msg);
    if (!reply || dbus_error_is_set(&err)) {
        diag_out = "BlueZ GetManagedObjects failed — ensure bluetooth.service is active.";
        dbus_error_free(&err);
        dbus_connection_unref(bus);
        return out;
    }

    DBusMessageIter root{};
    if (dbus_message_iter_init(reply, &root) &&
        dbus_message_iter_get_arg_type(&root) == DBUS_TYPE_ARRAY) {
        DBusMessageIter obj_dict{};
        dbus_message_iter_recurse(&root, &obj_dict);
        while (dbus_message_iter_get_arg_type(&obj_dict) == DBUS_TYPE_DICT_ENTRY) {
            DBusMessageIter obj_entry{};
            dbus_message_iter_recurse(&obj_dict, &obj_entry);
            dbus_message_iter_next(&obj_entry);
            if (dbus_message_iter_get_arg_type(&obj_entry) == DBUS_TYPE_ARRAY) {
                DBusMessageIter if_dict{};
                dbus_message_iter_recurse(&obj_entry, &if_dict);
                while (dbus_message_iter_get_arg_type(&if_dict) == DBUS_TYPE_DICT_ENTRY) {
                    DBusMessageIter if_entry{};
                    dbus_message_iter_recurse(&if_dict, &if_entry);
                    const char* if_name = nullptr;
                    dbus_message_iter_get_basic(&if_entry, &if_name);
                    dbus_message_iter_next(&if_entry);
                    if (if_name && std::strcmp(if_name, "org.bluez.Device1") == 0 &&
                        dbus_message_iter_get_arg_type(&if_entry) == DBUS_TYPE_ARRAY) {
                        std::string addr;
                        bool is_random = false;
                        bool matched = false;
                        bool service_match = false;
                        uint16_t pid = 0;

                        DBusMessageIter prop_dict{};
                        dbus_message_iter_recurse(&if_entry, &prop_dict);
                        while (dbus_message_iter_get_arg_type(&prop_dict) == DBUS_TYPE_DICT_ENTRY) {
                            DBusMessageIter p_entry{};
                            dbus_message_iter_recurse(&prop_dict, &p_entry);
                            const char* p_name = nullptr;
                            dbus_message_iter_get_basic(&p_entry, &p_name);
                            dbus_message_iter_next(&p_entry);
                            if (p_name &&
                                dbus_message_iter_get_arg_type(&p_entry) == DBUS_TYPE_VARIANT) {
                                DBusMessageIter var{};
                                dbus_message_iter_recurse(&p_entry, &var);
                                if (std::strcmp(p_name, "Address") == 0 &&
                                    dbus_message_iter_get_arg_type(&var) == DBUS_TYPE_STRING) {
                                    const char* s = nullptr;
                                    dbus_message_iter_get_basic(&var, &s);
                                    if (s) {
                                        addr = s;
                                    }
                                } else if (std::strcmp(p_name, "AddressType") == 0 &&
                                           dbus_message_iter_get_arg_type(&var) ==
                                               DBUS_TYPE_STRING) {
                                    const char* s = nullptr;
                                    dbus_message_iter_get_basic(&var, &s);
                                    if (s && std::strcmp(s, "random") == 0) {
                                        is_random = true;
                                    }
                                } else if (std::strcmp(p_name, "UUIDs") == 0 &&
                                           dbus_message_iter_get_arg_type(&var) ==
                                               DBUS_TYPE_ARRAY) {
                                    DBusMessageIter uuids{};
                                    dbus_message_iter_recurse(&var, &uuids);
                                    while (dbus_message_iter_get_arg_type(&uuids) ==
                                           DBUS_TYPE_STRING) {
                                        const char* uuid = nullptr;
                                        dbus_message_iter_get_basic(&uuids, &uuid);
                                        if (uuid &&
                                            strcasecmp(uuid,
                                                       "ab7de9be-89fe-49ad-828f-118f09df7fd0") == 0) {
                                            service_match = true;
                                        }
                                        dbus_message_iter_next(&uuids);
                                    }
                                } else if (std::strcmp(p_name, "ManufacturerData") == 0 &&
                                           dbus_message_iter_get_arg_type(&var) ==
                                               DBUS_TYPE_ARRAY) {
                                    DBusMessageIter mdict{};
                                    dbus_message_iter_recurse(&var, &mdict);
                                    while (dbus_message_iter_get_arg_type(&mdict) ==
                                           DBUS_TYPE_DICT_ENTRY) {
                                        DBusMessageIter mentry{};
                                        dbus_message_iter_recurse(&mdict, &mentry);
                                        uint16_t cid = 0;
                                        if (dbus_message_iter_get_arg_type(&mentry) ==
                                            DBUS_TYPE_UINT16) {
                                            dbus_message_iter_get_basic(&mentry, &cid);
                                        }
                                        dbus_message_iter_next(&mentry);
                                        if (cid == SW2_NINTENDO_BLE_COMPANY_ID &&
                                            dbus_message_iter_get_arg_type(&mentry) ==
                                                DBUS_TYPE_VARIANT) {
                                            DBusMessageIter mvar{};
                                            dbus_message_iter_recurse(&mentry, &mvar);
                                            if (dbus_message_iter_get_arg_type(&mvar) ==
                                                DBUS_TYPE_ARRAY) {
                                                DBusMessageIter bytes_it{};
                                                dbus_message_iter_recurse(&mvar, &bytes_it);
                                                std::vector<uint8_t> bytes;
                                                while (dbus_message_iter_get_arg_type(&bytes_it) ==
                                                       DBUS_TYPE_BYTE) {
                                                    unsigned char byte = 0;
                                                    dbus_message_iter_get_basic(&bytes_it, &byte);
                                                    bytes.push_back(byte);
                                                    dbus_message_iter_next(&bytes_it);
                                                }
                                                uint16_t parsed_pid = 0;
                                                if (ParseSwitch2ManufacturerData(bytes,
                                                                                 parsed_pid)) {
                                                    pid = parsed_pid;
                                                    matched = true;
                                                }
                                            }
                                        }
                                        dbus_message_iter_next(&mdict);
                                    }
                                }
                            }
                            dbus_message_iter_next(&prop_dict);
                        }

                        if ((matched || service_match) && !addr.empty()) {
                            uint32_t kind = SW2_KIND_PRO_CONTROLLER2;
                            if (pid == SW2_PID_JOYCON2_LEFT) {
                                kind = SW2_KIND_JOYCON2_LEFT;
                            } else if (pid == SW2_PID_JOYCON2_RIGHT) {
                                kind = SW2_KIND_JOYCON2_RIGHT;
                            } else if (pid == SW2_PID_NSO_GAMECUBE) {
                                kind = SW2_KIND_NSO_GAMECUBE;
                            }
                            out.push_back({addr, pid, kind, is_random});
                        }
                    }
                    dbus_message_iter_next(&if_dict);
                }
            }
            dbus_message_iter_next(&obj_dict);
        }
    }

    dbus_message_unref(reply);
    dbus_connection_unref(bus);
    diag_out = "BlueZ L2CAP ready";
    return out;
}
#endif

}

struct LinuxBleTransport::Impl {
    struct L2capSession {
        uint64_t key{0};
        std::string mac;
        int fd{-1};
        int32_t slot{-1};
        uint16_t pid{0};
        uint32_t kind{SW2_KIND_PRO_CONTROLLER2};
        uint16_t cmd_handle{0x0014};
        uint16_t rumble_handle{0x001A};
        uint16_t input_handle{0x0012};
        bool logged_first_report{false};
        std::atomic<bool> alive{true};
        std::jthread rx_thread;
        std::jthread rumble_thread;
    };

    std::atomic<bool> running{false};
    std::atomic<bool> force_scan{false};
    std::mutex connect_serialize_mutex;
    mutable std::mutex sessions_mutex;
    std::unordered_map<uint64_t, std::shared_ptr<L2capSession>> sessions;
    mutable std::mutex diag_mutex;
    std::string diag_text{"BlueZ L2CAP ready"};
    std::jthread scan_thread;

    void CloseSession(const std::shared_ptr<L2capSession>& s) {
        if (!s) {
            return;
        }
        s->alive.store(false, std::memory_order_release);
        if (s->fd >= 0) {
            ::shutdown(s->fd, SHUT_RDWR);
        }
        if (s->rumble_thread.joinable()) {
            s->rumble_thread.request_stop();
            s->rumble_thread.join();
        }
        if (s->rx_thread.joinable()) {
            s->rx_thread.request_stop();
            s->rx_thread.join();
        }
        if (s->fd >= 0) {
            ::close(s->fd);
            s->fd = -1;
        }
        if (s->slot >= 0) {
            sw2_bridge_unregister_device(static_cast<uint32_t>(s->slot));
            s->slot = -1;
        }
    }

    void ConnectDevice(const DiscoveredBluezDevice& dev) {
        Sw2BdAddr bd{};
        uint64_t key = 0;
        if (!ParseMacString(dev.mac, bd, key)) {
            return;
        }
        {
            std::scoped_lock lk{sessions_mutex};
            if (sessions.find(key) != sessions.end()) {
                return;
            }
        }

        std::scoped_lock connect_lk{connect_serialize_mutex};
        Sw2BdAddr local_bd{};
        if (!ReadLocalAdapterAddress(local_bd)) {
            std::fprintf(stderr, "[SW2 BLE] no local Bluetooth adapter address\n");
            return;
        }
        int fd = -1;
        const std::array<uint8_t, 2> dst_types{
            dev.is_random ? kBdAddrLeRandom : kBdAddrLePublic,
            dev.is_random ? kBdAddrLePublic : kBdAddrLeRandom,
        };
        for (const uint8_t dst_type : dst_types) {
            int candidate = ::socket(kAfBluetooth, SOCK_SEQPACKET, kBtProtoL2cap);
            if (candidate < 0) {
                continue;
            }
            Sw2BtSecurity sec{kBtSecurityLow, 0};
            ::setsockopt(candidate, kSolBluetooth, kBtSecurity, &sec, sizeof(sec));
            Sw2SockAddrL2 bind_addr{};
            bind_addr.l2_family = static_cast<sa_family_t>(kAfBluetooth);
            bind_addr.l2_cid = kL2capCidAtt;
            bind_addr.l2_bdaddr = local_bd;
            bind_addr.l2_bdaddr_type = kBdAddrLePublic;
            if (::bind(candidate, reinterpret_cast<const sockaddr*>(&bind_addr),
                       sizeof(bind_addr)) != 0) {
                ::close(candidate);
                continue;
            }
            Sw2SockAddrL2 dst{};
            dst.l2_family = static_cast<sa_family_t>(kAfBluetooth);
            dst.l2_cid = kL2capCidAtt;
            dst.l2_bdaddr = bd;
            dst.l2_bdaddr_type = dst_type;
            const int flags = ::fcntl(candidate, F_GETFL, 0);
            if (flags >= 0) {
                ::fcntl(candidate, F_SETFL, flags | O_NONBLOCK);
            }
            int connect_result =
                ::connect(candidate, reinterpret_cast<const sockaddr*>(&dst), sizeof(dst));
            if (connect_result != 0 && errno == EINPROGRESS) {
                pollfd pfd{candidate, POLLOUT, 0};
                const int poll_result = ::poll(&pfd, 1, 800);
                if (poll_result > 0) {
                    int socket_error = 0;
                    socklen_t error_length = sizeof(socket_error);
                    if (::getsockopt(candidate, SOL_SOCKET, SO_ERROR, &socket_error,
                                     &error_length) == 0 &&
                        socket_error == 0) {
                        connect_result = 0;
                    }
                }
            }
            if (connect_result != 0) {
                ::close(candidate);
                continue;
            }
            if (flags >= 0) {
                ::fcntl(candidate, F_SETFL, flags);
            }
            fd = candidate;
            break;
        }
        if (fd < 0) {
            std::fprintf(stderr, "[SW2 BLE] L2CAP connect failed for %s\n", dev.mac.c_str());
            return;
        }

        const auto mtu_response = AttRequest(fd, {0x02u, 0xF7u, 0x00u}, 1000);
        if (mtu_response.size() >= 3 && mtu_response[0] == 0x03u) {
            std::fprintf(stderr, "[SW2 BLE] %s MTU=%u\n", dev.mac.c_str(),
                         static_cast<unsigned>(mtu_response[1] |
                                               (static_cast<unsigned>(mtu_response[2]) << 8)));
        } else {
            std::fprintf(stderr, "[SW2 BLE] %s MTU exchange failed\n", dev.mac.c_str());
        }
        auto services = DiscoverAttServices(fd);
        for (auto& service : services) {
            DiscoverAttCharacteristics(fd, service);
        }
        const AttCharacteristic* input_char = nullptr;
        const AttCharacteristic* fallback_f9 = nullptr;
        const AttCharacteristic* fallback_f8 = nullptr;
        const AttCharacteristic* fallback_any = nullptr;
        const AttCharacteristic* cmd_write_char = nullptr;
        const AttCharacteristic* cmd_resp_char = nullptr;
        const AttCharacteristic* rumble_char = nullptr;
        const std::string rumble_uuid =
            dev.kind == SW2_KIND_JOYCON2_LEFT
                ? "289326cb-a471-485d-a8f4-240c14f18241"
                : dev.kind == SW2_KIND_JOYCON2_RIGHT
                      ? "fa19b0fb-cd1f-46a7-84a1-bbb09e00c149"
                      : "cc483f51-9258-427d-a939-630c31f72b05";
        for (const auto& service : services) {
            for (const auto& characteristic : service.characteristics) {
                if (characteristic.uuid == "ab7de9be-89fe-49ad-828f-118f09df7fd2") {
                    input_char = &characteristic;
                } else if (characteristic.uuid == "7492866c-ec3e-4619-8258-32755ffcc0f9") {
                    fallback_f9 = &characteristic;
                } else if (characteristic.uuid == "7492866c-ec3e-4619-8258-32755ffcc0f8") {
                    fallback_f8 = &characteristic;
                } else if (characteristic.uuid == "649d4ac9-8eb7-4e6c-af44-1ea54fe5f005") {
                    cmd_write_char = &characteristic;
                } else if (characteristic.uuid == "c765a961-d9d8-4d36-a20a-5315b111836a") {
                    cmd_resp_char = &characteristic;
                } else if (characteristic.uuid == rumble_uuid) {
                    rumble_char = &characteristic;
                }
                if ((characteristic.properties & 0x10u) != 0 && characteristic.uuid.size() > 4) {
                    fallback_any = &characteristic;
                }
            }
        }
        if (input_char == nullptr) {
            input_char = fallback_f9 ? fallback_f9 : (fallback_f8 ? fallback_f8 : fallback_any);
        }
        if (input_char == nullptr || input_char->cccd_handle == 0 || cmd_write_char == nullptr) {
            std::fprintf(stderr,
                         "[SW2 BLE] GATT discovery failed for %s (input=%s cccd=%u cmd=%s)\n",
                         dev.mac.c_str(), input_char ? "yes" : "no",
                         input_char ? input_char->cccd_handle : 0u,
                         cmd_write_char ? "yes" : "no");
            ::close(fd);
            return;
        }
        std::fprintf(stderr,
                     "[SW2 BLE] connected %s input=0x%04x cccd=0x%04x cmd=0x%04x rumble=0x%04x\n",
                     dev.mac.c_str(), input_char->value_handle, input_char->cccd_handle,
                     cmd_write_char->value_handle, rumble_char ? rumble_char->value_handle : 0u);

        auto s = std::make_shared<L2capSession>();
        s->key = key;
        s->mac = dev.mac;
        s->fd = fd;
        s->pid = dev.pid;
        s->kind = dev.kind;
        s->cmd_handle = cmd_write_char->value_handle;
        s->input_handle = input_char->value_handle;
        if (rumble_char != nullptr) {
            s->rumble_handle = rumble_char->value_handle;
        }

        const uint8_t cccd_on[2] = {0x01u, 0x00u};
        uint16_t cmd_resp_handle = 0;
        if (cmd_resp_char != nullptr && cmd_resp_char->cccd_handle != 0) {
            cmd_resp_handle = cmd_resp_char->value_handle;
            AttRequest(fd,
                       {0x12u, static_cast<uint8_t>(cmd_resp_char->cccd_handle & 0xFF),
                        static_cast<uint8_t>((cmd_resp_char->cccd_handle >> 8) & 0xFF), cccd_on[0],
                        cccd_on[1]},
                       1000);
        }

        const uint8_t feat = 0x07u;
        const uint8_t led_cmd[12] = {0x09, 0x91, 0x01, 0x07, 0x00, 0x04,
                                     0x00, 0x00, 0x01, 0x00, 0x00, 0x00};
        const uint8_t preset_cmd[12] = {0x0A, 0x91, 0x01, 0x02, 0x00, 0x04,
                                        0x00, 0x00, 0x03, 0x00, 0x00, 0x00};
        const uint8_t feat_set[12] = {0x0C, 0x91, 0x01, 0x02, 0x00, 0x04,
                                      0x00, 0x00, feat, 0x00, 0x00, 0x00};
        const uint8_t feat_en[12] = {0x0C, 0x91, 0x01, 0x04, 0x00, 0x04,
                                     0x00, 0x00, feat, 0x00, 0x00, 0x00};
        const bool led_ok =
            cmd_resp_handle != 0 &&
            SendCommandWait(fd, s->cmd_handle, cmd_resp_handle, led_cmd, sizeof(led_cmd));
        const bool preset_ok =
            cmd_resp_handle != 0 &&
            SendCommandWait(fd, s->cmd_handle, cmd_resp_handle, preset_cmd, sizeof(preset_cmd));
        const bool feat_set_ok =
            cmd_resp_handle != 0 &&
            SendCommandWait(fd, s->cmd_handle, cmd_resp_handle, feat_set, sizeof(feat_set));
        const bool feat_en_ok =
            cmd_resp_handle != 0 &&
            SendCommandWait(fd, s->cmd_handle, cmd_resp_handle, feat_en, sizeof(feat_en));
        if (s->kind == SW2_KIND_JOYCON2_LEFT || s->kind == SW2_KIND_JOYCON2_RIGHT) {
            std::array<uint8_t, 12> grip_cmd{};
            const size_t glen = sw2_bridge_build_charging_grip_enable_command(
                true, grip_cmd.data(), grip_cmd.size());
            if (glen > 0 && cmd_resp_handle != 0) {
                SendCommandWait(fd, s->cmd_handle, cmd_resp_handle, grip_cmd.data(), glen);
            }
        }
        std::fprintf(stderr,
                     "[SW2 BLE] %s init led=%d preset=%d feat_set=%d feat_en=%d resp=0x%04x\n",
                     dev.mac.c_str(), led_ok ? 1 : 0, preset_ok ? 1 : 0, feat_set_ok ? 1 : 0,
                     feat_en_ok ? 1 : 0, cmd_resp_handle);

        AttRequest(fd,
                   {0x12u, static_cast<uint8_t>(input_char->cccd_handle & 0xFF),
                    static_cast<uint8_t>((input_char->cccd_handle >> 8) & 0xFF), cccd_on[0],
                    cccd_on[1]},
                   1000);

        Sw2ControllerRegistration reg{};
        reg.device_key = key;
        reg.vendor_id = SW2_NINTENDO_VID;
        reg.product_id = dev.pid;
        reg.kind = dev.kind;
        reg.transport = SW2_TRANSPORT_BLE;
        reg.ci_ms = 7.5f;
        reg.conn_latency = 0;
        reg.has_rumble_handle =
            (dev.kind != SW2_KIND_NSO_GAMECUBE && rumble_char != nullptr) ? 1u : 0u;
        std::snprintf(reg.name, sizeof(reg.name), "%s",
                      dev.kind == SW2_KIND_JOYCON2_LEFT    ? "Joy-Con 2 (L)"
                      : dev.kind == SW2_KIND_JOYCON2_RIGHT ? "Joy-Con 2 (R)"
                      : dev.kind == SW2_KIND_NSO_GAMECUBE  ? "NSO GameCube Controller"
                                                           : "Switch 2 Pro Controller");
        s->slot = sw2_bridge_register_device(&reg);
        if (s->slot < 0) {
            CloseSession(s);
            return;
        }

        {
            std::scoped_lock lk{sessions_mutex};
            sessions[key] = s;
        }

        s->rx_thread = std::jthread([s](std::stop_token st) {
            std::array<uint8_t, 512> pdu{};
            while (!st.stop_requested() && s->alive.load(std::memory_order_acquire)) {
                pollfd pfd{s->fd, POLLIN, 0};
                const int prc = ::poll(&pfd, 1, 100);
                if (prc <= 0) {
                    continue;
                }
                const ssize_t n = ::recv(s->fd, pdu.data(), pdu.size(), 0);
                if (n <= 0) {
                    s->alive.store(false, std::memory_order_release);
                    break;
                }
                if (n >= 4 && pdu[0] == 0x1Bu) {
                    const uint16_t handle =
                        static_cast<uint16_t>(pdu[1] | (static_cast<uint16_t>(pdu[2]) << 8));
                    if (handle == s->input_handle) {
                        if (!s->logged_first_report) {
                            s->logged_first_report = true;
                            std::fprintf(stderr, "[SW2 BLE] first input report len=%zd\n",
                                         n - 3);
                        }
                        sw2_bridge_ingest_report(static_cast<uint32_t>(s->slot), 0x05u,
                                                 pdu.data() + 3, static_cast<size_t>(n - 3),
                                                 SteadyNowUs());
                    }
                }
            }
        });

        if (s->kind != SW2_KIND_NSO_GAMECUBE && s->rumble_handle != 0) {
            s->rumble_thread = std::jthread([s](std::stop_token st) {
                std::array<uint8_t, SW2_USB_PRO2_RUMBLE_SIZE> pkt{};
                while (!st.stop_requested() && s->alive.load(std::memory_order_acquire)) {
                    bool prio = false;
                    if (sw2_bridge_has_rumble_work(static_cast<uint32_t>(s->slot), &prio)) {
                        bool active = false;
                        bool neutral = false;
                        const size_t len = sw2_bridge_build_rumble_packet(
                            static_cast<uint32_t>(s->slot), SteadyNowUs(), pkt.data(), pkt.size(),
                            &active, &neutral);
                        if (len > 0) {
                            const uint64_t t0 = SteadyNowUs();
                            const bool ok =
                                SendAttWriteCmd(s->fd, s->rumble_handle, pkt.data(), len);
                            sw2_bridge_record_rumble_tx(static_cast<uint32_t>(s->slot), ok,
                                                        SteadyNowUs() - t0, pkt.data(), len,
                                                        neutral);
                        }
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(8));
                }
            });
        }
    }

    void ScanLoop(std::stop_token st) {
        sw2_bridge_notify_scan_startup(SteadyNowUs());
        bool discovery_active = false;
        while (!st.stop_requested() && running.load(std::memory_order_acquire)) {
            std::vector<std::shared_ptr<L2capSession>> dead;
            {
                std::scoped_lock lk{sessions_mutex};
                for (auto it = sessions.begin(); it != sessions.end();) {
                    if (!it->second || !it->second->alive.load(std::memory_order_acquire)) {
                        dead.push_back(std::move(it->second));
                        it = sessions.erase(it);
                    } else {
                        ++it;
                    }
                }
            }
            for (auto& d : dead) {
                CloseSession(d);
            }

            const bool want_scan = sw2_bridge_poll_scan_wanted(SteadyNowUs());
#ifdef SW2_ENABLE_DBUS
            if (want_scan && !discovery_active) {
                SetBluezDiscovery(true);
                discovery_active = true;
                std::fprintf(stderr, "[SW2 BLE] BlueZ scanner started\n");
            } else if (!want_scan && discovery_active) {
                SetBluezDiscovery(false);
                discovery_active = false;
                std::fprintf(stderr, "[SW2 BLE] BlueZ scanner stopped (radio free)\n");
            }
            if (want_scan) {
                std::string diag;
                const auto found = QueryBluezSwitch2Devices(diag);
                {
                    std::scoped_lock dlk{diag_mutex};
                    diag_text = diag;
                }
                if (!found.empty()) {
                    if (discovery_active) {
                        SetBluezDiscovery(false);
                        discovery_active = false;
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    for (const auto& dev : found) {
                        ConnectDevice(dev);
                    }
                }
            }
#else
            (void)want_scan;
            (void)discovery_active;
            {
                std::scoped_lock dlk{diag_mutex};
                diag_text = "BlueZ L2CAP compiled without libdbus-1; wired USB Pro 2 active.";
            }
#endif
            for (int i = 0; i < 10 && !st.stop_requested(); ++i) {
                if (force_scan.exchange(false, std::memory_order_acq_rel)) {
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        }
#ifdef SW2_ENABLE_DBUS
        if (discovery_active) {
            SetBluezDiscovery(false);
        }
#endif
        sw2_stop_scan();

        std::vector<std::shared_ptr<L2capSession>> all;
        {
            std::scoped_lock lk{sessions_mutex};
            for (auto& [k, s] : sessions) {
                all.push_back(std::move(s));
            }
            sessions.clear();
        }
        for (auto& s : all) {
            CloseSession(s);
        }
    }

    void SendSleepToSession(const std::shared_ptr<L2capSession>& s) {
        if (!s || s->fd < 0) {
            return;
        }
        if (s->slot >= 0) {
            sw2_bridge_mark_intentional_sleep(static_cast<uint32_t>(s->slot));
        }
        std::array<uint8_t, 16> sleep_cmd{};
        const size_t slen = sw2_bridge_build_sleep_command(sleep_cmd.data(), sleep_cmd.size());
        if (slen > 0) {
            SendAttWriteCmd(s->fd, s->cmd_handle, sleep_cmd.data(), slen);
        }
        std::array<uint8_t, 20> pwr_off{};
        pwr_off[0] = 0x06u;
        pwr_off[1] = 0x91u;
        pwr_off[2] = 0x01u;
        pwr_off[3] = 0x02u;
        pwr_off[5] = 12u;
        SendAttWriteCmd(s->fd, s->cmd_handle, pwr_off.data(), pwr_off.size());
        s->alive.store(false, std::memory_order_release);
    }
};

LinuxBleTransport::LinuxBleTransport() : impl_(std::make_unique<Impl>()) {}
LinuxBleTransport::~LinuxBleTransport() {
    Stop();
}

void LinuxBleTransport::Start() {
    if (impl_->running.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    impl_->scan_thread = std::jthread([this](std::stop_token st) { impl_->ScanLoop(st); });
}

void LinuxBleTransport::Stop() {
    if (!impl_->running.exchange(false, std::memory_order_acq_rel)) {
        return;
    }
    if (impl_->scan_thread.joinable()) {
        impl_->scan_thread.request_stop();
        impl_->scan_thread.join();
    }
}

void LinuxBleTransport::TriggerActiveScan(uint32_t duration_ms) {
    sw2_start_scan(duration_ms > 0 ? duration_ms : 30000u, SteadyNowUs());
    impl_->force_scan.store(true, std::memory_order_release);
}

void LinuxBleTransport::StopScan() {
    sw2_stop_scan();
    impl_->force_scan.store(true, std::memory_order_release);
}

void LinuxBleTransport::SetScanMode(uint32_t mode) {
    sw2_set_scan_mode(mode);
    impl_->force_scan.store(true, std::memory_order_release);
}

void LinuxBleTransport::WakeRumbleSlot(uint32_t) {}
void LinuxBleTransport::WakeAllRumble() {}

void LinuxBleTransport::SleepAllControllers() {
    std::scoped_lock lk{impl_->sessions_mutex};
    for (const auto& [k, s] : impl_->sessions) {
        impl_->SendSleepToSession(s);
    }
}

void LinuxBleTransport::SleepSlot(uint32_t slot_index) {
    std::scoped_lock lk{impl_->sessions_mutex};
    for (const auto& [k, s] : impl_->sessions) {
        if (s && s->slot == static_cast<int32_t>(slot_index)) {
            impl_->SendSleepToSession(s);
            break;
        }
    }
}

std::string LinuxBleTransport::GetDiagnosticsText() const {
    std::string base;
    {
        std::scoped_lock dlk{impl_->diag_mutex};
        base = impl_->diag_text;
    }
    size_t count = 0;
    {
        std::scoped_lock lk{impl_->sessions_mutex};
        count = impl_->sessions.size();
    }
    return base + " (" + std::to_string(count) + " BLE controller(s) active).";
}

}

#endif
