// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif






#define SW2_BRIDGE_ABI_VERSION 2u
#define SW2_LOG_LEVEL_INFO 0
#define SW2_LOG_LEVEL_WARNING 1
#define SW2_LOG_LEVEL_ERROR 2

typedef void (*Sw2BridgeLogCallback)(int level, const char* message);
void sw2_bridge_set_log_callback(Sw2BridgeLogCallback callback);
void sw2_bridge_log(int level, const char* format, ...);
#define SW2_MAX_SLOTS 16u
#define SW2_MAX_SERIAL_LEN 32u
#define SW2_MAX_NAME_LEN 64u
#define SW2_USB_PRO2_RUMBLE_SIZE 43u
#define SW2_BLE_PRO2_RUMBLE_SIZE 42u
#define SW2_BLE_JC2_RUMBLE_SIZE 42u
#define SW2_DIAG_RAW_PKT_COUNT 3u
#define SW2_DIAG_UUID_LEN 48u





#define SW2_NINTENDO_VID 0x057Eu
#define SW2_NINTENDO_BLE_COMPANY_ID 0x0553u
#define SW2_PID_JOYCON2_RIGHT 0x2066u
#define SW2_PID_JOYCON2_LEFT 0x2067u
#define SW2_PID_PRO_CONTROLLER2 0x2069u
#define SW2_PID_NSO_GAMECUBE 0x2073u


#define SW2_KIND_UNKNOWN 0u
#define SW2_KIND_JOYCON2_LEFT 1u
#define SW2_KIND_JOYCON2_RIGHT 2u
#define SW2_KIND_PRO_CONTROLLER2 3u
#define SW2_KIND_NSO_GAMECUBE 4u
#define SW2_KIND_THIRD_PARTY_SW2 5u


#define SW2_TRANSPORT_NONE 0u
#define SW2_TRANSPORT_BLE 1u
#define SW2_TRANSPORT_USB 2u
#define SW2_TRANSPORT_BLE_WINUSB_HCI 3u




#define SW2_BTN_Y          0x00000001u
#define SW2_BTN_X          0x00000002u
#define SW2_BTN_B          0x00000004u
#define SW2_BTN_A          0x00000008u
#define SW2_BTN_SR_R       0x00000010u
#define SW2_BTN_SL_R       0x00000020u
#define SW2_BTN_R          0x00000040u
#define SW2_BTN_ZR         0x00000080u
#define SW2_BTN_MINUS      0x00000100u
#define SW2_BTN_PLUS       0x00000200u
#define SW2_BTN_R_STICK    0x00000400u
#define SW2_BTN_L_STICK    0x00000800u
#define SW2_BTN_HOME       0x00001000u
#define SW2_BTN_CAPTURE    0x00002000u
#define SW2_BTN_C          0x00004000u
#define SW2_BTN_DOWN       0x00010000u
#define SW2_BTN_UP         0x00020000u
#define SW2_BTN_RIGHT      0x00040000u
#define SW2_BTN_LEFT       0x00080000u
#define SW2_BTN_SR_L       0x00100000u
#define SW2_BTN_SL_L       0x00200000u
#define SW2_BTN_L          0x00400000u
#define SW2_BTN_ZL         0x00800000u
#define SW2_BTN_GR         0x01000000u
#define SW2_BTN_GL         0x02000000u
#define SW2_BTN_GC_L_CLICK 0x40000000u
#define SW2_BTN_GC_R_CLICK 0x80000000u


#define SW2_RUMBLE_SIDE_BOTH 0u
#define SW2_RUMBLE_SIDE_LEFT 1u
#define SW2_RUMBLE_SIDE_RIGHT 2u


#define SW2_BLE_HEALTH_NORMAL 0u
#define SW2_BLE_HEALTH_GUARDED 1u
#define SW2_BLE_HEALTH_STARVED 2u

#define SW2_SCAN_MODE_AUTO_STOP 0u
#define SW2_SCAN_MODE_ALWAYS_SCAN 1u
#define SW2_SCAN_MODE_MANUAL 2u

#define SW2_SCAN_REASON_IDLE 0u
#define SW2_SCAN_REASON_STARTUP 1u
#define SW2_SCAN_REASON_MANUAL 2u
#define SW2_SCAN_REASON_RECOVERY 3u
#define SW2_SCAN_REASON_ALWAYS 4u

typedef struct Sw2RumbleDiagnostics {
    uint64_t packets_sent;
    uint64_t packets_dropped;
    uint64_t packets_dedup_skipped;
    uint64_t packets_rx_paused;
    uint64_t write_errors;
    uint64_t avg_write_us;
    uint64_t max_write_us;
    uint64_t neutral_interleaved;
    uint64_t last_input_gap_us;
    uint64_t max_input_gap_us;
    uint64_t burst_count;
    float ci_ms;
    float effective_hz;
    float polling_hz;
    uint32_t pace_us;
    uint16_t conn_latency;
    uint8_t last_packet_id;
    uint8_t health_state;
    uint8_t first_raw_count;
    uint8_t first_raw_len;
    uint8_t _pad[2];
    uint8_t first_raw_pkts[SW2_DIAG_RAW_PKT_COUNT][SW2_USB_PRO2_RUMBLE_SIZE];
    char rumble_uuid[SW2_DIAG_UUID_LEN];
} Sw2RumbleDiagnostics;

typedef struct Sw2StickCal {
    uint16_t center_x;
    uint16_t center_y;
    uint16_t min_x;
    uint16_t max_x;
    uint16_t min_y;
    uint16_t max_y;
    uint8_t valid;
    uint8_t _pad[3];
} Sw2StickCal;

typedef struct Sw2ControllerRegistration {
    uint64_t device_key;
    uint16_t vendor_id;
    uint16_t product_id;
    uint32_t kind;
    uint32_t transport;
    float ci_ms;
    uint16_t conn_latency;
    uint8_t has_rumble_handle;
    uint8_t _pad;
    Sw2StickCal primary_cal;
    Sw2StickCal secondary_cal;
    char serial[SW2_MAX_SERIAL_LEN];
    char name[SW2_MAX_NAME_LEN];
} Sw2ControllerRegistration;

typedef struct Sw2ControllerSnapshot {
    uint64_t seq;
    uint64_t timestamp_us;
    uint64_t device_key;
    uint32_t slot_index;
    uint32_t kind;
    uint32_t transport;
    uint32_t buttons;
    uint16_t vendor_id;
    uint16_t product_id;
    uint8_t connected;
    uint8_t battery_percent;
    uint8_t charging;
    uint8_t has_rumble_handle;
    uint16_t battery_mv;
    uint8_t player_hint;
    uint8_t stick_junk_guarded;


    float left_stick_x;
    float left_stick_y;
    float right_stick_x;
    float right_stick_y;
    uint16_t raw_left_x;
    uint16_t raw_left_y;
    uint16_t raw_right_x;
    uint16_t raw_right_y;


    float left_trigger;
    float right_trigger;


    float accel_x;
    float accel_y;
    float accel_z;
    float gyro_x;
    float gyro_y;
    float gyro_z;
    uint64_t imu_delta_us;


    int16_t mag_raw_x;
    int16_t mag_raw_y;
    int16_t mag_raw_z;
    uint8_t mag_valid;
    uint8_t _mag_pad;


    int16_t mouse_x;
    int16_t mouse_y;
    int16_t mouse_dx;
    int16_t mouse_dy;
    uint16_t mouse_quality;
    uint16_t mouse_surface;
    uint8_t mouse_on_surface;
    uint8_t mouse_present;
    uint8_t _mouse_pad[2];


    float ci_ms;
    float polling_hz;
    uint16_t conn_latency;
    uint16_t _link_pad;
    uint64_t last_input_gap_us;

    char serial[SW2_MAX_SERIAL_LEN];
    char name[SW2_MAX_NAME_LEN];
} Sw2ControllerSnapshot;


uint32_t sw2_bridge_abi_version(void);
void sw2_bridge_set_storage_dir(const char* utf8_dir);

int32_t sw2_bridge_register_device(const Sw2ControllerRegistration* reg);
void sw2_bridge_unregister_device(uint32_t slot_index);
void sw2_bridge_update_connection_params(uint32_t slot_index, float ci_ms, uint16_t conn_latency,
                                         uint8_t has_rumble_handle);



bool sw2_bridge_ingest_report(uint32_t slot_index, uint8_t report_id, const uint8_t* data,
                              size_t len, uint64_t now_us);


uint32_t sw2_bridge_pro2_report09_buttons(uint8_t b0, uint8_t b1, uint8_t b2);


void sw2_bridge_set_deadzone(uint32_t slot_index, float deadzone_percent);
void sw2_bridge_recenter_slot(uint32_t slot_index);


bool sw2_bridge_read_snapshot(uint32_t slot_index, Sw2ControllerSnapshot* out_snapshot);
uint32_t sw2_bridge_active_slot_count(void);


uint8_t sw2_bridge_get_player_hint(uint64_t device_key);
void sw2_bridge_set_player_hint(uint64_t device_key, uint8_t player_slot);



bool sw2_bridge_submit_vibration_noop(uint32_t slot_index, uint32_t side, float low_amp,
                                      float low_freq, float high_amp, float high_freq,
                                      int32_t nx2_mode, uint64_t now_us);

bool sw2_bridge_submit_vibration(uint32_t slot_index, uint32_t side, float low_amp,
                                 float low_freq, float high_amp, float high_freq,
                                 int32_t nx2_mode, float user_gain, uint64_t now_us);


void sw2_bridge_set_test_mode(bool active);

bool sw2_bridge_submit_test_vibration(uint32_t slot_index, uint32_t side, float low_amp,
                                      float low_freq, float high_amp, float high_freq,
                                      int32_t nx2_mode, float user_gain, uint64_t now_us);


void sw2_bridge_stop_all_vibration(uint64_t now_us);



bool sw2_bridge_has_rumble_work(uint32_t slot_index, bool* out_is_priority);




size_t sw2_bridge_build_rumble_packet(uint32_t slot_index, uint64_t now_us, uint8_t* out_buf,
                                      size_t out_cap, bool* out_is_active, bool* out_is_neutral);




uint32_t sw2_bridge_recommended_ble_pace_us(uint32_t slot_index, uint64_t now_us);


uint32_t sw2_bridge_ble_joycon2_count(void);

void sw2_bridge_set_rumble_uuid(uint32_t slot_index, const char* uuid_utf8);
void sw2_bridge_record_rumble_tx(uint32_t slot_index, bool ok, uint64_t write_us,
                                 const uint8_t* pkt, size_t len, bool is_neutral);
void sw2_bridge_record_rumble_drop(uint32_t slot_index);
void sw2_bridge_reset_rumble_diagnostics(uint32_t slot_index);
bool sw2_bridge_get_rumble_diagnostics(uint32_t slot_index, Sw2RumbleDiagnostics* out_diag);

void sw2_bridge_set_rumble_weak_boost(float weak_boost_0_to_1);
float sw2_bridge_get_rumble_weak_boost(void);


void sw2_bridge_encode_hd_rumble2_frame(float low_amp, float low_freq, float high_amp,
                                        float high_freq, int32_t nx2_mode, float headroom,
                                        uint8_t out_frame5[5]);
void sw2_bridge_encode_hd_rumble2_frame_ex(float low_amp, float low_freq, float high_amp,
                                           float high_freq, int32_t nx2_mode, float headroom,
                                           float user_gain, float weak_boost,
                                           uint8_t out_frame5[5]);

bool sw2_bridge_classify_winusb_dongle(uint16_t vendor_id, uint16_t product_id,
                                       char* out_reason, size_t out_reason_cap);
size_t sw2_bridge_build_le_create_conn_133hz(uint64_t peer_addr, bool random_addr,
                                             uint8_t* out_buf, size_t out_cap);
size_t sw2_bridge_build_sleep_command(uint8_t* out_buf, size_t out_cap);
size_t sw2_bridge_build_charging_grip_enable_command(bool is_ble, uint8_t* out_buf, size_t out_cap);

void sw2_set_scan_mode(uint32_t mode);
uint32_t sw2_get_scan_mode(void);
void sw2_start_scan(uint32_t duration_ms, uint64_t now_us);
void sw2_stop_scan(void);
bool sw2_is_scanning(void);
uint32_t sw2_get_scan_reason(void);
uint32_t sw2_bridge_get_scan_remaining_ms(uint64_t now_us);
void sw2_bridge_notify_scan_startup(uint64_t now_us);
bool sw2_bridge_poll_scan_wanted(uint64_t now_us);
void sw2_bridge_mark_intentional_sleep(uint32_t slot_index);
void sw2_bridge_reset_scanner_for_test(uint64_t now_us);

#ifdef __cplusplus
}
#endif
