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

cmake_minimum_required(VERSION 3.16)

# Keep ESP-IDF compile and link invocations below Windows' command-line limit.
# This is required by the Brookesia System Super example as well: the aggregate
# ESP-IDF component include graph otherwise exceeds CreateProcess limits.
set(CMAKE_NINJA_FORCE_RESPONSE_FILE 1 CACHE INTERNAL "")

# Keep generated runtime resources inside the active build tree. Sharing the
# source-tree littlefs/ directory across profiles lets one configured variant
# overwrite another variant's package without invalidating its Ninja stamps.
set(
    BROOKESIA_SYSTEM_CORE_ESP_RESOURCE_STAGE_ROOT
    "${CMAKE_BINARY_DIR}/littlefs"
    CACHE PATH
    "Build-local Brookesia runtime resource staging root"
    FORCE
)

# The versioned profile catalog supplies roots needed before Kconfig is
# available. Conditional CMake dependencies can then link only components that
# discovery has already admitted to this build graph.
if(NOT DEFINED ENV{LUNASHELL_PROFILE_COMPONENT_ROOTS} OR
   "$ENV{LUNASHELL_PROFILE_COMPONENT_ROOTS}" STREQUAL "" OR
   NOT DEFINED ENV{LUNASHELL_PROFILE_COMPONENT_DIRS} OR
   "$ENV{LUNASHELL_PROFILE_COMPONENT_DIRS}" STREQUAL "")
    message(FATAL_ERROR
        "LUNASHELL profile component graph is missing; use scripts/device.ps1"
    )
endif()
set(COMPONENTS "$ENV{LUNASHELL_PROFILE_COMPONENT_ROOTS}")
set(
    COMPONENT_DIRS
    "$ENV{IDF_PATH}/components;$ENV{LUNASHELL_PROFILE_COMPONENT_DIRS}"
)
# The optional experiment is discovered before Kconfig and reuses the same
# build, compiler and sdkconfig. Normal firmware does not acquire Rust tooling.
if("$ENV{LUNASHELL_WHATSAPP_EXPERIMENT}" STREQUAL "1")
    list(APPEND COMPONENTS whatsapp)
    list(APPEND COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/experimental")
endif()
if(NOT DEFINED LUNASHELL_BUILD_FEATURE OR
   NOT LUNASHELL_BUILD_FEATURE MATCHES "^(none|distance|wake-word|tts-sd|tts-flash)$")
    message(FATAL_ERROR "Explicit firmware feature is missing; use scripts/device.ps1")
endif()
set(_wake_word_selected OFF)
if(LUNASHELL_BUILD_FEATURE STREQUAL "wake-word")
    set(_wake_word_selected ON)
    if(NOT "espressif__esp-sr" IN_LIST COMPONENTS)
        message(FATAL_ERROR "Wake word requires explicit ESP-SR component admission")
    endif()
else()
    foreach(_profile_component IN LISTS COMPONENTS)
        if(_profile_component MATCHES "(^|__)(esp-sr|esp-dsp|dl_fft)$")
            message(FATAL_ERROR "Disabled wake word rejected component before model discovery: ${_profile_component}")
        endif()
    endforeach()
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
if(NOT DEFINED LUNASHELL_BUILD_MODE OR
   NOT LUNASHELL_BUILD_MODE MATCHES "^(Debug|Release)$")
    message(FATAL_ERROR "Explicit firmware build mode is missing; use scripts/device.ps1")
endif()
# Both mode defaults select a panic policy, so its Kconfig must be discovered
# even when Release selects NONE. That selection links no core-dump sources.
# Keeping discovery explicit also lets a fresh native display profile configure.
list(APPEND COMPONENTS espcoredump)
if(NOT DEFINED LUNASHELL_DEPENDENCIES_LOCK OR
   LUNASHELL_DEPENDENCIES_LOCK STREQUAL "")
    message(FATAL_ERROR
        "LUNASHELL profile dependency lock is missing; use scripts/device.ps1"
    )
endif()
get_filename_component(
    LUNASHELL_DEPENDENCIES_LOCK
    "${LUNASHELL_DEPENDENCIES_LOCK}"
    ABSOLUTE
)
idf_build_set_property(
    DEPENDENCIES_LOCK
    "${LUNASHELL_DEPENDENCIES_LOCK}"
)
project(esp32_luna_shell)

if("$ENV{IDF_COMPONENT_MANAGER}" STREQUAL "0")
    # The component manager normally links manifest-only dependencies. Restore
    # those documented edges using public IDF/CMake targets when using the
    # verified existing component directories without running the resolver.
    set(_offline_roots "$ENV{LUNASHELL_PROFILE_COMPONENT_ROOTS}")
    function(cody_link_offline_dependency consumer visibility dependency)
        if(consumer IN_LIST _offline_roots AND dependency IN_LIST _offline_roots)
            idf_component_get_property(_consumer_lib ${consumer} COMPONENT_LIB)
            idf_component_get_property(_dependency_lib ${dependency} COMPONENT_LIB)
            if(consumer STREQUAL "espressif__esp-sr")
                # ESP-SR itself uses CMake's plain linking signature.
                target_link_libraries(${_consumer_lib} ${_dependency_lib})
            else()
                target_link_libraries(${_consumer_lib} ${visibility} ${_dependency_lib})
            endif()
        endif()
    endfunction()
    cody_link_offline_dependency(espressif__network_provisioning PRIVATE espressif__cjson)
    cody_link_offline_dependency(espressif__esp-sr PRIVATE espressif__cjson)
    cody_link_offline_dependency(espressif__esp-sr PRIVATE espressif__dl_fft)
    cody_link_offline_dependency(espressif__esp-sr PRIVATE espressif__esp-dsp)
    cody_link_offline_dependency(espressif__esp_io_expander_tca9554 PUBLIC espressif__esp_io_expander)
    cody_link_offline_dependency(espressif__esp_lcd_panel_io_additions PUBLIC espressif__esp_io_expander)
    cody_link_offline_dependency(waveshare__esp_lcd_touch_cst9217 PUBLIC espressif__esp_lcd_touch)
endif()

if(LUNASHELL_BUILD_MODE STREQUAL "Debug" AND
   NOT CONFIG_ESP_COREDUMP_ENABLE_TO_UART)
    message(FATAL_ERROR "Debug panic task-stack capture requires UART core dumps")
endif()

set(_tts_roots "$ENV{LUNASHELL_PROFILE_COMPONENT_ROOTS}")
if("LUNASHELL_tts" IN_LIST _tts_roots)
    if(NOT CONFIG_LUNASHELL_BUILD_ENABLE_TTS)
        message(FATAL_ERROR "Disabled TTS must not admit its engine component")
    endif()
elseif(CONFIG_LUNASHELL_BUILD_ENABLE_TTS)
    message(FATAL_ERROR "TTS opt-in requires an explicit tts-sd or tts-flash catalog variant")
endif()
if(CONFIG_LUNASHELL_BUILD_ENABLE_TTS)
    if("$ENV{LUNASHELL_PROFILE_TTS_BACKEND}" STREQUAL "sd")
        if(NOT CONFIG_LUNASHELL_TTS_DATA_SD OR CONFIG_LUNASHELL_TTS_DATA_FLASH)
            message(FATAL_ERROR "SD feature cannot configure embedded flash speech data")
        endif()
    elseif("$ENV{LUNASHELL_PROFILE_TTS_BACKEND}" STREQUAL "flash")
        if(NOT CONFIG_LUNASHELL_TTS_DATA_FLASH OR CONFIG_LUNASHELL_TTS_DATA_SD)
            message(FATAL_ERROR "Flash feature requires the English-only data package")
        endif()
    else()
        message(FATAL_ERROR "Explicit TTS backend is missing; use scripts/device.ps1")
    endif()
endif()
if((CONFIG_LUNASHELL_BUILD_ENABLE_WAKE_WORD AND NOT _wake_word_selected) OR
   (_wake_word_selected AND NOT CONFIG_LUNASHELL_BUILD_ENABLE_WAKE_WORD) OR
   (CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_AFE AND NOT CONFIG_LUNASHELL_BUILD_ENABLE_WAKE_WORD))
    message(FATAL_ERROR "Wake word, its internal AFE and the public feature selector must agree")
endif()
if(_wake_word_selected)
    set(_feature_partition_table "config/partitions/wake-word.csv")
else()
    set(_feature_partition_table "partitions.csv")
endif()
if(CONFIG_LUNASHELL_BUILD_BOARD_PROFILE_WAVESHARE_ESP32S3_TOUCH_AMOLED_1_75C)
    if(_wake_word_selected)
        set(_feature_partition_table "config/partitions/amoled-1.75c-wake-word.csv")
    else()
        set(_feature_partition_table "config/partitions/amoled-1.75c.csv")
    endif()
    if(NOT CONFIG_ESPTOOLPY_FLASHSIZE_32MB OR
       CONFIG_LUNASHELL_BUILD_ENABLE_RTC OR CONFIG_LUNASHELL_BUILD_ENABLE_GNSS OR
       CONFIG_LUNASHELL_BUILD_ENABLE_REMOVABLE_STORAGE)
        message(FATAL_ERROR "1.75C requires 32 MB flash and excludes prototype RTC/GNSS/SD owners")
    endif()
elseif(NOT CONFIG_LUNASHELL_BUILD_BOARD_PROFILE_WAVESHARE_ESP32S3_TOUCH_AMOLED_1_75 OR
       NOT CONFIG_ESPTOOLPY_FLASHSIZE_16MB)
    message(FATAL_ERROR "Unknown physical board or mismatched prototype flash size")
endif()
if(CONFIG_SECURE_FLASH_ENC_ENABLED)
    if(NOT CONFIG_LUNA_SHELL_CODY_STANDALONE OR NOT _wake_word_selected OR
       NOT CONFIG_LUNASHELL_BUILD_BOARD_PROFILE_WAVESHARE_ESP32S3_TOUCH_AMOLED_1_75C OR
       NOT LUNASHELL_BUILD_MODE STREQUAL "Release" OR
       NOT CONFIG_SECURE_FLASH_ENCRYPTION_MODE_DEVELOPMENT OR
       NOT CONFIG_SECURE_FLASH_CHECK_ENC_EN_IN_APP OR
       NOT CONFIG_NVS_ENCRYPTION OR NOT CONFIG_NVS_SEC_KEY_PROTECT_USING_FLASH_ENC OR
       CONFIG_ESP_PHY_INIT_DATA_IN_PARTITION OR NOT CONFIG_ESP_COREDUMP_ENABLE_TO_NONE)
        message(FATAL_ERROR "Encrypted storage requires the standalone security and partition policy")
    endif()
    set(_feature_partition_table "config/partitions/amoled-1.75c-wake-word-encrypted.csv")
    esptool_py_partition_needs_encryption(_wake_model_encrypted model)
    if(NOT _wake_model_encrypted)
        message(FATAL_ERROR "The memory-mapped wake model must be encrypted")
    endif()
    partition_table_get_partition_info(_nvs_keys_offset "--partition-type data --partition-subtype nvs_keys" "offset")
    partition_table_get_partition_info(_nvs_keys_size "--partition-type data --partition-subtype nvs_keys" "size")
    if(NOT _nvs_keys_offset OR NOT _nvs_keys_size)
        message(FATAL_ERROR "Encrypted storage requires the dedicated NVS keys partition")
    endif()
    math(EXPR _nvs_keys_offset_value "${_nvs_keys_offset}")
    math(EXPR _nvs_keys_size_value "${_nvs_keys_size}")
    if(NOT _nvs_keys_offset_value EQUAL 61440 OR NOT _nvs_keys_size_value EQUAL 4096)
        message(FATAL_ERROR "NVS keys must occupy the reviewed 0xf000 sector")
    endif()
endif()
if(NOT CONFIG_PARTITION_TABLE_CUSTOM OR
   NOT CONFIG_PARTITION_TABLE_CUSTOM_FILENAME STREQUAL _feature_partition_table)
    message(FATAL_ERROR "Selected feature requires its reviewed partition table: ${_feature_partition_table}")
endif()
# The WhatsApp experiment uses only the previously unassigned gap. Reject any
# future layout that would silently move it over another existing partition.
partition_table_get_partition_info(_whatsapp_offset "--partition-name wa_store" "offset")
partition_table_get_partition_info(_whatsapp_size "--partition-name wa_store" "size")
if(NOT _whatsapp_offset OR NOT _whatsapp_size)
    message(FATAL_ERROR "The WhatsApp state partition is missing")
endif()
math(EXPR _whatsapp_offset_value "${_whatsapp_offset}")
math(EXPR _whatsapp_size_value "${_whatsapp_size}")
if(NOT _whatsapp_offset_value EQUAL 73728 OR NOT _whatsapp_size_value EQUAL 57344)
    message(FATAL_ERROR "WhatsApp state must remain in the reviewed 0x12000..0x20000 gap")
endif()
partition_table_get_partition_info(_wake_model_size "--partition-name model" "size")
if(CONFIG_LUNASHELL_BUILD_BOARD_PROFILE_WAVESHARE_ESP32S3_TOUCH_AMOLED_1_75C)
    # The two OTA images and ESP-SR dictionary are CPU-mapped from quad flash.
    # Raw filesystem I/O can use the upper 16 MiB independently.
    set(_mapped_partitions ota_0 ota_1)
    if(_wake_word_selected)
        list(APPEND _mapped_partitions model)
    endif()
    foreach(_mapped_name IN LISTS _mapped_partitions)
        partition_table_get_partition_info(_mapped_offset "--partition-name ${_mapped_name}" "offset")
        partition_table_get_partition_info(_mapped_size "--partition-name ${_mapped_name}" "size")
        if(NOT _mapped_offset OR NOT _mapped_size)
            message(FATAL_ERROR "Missing mapped partition: ${_mapped_name}")
        endif()
        math(EXPR _mapped_end "${_mapped_offset} + ${_mapped_size}")
        if(_mapped_end GREATER 16777216)
            message(FATAL_ERROR "${_mapped_name} exceeds the 1.75C 24-bit flash cache window")
        endif()
    endforeach()
endif()
if(NOT _wake_word_selected AND (_wake_model_size OR CONFIG_ESP_SR_EXTERNAL_MODEL_PATH OR CONFIG_MODEL_IN_FLASH))
    message(FATAL_ERROR "Disabled wake word cannot reserve or pack recognition models")
endif()

if(LUNASHELL_BUILD_MODE STREQUAL "Debug")
    if(NOT CONFIG_LUNASHELL_BUILD_MODE_DEBUG OR CONFIG_LUNASHELL_BUILD_MODE_RELEASE)
        message(FATAL_ERROR "Debug command cannot use a Release configuration")
    endif()
else()
    if(NOT CONFIG_LUNASHELL_BUILD_MODE_RELEASE OR CONFIG_LUNASHELL_BUILD_MODE_DEBUG)
        message(FATAL_ERROR "Release command requires its own Release configuration")
    endif()
endif()

if(CONFIG_LUNASHELL_BUILD_ENABLE_TOUCH AND NOT CONFIG_LUNASHELL_BUILD_ENABLE_DISPLAY)
    message(FATAL_ERROR "Touch requires the selected physical display")
endif()
if(CONFIG_LUNASHELL_BUILD_ENABLE_UI AND
   (NOT CONFIG_LUNASHELL_BUILD_ENABLE_DISPLAY OR NOT CONFIG_LUNASHELL_BUILD_ENABLE_TOUCH))
    message(FATAL_ERROR "The Luna UI requires both display and touch hardware")
endif()
if(CONFIG_LUNASHELL_BUILD_PROFILE_DISPLAY_TOUCH AND
   (NOT CONFIG_LUNASHELL_BUILD_ENABLE_DISPLAY OR
    NOT CONFIG_LUNASHELL_BUILD_ENABLE_TOUCH OR
    CONFIG_LUNASHELL_BUILD_ENABLE_UI))
    message(FATAL_ERROR "The display-touch profile requires display and touch without the Luna UI")
endif()
if(CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION AND
   (NOT CONFIG_LUNASHELL_BUILD_ENABLE_DISPLAY OR
    NOT CONFIG_LUNASHELL_BUILD_ENABLE_TOUCH OR
    NOT CONFIG_LUNASHELL_BUILD_ENABLE_WIFI OR
    NOT CONFIG_LUNASHELL_BUILD_ENABLE_BLUETOOTH OR
    CONFIG_LUNASHELL_BUILD_ENABLE_UI OR
    CONFIG_LUNASHELL_BUILD_ENABLE_GNSS))
    message(FATAL_ERROR "Cody requires display, touch, Wi-Fi and BLE with the Luna UI and GNSS excluded")
endif()
if(NOT CONFIG_LUNASHELL_BUILD_ENABLE_UI)
    set(_reviewed_profile_roots "$ENV{LUNASHELL_PROFILE_COMPONENT_ROOTS}")
    foreach(_profile_root IN LISTS _reviewed_profile_roots)
        if(_profile_root MATCHES "lvgl|brookesia_gui" OR _profile_root STREQUAL "LUNASHELL_app")
            message(FATAL_ERROR "UI-off firmware requires a profile without GUI component roots")
        endif()
    endforeach()
endif()

if(CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_AFE AND
   (NOT CONFIG_LUNASHELL_BUILD_VOICE_CAPTURE_AVAILABLE OR
    NOT CONFIG_LUNASHELL_BUILD_VOICE_ENGINE_AVAILABLE))
    message(FATAL_ERROR "Voice AFE requires enabled PCM16 capture, a supported CPU and PSRAM")
endif()
if(CONFIG_LUNASHELL_BUILD_ENABLE_WAKE_WORD)
    if(NOT CONFIG_SPIRAM OR NOT CONFIG_SPIRAM_BOOT_INIT OR
       NOT CONFIG_SPIRAM_USE_MALLOC OR
       NOT CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY OR
       NOT CONFIG_FREERTOS_SUPPORT_STATIC_ALLOCATION OR
       NOT CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM)
        message(FATAL_ERROR "Wake word requires initialized PSRAM, external BSS and static task stacks")
    endif()
    if(NOT CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL EQUAL 0 OR
       CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL LESS 65536)
        message(FATAL_ERROR "Wake word requires PSRAM-preferred heap allocation and at least 64 KiB reserved internal RAM")
    endif()
    if(NOT CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_AFE OR
       NOT CONFIG_MODEL_IN_FLASH OR
       NOT CONFIG_ESP_SR_EXTERNAL_MODEL_PATH)
        message(FATAL_ERROR "Wake word requires AFE and the reviewed internal-flash model path")
    endif()
    if(CONFIG_FREERTOS_UNICORE OR NOT CONFIG_LUNASHELL_BUILD_ENABLE_POWER_INPUTS OR
       NOT CONFIG_LUNASHELL_BUILD_WAKE_WORD_STANDBY_LISTENING)
        message(FATAL_ERROR "The wake-word trial requires dual cores and software standby listening")
    endif()
    if(CONFIG_LUNASHELL_BUILD_ENABLE_UI AND
       (NOT CONFIG_BROOKESIA_GUI_LVGL_DISPLAY_SOURCE_TASK_CORE_ID EQUAL 1 OR
        NOT CONFIG_LV_DRAW_SW_DRAW_UNIT_CNT EQUAL 1))
        message(FATAL_ERROR "Wake word requires the Luna LVGL renderer on CPU1 with one software draw unit")
    endif()
    if(NOT CONFIG_ESP_SR_EXTERNAL_MODEL_PATH STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}/assets/wake-word/models")
        message(FATAL_ERROR "Wake word model path must belong to the selected checkout")
    endif()
    if(NOT _wake_model_size OR _wake_model_size LESS 1048576)
        message(FATAL_ERROR "Wake word requires an internal model partition of at least 1024 KiB")
    endif()
endif()
if(CONFIG_LUNASHELL_BUILD_ENABLE_PROVISIONING AND
   (NOT CONFIG_LUNASHELL_BUILD_ENABLE_WIFI OR
    NOT CONFIG_LUNASHELL_BUILD_ENABLE_BLUETOOTH))
    message(FATAL_ERROR "Provisioning requires both Wi-Fi and Bluetooth")
endif()

# Create the filesystem image only after every UI component has published its
# final package stamp. Both package preparation and image generation are then
# normal timestamp-driven Ninja edges rather than unconditional commands.
if(CONFIG_LUNASHELL_BUILD_ENABLE_UI)
    if(NOT TARGET LUNASHELL_prepare_runtime_app_package)
        message(FATAL_ERROR "LUNASHELL runtime package preparation target was not created")
    endif()
    get_property(
        LUNASHELL_runtime_app_prepare_stamp
        GLOBAL PROPERTY LUNASHELL_RUNTIME_APP_PREPARE_STAMP
    )
    if(NOT LUNASHELL_runtime_app_prepare_stamp)
        message(FATAL_ERROR "LUNASHELL runtime package stamp was not published")
    endif()
    include("${CMAKE_CURRENT_LIST_DIR}/cmake/LUNASHELLIncrementalLittleFS.cmake")
    lunashell_create_incremental_littlefs_image(
        littlefs_data
        "${CMAKE_BINARY_DIR}/littlefs"
        FLASH_IN_PROJECT
        DEPENDS
            "${LUNASHELL_runtime_app_prepare_stamp}"
    )
    if(NOT TARGET littlefs_littlefs_data_bin)
        message(FATAL_ERROR "LUNASHELL incremental LittleFS target was not created")
    endif()
    add_dependencies(
        littlefs_littlefs_data_bin
        LUNASHELL_prepare_runtime_app_package
    )
endif()

# Keep the Brookesia C++ runtime compact under the firmware's -O2 build,
# matching the upstream System Super example integration.
idf_build_get_property(brookesia_build_components BUILD_COMPONENTS)
if("espressif__esp-dsp" IN_LIST brookesia_build_components AND
   IDF_TARGET STREQUAL "esp32s3" AND CMAKE_C_COMPILER_ID STREQUAL "GNU" AND
   CMAKE_C_COMPILER_VERSION VERSION_EQUAL "15.2.0")
    # Xtensa GCC 15.2.0 crashes in register allocation for this file at -O2.
    idf_component_get_property(esp_dsp_library espressif__esp-dsp COMPONENT_LIB)
    idf_component_get_property(esp_dsp_directory espressif__esp-dsp COMPONENT_DIR)
    set_property(SOURCE "${esp_dsp_directory}/modules/conv/float/dspi_conv_f32_ansi.c"
        TARGET_DIRECTORY ${esp_dsp_library} APPEND PROPERTY COMPILE_OPTIONS -O1)
endif()
if("espressif__qrcode" IN_LIST brookesia_build_components)
    # The encoder logs its entire input at INFO, including the session proof.
    idf_component_get_property(qrcode_library espressif__qrcode COMPONENT_LIB)
    target_compile_definitions(${qrcode_library} PRIVATE LOG_LOCAL_LEVEL=ESP_LOG_WARN)
endif()
foreach(brookesia_component ${brookesia_build_components})
    if(NOT _wake_word_selected AND brookesia_component MATCHES "(^|__)(esp-sr|esp-dsp|dl_fft)$")
        message(FATAL_ERROR "Disabled wake word rejected recognition dependency: ${brookesia_component}")
    endif()
    if(brookesia_component MATCHES "brookesia")
        set(brookesia_library "__idf_${brookesia_component}")
        if(TARGET ${brookesia_library})
            get_target_property(brookesia_library_type ${brookesia_library} TYPE)
            if(NOT brookesia_library_type STREQUAL "INTERFACE_LIBRARY")
                target_compile_options(
                    ${brookesia_library}
                    PRIVATE
                        -fno-ipa-cp-clone
                        -fno-ipa-sra
                )
            endif()
        endif()
    endif()
endforeach()

# Emit compiler stack records for the native Debug profile without changing optimization.
if(CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION AND CONFIG_LUNASHELL_BUILD_MODE_DEBUG)
    foreach(stack_component LUNASHELL_platform LUNASHELL_logger CODY_companion CODY2D)
        idf_component_get_property(stack_library ${stack_component} COMPONENT_LIB)
        target_compile_options(${stack_library} PRIVATE "$<$<COMPILE_LANGUAGE:C,CXX>:-fstack-usage>")
    endforeach()
endif()

# Apply after ESP-DL's own -O3. Keep renderers, Sophia and assembly optimized
# for speed; size-optimize the observer and control plane within existing OTA slots.
if(CONFIG_LUNASHELL_ACTIVITY_MODEL)
    idf_component_get_property(activity_dl_library espressif__esp-dl COMPONENT_LIB)
    target_compile_options(${activity_dl_library} PRIVATE
        "$<$<COMPILE_LANGUAGE:C,CXX>:-Os>"
        "$<$<COMPILE_LANGUAGE:C,CXX>:-fstack-usage>")
    # Storage, OTA, provisioning and HTTP are control-plane services; size-optimize
    # their source libraries rather than changing model assets or OTA geometry.
    foreach(activity_control_component LUNASHELL_platform LUNASHELL_logger main
            nvs_flash app_update espressif__network_provisioning esp_http_server protocomm)
        idf_component_get_property(activity_control_library ${activity_control_component} COMPONENT_LIB)
        target_compile_options(${activity_control_library} PRIVATE
            "$<$<COMPILE_LANGUAGE:C,CXX>:-Os>"
            "$<$<COMPILE_LANGUAGE:C,CXX>:-fstack-usage>")
    endforeach()
    # Control, policy and diagnostic panels need a bounded flash footprint.
    # Keep drawing, the geometric rig and benchmark translation units at speed.
    idf_component_get_property(activity_cody_library CODY_companion COMPONENT_LIB)
    # Compiler sidecars remain in this build's artifacts; they do not change
    # firmware behavior and make schema/callback stack growth reviewable.
    target_compile_options(${activity_cody_library} PRIVATE
        "$<$<COMPILE_LANGUAGE:C,CXX>:-fstack-usage>")
    # Include the nested native raster helpers in the same compiler-only evidence.
    # Preserve their optimization level and the device's existing task budgets.
    idf_component_get_property(activity_cody2d_library CODY2D COMPONENT_LIB)
    target_compile_options(${activity_cody2d_library} PRIVATE
        "$<$<COMPILE_LANGUAGE:C,CXX>:-fstack-usage>")
    get_target_property(activity_cody_sources ${activity_cody_library} SOURCES)
    foreach(activity_cody_source IN LISTS activity_cody_sources)
        if(activity_cody_source MATCHES "(^|/)src/(runtime|scenes|model|diagnostics)/.*[.]cpp$" AND
           NOT activity_cody_source MATCHES "/CODY_(rig|benchmark|raster_benchmark|jelly_simd_validation)[.]cpp$")
            set_property(SOURCE "${activity_cody_source}"
                DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/components/CODY_companion"
                APPEND PROPERTY COMPILE_OPTIONS -Os)
        endif()
    endforeach()
endif()

if(CONFIG_LUNASHELL_BUILD_ENABLE_TTS AND CONFIG_LUNASHELL_BUILD_ENABLE_UI)
    # Supply the shared core constants without a circular LVGL/BSP dependency.
    idf_component_get_property(_tts_lvgl_library lvgl__lvgl COMPONENT_LIB)
    target_include_directories(${_tts_lvgl_library} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/components/esp32_s3_touch_amoled_1_75/include")
endif()
