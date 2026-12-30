// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#ifdef _WIN32

#include "sw2_win_ble.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <roapi.h>
#include <robuffer.h>
#include <windows.devices.bluetooth.advertisement.h>
#include <windows.devices.bluetooth.genericattributeprofile.h>
#include <windows.devices.bluetooth.h>
#include <windows.devices.enumeration.h>
#include <windows.foundation.collections.h>
#include <windows.foundation.h>
#include <windows.storage.streams.h>
#include <wrl/client.h>
#include <wrl/event.h>
#include <wrl/implements.h>
#include <wrl/wrappers/corewrappers.h>

#include "sw2_input_bridge.h"

namespace Sw2Bridge::Win {
namespace {

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HString;
using Microsoft::WRL::Wrappers::HStringReference;

namespace abi_wf = ABI::Windows::Foundation;
namespace abi_wfc = ABI::Windows::Foundation::Collections;
namespace abi_wss = ABI::Windows::Storage::Streams;
namespace abi_wde = ABI::Windows::Devices::Enumeration;
namespace abi_bt = ABI::Windows::Devices::Bluetooth;
namespace abi_adv = ABI::Windows::Devices::Bluetooth::Advertisement;
namespace abi_gatt = ABI::Windows::Devices::Bluetooth::GenericAttributeProfile;




constexpr uint16_t kNintendoBleManufacturerId = SW2_NINTENDO_BLE_COMPANY_ID;
constexpr uint32_t kAddrControllerInfo = 0x00013000;
constexpr uint32_t kAddrUserCal1 = 0x001FC042;
constexpr uint32_t kAddrFactoryCal1 = 0x000130A8;
constexpr uint32_t kAddrUserCal2 = 0x001FC062;
constexpr uint32_t kAddrFactoryCal2 = 0x000130E8;



constexpr uint8_t kS2Pro2Features = 0xA7u;
constexpr uint8_t kS2JoyCon2Features = 0xB7u;
constexpr uint8_t kS2GameCubeFeatures = 0x27u;





constexpr GUID kSw2ServiceUuid = {
    0xab7de9be, 0x89fe, 0x49ad, {0x82, 0x8f, 0x11, 0x8f, 0x09, 0xdf, 0x7f, 0xd0}};
constexpr GUID kInputReportUuid = {
    0xab7de9be, 0x89fe, 0x49ad, {0x82, 0x8f, 0x11, 0x8f, 0x09, 0xdf, 0x7f, 0xd2}};


constexpr GUID kRateDescriptorUuid = {
    0x679d5510, 0x5a24, 0x4dee, {0x95, 0x57, 0x95, 0xdf, 0x80, 0x48, 0x6e, 0xcb}};
constexpr GUID kVibrationPro2Uuid = {
    0xcc483f51, 0x9258, 0x427d, {0xa9, 0x39, 0x63, 0x0c, 0x31, 0xf7, 0x2b, 0x05}};
constexpr GUID kVibrationJoyConLUuid = {
    0x289326cb, 0xa471, 0x485d, {0xa8, 0xf4, 0x24, 0x0c, 0x14, 0xf1, 0x82, 0x41}};
constexpr GUID kVibrationJoyConRUuid = {
    0xfa19b0fb, 0xcd1f, 0x46a7, {0x84, 0xa1, 0xbb, 0xb0, 0x9e, 0x00, 0xc1, 0x49}};
constexpr GUID kVibrationGameCubeUuid = {
    0x3f8fb670, 0xab25, 0x45bf, {0xb5, 0x40, 0x38, 0xc7, 0x28, 0x34, 0xd0, 0x64}};
constexpr GUID kCommandWriteUuid = {
    0x649d4ac9, 0x8eb7, 0x4e6c, {0xaf, 0x44, 0x1e, 0xa5, 0x4f, 0xe5, 0xf0, 0x05}};
constexpr GUID kCommandResponseUuid = {
    0xc765a961, 0xd9d8, 0x4d36, {0xa2, 0x0a, 0x53, 0x15, 0xb1, 0x11, 0x83, 0x6a}};

uint64_t SteadyNowUs() noexcept {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

bool GuidEquals(const GUID& a, const GUID& b) noexcept {
    return std::memcmp(&a, &b, sizeof(GUID)) == 0;
}

bool IsKnownSw2Pid(uint16_t vid, uint16_t pid) noexcept {
    return vid == SW2_NINTENDO_VID &&
           (pid == SW2_PID_JOYCON2_RIGHT || pid == SW2_PID_JOYCON2_LEFT ||
            pid == SW2_PID_PRO_CONTROLLER2 || pid == SW2_PID_NSO_GAMECUBE);
}

uint32_t KindFromVidPid(uint16_t vid, uint16_t pid) noexcept {
    if (vid == SW2_NINTENDO_VID) {
        switch (pid) {
        case SW2_PID_JOYCON2_LEFT:
            return SW2_KIND_JOYCON2_LEFT;
        case SW2_PID_JOYCON2_RIGHT:
            return SW2_KIND_JOYCON2_RIGHT;
        case SW2_PID_PRO_CONTROLLER2:
            return SW2_KIND_PRO_CONTROLLER2;
        case SW2_PID_NSO_GAMECUBE:
            return SW2_KIND_NSO_GAMECUBE;
        default:
            break;
        }
    }
    return SW2_KIND_THIRD_PARTY_SW2;
}

const char* NameForKind(uint32_t kind) noexcept {
    switch (kind) {
    case SW2_KIND_JOYCON2_LEFT:
        return "Joy-Con 2 (L)";
    case SW2_KIND_JOYCON2_RIGHT:
        return "Joy-Con 2 (R)";
    case SW2_KIND_PRO_CONTROLLER2:
        return "Switch 2 Pro Controller";
    case SW2_KIND_NSO_GAMECUBE:
        return "NSO GameCube Controller";
    case SW2_KIND_THIRD_PARTY_SW2:
        return "Switch 2 Compatible Controller";
    default:
        return "Switch 2 Controller";
    }
}

std::string HStringToUtf8(HSTRING hs) {
    UINT32 len = 0;
    const wchar_t* raw = WindowsGetStringRawBuffer(hs, &len);
    if (!raw || len == 0) {
        return {};
    }
    const int needed = WideCharToMultiByte(CP_UTF8, 0, raw, static_cast<int>(len), nullptr, 0,
                                           nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string out(static_cast<std::size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, raw, static_cast<int>(len), out.data(), needed, nullptr,
                        nullptr);
    return out;
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) {
        return {};
    }
    const int needed =
        MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring out(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
    return out;
}

template <typename T>
HRESULT GetWinRtActivationFactory(const wchar_t* class_name, T** out) {
    HStringReference ref(class_name);
    return RoGetActivationFactory(ref.Get(), IID_PPV_ARGS(out));
}

template <typename T>
void CloseWinRtObject(ComPtr<T>& obj) {
    if (!obj) {
        return;
    }
    ComPtr<abi_wf::IClosable> closable;
    if (SUCCEEDED(obj.As(&closable)) && closable) {
        closable->Close();
    }
    obj.Reset();
}

inline bool HrOk(HRESULT hr) noexcept {
    return hr >= 0;
}

template <typename IAsyncOp, typename IHandler, typename TResult>
HRESULT AwaitAsyncOp(const ComPtr<IAsyncOp>& op, TResult* out_result, uint32_t timeout_ms = 4000) {
    if (!op) {
        return E_POINTER;
    }
    HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ev) {
        return HRESULT_FROM_WIN32(GetLastError());
    }
    auto handler = Callback<IHandler>([ev](IAsyncOp*, abi_wf::AsyncStatus) -> HRESULT {
        SetEvent(ev);
        return S_OK;
    });
    HRESULT hr = op->put_Completed(handler.Get());
    if (FAILED(hr)) {
        CloseHandle(ev);
        return hr;
    }
    const DWORD wait_rc = WaitForSingleObject(ev, timeout_ms);
    CloseHandle(ev);
    if (wait_rc != WAIT_OBJECT_0) {
        ComPtr<abi_wf::IAsyncInfo> info;
        if (SUCCEEDED(op.As(&info)) && info) {
            info->Cancel();
        }
        return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
    }
    ComPtr<abi_wf::IAsyncInfo> info;
    if (SUCCEEDED(op.As(&info)) && info) {
        abi_wf::AsyncStatus status{};
        if (SUCCEEDED(info->get_Status(&status)) && status != abi_wf::AsyncStatus::Completed) {
            HRESULT err = E_FAIL;
            info->get_ErrorCode(&err);
            return FAILED(err) ? err : E_FAIL;
        }
    }
    return op->GetResults(out_result);
}

ComPtr<abi_wss::IBuffer> MakeBuffer(const uint8_t* data, size_t len) {
    ComPtr<abi_wss::IBufferFactory> factory;
    if (FAILED(GetWinRtActivationFactory(RuntimeClass_Windows_Storage_Streams_Buffer,
                                         factory.ReleaseAndGetAddressOf())) ||
        !factory) {
        return nullptr;
    }
    ComPtr<abi_wss::IBuffer> buf;
    if (FAILED(factory->Create(static_cast<UINT32>(len), &buf)) || !buf) {
        return nullptr;
    }
    buf->put_Length(static_cast<UINT32>(len));
    ComPtr<Windows::Storage::Streams::IBufferByteAccess> access;
    if (FAILED(buf.As(&access)) || !access) {
        return nullptr;
    }
    byte* dst = nullptr;
    if (FAILED(access->Buffer(&dst)) || !dst) {
        return nullptr;
    }
    if (len > 0 && data != nullptr) {
        std::memcpy(dst, data, len);
    }
    return buf;
}

std::vector<uint8_t> ReadBuffer(abi_wss::IBuffer* buf) {
    if (!buf) {
        return {};
    }
    UINT32 len = 0;
    if (FAILED(buf->get_Length(&len)) || len == 0) {
        return {};
    }
    ComPtr<Windows::Storage::Streams::IBufferByteAccess> access;
    if (FAILED(buf->QueryInterface(IID_PPV_ARGS(&access))) || !access) {
        return {};
    }
    byte* src = nullptr;
    if (FAILED(access->Buffer(&src)) || !src) {
        return {};
    }
    return std::vector<uint8_t>(src, src + len);
}

bool WriteGattInitCommand(abi_gatt::IGattCharacteristic* ch, const uint8_t* data, size_t len,
                          uint32_t timeout_ms = 2000) {
    if (!ch || !data || len == 0) {
        return false;
    }
    auto buf = MakeBuffer(data, len);
    if (!buf) {
        return false;
    }
    abi_gatt::GattCharacteristicProperties props{};
    ch->get_CharacteristicProperties(&props);
    const bool can_wo =
        (static_cast<uint32_t>(props) &
         static_cast<uint32_t>(abi_gatt::GattCharacteristicProperties_WriteWithoutResponse)) != 0;
    const auto opt = can_wo ? abi_gatt::GattWriteOption_WriteWithoutResponse
                            : abi_gatt::GattWriteOption_WriteWithResponse;

    ComPtr<abi_gatt::IGattCharacteristic3> ch3;
    if (SUCCEEDED(ch->QueryInterface(IID_PPV_ARGS(&ch3))) && ch3) {
        ComPtr<abi_wf::IAsyncOperation<abi_gatt::GattWriteResult*>> op;
        if (SUCCEEDED(ch3->WriteValueWithResultAndOptionAsync(buf.Get(), opt, &op)) && op) {
            ComPtr<abi_gatt::IGattWriteResult> res;
            if (HrOk(AwaitAsyncOp<
                    abi_wf::IAsyncOperation<abi_gatt::GattWriteResult*>,
                    abi_wf::IAsyncOperationCompletedHandler<abi_gatt::GattWriteResult*>>(
                    op, res.ReleaseAndGetAddressOf(), timeout_ms)) &&
                res) {
                abi_gatt::GattCommunicationStatus st{};
                if (SUCCEEDED(res->get_Status(&st)) &&
                    st == abi_gatt::GattCommunicationStatus_Success) {
                    return true;
                }
            }
        }
    }

    ComPtr<abi_wf::IAsyncOperation<abi_gatt::GattCommunicationStatus>> op;
    if (FAILED(ch->WriteValueWithOptionAsync(buf.Get(), opt, &op)) || !op) {
        return false;
    }
    abi_gatt::GattCommunicationStatus st{};
    return HrOk(AwaitAsyncOp<
               abi_wf::IAsyncOperation<abi_gatt::GattCommunicationStatus>,
               abi_wf::IAsyncOperationCompletedHandler<abi_gatt::GattCommunicationStatus>>(
               op, &st, timeout_ms)) &&
           st == abi_gatt::GattCommunicationStatus_Success;
}

bool WriteCccdNotify(abi_gatt::IGattCharacteristic* ch) {
    if (!ch) {
        return false;
    }
    ch->put_ProtectionLevel(abi_gatt::GattProtectionLevel_Plain);
    ComPtr<abi_wf::IAsyncOperation<abi_gatt::GattCommunicationStatus>> op;
    if (FAILED(ch->WriteClientCharacteristicConfigurationDescriptorAsync(
            abi_gatt::GattClientCharacteristicConfigurationDescriptorValue_Notify, &op)) ||
        !op) {
        return false;
    }
    abi_gatt::GattCommunicationStatus st{};
    return HrOk(AwaitAsyncOp<
               abi_wf::IAsyncOperation<abi_gatt::GattCommunicationStatus>,
               abi_wf::IAsyncOperationCompletedHandler<abi_gatt::GattCommunicationStatus>>(
               op, &st, 3000)) &&
           st == abi_gatt::GattCommunicationStatus_Success;
}




void WriteRateDescriptor(abi_gatt::IGattCharacteristic* input_ch) {
    if (!input_ch) {
        return;
    }
    ComPtr<abi_gatt::IGattCharacteristic3> ch3;
    if (FAILED(input_ch->QueryInterface(IID_PPV_ARGS(&ch3))) || !ch3) {
        return;
    }
    ComPtr<abi_wf::IAsyncOperation<abi_gatt::GattDescriptorsResult*>> dop;
    if (FAILED(ch3->GetDescriptorsForUuidAsync(kRateDescriptorUuid, &dop)) || !dop) {
        return;
    }
    ComPtr<abi_gatt::IGattDescriptorsResult> dres;
    if (!HrOk(AwaitAsyncOp<
            abi_wf::IAsyncOperation<abi_gatt::GattDescriptorsResult*>,
            abi_wf::IAsyncOperationCompletedHandler<abi_gatt::GattDescriptorsResult*>>(
            dop, dres.ReleaseAndGetAddressOf(), 3000)) ||
        !dres) {
        return;
    }
    ComPtr<abi_wfc::IVectorView<abi_gatt::GattDescriptor*>> descs;
    unsigned int count = 0;
    if (FAILED(dres->get_Descriptors(&descs)) || !descs || FAILED(descs->get_Size(&count)) ||
        count == 0) {
        return;
    }
    ComPtr<abi_gatt::IGattDescriptor> desc;
    if (FAILED(descs->GetAt(0, &desc)) || !desc) {
        return;
    }
    static constexpr uint8_t kRatePayload[2] = {0x85u, 0x00u};
    auto buf = MakeBuffer(kRatePayload, sizeof(kRatePayload));
    if (!buf) {
        return;
    }
    ComPtr<abi_wf::IAsyncOperation<abi_gatt::GattCommunicationStatus>> wop;
    if (SUCCEEDED(desc->WriteValueAsync(buf.Get(), &wop)) && wop) {
        abi_gatt::GattCommunicationStatus st{};
        AwaitAsyncOp<abi_wf::IAsyncOperation<abi_gatt::GattCommunicationStatus>,
                     abi_wf::IAsyncOperationCompletedHandler<abi_gatt::GattCommunicationStatus>>(
            wop, &st, 3000);
    }
}


bool DecodeCalBytes(const std::vector<uint8_t>& raw, Sw2StickCal& out) {
    if (raw.size() < 9) {
        return false;
    }
    const bool all_ff =
        std::all_of(raw.begin(), raw.begin() + 9, [](uint8_t b) { return b == 0xFF; });
    const bool all_00 =
        std::all_of(raw.begin(), raw.begin() + 9, [](uint8_t b) { return b == 0x00; });
    if (all_ff || all_00) {
        return false;
    }
    const auto unpack = [&](size_t off, uint16_t& x, uint16_t& y) {
        const uint32_t v = static_cast<uint32_t>(raw[off]) |
                           (static_cast<uint32_t>(raw[off + 1]) << 8) |
                           (static_cast<uint32_t>(raw[off + 2]) << 16);
        x = static_cast<uint16_t>(v & 0x0FFFu);
        y = static_cast<uint16_t>((v >> 12) & 0x0FFFu);
    };
    uint16_t cx = 0, cy = 0, nx = 0, ny = 0, mx = 0, my = 0;
    unpack(0, cx, cy);
    unpack(3, nx, ny);
    unpack(6, mx, my);
    if (cx < 1024 || cx > 3072 || cy < 1024 || cy > 3072) {
        return false;
    }
    if (nx == 0 || ny == 0 || mx == 0 || my == 0 || nx > cx || ny > cy ||
        mx > (4095u - cx) || my > (4095u - cy)) {
        return false;
    }
    out.center_x = cx;
    out.center_y = cy;
    out.min_x = nx;
    out.min_y = ny;
    out.max_x = mx;
    out.max_y = my;
    out.valid = 1;
    return true;
}

struct CandidateTarget {
    uint64_t address{0};
    uint16_t advertised_vid{0};
    uint16_t advertised_pid{0};
    bool is_pairing{false};
    std::string device_id;
};




std::atomic<HANDLE> g_ble_coordinator_wake_event{nullptr};

const char* RumbleUuidStringForKind(uint32_t kind) noexcept {
    switch (kind) {
    case SW2_KIND_JOYCON2_LEFT:
        return "289326cb-a471-485d-a8f4-240c14f18241";
    case SW2_KIND_JOYCON2_RIGHT:
        return "fa19b0fb-cd1f-46a7-84a1-bbb09e00c149";
    case SW2_KIND_PRO_CONTROLLER2:
    case SW2_KIND_THIRD_PARTY_SW2:
        return "cc483f51-9258-427d-a939-630c31f72b05";
    case SW2_KIND_NSO_GAMECUBE:
        return "3f8fb670-ab25-45bf-b540-38c72834d064";
    default:
        return "unknown";
    }
}

class HighResWaitableTimer {
public:
    HighResWaitableTimer() {
        handle_ = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                         TIMER_ALL_ACCESS);
        if (!handle_) {
            handle_ = CreateWaitableTimerW(nullptr, TRUE, nullptr);
        }
    }
    ~HighResWaitableTimer() {
        if (handle_) {
            CloseHandle(handle_);
        }
    }
    HighResWaitableTimer(const HighResWaitableTimer&) = delete;
    HighResWaitableTimer& operator=(const HighResWaitableTimer&) = delete;

    void WaitMicroseconds(uint64_t wait_us, HANDLE wake_event) noexcept {
        if (wait_us == 0) {
            return;
        }
        if (!handle_) {
            const DWORD ms = static_cast<DWORD>((std::max)(1ULL, wait_us / 1000ULL));
            if (wake_event) {
                WaitForSingleObject(wake_event, ms);
            } else {
                Sleep(ms);
            }
            return;
        }
        LARGE_INTEGER due{};
        due.QuadPart = -static_cast<LONGLONG>(wait_us * 10ULL);
        SetWaitableTimer(handle_, &due, 0, nullptr, nullptr, FALSE);
        if (wake_event) {
            HANDLE handles[2]{handle_, wake_event};
            WaitForMultipleObjects(2, handles, FALSE, INFINITE);
        } else {
            WaitForSingleObject(handle_, INFINITE);
        }
    }

private:
    HANDLE handle_{nullptr};
};

ComPtr<abi_wss::IBuffer> MakeBufferWithFactory(abi_wss::IBufferFactory* factory,
                                               const uint8_t* data, size_t len) {
    if (!factory || !data || len == 0) {
        return nullptr;
    }
    ComPtr<abi_wss::IBuffer> buf;
    if (FAILED(factory->Create(static_cast<UINT32>(len), &buf)) || !buf) {
        return nullptr;
    }
    buf->put_Length(static_cast<UINT32>(len));
    ComPtr<Windows::Storage::Streams::IBufferByteAccess> access;
    if (FAILED(buf.As(&access)) || !access) {
        return nullptr;
    }
    byte* dst = nullptr;
    if (FAILED(access->Buffer(&dst)) || !dst) {
        return nullptr;
    }
    std::memcpy(dst, data, len);
    return buf;
}




bool WriteFireAndForget(abi_gatt::IGattCharacteristic* ch, abi_wss::IBufferFactory* factory,
                        const uint8_t* data, size_t len, uint64_t* out_elapsed_us = nullptr) {
    if (!ch || !factory || !data || len == 0) {
        return false;
    }
    const uint64_t t0 = SteadyNowUs();
    auto buf = MakeBufferWithFactory(factory, data, len);
    if (!buf) {
        return false;
    }
    ComPtr<abi_wf::IAsyncOperation<abi_gatt::GattCommunicationStatus>> op;
    const HRESULT hr = ch->WriteValueWithOptionAsync(
        buf.Get(), abi_gatt::GattWriteOption_WriteWithoutResponse, &op);
    if (out_elapsed_us) {
        *out_elapsed_us = SteadyNowUs() - t0;
    }

    return SUCCEEDED(hr);
}

struct BleDeviceSession {
    uint64_t address{0};
    int32_t slot_index{-1};
    uint16_t vendor_id{SW2_NINTENDO_VID};
    uint16_t product_id{0};
    uint32_t kind{SW2_KIND_UNKNOWN};
    std::string serial;
    std::atomic<bool> active{true};
    std::atomic<int> conn_param_retries{0};

    ComPtr<abi_bt::IBluetoothLEDevice> device;
    ComPtr<abi_gatt::IGattSession> gatt_session;
    ComPtr<abi_bt::IBluetoothLEPreferredConnectionParametersRequest> conn_param_req;
    ComPtr<abi_gatt::IGattDeviceService> service;
    ComPtr<abi_gatt::IGattCharacteristic> input_char;
    ComPtr<abi_gatt::IGattCharacteristic> rumble_char;
    ComPtr<abi_gatt::IGattCharacteristic> cmd_write_char;
    ComPtr<abi_gatt::IGattCharacteristic> cmd_resp_char;


    uint64_t next_led_keepalive_us{0};
    uint64_t last_host_tx_us{0};
    uint8_t led_pattern{0x01};

    EventRegistrationToken input_token{};
    EventRegistrationToken cmd_resp_token{};
    EventRegistrationToken conn_status_token{};
    EventRegistrationToken conn_params_token{};
    EventRegistrationToken gatt_status_token{};

    std::mutex cmd_mutex;
    std::condition_variable cmd_cv;
    uint8_t expected_cmd_id{0};
    bool has_cmd_response{false};
    std::vector<uint8_t> cmd_response;

    bool WriteCommand(uint8_t cmd, uint8_t sub, const std::vector<uint8_t>& payload,
                      std::vector<uint8_t>* out_resp = nullptr, uint32_t wait_ms = 1200) {
        if (!cmd_write_char) {
            return false;
        }


        std::vector<uint8_t> pkt(8 + payload.size(), 0);
        pkt[0] = cmd;
        pkt[1] = 0x91u;
        pkt[2] = 0x01u;
        pkt[3] = sub;
        pkt[4] = 0x00u;
        pkt[5] = static_cast<uint8_t>(payload.size());
        if (!payload.empty()) {
            std::memcpy(pkt.data() + 8, payload.data(), payload.size());
        }

        {
            std::scoped_lock lk{cmd_mutex};
            expected_cmd_id = cmd;
            has_cmd_response = false;
            cmd_response.clear();
        }
        if (!WriteGattInitCommand(cmd_write_char.Get(), pkt.data(), pkt.size(), wait_ms)) {
            return false;
        }
        std::unique_lock lk{cmd_mutex};
        const bool got = cmd_cv.wait_for(lk, std::chrono::milliseconds(wait_ms), [&] {
            return has_cmd_response || !active.load(std::memory_order_acquire);
        });
        if (got && out_resp != nullptr) {
            *out_resp = cmd_response;
        }
        return got && has_cmd_response;
    }

    bool ReadMemory(uint8_t len, uint32_t addr, std::vector<uint8_t>& out) {
        const std::vector<uint8_t> req = {
            len,
            0x7Eu,
            0x00u,
            0x00u,
            static_cast<uint8_t>(addr & 0xFFu),
            static_cast<uint8_t>((addr >> 8) & 0xFFu),
            static_cast<uint8_t>((addr >> 16) & 0xFFu),
            static_cast<uint8_t>((addr >> 24) & 0xFFu),
        };
        std::vector<uint8_t> resp;
        if (!WriteCommand(0x02u, 0x04u, req, &resp, 1500) || resp.size() <= 16) {
            return false;
        }
        out.assign(resp.begin() + 16, resp.end());
        return true;
    }

    static uint8_t LedPatternForPlayerPort(uint8_t port) noexcept {
        static constexpr std::array<uint8_t, 8> kLedPatterns = {
            0x01, 0x03, 0x07, 0x0F, 0x09, 0x05, 0x0D, 0x06};
        return kLedPatterns[port & 7u];
    }

    uint8_t DesiredLedPattern() const noexcept {
        const uint8_t hint = sw2_bridge_get_player_hint(address);
        const uint8_t player_port = (hint < 8u) ? hint : 0u;
        return LedPatternForPlayerPort(player_port);
    }

    void RegisterRumbleTelemetry() {
        if (!rumble_char || slot_index < 0 || kind == SW2_KIND_NSO_GAMECUBE) {
            return;
        }
        const uint32_t sidx = static_cast<uint32_t>(slot_index);
        sw2_bridge_set_rumble_uuid(sidx, RumbleUuidStringForKind(kind));



        led_pattern = DesiredLedPattern();
        const uint64_t now_us = SteadyNowUs();
        last_host_tx_us = now_us;
        next_led_keepalive_us = now_us + 1'000'000ULL;
    }

    void Cleanup() {
        active.store(false, std::memory_order_release);
        cmd_cv.notify_all();
        if (input_char && input_token.value != 0) {
            input_char->remove_ValueChanged(input_token);
            input_token = {};
        }
        if (cmd_resp_char && cmd_resp_token.value != 0) {
            cmd_resp_char->remove_ValueChanged(cmd_resp_token);
            cmd_resp_token = {};
        }
        if (device && conn_status_token.value != 0) {
            device->remove_ConnectionStatusChanged(conn_status_token);
            conn_status_token = {};
        }
        if (device && conn_params_token.value != 0) {
            ComPtr<abi_bt::IBluetoothLEDevice6> dev6;
            if (SUCCEEDED(device.As(&dev6)) && dev6) {
                dev6->remove_ConnectionParametersChanged(conn_params_token);
            }
            conn_params_token = {};
        }
        if (gatt_session && gatt_status_token.value != 0) {
            gatt_session->remove_SessionStatusChanged(gatt_status_token);
            gatt_status_token = {};
        }
        CloseWinRtObject(conn_param_req);
        CloseWinRtObject(gatt_session);
        input_char.Reset();
        rumble_char.Reset();
        cmd_write_char.Reset();
        cmd_resp_char.Reset();
        CloseWinRtObject(service);
        CloseWinRtObject(device);
        if (slot_index >= 0) {
            sw2_bridge_unregister_device(static_cast<uint32_t>(slot_index));
            slot_index = -1;
        }
    }

    ~BleDeviceSession() {
        Cleanup();
    }
};

}

struct WinBleTransport::Impl {
    std::atomic<bool> running{false};
    uint64_t local_bt_mac{0};

    ComPtr<abi_adv::IBluetoothLEAdvertisementWatcher> adv_watcher;
    EventRegistrationToken adv_token{};

    std::mutex sessions_mutex;
    std::unordered_map<uint64_t, std::shared_ptr<BleDeviceSession>> sessions;
    std::unordered_set<uint64_t> connecting_addrs;

    std::mutex queue_mutex;
    std::condition_variable queue_cv;
    std::deque<CandidateTarget> pending;
    std::unordered_set<uint64_t> attempted_addrs;
    std::unordered_set<std::string> attempted_ids;
    std::atomic<bool> force_scan_now{false};
    std::atomic<bool> restart_watcher_now{false};
    std::atomic<bool> adapter_available{false};
    std::atomic<bool> adapter_checked{false};
    std::atomic<bool> stale_os_pairing_detected{false};

    std::mutex connect_threads_mutex;
    std::vector<std::jthread> connect_threads;

    HANDLE coordinator_wake_event{nullptr};
    std::jthread rumble_coordinator_thread;
    std::jthread worker_thread;




    void RumbleCoordinatorLoop(std::stop_token st) {
        const HRESULT mta_hr = RoInitialize(RO_INIT_MULTITHREADED);
        ComPtr<abi_wss::IBufferFactory> factory;
        GetWinRtActivationFactory(RuntimeClass_Windows_Storage_Streams_Buffer,
                                  factory.ReleaseAndGetAddressOf());
        HighResWaitableTimer hr_timer;
        std::array<uint8_t, SW2_USB_PRO2_RUMBLE_SIZE> pkt{};
        uint64_t next_tick_us = 0;
        uint64_t tick_counter = 0;

        while (!st.stop_requested() && running.load(std::memory_order_acquire)) {
            std::vector<std::shared_ptr<BleDeviceSession>> active_list;
            {
                std::scoped_lock lk{sessions_mutex};
                active_list.reserve(sessions.size());
                for (const auto& [addr, sess] : sessions) {
                    if (sess && sess->active.load(std::memory_order_acquire) &&
                        sess->slot_index >= 0) {
                        active_list.push_back(sess);
                    }
                }
            }

            const uint64_t now_us = SteadyNowUs();




            for (const auto& s : active_list) {
                const uint8_t desired_led = s->DesiredLedPattern();
                const bool led_changed = (desired_led != s->led_pattern);
                if (led_changed) {
                    s->led_pattern = desired_led;
                }
                const bool idle_due =
                    (s->next_led_keepalive_us > 0 && now_us >= s->next_led_keepalive_us &&
                     (now_us - s->last_host_tx_us) >= 1'000'000ULL);
                if (s->cmd_write_char && (led_changed || idle_due)) {
                    const uint8_t led_cmd[12] = {0x09u, 0x91u, 0x01u, 0x07u, 0x00u, 0x04u,
                                                 0x00u, 0x00u, s->led_pattern, 0x00u, 0x00u, 0x00u};
                    WriteFireAndForget(s->cmd_write_char.Get(), factory.Get(), led_cmd,
                                       sizeof(led_cmd));
                    s->last_host_tx_us = now_us;
                    s->next_led_keepalive_us = now_us + 1'000'000ULL;
                }
            }

            std::vector<std::shared_ptr<BleDeviceSession>> work_list;
            work_list.reserve(active_list.size());
            for (const auto& s : active_list) {
                if (s->rumble_char && s->kind != SW2_KIND_NSO_GAMECUBE &&
                    sw2_bridge_has_rumble_work(static_cast<uint32_t>(s->slot_index), nullptr)) {
                    work_list.push_back(s);
                }
            }

            if (work_list.empty()) {
                next_tick_us = 0;
                if (coordinator_wake_event) {
                    WaitForSingleObject(coordinator_wake_event, 200);
                } else {
                    hr_timer.WaitMicroseconds(200'000ULL, nullptr);
                }
                continue;
            }



            std::sort(work_list.begin(), work_list.end(),
                      [](const auto& a, const auto& b) { return a->slot_index < b->slot_index; });

            const uint64_t t_now = SteadyNowUs();
            if (next_tick_us == 0) {
                next_tick_us = t_now;
            }
            if (t_now < next_tick_us) {
                hr_timer.WaitMicroseconds(next_tick_us - t_now, nullptr);
                if (st.stop_requested() || !running.load(std::memory_order_acquire)) {
                    break;
                }
            }

            const uint64_t tick_now = SteadyNowUs();




            const size_t m = work_list.size();
            const auto& s = work_list[static_cast<size_t>(tick_counter % m)];
            const uint32_t sidx = static_cast<uint32_t>(s->slot_index);
            bool is_active = false;
            bool is_neutral = false;
            const size_t pkt_len = sw2_bridge_build_rumble_packet(
                sidx, tick_now, pkt.data(), pkt.size(), &is_active, &is_neutral);
            if (pkt_len > 0) {
                uint64_t write_us = 0;
                const bool ok = WriteFireAndForget(s->rumble_char.Get(), factory.Get(),
                                                   pkt.data(), pkt_len, &write_us);
                s->last_host_tx_us = tick_now;
                s->next_led_keepalive_us = tick_now + 1'000'000ULL;
                sw2_bridge_record_rumble_tx(sidx, ok, write_us, pkt.data(), pkt_len, is_neutral);
                if (!ok) {
                    sw2_bridge_record_rumble_drop(sidx);
                }
            }
            ++tick_counter;
            constexpr uint64_t kPerDeviceIntervalUs = 15'000ULL;
            const uint64_t step_us = (std::max)(2'000ULL, kPerDeviceIntervalUs / static_cast<uint64_t>(m));
            next_tick_us = (std::max)(next_tick_us + step_us, tick_now + step_us);
        }

        if (SUCCEEDED(mta_hr)) {
            RoUninitialize();
        }
    }

    void DetectLocalAdapter() {
        bool avail = false;
        ComPtr<abi_bt::IBluetoothAdapterStatics> statics;
        if (SUCCEEDED(GetWinRtActivationFactory(
                RuntimeClass_Windows_Devices_Bluetooth_BluetoothAdapter,
                statics.ReleaseAndGetAddressOf())) &&
            statics) {
            ComPtr<abi_wf::IAsyncOperation<abi_bt::BluetoothAdapter*>> op;
            if (SUCCEEDED(statics->GetDefaultAsync(&op)) && op) {
                ComPtr<abi_bt::IBluetoothAdapter> adapter;
                if (HrOk(AwaitAsyncOp<
                        abi_wf::IAsyncOperation<abi_bt::BluetoothAdapter*>,
                        abi_wf::IAsyncOperationCompletedHandler<abi_bt::BluetoothAdapter*>>(
                        op, adapter.ReleaseAndGetAddressOf(), 3000)) &&
                    adapter) {
                    UINT64 mac = 0;
                    if (SUCCEEDED(adapter->get_BluetoothAddress(&mac))) {
                        local_bt_mac = mac;
                        avail = (mac != 0);
                    }
                }
            }
        }
        adapter_available.store(avail, std::memory_order_release);
        adapter_checked.store(true, std::memory_order_release);
    }

    void EnqueueCandidate(CandidateTarget target) {
        if (!running.load(std::memory_order_acquire)) {
            return;
        }
        {
            std::scoped_lock slk{sessions_mutex};
            if (target.address != 0 &&
                (sessions.contains(target.address) || connecting_addrs.contains(target.address))) {
                return;
            }
        }
        {
            std::scoped_lock lk{queue_mutex};
            if (target.address != 0) {
                if (!attempted_addrs.insert(target.address).second) {
                    return;
                }
            } else if (!target.device_id.empty()) {
                if (!attempted_ids.insert(target.device_id).second) {
                    return;
                }
            } else {
                return;
            }
            pending.push_back(std::move(target));
        }
        queue_cv.notify_one();
    }

    void StartWatcher() {
        ComPtr<IInspectable> insp;
        HString class_id;
        if (FAILED(class_id.Set(
                RuntimeClass_Windows_Devices_Bluetooth_Advertisement_BluetoothLEAdvertisementWatcher)) ||
            FAILED(RoActivateInstance(class_id.Get(), &insp)) ||
            FAILED(insp.As(&adv_watcher)) || !adv_watcher) {
            return;
        }


        adv_watcher->put_ScanningMode(abi_adv::BluetoothLEScanningMode_Passive);

        auto handler = Callback<
            abi_wf::ITypedEventHandler<abi_adv::BluetoothLEAdvertisementWatcher*,
                                       abi_adv::BluetoothLEAdvertisementReceivedEventArgs*>>(
            [this](abi_adv::IBluetoothLEAdvertisementWatcher*,
                   abi_adv::IBluetoothLEAdvertisementReceivedEventArgs* args) -> HRESULT {
                if (!args || !running.load(std::memory_order_acquire)) {
                    return S_OK;
                }
                UINT64 bt_addr = 0;
                if (FAILED(args->get_BluetoothAddress(&bt_addr)) || bt_addr == 0) {
                    return S_OK;
                }
                ComPtr<abi_adv::IBluetoothLEAdvertisement> adv;
                if (FAILED(args->get_Advertisement(&adv)) || !adv) {
                    return S_OK;
                }




                ComPtr<abi_wfc::IVector<abi_adv::BluetoothLEManufacturerData*>> mfg_list;
                if (SUCCEEDED(adv->get_ManufacturerData(&mfg_list)) && mfg_list) {
                    unsigned int count = 0;
                    mfg_list->get_Size(&count);
                    for (unsigned int i = 0; i < count; ++i) {
                        ComPtr<abi_adv::IBluetoothLEManufacturerData> mfg;
                        if (FAILED(mfg_list->GetAt(i, &mfg)) || !mfg) {
                            continue;
                        }
                        UINT16 company_id = 0;
                        if (FAILED(mfg->get_CompanyId(&company_id)) ||
                            company_id != kNintendoBleManufacturerId) {
                            continue;
                        }
                        ComPtr<abi_wss::IBuffer> buf;
                        if (FAILED(mfg->get_Data(&buf)) || !buf) {
                            continue;
                        }
                        const auto bytes = ReadBuffer(buf.Get());
                        if (bytes.size() < 7) {
                            continue;
                        }
                        const uint16_t vid =
                            static_cast<uint16_t>(bytes[3]) | (static_cast<uint16_t>(bytes[4]) << 8);
                        const uint16_t pid =
                            static_cast<uint16_t>(bytes[5]) | (static_cast<uint16_t>(bytes[6]) << 8);
                        if (IsKnownSw2Pid(vid, pid) || vid == SW2_NINTENDO_VID) {
                            uint64_t reconnect_mac = 0;
                            const bool has_rmac = bytes.size() >= 16;
                            if (has_rmac) {
                                for (int b = 0; b < 6; ++b) {
                                    reconnect_mac |=
                                        static_cast<uint64_t>(bytes[10 + static_cast<size_t>(b)])
                                        << (8 * b);
                                }
                            }
                            if (has_rmac && reconnect_mac != 0 && local_bt_mac != 0 &&
                                reconnect_mac != local_bt_mac) {
                                continue;
                            }
                            EnqueueCandidate(CandidateTarget{
                                .address = bt_addr,
                                .advertised_vid = vid,
                                .advertised_pid = pid,
                                .is_pairing = (has_rmac && reconnect_mac == 0),
                            });
                            return S_OK;
                        }
                    }
                }


                ComPtr<abi_wfc::IVector<GUID>> svc_uuids;
                if (SUCCEEDED(adv->get_ServiceUuids(&svc_uuids)) && svc_uuids) {
                    unsigned int ucount = 0;
                    svc_uuids->get_Size(&ucount);
                    for (unsigned int i = 0; i < ucount; ++i) {
                        GUID g{};
                        if (SUCCEEDED(svc_uuids->GetAt(i, &g)) && GuidEquals(g, kSw2ServiceUuid)) {
                            EnqueueCandidate(CandidateTarget{
                                .address = bt_addr,
                                .advertised_vid = 0,
                                .advertised_pid = 0,
                                .is_pairing = false,
                            });
                            return S_OK;
                        }
                    }
                }
                return S_OK;
            });

        if (FAILED(adv_watcher->add_Received(handler.Get(), &adv_token)) ||
            FAILED(adv_watcher->Start())) {
            adv_watcher.Reset();
        }
    }

    void StopWatcher() {
        if (!adv_watcher) {
            return;
        }
        adv_watcher->Stop();
        if (adv_token.value != 0) {
            adv_watcher->remove_Received(adv_token);
            adv_token = {};
        }
        adv_watcher.Reset();
    }

    void ScanPairedOrConnected() {
        ComPtr<abi_gatt::IGattDeviceServiceStatics> gatt_statics;
        if (FAILED(GetWinRtActivationFactory(
                RuntimeClass_Windows_Devices_Bluetooth_GenericAttributeProfile_GattDeviceService,
                gatt_statics.ReleaseAndGetAddressOf())) ||
            !gatt_statics) {
            return;
        }
        HString selector;
        if (FAILED(gatt_statics->GetDeviceSelectorFromUuid(kSw2ServiceUuid,
                                                           selector.GetAddressOf())) ||
            !selector.IsValid()) {
            return;
        }
        ComPtr<abi_wde::IDeviceInformationStatics> dev_statics;
        if (FAILED(GetWinRtActivationFactory(
                RuntimeClass_Windows_Devices_Enumeration_DeviceInformation,
                dev_statics.ReleaseAndGetAddressOf())) ||
            !dev_statics) {
            return;
        }
        ComPtr<abi_wf::IAsyncOperation<abi_wde::DeviceInformationCollection*>> op;
        if (FAILED(dev_statics->FindAllAsyncAqsFilter(selector.Get(), &op)) || !op) {
            return;
        }
        ComPtr<abi_wfc::IVectorView<abi_wde::DeviceInformation*>> infos;
        if (!HrOk(AwaitAsyncOp<
                abi_wf::IAsyncOperation<abi_wde::DeviceInformationCollection*>,
                abi_wf::IAsyncOperationCompletedHandler<abi_wde::DeviceInformationCollection*>>(
                op, infos.ReleaseAndGetAddressOf(), 3500)) ||
            !infos) {
            return;
        }
        unsigned int count = 0;
        infos->get_Size(&count);
        for (unsigned int i = 0; i < count; ++i) {
            if (!running.load(std::memory_order_acquire)) {
                break;
            }
            ComPtr<abi_wde::IDeviceInformation> info;
            if (FAILED(infos->GetAt(i, &info)) || !info) {
                continue;
            }
            HString id_h;
            if (SUCCEEDED(info->get_Id(id_h.GetAddressOf()))) {
                std::string id = HStringToUtf8(id_h.Get());
                if (!id.empty()) {
                    EnqueueCandidate(CandidateTarget{.device_id = std::move(id)});
                }
            }
        }
    }

    void ConnectCandidateWorker(CandidateTarget target) {
        const HRESULT ro_hr = RoInitialize(RO_INIT_MULTITHREADED);
        auto finish_ro = [&]() {
            if (SUCCEEDED(ro_hr)) {
                RoUninitialize();
            }
        };

        auto session = std::make_shared<BleDeviceSession>();
        ComPtr<abi_bt::IBluetoothLEDevice> dev;

        if (target.address != 0) {
            ComPtr<abi_bt::IBluetoothLEDeviceStatics> bt_statics;
            if (SUCCEEDED(GetWinRtActivationFactory(
                    RuntimeClass_Windows_Devices_Bluetooth_BluetoothLEDevice,
                    bt_statics.ReleaseAndGetAddressOf())) &&
                bt_statics) {
                ComPtr<abi_wf::IAsyncOperation<abi_bt::BluetoothLEDevice*>> op;
                if (SUCCEEDED(bt_statics->FromBluetoothAddressAsync(target.address, &op)) && op) {
                    AwaitAsyncOp<
                        abi_wf::IAsyncOperation<abi_bt::BluetoothLEDevice*>,
                        abi_wf::IAsyncOperationCompletedHandler<abi_bt::BluetoothLEDevice*>>(
                        op, dev.ReleaseAndGetAddressOf(), 4000);
                }
            }
        } else if (!target.device_id.empty()) {
            ComPtr<abi_gatt::IGattDeviceServiceStatics> gatt_statics;
            if (SUCCEEDED(GetWinRtActivationFactory(
                    RuntimeClass_Windows_Devices_Bluetooth_GenericAttributeProfile_GattDeviceService,
                    gatt_statics.ReleaseAndGetAddressOf())) &&
                gatt_statics) {
                const std::wstring wid = Utf8ToWide(target.device_id);
                HString id_h;
                if (SUCCEEDED(id_h.Set(wid.c_str()))) {
                    ComPtr<abi_wf::IAsyncOperation<abi_gatt::GattDeviceService*>> op;
                    if (SUCCEEDED(gatt_statics->FromIdAsync(id_h.Get(), &op)) && op) {
                        ComPtr<abi_gatt::IGattDeviceService> svc;
                        if (HrOk(AwaitAsyncOp<
                                abi_wf::IAsyncOperation<abi_gatt::GattDeviceService*>,
                                abi_wf::IAsyncOperationCompletedHandler<
                                    abi_gatt::GattDeviceService*>>(
                                op, svc.ReleaseAndGetAddressOf(), 4000)) &&
                            svc) {
                            ComPtr<abi_gatt::IGattDeviceService2> svc2;
                            if (SUCCEEDED(svc.As(&svc2)) && svc2) {
                                svc2->get_Device(&dev);
                            }
                            CloseWinRtObject(svc);
                        }
                    }
                }
            }
        }

        if (!dev) {
            finish_ro();
            return;
        }
        UINT64 addr = 0;
        if (FAILED(dev->get_BluetoothAddress(&addr)) || addr == 0) {
            CloseWinRtObject(dev);
            finish_ro();
            return;
        }

        {
            std::scoped_lock lk{sessions_mutex};
            if (sessions.contains(addr) || connecting_addrs.contains(addr)) {
                CloseWinRtObject(dev);
                finish_ro();
                return;
            }
            connecting_addrs.insert(addr);
        }

        auto abort_connect = [&]() {
            {
                std::scoped_lock lk{sessions_mutex};
                connecting_addrs.erase(addr);
            }
            session->Cleanup();
            finish_ro();
        };

        session->address = addr;
        session->device = dev;

        ComPtr<abi_bt::IBluetoothLEDevice3> dev3;
        if (FAILED(dev.As(&dev3)) || !dev3) {
            abort_connect();
            return;
        }

        {
            ComPtr<abi_wf::IAsyncOperation<abi_wde::DeviceAccessStatus>> access_op;
            if (SUCCEEDED(dev3->RequestAccessAsync(&access_op)) && access_op) {
                abi_wde::DeviceAccessStatus st{};
                AwaitAsyncOp<abi_wf::IAsyncOperation<abi_wde::DeviceAccessStatus>,
                             abi_wf::IAsyncOperationCompletedHandler<abi_wde::DeviceAccessStatus>>(
                    access_op, &st, 2500);
            }
        }


        std::mutex sess_mutex;
        std::condition_variable sess_cv;
        bool gatt_active = false;
        {
            ComPtr<abi_bt::IBluetoothLEDevice4> dev4;
            ComPtr<abi_bt::IBluetoothDeviceId> dev_id;
            if (SUCCEEDED(dev.As(&dev4)) && dev4 &&
                SUCCEEDED(dev4->get_BluetoothDeviceId(&dev_id)) && dev_id) {
                ComPtr<abi_gatt::IGattSessionStatics> sess_statics;
                if (SUCCEEDED(GetWinRtActivationFactory(
                        RuntimeClass_Windows_Devices_Bluetooth_GenericAttributeProfile_GattSession,
                        sess_statics.ReleaseAndGetAddressOf())) &&
                    sess_statics) {
                    ComPtr<abi_wf::IAsyncOperation<abi_gatt::GattSession*>> op;
                    if (SUCCEEDED(sess_statics->FromDeviceIdAsync(dev_id.Get(), &op)) && op) {
                        if (HrOk(AwaitAsyncOp<
                                abi_wf::IAsyncOperation<abi_gatt::GattSession*>,
                                abi_wf::IAsyncOperationCompletedHandler<
                                    abi_gatt::GattSession*>>(
                                op, session->gatt_session.ReleaseAndGetAddressOf(), 3000)) &&
                            session->gatt_session) {
                            auto st_handler = Callback<abi_wf::ITypedEventHandler<
                                abi_gatt::GattSession*,
                                abi_gatt::GattSessionStatusChangedEventArgs*>>(
                                [&](abi_gatt::IGattSession*,
                                    abi_gatt::IGattSessionStatusChangedEventArgs* a) -> HRESULT {
                                    if (!a) {
                                        return S_OK;
                                    }
                                    abi_gatt::GattSessionStatus st{};
                                    if (SUCCEEDED(a->get_Status(&st)) &&
                                        st == abi_gatt::GattSessionStatus_Active) {
                                        std::scoped_lock lk{sess_mutex};
                                        gatt_active = true;
                                        sess_cv.notify_all();
                                    }
                                    return S_OK;
                                });
                            session->gatt_session->add_SessionStatusChanged(
                                st_handler.Get(), &session->gatt_status_token);
                            session->gatt_session->put_MaintainConnection(TRUE);
                            abi_gatt::GattSessionStatus cur_st{};
                            if (SUCCEEDED(session->gatt_session->get_SessionStatus(&cur_st)) &&
                                cur_st == abi_gatt::GattSessionStatus_Active) {
                                gatt_active = true;
                            }
                        }
                    }
                }
            }
        }

        auto discover_service =
            [&](abi_bt::BluetoothCacheMode mode) -> ComPtr<abi_gatt::IGattDeviceService> {
            ComPtr<abi_wf::IAsyncOperation<abi_gatt::GattDeviceServicesResult*>> op;
            if (FAILED(dev3->GetGattServicesForUuidWithCacheModeAsync(kSw2ServiceUuid, mode, &op)) ||
                !op) {
                return nullptr;
            }
            ComPtr<abi_gatt::IGattDeviceServicesResult> res;
            if (!HrOk(AwaitAsyncOp<
                    abi_wf::IAsyncOperation<abi_gatt::GattDeviceServicesResult*>,
                    abi_wf::IAsyncOperationCompletedHandler<
                        abi_gatt::GattDeviceServicesResult*>>(
                    op, res.ReleaseAndGetAddressOf(), 5000)) ||
                !res) {
                return nullptr;
            }
            abi_gatt::GattCommunicationStatus st{};
            if (FAILED(res->get_Status(&st)) || st != abi_gatt::GattCommunicationStatus_Success) {
                return nullptr;
            }
            ComPtr<abi_wfc::IVectorView<abi_gatt::GattDeviceService*>> svcs;
            unsigned int n = 0;
            if (FAILED(res->get_Services(&svcs)) || !svcs || FAILED(svcs->get_Size(&n)) || n == 0) {
                return nullptr;
            }
            ComPtr<abi_gatt::IGattDeviceService> found;
            svcs->GetAt(0, &found);
            return found;
        };

        session->service = discover_service(abi_bt::BluetoothCacheMode_Uncached);
        if (!session->service) {
            session->service = discover_service(abi_bt::BluetoothCacheMode_Cached);
        }
        if (!session->service) {
            abort_connect();
            return;
        }

        ComPtr<abi_gatt::IGattDeviceService3> svc3;
        if (SUCCEEDED(session->service.As(&svc3)) && svc3) {
            ComPtr<abi_wf::IAsyncOperation<abi_wde::DeviceAccessStatus>> aop;
            if (SUCCEEDED(svc3->RequestAccessAsync(&aop)) && aop) {
                abi_wde::DeviceAccessStatus st{};
                AwaitAsyncOp<abi_wf::IAsyncOperation<abi_wde::DeviceAccessStatus>,
                             abi_wf::IAsyncOperationCompletedHandler<abi_wde::DeviceAccessStatus>>(
                    aop, &st, 2500);
            }
            ComPtr<abi_wf::IAsyncOperation<abi_gatt::GattOpenStatus>> oop;
            if (SUCCEEDED(svc3->OpenAsync(abi_gatt::GattSharingMode_SharedReadAndWrite, &oop)) &&
                oop) {
                abi_gatt::GattOpenStatus ost{};
                AwaitAsyncOp<abi_wf::IAsyncOperation<abi_gatt::GattOpenStatus>,
                             abi_wf::IAsyncOperationCompletedHandler<abi_gatt::GattOpenStatus>>(
                    oop, &ost, 3000);
            }
        }

        if (session->gatt_session && !gatt_active) {
            std::unique_lock lk{sess_mutex};
            sess_cv.wait_for(lk, std::chrono::milliseconds(1200), [&] { return gatt_active; });
        }

        ComPtr<abi_wfc::IVectorView<abi_gatt::GattCharacteristic*>> characteristics;
        if (svc3) {
            for (auto mode :
                 {abi_bt::BluetoothCacheMode_Uncached, abi_bt::BluetoothCacheMode_Cached}) {
                ComPtr<abi_wf::IAsyncOperation<abi_gatt::GattCharacteristicsResult*>> op;
                if (FAILED(svc3->GetCharacteristicsWithCacheModeAsync(mode, &op)) || !op) {
                    continue;
                }
                ComPtr<abi_gatt::IGattCharacteristicsResult> res;
                if (HrOk(AwaitAsyncOp<
                        abi_wf::IAsyncOperation<abi_gatt::GattCharacteristicsResult*>,
                        abi_wf::IAsyncOperationCompletedHandler<
                            abi_gatt::GattCharacteristicsResult*>>(
                        op, res.ReleaseAndGetAddressOf(), 5000)) &&
                    res) {
                    abi_gatt::GattCommunicationStatus st{};
                    if (SUCCEEDED(res->get_Status(&st)) &&
                        st == abi_gatt::GattCommunicationStatus_Success) {
                        res->get_Characteristics(&characteristics);
                        if (characteristics) {
                            break;
                        }
                    }
                }
            }
        }
        if (!characteristics) {
            abort_connect();
            return;
        }

        struct CharWithHandle {
            uint16_t handle{0};
            ComPtr<abi_gatt::IGattCharacteristic> ch;
        };
        std::vector<CharWithHandle> write_chars;
        std::vector<CharWithHandle> notify_chars;
        ComPtr<abi_gatt::IGattCharacteristic> vib_pro;
        ComPtr<abi_gatt::IGattCharacteristic> vib_l;
        ComPtr<abi_gatt::IGattCharacteristic> vib_r;
        ComPtr<abi_gatt::IGattCharacteristic> vib_gc;

        unsigned int ch_count = 0;
        characteristics->get_Size(&ch_count);
        for (unsigned int i = 0; i < ch_count; ++i) {
            ComPtr<abi_gatt::IGattCharacteristic> ch;
            if (FAILED(characteristics->GetAt(i, &ch)) || !ch) {
                continue;
            }
            GUID uuid{};
            abi_gatt::GattCharacteristicProperties props{};
            UINT16 attr_handle = 0;
            if (FAILED(ch->get_Uuid(&uuid))) {
                continue;
            }
            ch->get_CharacteristicProperties(&props);
            ch->get_AttributeHandle(&attr_handle);
            ch->put_ProtectionLevel(abi_gatt::GattProtectionLevel_Plain);

            if (GuidEquals(uuid, kInputReportUuid)) {
                session->input_char = ch;
            } else if (GuidEquals(uuid, kVibrationPro2Uuid)) {
                vib_pro = ch;
            } else if (GuidEquals(uuid, kVibrationJoyConLUuid)) {
                vib_l = ch;
            } else if (GuidEquals(uuid, kVibrationJoyConRUuid)) {
                vib_r = ch;
            } else if (GuidEquals(uuid, kVibrationGameCubeUuid)) {
                vib_gc = ch;
            } else if (GuidEquals(uuid, kCommandWriteUuid)) {
                session->cmd_write_char = ch;
            } else if (GuidEquals(uuid, kCommandResponseUuid)) {
                session->cmd_resp_char = ch;
            }

            const uint32_t p = static_cast<uint32_t>(props);
            const uint32_t kWriteMask =
                static_cast<uint32_t>(abi_gatt::GattCharacteristicProperties_WriteWithoutResponse) |
                static_cast<uint32_t>(abi_gatt::GattCharacteristicProperties_Write);
            if ((p & kWriteMask) != 0) {
                write_chars.push_back({attr_handle, ch});
            }
            if ((p & static_cast<uint32_t>(abi_gatt::GattCharacteristicProperties_Notify)) != 0) {
                notify_chars.push_back({attr_handle, ch});
            }
        }

        std::sort(write_chars.begin(), write_chars.end(),
                  [](const CharWithHandle& a, const CharWithHandle& b) {
                      return a.handle < b.handle;
                  });
        std::sort(notify_chars.begin(), notify_chars.end(),
                  [](const CharWithHandle& a, const CharWithHandle& b) {
                      return a.handle < b.handle;
                  });

        if (!session->cmd_write_char && !write_chars.empty()) {
            session->cmd_write_char =
                write_chars.size() >= 2 ? write_chars[1].ch : write_chars[0].ch;
        }
        if (!session->cmd_resp_char && !notify_chars.empty()) {
            session->cmd_resp_char =
                notify_chars.size() >= 3 ? notify_chars[2].ch : notify_chars.back().ch;
        }
        if (!session->input_char || !session->cmd_write_char || !session->cmd_resp_char) {
            abort_connect();
            return;
        }


        auto cmd_handler = Callback<
            abi_wf::ITypedEventHandler<abi_gatt::GattCharacteristic*,
                                       abi_gatt::GattValueChangedEventArgs*>>(
            [weak = std::weak_ptr<BleDeviceSession>(session)](
                abi_gatt::IGattCharacteristic*,
                abi_gatt::IGattValueChangedEventArgs* args) -> HRESULT {
                const auto s = weak.lock();
                if (!s || !s->active.load(std::memory_order_acquire) || !args) {
                    return S_OK;
                }
                ComPtr<abi_wss::IBuffer> buf;
                if (FAILED(args->get_CharacteristicValue(&buf)) || !buf) {
                    return S_OK;
                }
                auto data = ReadBuffer(buf.Get());
                if (data.empty()) {
                    return S_OK;
                }
                std::scoped_lock lk{s->cmd_mutex};
                if (data[0] == s->expected_cmd_id) {
                    s->cmd_response = std::move(data);
                    s->has_cmd_response = true;
                    s->cmd_cv.notify_all();
                }
                return S_OK;
            });

        if (FAILED(session->cmd_resp_char->add_ValueChanged(cmd_handler.Get(),
                                                            &session->cmd_resp_token)) ||
            !WriteCccdNotify(session->cmd_resp_char.Get())) {
            abort_connect();
            return;
        }

        const bool initial_gc = (target.advertised_pid == SW2_PID_NSO_GAMECUBE);
        const bool initial_jc2 = (target.advertised_pid == SW2_PID_JOYCON2_LEFT ||
                                  target.advertised_pid == SW2_PID_JOYCON2_RIGHT);
        const uint8_t init_feat =
            initial_gc ? kS2GameCubeFeatures : (initial_jc2 ? kS2JoyCon2Features : kS2Pro2Features);

        struct InitStep {
            uint8_t cmd;
            uint8_t sub;
            std::vector<uint8_t> data;
            bool required;
        };
        const std::vector<InitStep> init_steps = {
            {0x07, 0x01, {}, false},
            {0x16, 0x01, {}, false},
            {0x0C, 0x02, {init_feat, 0x00, 0x00, 0x00}, true},
            {0x11, 0x03, {}, false},
            {0x0A,
             0x08,
             {0x01, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x35,
              0x00, 0x46, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
             false},
            {0x0C, 0x04, {init_feat, 0x00, 0x00, 0x00}, true},
            {0x09, 0x07, {0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, false},
        };

        int req_fail = 0;
        for (const auto& step : init_steps) {
            if (!running.load(std::memory_order_acquire)) {
                abort_connect();
                return;
            }
            if (!session->WriteCommand(step.cmd, step.sub, step.data) && step.required) {
                if (++req_fail >= 2) {
                    abort_connect();
                    return;
                }
            }
        }



        uint16_t vid = target.advertised_vid;
        uint16_t pid = target.advertised_pid;
        std::vector<uint8_t> info_bytes;
        if (session->ReadMemory(0x40, kAddrControllerInfo, info_bytes) && info_bytes.size() >= 22) {
            vid = static_cast<uint16_t>(info_bytes[18]) |
                  (static_cast<uint16_t>(info_bytes[19]) << 8);
            pid = static_cast<uint16_t>(info_bytes[20]) |
                  (static_cast<uint16_t>(info_bytes[21]) << 8);
            for (size_t i = 2; i < 16 && i < info_bytes.size(); ++i) {
                const char ch = static_cast<char>(info_bytes[i]);
                if (ch == '\0') {
                    break;
                }
                session->serial.push_back(ch);
            }
        }

        session->vendor_id = vid;
        session->product_id = pid;
        session->kind = KindFromVidPid(vid, pid);




        if (vib_l && !vib_r && !vib_pro) {
            session->kind = SW2_KIND_JOYCON2_LEFT;
            if (session->product_id == 0) {
                session->product_id = SW2_PID_JOYCON2_LEFT;
            }
        } else if (vib_r && !vib_l && !vib_pro) {
            session->kind = SW2_KIND_JOYCON2_RIGHT;
            if (session->product_id == 0) {
                session->product_id = SW2_PID_JOYCON2_RIGHT;
            }
        } else if (vib_pro && !vib_l && !vib_r && session->kind == SW2_KIND_THIRD_PARTY_SW2) {
            session->kind = SW2_KIND_PRO_CONTROLLER2;
            if (session->product_id == 0) {
                session->product_id = SW2_PID_PRO_CONTROLLER2;
            }
        } else if (vib_gc && !vib_l && !vib_r && !vib_pro) {
            session->kind = SW2_KIND_NSO_GAMECUBE;
            if (session->product_id == 0) {
                session->product_id = SW2_PID_NSO_GAMECUBE;
            }
        }



        ComPtr<abi_bt::IBluetoothLEDevice2> dev2;
        if (SUCCEEDED(dev.As(&dev2)) && dev2) {
            ComPtr<abi_wde::IDeviceInformation> dev_info;
            if (SUCCEEDED(dev2->get_DeviceInformation(&dev_info)) && dev_info) {
                ComPtr<abi_wde::IDeviceInformation2> dev_info2;
                if (SUCCEEDED(dev_info.As(&dev_info2)) && dev_info2) {
                    ComPtr<abi_wde::IDeviceInformationPairing> pairing;
                    boolean is_os_paired = FALSE;
                    if (SUCCEEDED(dev_info2->get_Pairing(&pairing)) && pairing &&
                        SUCCEEDED(pairing->get_IsPaired(&is_os_paired)) && is_os_paired) {
                        stale_os_pairing_detected.store(true, std::memory_order_release);
                        sw2_bridge_log(SW2_LOG_LEVEL_WARNING,
                                     "[Switch2Native] WARNING: '%s' is paired in Windows Bluetooth "
                                     "Settings; remove it there if BLE reconnects fight.",
                                     NameForKind(session->kind));
                    } else {
                        stale_os_pairing_detected.store(false, std::memory_order_release);
                    }
                }
            }
        }



        if (session->kind == SW2_KIND_JOYCON2_LEFT || session->kind == SW2_KIND_JOYCON2_RIGHT) {
            if (!initial_jc2) {
                const std::vector<uint8_t> feat_payload = {kS2JoyCon2Features, 0x00, 0x00, 0x00};
                session->WriteCommand(0x0C, 0x02, feat_payload);
                session->WriteCommand(0x0C, 0x04, feat_payload);
            }
            const std::vector<uint8_t> grip_enable = {0x01u, 0x00u, 0x00u, 0x00u};
            session->WriteCommand(0x08u, 0x02u, grip_enable, nullptr, 600);
        } else if (session->kind == SW2_KIND_NSO_GAMECUBE) {
            if (!initial_gc) {
                const std::vector<uint8_t> feat_payload = {kS2GameCubeFeatures, 0x00, 0x00, 0x00};
                session->WriteCommand(0x0C, 0x02, feat_payload);
                session->WriteCommand(0x0C, 0x04, feat_payload);
            }
        }


        if (target.is_pairing && local_bt_mac != 0) {
            std::vector<uint8_t> mac_payload(14, 0);
            mac_payload[0] = 0x00;
            mac_payload[1] = 0x02;
            for (int b = 0; b < 6; ++b) {
                const uint8_t byte_val = static_cast<uint8_t>((local_bt_mac >> (8 * b)) & 0xFFu);
                mac_payload[2 + static_cast<size_t>(b)] = byte_val;
                mac_payload[8 + static_cast<size_t>(b)] = byte_val;
            }
            const std::vector<uint8_t> ltk1 = {
                0x00, 0xEA, 0xBD, 0x47, 0x13, 0x89, 0x35, 0x42, 0xC6,
                0x79, 0xEE, 0x07, 0xF2, 0x53, 0x2C, 0x6C, 0x31};
            const std::vector<uint8_t> ltk2 = {
                0x00, 0x40, 0xB0, 0x8A, 0x5F, 0xCD, 0x1F, 0x9B, 0x41,
                0x12, 0x5C, 0xAC, 0xC6, 0x3F, 0x38, 0xA0, 0x73};
            session->WriteCommand(0x15, 0x01, mac_payload);
            session->WriteCommand(0x15, 0x04, ltk1);
            session->WriteCommand(0x15, 0x02, ltk2);
            session->WriteCommand(0x15, 0x03, {0x00});
        }


        if (pid == SW2_PID_PRO_CONTROLLER2) {
            session->rumble_char = vib_pro;
        } else if (pid == SW2_PID_JOYCON2_LEFT) {
            session->rumble_char = vib_l;
        } else if (pid == SW2_PID_JOYCON2_RIGHT) {
            session->rumble_char = vib_r;
        } else if (pid == SW2_PID_NSO_GAMECUBE) {
            session->rumble_char = vib_gc;
        }
        if (!session->rumble_char && !write_chars.empty()) {
            session->rumble_char = write_chars[0].ch;
        }



        Sw2StickCal cal1{};
        Sw2StickCal cal2{};
        if (session->kind != SW2_KIND_NSO_GAMECUBE) {
            std::vector<uint8_t> raw_cal;
            if (!((session->ReadMemory(0x0B, kAddrUserCal1, raw_cal) &&
                   DecodeCalBytes(raw_cal, cal1)) ||
                  (session->ReadMemory(0x0B, kAddrFactoryCal1, raw_cal) &&
                   DecodeCalBytes(raw_cal, cal1)))) {
                cal1 = {};
            }
            if (session->kind == SW2_KIND_PRO_CONTROLLER2 ||
                session->kind == SW2_KIND_THIRD_PARTY_SW2) {
                raw_cal.clear();
                if (!((session->ReadMemory(0x0B, kAddrUserCal2, raw_cal) &&
                       DecodeCalBytes(raw_cal, cal2)) ||
                      (session->ReadMemory(0x0B, kAddrFactoryCal2, raw_cal) &&
                       DecodeCalBytes(raw_cal, cal2)))) {
                    cal2 = {};
                }
            }
        }




        class CustomBleConnectionParameters final
            : public Microsoft::WRL::RuntimeClass<
                  Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::WinRt>,
                  abi_bt::IBluetoothLEPreferredConnectionParameters> {
        public:
            explicit CustomBleConnectionParameters(UINT16 interval) noexcept
                : interval_(interval) {}
            HRESULT STDMETHODCALLTYPE get_LinkTimeout(UINT16* value) override {
                if (!value) {
                    return E_POINTER;
                }
                *value = 200u;
                return S_OK;
            }
            HRESULT STDMETHODCALLTYPE get_ConnectionLatency(UINT16* value) override {
                if (!value) {
                    return E_POINTER;
                }
                *value = 0u;
                return S_OK;
            }
            HRESULT STDMETHODCALLTYPE get_MinConnectionInterval(UINT16* value) override {
                if (!value) {
                    return E_POINTER;
                }
                *value = interval_;
                return S_OK;
            }
            HRESULT STDMETHODCALLTYPE get_MaxConnectionInterval(UINT16* value) override {
                if (!value) {
                    return E_POINTER;
                }
                *value = interval_;
                return S_OK;
            }

        private:
            UINT16 interval_;
        };

        auto request_throughput_optimized =
            [](abi_bt::IBluetoothLEDevice6* d6,
               ComPtr<abi_bt::IBluetoothLEPreferredConnectionParametersRequest>& slot_req) {
                if (!d6) {
                    return;
                }


                CloseWinRtObject(slot_req);


                auto custom6 = Microsoft::WRL::Make<CustomBleConnectionParameters>(6u);
                if (custom6) {
                    ComPtr<abi_bt::IBluetoothLEPreferredConnectionParametersRequest> nr6;
                    if (SUCCEEDED(d6->RequestPreferredConnectionParameters(custom6.Get(), &nr6)) &&
                        nr6) {
                        abi_bt::BluetoothLEPreferredConnectionParametersRequestStatus req_st =
                            abi_bt::BluetoothLEPreferredConnectionParametersRequestStatus_Unspecified;
                        nr6->get_Status(&req_st);
                        if (req_st ==
                            abi_bt::BluetoothLEPreferredConnectionParametersRequestStatus_Success) {
                            slot_req = std::move(nr6);
                            return;
                        }
                        CloseWinRtObject(nr6);
                    }
                }


                ComPtr<abi_bt::IBluetoothLEPreferredConnectionParametersStatics> ps;
                ComPtr<abi_bt::IBluetoothLEPreferredConnectionParameters> pref;
                if (FAILED(GetWinRtActivationFactory(
                        RuntimeClass_Windows_Devices_Bluetooth_BluetoothLEPreferredConnectionParameters,
                        ps.ReleaseAndGetAddressOf())) ||
                    !ps || FAILED(ps->get_ThroughputOptimized(&pref)) || !pref) {
                    return;
                }
                ComPtr<abi_bt::IBluetoothLEPreferredConnectionParametersRequest> nr;
                if (SUCCEEDED(d6->RequestPreferredConnectionParameters(pref.Get(), &nr)) && nr) {
                    abi_bt::BluetoothLEPreferredConnectionParametersRequestStatus req_st =
                        abi_bt::BluetoothLEPreferredConnectionParametersRequestStatus_Unspecified;
                    nr->get_Status(&req_st);
                    if (req_st ==
                        abi_bt::BluetoothLEPreferredConnectionParametersRequestStatus_Success) {
                        slot_req = std::move(nr);
                    } else {
                        CloseWinRtObject(nr);
                    }
                }
            };

        auto read_conn_params = [](abi_bt::IBluetoothLEDevice6* d6, float& out_ci_ms,
                                   uint16_t& out_lat) {
            ComPtr<abi_bt::IBluetoothLEConnectionParameters> cp;
            UINT16 raw_ci = 0;
            UINT16 raw_lat = 0;
            if (d6 && SUCCEEDED(d6->GetConnectionParameters(&cp)) && cp) {
                if (SUCCEEDED(cp->get_ConnectionInterval(&raw_ci)) && raw_ci > 0) {
                    out_ci_ms = static_cast<float>(raw_ci) * 1.25f;
                }
                if (SUCCEEDED(cp->get_ConnectionLatency(&raw_lat))) {
                    out_lat = raw_lat;
                }
            }
        };

        float ci_ms = 15.0f;
        uint16_t conn_lat = 0;
        ComPtr<abi_bt::IBluetoothLEDevice6> dev6;
        if (SUCCEEDED(dev.As(&dev6)) && dev6) {
            request_throughput_optimized(dev6.Get(), session->conn_param_req);
            std::this_thread::sleep_for(std::chrono::milliseconds(60));
            read_conn_params(dev6.Get(), ci_ms, conn_lat);
        }


        Sw2ControllerRegistration reg{};
        reg.device_key = addr;
        reg.vendor_id = vid;
        reg.product_id = pid;
        reg.kind = session->kind;
        reg.transport = SW2_TRANSPORT_BLE;
        reg.ci_ms = ci_ms;
        reg.conn_latency = conn_lat;
        reg.has_rumble_handle = session->rumble_char ? 1u : 0u;
        reg.primary_cal = cal1;
        reg.secondary_cal = cal2;
        std::snprintf(reg.serial, sizeof(reg.serial), "%s", session->serial.c_str());
        std::snprintf(reg.name, sizeof(reg.name), "%s", NameForKind(session->kind));

        session->slot_index = sw2_bridge_register_device(&reg);
        if (session->slot_index < 0) {
            abort_connect();
            return;
        }

        if (dev6) {


            auto params_handler = Callback<
                abi_wf::ITypedEventHandler<abi_bt::BluetoothLEDevice*, IInspectable*>>(
                [weak = std::weak_ptr<BleDeviceSession>(session)](
                    abi_bt::IBluetoothLEDevice* sender, IInspectable*) -> HRESULT {
                    const auto s = weak.lock();
                    if (!s || !s->active.load(std::memory_order_acquire) || !sender) {
                        return S_OK;
                    }
                    ComPtr<abi_bt::IBluetoothLEDevice6> d6;
                    if (FAILED(sender->QueryInterface(IID_PPV_ARGS(&d6))) || !d6) {
                        return S_OK;
                    }
                    ComPtr<abi_bt::IBluetoothLEConnectionParameters> cur;
                    UINT16 ci = 0;
                    UINT16 lat = 0;
                    if (SUCCEEDED(d6->GetConnectionParameters(&cur)) && cur) {
                        cur->get_ConnectionInterval(&ci);
                        cur->get_ConnectionLatency(&lat);
                    }
                    if (s->slot_index >= 0 && ci > 0) {
                        sw2_bridge_update_connection_params(
                            static_cast<uint32_t>(s->slot_index), static_cast<float>(ci) * 1.25f,
                            lat, s->rumble_char ? 1u : 0u);
                    }
                    return S_OK;
                });
            dev6->add_ConnectionParametersChanged(params_handler.Get(),
                                                  &session->conn_params_token);
            float re_ci = ci_ms;
            uint16_t re_lat = conn_lat;
            read_conn_params(dev6.Get(), re_ci, re_lat);
            sw2_bridge_update_connection_params(static_cast<uint32_t>(session->slot_index), re_ci,
                                                re_lat, session->rumble_char ? 1u : 0u);
        }

        const uint8_t ble_report_id =
            (session->kind == SW2_KIND_NSO_GAMECUBE) ? 0x0Au : 0x05u;


        auto input_handler = Callback<
            abi_wf::ITypedEventHandler<abi_gatt::GattCharacteristic*,
                                       abi_gatt::GattValueChangedEventArgs*>>(
            [weak = std::weak_ptr<BleDeviceSession>(session), ble_report_id](
                abi_gatt::IGattCharacteristic*,
                abi_gatt::IGattValueChangedEventArgs* args) -> HRESULT {
                const auto s = weak.lock();
                if (!s || !s->active.load(std::memory_order_acquire) || s->slot_index < 0 || !args) {
                    return S_OK;
                }
                ComPtr<abi_wss::IBuffer> buf;
                if (FAILED(args->get_CharacteristicValue(&buf)) || !buf) {
                    return S_OK;
                }
                const auto data = ReadBuffer(buf.Get());
                if (!data.empty()) {
                    sw2_bridge_ingest_report(static_cast<uint32_t>(s->slot_index), ble_report_id,
                                             data.data(), data.size(), SteadyNowUs());
                }
                return S_OK;
            });



        WriteRateDescriptor(session->input_char.Get());

        if (FAILED(session->input_char->add_ValueChanged(input_handler.Get(),
                                                         &session->input_token)) ||
            !WriteCccdNotify(session->input_char.Get())) {
            abort_connect();
            return;
        }

        auto status_handler =
            Callback<abi_wf::ITypedEventHandler<abi_bt::BluetoothLEDevice*, IInspectable*>>(
                [this, weak = std::weak_ptr<BleDeviceSession>(session), addr](
                    abi_bt::IBluetoothLEDevice* sender, IInspectable*) -> HRESULT {
                    const auto s = weak.lock();
                    if (!s || !sender) {
                        return S_OK;
                    }
                    abi_bt::BluetoothConnectionStatus st{};
                    if (SUCCEEDED(sender->get_ConnectionStatus(&st)) &&
                        st == abi_bt::BluetoothConnectionStatus_Disconnected) {
                        std::shared_ptr<BleDeviceSession> removed;
                        {
                            std::scoped_lock lk{sessions_mutex};
                            auto it = sessions.find(addr);
                            if (it != sessions.end() && it->second == s) {
                                removed = std::move(it->second);
                                sessions.erase(it);
                            }
                        }
                        if (removed) {
                            removed->Cleanup();
                            queue_cv.notify_all();
                        }
                    }
                    return S_OK;
                });
        dev->add_ConnectionStatusChanged(status_handler.Get(), &session->conn_status_token);

        session->RegisterRumbleTelemetry();


        {
            std::scoped_lock lk{sessions_mutex};
            connecting_addrs.erase(addr);
            sessions.insert_or_assign(addr, std::move(session));
        }
        queue_cv.notify_all();

        finish_ro();
    }

    static const char* ScanReasonText(uint32_t reason) noexcept {
        switch (reason) {
        case SW2_SCAN_REASON_MANUAL:
            return "manual";
        case SW2_SCAN_REASON_RECOVERY:
            return "peer dropped";
        case SW2_SCAN_REASON_ALWAYS:
            return "always-scan";
        case SW2_SCAN_REASON_STARTUP:
            return "startup";
        default:
            return "idle";
        }
    }

    void WorkerLoop(std::stop_token st) {
        const HRESULT ro_hr = RoInitialize(RO_INIT_MULTITHREADED);

        DetectLocalAdapter();
        sw2_bridge_notify_scan_startup(SteadyNowUs());
        bool watcher_active = false;

        auto sync_scanner = [&](bool force_rescan_paired) {
            const bool want_scan = sw2_bridge_poll_scan_wanted(SteadyNowUs());
            if (want_scan && !watcher_active) {
                StartWatcher();
                watcher_active = (adv_watcher != nullptr);
                {
                    std::scoped_lock lk{queue_mutex};
                    attempted_addrs.clear();
                    attempted_ids.clear();
                }
                const uint32_t reason = sw2_get_scan_reason();
                if (reason == SW2_SCAN_REASON_RECOVERY) {
                    sw2_bridge_log(SW2_LOG_LEVEL_INFO, "[SW2 BLE] Scanner reopened (peer dropped)");
                } else {
                    sw2_bridge_log(SW2_LOG_LEVEL_INFO, "[SW2 BLE] Scanner started (%s)",
                                 ScanReasonText(reason));
                }
                ScanPairedOrConnected();
            } else if (!want_scan && watcher_active) {
                StopWatcher();
                watcher_active = false;
                size_t active_count = 0;
                {
                    std::scoped_lock slk{sessions_mutex};
                    active_count = sessions.size();
                }
                if (active_count > 0) {
                    sw2_bridge_log(
                        SW2_LOG_LEVEL_INFO,
                        "[SW2 BLE] Scanner stopped (connected pads active — radio free)");
                } else {
                    sw2_bridge_log(SW2_LOG_LEVEL_INFO, "[SW2 BLE] Scanner stopped (timeout — radio free)");
                }
            } else if (want_scan && force_rescan_paired) {
                {
                    std::scoped_lock lk{queue_mutex};
                    attempted_addrs.clear();
                    attempted_ids.clear();
                }
                ScanPairedOrConnected();
            }
        };

        sync_scanner(true);

        auto last_scan = std::chrono::steady_clock::now();
        auto last_retry_clear = last_scan;

        while (!st.stop_requested() && running.load(std::memory_order_acquire)) {
            std::vector<CandidateTarget> batch;
            {
                std::unique_lock lk{queue_mutex};
                queue_cv.wait_for(lk, std::chrono::milliseconds(250), [&] {
                    return !pending.empty() || force_scan_now.load(std::memory_order_acquire) ||
                           restart_watcher_now.load(std::memory_order_acquire) ||
                           st.stop_requested() || !running.load(std::memory_order_acquire);
                });
                while (!pending.empty()) {
                    batch.push_back(std::move(pending.front()));
                    pending.pop_front();
                }
            }
            if (st.stop_requested() || !running.load(std::memory_order_acquire)) {
                break;
            }


            for (auto& candidate : batch) {
                std::scoped_lock tlk{connect_threads_mutex};
                if (connect_threads.size() > 16) {
                    connect_threads.erase(
                        std::remove_if(connect_threads.begin(), connect_threads.end(),
                                       [](const std::jthread& t) { return !t.joinable(); }),
                        connect_threads.end());
                }
                connect_threads.emplace_back(
                    [this, c = std::move(candidate)](std::stop_token) mutable {
                        ConnectCandidateWorker(std::move(c));
                    });
            }

            const auto now = std::chrono::steady_clock::now();
            if (restart_watcher_now.exchange(false, std::memory_order_acq_rel)) {
                StopWatcher();
                watcher_active = false;
                DetectLocalAdapter();
                sw2_bridge_notify_scan_startup(SteadyNowUs());
            }
            const bool forced = force_scan_now.exchange(false, std::memory_order_acq_rel);
            sync_scanner(forced);
            if (forced) {
                last_scan = now;
                last_retry_clear = now;
            } else if (watcher_active) {
                if (now - last_retry_clear >= std::chrono::seconds(2)) {
                    std::scoped_lock lk{queue_mutex};
                    attempted_addrs.clear();
                    attempted_ids.clear();
                    last_retry_clear = now;
                }
                if (now - last_scan >= std::chrono::seconds(8)) {
                    ScanPairedOrConnected();
                    last_scan = now;
                }
            }
        }

        StopWatcher();
        sw2_stop_scan();

        {
            std::scoped_lock tlk{connect_threads_mutex};
            connect_threads.clear();
        }

        std::vector<std::shared_ptr<BleDeviceSession>> to_close;
        {
            std::scoped_lock lk{sessions_mutex};
            for (auto& [addr, s] : sessions) {
                to_close.push_back(std::move(s));
            }
            sessions.clear();
            connecting_addrs.clear();
        }
        for (auto& s : to_close) {
            s->Cleanup();
        }

        if (SUCCEEDED(ro_hr)) {
            RoUninitialize();
        }
    }
    void SleepSession(const std::shared_ptr<BleDeviceSession>& s) {
        if (!s || !s->active.exchange(false, std::memory_order_acq_rel)) {
            return;
        }
        if (s->slot_index >= 0) {
            sw2_bridge_mark_intentional_sleep(static_cast<uint32_t>(s->slot_index));
        }
        if (s->cmd_write_char) {
            std::array<uint8_t, 16> sleep_cmd{};
            const size_t slen = sw2_bridge_build_sleep_command(sleep_cmd.data(), sleep_cmd.size());
            ComPtr<abi_wss::IBufferFactory> factory;
            if (SUCCEEDED(GetWinRtActivationFactory(RuntimeClass_Windows_Storage_Streams_Buffer,
                                                    factory.ReleaseAndGetAddressOf())) &&
                factory) {
                if (slen > 0) {
                    WriteFireAndForget(s->cmd_write_char.Get(), factory.Get(), sleep_cmd.data(),
                                       slen);
                }
                std::array<uint8_t, 20> pwr_off{};
                pwr_off[0] = 0x06u;
                pwr_off[1] = 0x91u;
                pwr_off[2] = 0x01u;
                pwr_off[3] = 0x02u;
                pwr_off[5] = 12u;
                WriteFireAndForget(s->cmd_write_char.Get(), factory.Get(), pwr_off.data(),
                                   pwr_off.size());
            }
        }
        s->Cleanup();
    }
};

WinBleTransport::WinBleTransport() : impl_(std::make_unique<Impl>()) {}
WinBleTransport::~WinBleTransport() {
    Stop();
}

void WinBleTransport::Start() {
    if (impl_->running.exchange(true)) {
        return;
    }
    impl_->coordinator_wake_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    g_ble_coordinator_wake_event.store(impl_->coordinator_wake_event, std::memory_order_release);
    impl_->rumble_coordinator_thread =
        std::jthread([this](std::stop_token st) { impl_->RumbleCoordinatorLoop(st); });
    impl_->worker_thread = std::jthread([this](std::stop_token st) { impl_->WorkerLoop(st); });
}

void WinBleTransport::Stop() {
    if (!impl_->running.exchange(false)) {
        return;
    }
    impl_->queue_cv.notify_all();
    if (impl_->coordinator_wake_event) {
        SetEvent(impl_->coordinator_wake_event);
    }
    if (impl_->rumble_coordinator_thread.joinable()) {
        impl_->rumble_coordinator_thread.request_stop();
        impl_->rumble_coordinator_thread.join();
    }
    if (impl_->worker_thread.joinable()) {
        impl_->worker_thread.request_stop();
        impl_->worker_thread.join();
    }
    g_ble_coordinator_wake_event.store(nullptr, std::memory_order_release);
    if (impl_->coordinator_wake_event) {
        CloseHandle(impl_->coordinator_wake_event);
        impl_->coordinator_wake_event = nullptr;
    }
}

void WinBleTransport::TriggerActiveScan(uint32_t duration_ms) {
    sw2_start_scan(duration_ms > 0 ? duration_ms : 30000u, SteadyNowUs());
    if (!impl_->running.load(std::memory_order_acquire)) {
        return;
    }
    impl_->force_scan_now.store(true, std::memory_order_release);
    impl_->queue_cv.notify_all();
}

void WinBleTransport::StopScan() {
    sw2_stop_scan();
    if (!impl_->running.load(std::memory_order_acquire)) {
        return;
    }
    impl_->queue_cv.notify_all();
}

void WinBleTransport::SetScanMode(uint32_t mode) {
    sw2_set_scan_mode(mode);
    if (!impl_->running.load(std::memory_order_acquire)) {
        return;
    }
    impl_->queue_cv.notify_all();
}

void WinBleTransport::WakeRumbleSlot(uint32_t ) {
    HANDLE ev = g_ble_coordinator_wake_event.load(std::memory_order_acquire);
    if (ev) {
        SetEvent(ev);
    }
}

void WinBleTransport::WakeAllRumble() {
    HANDLE ev = g_ble_coordinator_wake_event.load(std::memory_order_acquire);
    if (ev) {
        SetEvent(ev);
    }
}

void WinBleTransport::SleepAllControllers() {
    sw2_bridge_stop_all_vibration(SteadyNowUs());
    WakeAllRumble();
    std::this_thread::sleep_for(std::chrono::milliseconds(30));

    std::vector<std::shared_ptr<BleDeviceSession>> to_sleep;
    {
        std::scoped_lock lk{impl_->sessions_mutex};
        for (auto& [addr, s] : impl_->sessions) {
            to_sleep.push_back(std::move(s));
        }
        impl_->sessions.clear();
        impl_->connecting_addrs.clear();
    }
    for (auto& s : to_sleep) {
        impl_->SleepSession(s);
    }
    {
        std::scoped_lock qlk{impl_->queue_mutex};
        impl_->attempted_addrs.clear();
        impl_->attempted_ids.clear();
    }
}

void WinBleTransport::SleepSlot(uint32_t slot_index) {
    std::shared_ptr<BleDeviceSession> target;
    {
        std::scoped_lock lk{impl_->sessions_mutex};
        for (auto it = impl_->sessions.begin(); it != impl_->sessions.end(); ++it) {
            if (it->second && it->second->slot_index == static_cast<int32_t>(slot_index)) {
                target = std::move(it->second);
                impl_->sessions.erase(it);
                break;
            }
        }
    }
    if (target) {
        const uint64_t addr = target->address;
        impl_->SleepSession(target);
        std::scoped_lock qlk{impl_->queue_mutex};
        impl_->attempted_addrs.erase(addr);
    }
}

void WinBleTransport::HandleSystemResume() {
    if (!impl_->running.load(std::memory_order_acquire)) {
        return;
    }
    {
        std::scoped_lock qlk{impl_->queue_mutex};
        impl_->attempted_addrs.clear();
        impl_->attempted_ids.clear();
    }
    impl_->restart_watcher_now.store(true, std::memory_order_release);
    impl_->force_scan_now.store(true, std::memory_order_release);
    impl_->queue_cv.notify_all();
}

std::string WinBleTransport::GetDiagnosticsText() const {
    if (!impl_->running.load(std::memory_order_acquire)) {
        return "Standard WinRT BLE idle (enable Auto-Connect or click Scan & Pair).";
    }
    if (!impl_->adapter_available.load(std::memory_order_acquire)) {
        return "Bluetooth adapter unavailable or turned off — enable Windows Bluetooth or plug in a USB Bluetooth adapter.";
    }
    size_t count = 0;
    {
        std::scoped_lock lk{impl_->sessions_mutex};
        count = impl_->sessions.size();
    }
    if (count == 0) {
        return "Standard WinRT BLE ready (0 connected). If a controller refuses to connect, remove any stale entry in Windows Bluetooth Settings and wait ~10 s for pairing cooldown.";
    }
    return "Standard WinRT BLE healthy (" + std::to_string(count) + " BLE controller(s) active).";
}

bool WinBleTransport::IsAdapterAvailable() const {
    if (!impl_->running.load(std::memory_order_acquire) ||
        !impl_->adapter_checked.load(std::memory_order_acquire)) {
        return true;
    }
    return impl_->adapter_available.load(std::memory_order_acquire);
}

bool WinBleTransport::HasStaleOsPairing() const {
    return impl_->stale_os_pairing_detected.load(std::memory_order_acquire);
}

}

#endif
