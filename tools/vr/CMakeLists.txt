cmake_minimum_required(VERSION 3.22)
project(EglantineVRProbe LANGUAGES CXX)

add_executable(camera-math-tests camera_math_tests.cpp)
target_compile_features(camera-math-tests PRIVATE cxx_std_20)
target_include_directories(camera-math-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../src")
enable_testing()
add_test(NAME camera-math-tests COMMAND camera-math-tests)

set(OPENXR_SDK_ROOT "" CACHE PATH "Extracted official OpenXR.Loader Windows package")
find_path(OPENXR_INCLUDE_DIR openxr/openxr.h HINTS "${OPENXR_SDK_ROOT}/include" REQUIRED)
find_library(OPENXR_LOADER_LIBRARY openxr_loader
    HINTS "${OPENXR_SDK_ROOT}/native/x64/release/lib" REQUIRED)
add_executable(openxr-probe openxr_probe.cpp)
target_compile_features(openxr-probe PRIVATE cxx_std_20)
target_include_directories(openxr-probe PRIVATE "${OPENXR_INCLUDE_DIR}")
target_link_libraries(openxr-probe PRIVATE "${OPENXR_LOADER_LIBRARY}")
if(WIN32)
    add_custom_command(TARGET openxr-probe POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${OPENXR_SDK_ROOT}/native/x64/release/bin/openxr_loader.dll"
        "$<TARGET_FILE_DIR:openxr-probe>")
endif()

find_path(VULKAN_INCLUDE_DIR vulkan/vulkan.h HINTS "${VULKAN_HEADERS_ROOT}/include" REQUIRED)
add_executable(openxr-present openxr_present.cpp)
target_compile_features(openxr-present PRIVATE cxx_std_20)
target_include_directories(openxr-present PRIVATE "${OPENXR_INCLUDE_DIR}" "${VULKAN_INCLUDE_DIR}")
target_link_libraries(openxr-present PRIVATE "${OPENXR_LOADER_LIBRARY}")
if(WIN32)
    add_custom_command(TARGET openxr-present POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${OPENXR_SDK_ROOT}/native/x64/release/bin/openxr_loader.dll"
        "$<TARGET_FILE_DIR:openxr-present>")
endif()

add_executable(openxr-pair-viewer openxr_pair_viewer.cpp)
target_compile_features(openxr-pair-viewer PRIVATE cxx_std_20)
target_include_directories(openxr-pair-viewer PRIVATE "${OPENXR_INCLUDE_DIR}" "${VULKAN_INCLUDE_DIR}")
target_link_libraries(openxr-pair-viewer PRIVATE "${OPENXR_LOADER_LIBRARY}")
