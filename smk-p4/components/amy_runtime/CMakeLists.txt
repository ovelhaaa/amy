set(AMY_SRC_DIR "${CMAKE_CURRENT_LIST_DIR}/../../../src")

if(CONFIG_SMKP4_STANDALONE)
include("${CMAKE_CURRENT_LIST_DIR}/amy_core.cmake")
set(runtime_sources amy_runtime.cpp self_test.cpp ${p4my_amy_sources})
endif()
idf_component_register(SRCS ${runtime_sources}
    INCLUDE_DIRS "." "${AMY_SRC_DIR}"
    REQUIRES esp_timer esp_psram esp_driver_uart audio_capture
)

if(CONFIG_SMKP4_STANDALONE)
target_compile_definitions(${COMPONENT_LIB} PUBLIC ${p4my_amy_definitions})
target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -fno-strict-aliasing)
endif()
