set(capture_sources "")
if(CONFIG_SMKP4_AUDIO_CAPTURE)
    list(APPEND capture_sources "audio_capture.cpp" "capture_idf.cpp")
endif()
idf_component_register(SRCS ${capture_sources} INCLUDE_DIRS "."
                       REQUIRES esp_driver_i2s PRIV_REQUIRES esp_timer heap)
if(CONFIG_SMKP4_AUDIO_CAPTURE)
    target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
endif()
