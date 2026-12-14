# VBWR B
#
# Project: ESP32 Luna Shell
# Repository: https://github.com/umbertotechnopreneur/esp32-luna-shell
# Creator: Umberto Giacobbi | https://umbertogiacobbi.biz
#
# VibeWare: Human intent, AI execution, and plenty of tokens
# Manifesto: https://umbertogiacobbi.biz/vibeware/manifesto
#
# Modified with AI: OpenAI Codex; added VibeWare branding on 2026-10-10.
# Human guidance: Umberto Giacobbi; requested VibeWare branding.
#
# Copyright (c) 2026 Umberto Giacobbi
#
# VBWR E

set(tts_requirements LUNASHELL_platform esp_timer esp_system heap freertos)
if("$ENV{LUNASHELL_PROFILE_TTS_ENGINE}" STREQUAL "pico")
    list(APPEND tts_requirements jmattsson__picotts vfs)
    set(tts_select_pico TRUE)
endif()
if(CMAKE_BUILD_EARLY_EXPANSION)
    idf_component_register(REQUIRES ${tts_requirements})
    return()
endif()
if(NOT CONFIG_LUNASHELL_BUILD_ENABLE_TTS)
    message(FATAL_ERROR "TTS component must be excluded from disabled profile roots")
endif()
if(NOT CONFIG_IDF_TARGET_ESP32S3 OR NOT CONFIG_SPIRAM OR
   NOT CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY OR
   NOT CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM OR
   NOT CONFIG_LUNASHELL_BUILD_AUDIO_OUTPUT_DRIVER_ES8311)
    message(FATAL_ERROR "TTS requires ESP32-S3, PSRAM with external BSS and explicitly selected ES8311 output")
endif()
if(CONFIG_FREERTOS_UNICORE)
    message(FATAL_ERROR "TTS must execute on a separate core from the renderer")
endif()
if(CONFIG_LUNASHELL_TTS_BOOT_TEST_ITALIAN AND
   (NOT CONFIG_LUNASHELL_TTS_DATA_SD OR NOT CONFIG_LUNASHELL_TTS_LANGUAGE_ITALIAN))
    message(FATAL_ERROR "Italian boot speech requires the explicitly selected SD/Italian package")
endif()
if((CONFIG_LUNASHELL_BUILD_ENABLE_WAKE_WORD OR CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_AFE) AND
   NOT (CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION AND CONFIG_LUNASHELL_BUILD_ENABLE_WAKE_WORD AND
        CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_AFE AND CONFIG_LUNASHELL_TTS_DATA_FLASH))
    message(FATAL_ERROR "TTS plus wake-word/AFE is not an admitted clock/ownership combination")
endif()
if(CONFIG_LUNASHELL_TTS_DATA_FLASH)
    if(NOT CONFIG_LUNASHELL_TTS_LANGUAGE_ENGLISH OR
       CONFIG_LUNASHELL_TTS_LANGUAGE_ITALIAN OR CONFIG_LUNASHELL_TTS_LANGUAGE_MANDARIN OR
       CONFIG_LUNASHELL_TTS_LANGUAGE_CANTONESE)
        message(FATAL_ERROR "Flash TTS supports English only")
    endif()
    set(tts_backend flash)
elseif(CONFIG_LUNASHELL_TTS_DATA_SD AND CONFIG_LUNASHELL_BUILD_ENABLE_REMOVABLE_STORAGE)
    if(NOT CONFIG_MBEDTLS_SHA256_C)
        message(FATAL_ERROR "SD speech package verification requires IDF SHA-256 support")
    endif()
    set(tts_backend sd)
else()
    message(FATAL_ERROR "Select exactly one supported TTS storage backend; SD requires its owner")
endif()
if(tts_backend STREQUAL "sd" AND
   (NOT CONFIG_LUNASHELL_TTS_LANGUAGE_ENGLISH OR NOT CONFIG_LUNASHELL_TTS_LANGUAGE_ITALIAN OR
    NOT CONFIG_LUNASHELL_TTS_LANGUAGE_MANDARIN OR NOT CONFIG_LUNASHELL_TTS_LANGUAGE_CANTONESE))
    message(FATAL_ERROR "The reviewed SD package requires English, Italian, Mandarin and Cantonese")
endif()

if((CONFIG_LUNASHELL_TTS_ENGINE_PICO AND NOT tts_select_pico) OR
   (tts_select_pico AND NOT CONFIG_LUNASHELL_TTS_ENGINE_PICO))
    message(FATAL_ERROR "TTS engine selection disagrees with sdkconfig; reconfigure with scripts/device.ps1")
endif()
if(tts_select_pico)
    if(NOT tts_backend STREQUAL "flash" OR NOT CONFIG_VFS_SUPPORT_IO OR
       NOT CONFIG_PICOTTS_LANGUAGE_EN_GB OR NOT CONFIG_PICOTTS_RESOURCE_MODE_EMBED)
        message(FATAL_ERROR "PicoTTS requires English UK resources, internal flash and ESP-IDF VFS I/O")
    endif()
    # Pico's documented synchronous SVOX API is in pico/lib in the versioned
    # package. Only this adapter uses it; the package's async wrapper is unused.
    idf_component_get_property(picotts_sources jmattsson__picotts COMPONENT_DIR)
    idf_component_register(SRCS src/LUNASHELL_tts.cpp src/native_pico.cpp src/native_pico_synth.cpp
        INCLUDE_DIRS include
        PRIV_INCLUDE_DIRS src "${picotts_sources}/pico/lib"
        REQUIRES ${tts_requirements})
    return()
endif()

set(tts_vendor "${CMAKE_CURRENT_LIST_DIR}/../../third_party/espeak-ng")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/espeak-sources.txt")
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/espeak-sources.txt" tts_vendor_sources)
set(tts_sources src/LUNASHELL_tts.cpp src/native_assets.c src/native_memory.c src/native_engine.c src/native_text.c)
foreach(source IN LISTS tts_vendor_sources)
    list(APPEND tts_sources "${tts_vendor}/${source}")
endforeach()
set(tts_generated "${CMAKE_CURRENT_BINARY_DIR}/tts-${tts_backend}")
set(tts_generated_source "${tts_generated}/tts_assets.cpp")
set(tts_package_outputs)
if(tts_backend STREQUAL "sd")
    foreach(path phondata phontab phonindex intonations en_dict it_dict cmn_dict yue_dict
                 lang/gmw/en lang/roa/it lang/sit/cmn lang/sit/yue manifest.json)
        list(APPEND tts_package_outputs "${tts_generated}/sd-root/LUNASHELL/tts/espeak-ng-data/${path}")
    endforeach()
endif()
file(GLOB_RECURSE tts_asset_inputs "${CMAKE_CURRENT_LIST_DIR}/../../assets/tts/espeak-ng/*")
idf_build_get_property(tts_python PYTHON)
add_custom_command(OUTPUT "${tts_generated_source}"
    COMMAND "${tts_python}" "${CMAKE_CURRENT_LIST_DIR}/../../../scripts/generators/generate_tts_assets.py"
        --backend "${tts_backend}" --output "${tts_generated}"
    BYPRODUCTS ${tts_package_outputs}
    DEPENDS ${tts_asset_inputs} "${CMAKE_CURRENT_LIST_DIR}/../../../scripts/generators/generate_tts_assets.py"
    VERBATIM)
list(APPEND tts_sources "${tts_generated_source}")
idf_component_register(SRCS ${tts_sources}
    LDFRAGMENTS linker.lf
    INCLUDE_DIRS include
    PRIV_INCLUDE_DIRS src "${tts_vendor}" "${tts_vendor}/libespeak-ng" "${tts_vendor}/ucd/include"
    REQUIRES ${tts_requirements})
