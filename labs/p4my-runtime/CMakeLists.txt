cmake_minimum_required(VERSION 3.16)
project(p4my_runtime_lab LANGUAGES C CXX)

set(REPO "${CMAKE_CURRENT_SOURCE_DIR}/../..")
set(RUNTIME "${REPO}/smk-p4/components/amy_runtime")
set(AMY_SRC_DIR "${REPO}/src")
include("${RUNTIME}/amy_core.cmake")

add_library(p4my_core STATIC "${RUNTIME}/amy_runtime.cpp" ${p4my_amy_sources})
target_include_directories(p4my_core PUBLIC "${RUNTIME}" "${AMY_SRC_DIR}")
target_compile_features(p4my_core PUBLIC c_std_11 cxx_std_17)
set(PROFILE_DEFINITIONS
    ${p4my_amy_definitions}
    SMKP4_VOICES=8 SMKP4_FULL_FACTORY_LIBRARY=1 SMKP4_UNIFIED_ENGINE=1
    SMKP4_SOUND_LIBRARY=1 SMKP4_SOUND_EDITOR=1 SMKP4_HARMONY=1)
if(EMSCRIPTEN)
    list(APPEND PROFILE_DEFINITIONS AMY_WASM_OFFLINE=1)
endif()
set(DSP_OPTIONS -O2 -fno-strict-aliasing -ffp-contract=off)
target_compile_definitions(p4my_core PUBLIC ${PROFILE_DEFINITIONS})
target_compile_options(p4my_core PUBLIC ${DSP_OPTIONS})

add_executable(p4my_runner runner.cpp offline.cpp)
target_link_libraries(p4my_runner PRIVATE p4my_core m)
if(EMSCRIPTEN)
    set(WASM_OPTIONS -fexceptions -sENVIRONMENT=node -sNODERAWFS=1 -sEXIT_RUNTIME=1)
    target_compile_options(p4my_runner PRIVATE -fexceptions)
    target_link_options(p4my_runner PRIVATE ${WASM_OPTIONS})
endif()

# Record the effective, ordered compiler commands alongside the runtime inventory.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set_target_properties(p4my_core p4my_runner PROPERTIES EXPORT_COMPILE_COMMANDS ON)
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/toolchain.txt"
    CONTENT "${CMAKE_C_COMPILER_ID} ${CMAKE_C_COMPILER_VERSION}\n${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}\n${PROFILE_DEFINITIONS}\n${DSP_OPTIONS}\n${WASM_OPTIONS}\n")

if(NOT EMSCRIPTEN)
    include(CTest)
    if(BUILD_TESTING)
        set(TESTS "${REPO}/smk-p4/tests")
        foreach(test factory_runtime_test sound_editor_pcm_test fm_algorithm_selector_test usb_musical_test)
            add_executable(${test} "${TESTS}/${test}.cpp" "${TESTS}/heap_probe.cpp")
            target_link_libraries(${test} PRIVATE p4my_core m)
            target_include_directories(${test} PRIVATE "${TESTS}/nvs_mocks" "${REPO}/smk-p4/main" "${REPO}/shared/smk_protocol")
            target_compile_options(${test} PRIVATE -UNDEBUG)
            target_link_options(${test} PRIVATE
                -Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=realloc -Wl,--wrap=free)
            add_test(NAME ${test} COMMAND ${test})
        endforeach()
        file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/build/editor011")
        add_executable(user_preset_nvs_v2_test "${TESTS}/user_preset_nvs_v2_test.cpp")
        target_include_directories(user_preset_nvs_v2_test PRIVATE "${TESTS}/nvs_mocks" "${REPO}/smk-p4/main")
        target_compile_options(user_preset_nvs_v2_test PRIVATE -UNDEBUG)
        target_link_libraries(user_preset_nvs_v2_test PRIVATE p4my_core)
        add_test(NAME user_preset_nvs_v2_mock COMMAND user_preset_nvs_v2_test)
    endif()
endif()
