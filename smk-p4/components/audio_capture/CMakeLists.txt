set(capture_sources "")
if(CONFIG_SMKP4_AUDIO_CAPTURE)
    list(APPEND capture_sources "audio_capture.cpp" "capture_idf.cpp")
endif()
if(CONFIG_SMKP4_CAPTURE_GUITION_JC4880P443C_I_W)
    list(APPEND capture_sources "capture_command.cpp" "recording_session.cpp"
         "sample_store.cpp" "wave_export.cpp" "es8311_control.cpp"
         "recording_sd.cpp" "recording_worker.cpp")
endif()
if(CONFIG_SMKP4_SAMPLE_ENGINE)
    list(APPEND capture_sources "sample_library.cpp")
endif()
if(CONFIG_SMKP4_GRANULAR_G3)
    list(APPEND capture_sources "granular_engine.cpp")
endif()
# The managed codec component is resolved for P4 via idf_component.yml.
idf_component_register(SRCS ${capture_sources} INCLUDE_DIRS "."
                       REQUIRES esp_driver_i2s esp_driver_i2c
                       PRIV_REQUIRES esp_timer heap esp_driver_gpio esp_driver_sdmmc
                                     esp_driver_usb_serial_jtag fatfs sdmmc)
if(CONFIG_SMKP4_AUDIO_CAPTURE)
    target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
endif()
