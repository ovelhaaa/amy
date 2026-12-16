cmake_minimum_required(VERSION 3.20)
project(p4my_runtime LANGUAGES C CXX)

set(REPO "${CMAKE_CURRENT_LIST_DIR}/../..")
set(AMY_SRC_DIR "${REPO}/src")
set(P4 "${REPO}/smk-p4/components/amy_runtime")

# Follow the explicit P4 component source list and AMY build definitions.
# Keep ESP-IDF-only self_test.cpp and the firmware task/HAL out of this target.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${P4}/CMakeLists.txt")
file(READ "${P4}/CMakeLists.txt" firmware_build)
string(REGEX MATCHALL "\\$\\{AMY_SRC_DIR\\}/[a-zA-Z0-9_]+\\.c" source_entries "${firmware_build}")
foreach(entry IN LISTS source_entries)
    string(REPLACE "\${AMY_SRC_DIR}" "${AMY_SRC_DIR}" source "${entry}")
    list(APPEND amy_sources "${source}")
endforeach()
string(REGEX MATCH "PUBLIC[ \n]+(AMY_SAMPLE_RATE=[^)]*)" amy_definitions "${firmware_build}")
string(REGEX REPLACE "[ \n\r\t]+" ";" amy_definitions "${CMAKE_MATCH_1}")
list(FILTER amy_definitions EXCLUDE REGEX "^$")
if(NOT amy_sources OR NOT amy_definitions)
    message(FATAL_ERROR "Cannot read the AMY sources and profile from the P4 component")
endif()
set(profile ${amy_definitions} SMKP4_VOICES=8 SMKP4_SOUND_LIBRARY=1 SMKP4_UNIFIED_ENGINE=1
    SMKP4_HARMONY=1 SMKP4_FULL_FACTORY_LIBRARY=1 SMKP4_SOUND_EDITOR=1)
set(options -O2 -fno-strict-aliasing -ffp-contract=off)
option(P4MY_GAIN_DIAGNOSTICS "Instrument the Native offline gain qualification runner" OFF)
add_library(p4my STATIC api.cpp "${P4}/amy_runtime.cpp" ${amy_sources})
target_include_directories(p4my PRIVATE "${AMY_SRC_DIR}" "${P4}" "${REPO}/smk-p4/main"
    "${REPO}/shared/smk_protocol" "${CMAKE_CURRENT_BINARY_DIR}")
target_include_directories(p4my PUBLIC "${CMAKE_CURRENT_LIST_DIR}")
target_compile_features(p4my PUBLIC cxx_std_17 PRIVATE c_std_11)
target_compile_definitions(p4my PRIVATE ${profile})
target_compile_options(p4my PRIVATE ${options})
if(P4MY_GAIN_DIAGNOSTICS)
    if(EMSCRIPTEN)
        message(FATAL_ERROR "The gain qualification probe is Native-only")
    endif()
    target_compile_definitions(p4my PUBLIC AMY_GAIN_DIAGNOSTICS=1)
    target_sources(p4my PRIVATE gain_probe.cpp)
endif()

find_package(Git REQUIRED)
if(EMSCRIPTEN)
    execute_process(COMMAND "${CMAKE_C_COMPILER}" --version
        OUTPUT_VARIABLE emcc_version COMMAND_ERROR_IS_FATAL ANY)
    string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" emcc_version "${emcc_version}")
    set(platform_definition AMY_OFFLINE_WASM=1)
    target_compile_definitions(p4my PRIVATE ${platform_definition})
    set(browser_link --no-entry -sSTANDALONE_WASM=1 -sFILESYSTEM=0
        -sINITIAL_MEMORY=33554432 -sALLOW_MEMORY_GROWTH=0 -sSTACK_SIZE=1048576 -sABORTING_MALLOC=0)
    set(platform_link -sENVIRONMENT=node -sNODERAWFS=1 -sINITIAL_MEMORY=33554432
        -sALLOW_MEMORY_GROWTH=0 -sSTACK_SIZE=1048576)
else()
    set(platform_link "Threads::Threads;m")
endif()
string(TOUPPER "${CMAKE_BUILD_TYPE}" build_config)
set(effective_c_flags "${CMAKE_C_FLAGS} ${CMAKE_C_FLAGS_${build_config}}")
set(effective_cxx_flags "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${build_config}}")
set(effective_link_flags "${CMAKE_EXE_LINKER_FLAGS} ${CMAKE_EXE_LINKER_FLAGS_${build_config}}")
configure_file(stamp.cmake.in stamp.cmake @ONLY)
add_custom_target(p4my_build_identity
    COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_BINARY_DIR}/stamp.cmake"
    BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/build_info.h"
    VERBATIM)
add_dependencies(p4my p4my_build_identity)

add_executable(p4my_offline runner.cpp)
target_link_libraries(p4my_offline PRIVATE p4my)
if(EMSCRIPTEN)
    set(contract_exports _p4my_parameter_version _p4my_parameter_count _p4my_parameter_id
        _p4my_parameter_descriptor _p4my_parameter_state _p4my_clear_overrides
        _p4my_save_overrides_v2 _p4my_restore_overrides_v2)
    set(offline_exports _main _p4my_begin _p4my_end _p4my_profile _p4my_patch_id
        _p4my_patch_family _p4my_patch_editable _p4my_state _p4my_load _p4my_event
        _p4my_override _p4my_effective _p4my_echo _p4my_render _p4my_build_info
        _p4my_encode_probe _p4my_decode_probe _p4my_clear_override ${contract_exports})
    list(JOIN offline_exports "," offline_exports_csv)
    target_link_options(p4my_offline PRIVATE ${platform_link} "-sEXPORTED_FUNCTIONS=${offline_exports_csv}")

    add_executable(p4my_browser browser.cpp)
    target_link_libraries(p4my_browser PRIVATE p4my)
    set_target_properties(p4my_browser PROPERTIES SUFFIX ".wasm")
    target_include_directories(p4my_browser PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    set(browser_exports _p4my_workspace _p4my_browser_options _p4my_begin _p4my_end _p4my_profile
        _p4my_patch_id _p4my_patch_name _p4my_patch_family _p4my_patch_editable _p4my_state _p4my_load
        _p4my_event _p4my_override _p4my_clear_override _p4my_effective _p4my_echo _p4my_echo_state
        _p4my_render _p4my_build_info ${contract_exports})
    list(JOIN browser_exports "," browser_exports_csv)
    target_link_options(p4my_browser PRIVATE ${browser_link} "-sEXPORTED_FUNCTIONS=${browser_exports_csv}")
else()
    find_package(Threads REQUIRED)
    target_link_libraries(p4my PUBLIC Threads::Threads m)
    # Existing real-runtime and NVS-mock regressions. Retain assertions in Release.
    enable_testing()
    add_test(NAME parameter_contract COMMAND p4my_offline check-contract)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/build/editor011")
    foreach(test factory_runtime_test sound_editor_pcm_test usb_musical_test user_preset_nvs_v2_test)
        add_executable(${test} "${REPO}/smk-p4/tests/${test}.cpp")
        target_compile_definitions(${test} PRIVATE ${profile})
        target_compile_options(${test} PRIVATE -UNDEBUG ${options})
        target_include_directories(${test} PRIVATE "${AMY_SRC_DIR}" "${P4}"
            "${REPO}/smk-p4/main" "${REPO}/shared/smk_protocol" "${REPO}/smk-p4/tests/nvs_mocks")
        if(NOT test STREQUAL "user_preset_nvs_v2_test")
            target_sources(${test} PRIVATE "${REPO}/smk-p4/tests/heap_probe.cpp")
            target_link_libraries(${test} PRIVATE p4my)
            target_link_options(${test} PRIVATE -Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=realloc -Wl,--wrap=free)
        else()
            target_compile_features(${test} PRIVATE cxx_std_17)
        endif()
        add_test(NAME ${test} COMMAND ${test})
    endforeach()
endif()
