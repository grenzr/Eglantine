# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

set(SW2_BRIDGE_SOURCES
    include/sw2_input_bridge.h
    src/sw2_bridge_internal.h
    src/sw2_bridge_core.cpp
    src/sw2_bridge_rumble.cpp
    sw2_bridge_runtime.cpp
    sw2_bridge_runtime.h
)

if (WIN32)
    list(APPEND SW2_BRIDGE_SOURCES
        platform/win/sw2_win_ble.cpp
        platform/win/sw2_win_ble.h
        platform/win/sw2_win_hci.cpp
        platform/win/sw2_win_hci.h
        platform/win/sw2_win_usb.cpp
        platform/win/sw2_win_usb.h
    )
elseif (APPLE)
    list(APPEND SW2_BRIDGE_SOURCES
        platform/macos/sw2_mac_ble.h
        platform/macos/sw2_mac_ble.mm
        platform/posix/sw2_posix_usb.cpp
        platform/posix/sw2_posix_usb.h
    )
elseif (UNIX)
    list(APPEND SW2_BRIDGE_SOURCES
        platform/linux/sw2_linux_ble.cpp
        platform/linux/sw2_linux_ble.h
        platform/posix/sw2_posix_usb.cpp
        platform/posix/sw2_posix_usb.h
    )
endif()

add_library(sw2_input_bridge STATIC ${SW2_BRIDGE_SOURCES})
target_include_directories(sw2_input_bridge
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

if (WIN32)
    target_link_libraries(sw2_input_bridge PRIVATE
        runtimeobject
        windowsapp
        winusb
        hid
        setupapi
        ws2_32
        userenv
        bcrypt
        ntdll
        advapi32
    )
    if (ENABLE_LIBUSB AND TARGET libusb::usb)
        target_link_libraries(sw2_input_bridge PRIVATE libusb::usb)
        target_compile_definitions(sw2_input_bridge PRIVATE SW2_ENABLE_LIBUSB)
    endif()
elseif (APPLE)
    set_source_files_properties(platform/macos/sw2_mac_ble.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    find_library(SW2_COREBLUETOOTH_FRAMEWORK CoreBluetooth REQUIRED)
    find_library(SW2_FOUNDATION_FRAMEWORK Foundation REQUIRED)
    target_link_libraries(sw2_input_bridge PRIVATE
        "${SW2_COREBLUETOOTH_FRAMEWORK}"
        "${SW2_FOUNDATION_FRAMEWORK}"
    )
    if (ENABLE_LIBUSB AND TARGET libusb::usb)
        target_link_libraries(sw2_input_bridge PRIVATE libusb::usb)
        target_compile_definitions(sw2_input_bridge PRIVATE SW2_ENABLE_LIBUSB)
    endif()
elseif (UNIX)
    find_package(PkgConfig QUIET)
    if (PkgConfig_FOUND)
        pkg_check_modules(SW2_DBUS QUIET dbus-1)
        if (SW2_DBUS_FOUND)
            target_include_directories(sw2_input_bridge PRIVATE ${SW2_DBUS_INCLUDE_DIRS})
            target_link_libraries(sw2_input_bridge PRIVATE ${SW2_DBUS_LIBRARIES})
            target_compile_definitions(sw2_input_bridge PRIVATE SW2_ENABLE_DBUS)
        endif()
    endif()
    target_link_libraries(sw2_input_bridge PRIVATE pthread dl m)
    if (ENABLE_LIBUSB AND TARGET libusb::usb)
        target_link_libraries(sw2_input_bridge PRIVATE libusb::usb)
        target_compile_definitions(sw2_input_bridge PRIVATE SW2_ENABLE_LIBUSB)
    endif()
endif()
