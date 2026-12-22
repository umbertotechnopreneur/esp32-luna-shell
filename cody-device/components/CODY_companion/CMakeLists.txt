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

# Keep the product identity for the existing CCP, pairing and power owners.
# The native image uses the Muse avatar with the lightweight device panel.
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    if(CONFIG_LUNASHELL_CODY_RENDER_PEARL_JELLY OR
       CONFIG_LUNASHELL_ACTIVITY_MODEL OR
       CONFIG_LUNASHELL_ACTIVITY_CAPTURE)
        message(FATAL_ERROR
            "The Cody device panel excludes the legacy character rig and activity models.")
    endif()
    if(NOT CONFIG_LUNASHELL_BUILD_ENABLE_WAKE_WORD AND
       NOT CONFIG_LUNASHELL_BUILD_AUDIO_INPUT_DRIVER_NONE)
        message(FATAL_ERROR
            "The lightweight Cody device panel requires AUDIO_INPUT_DRIVER_NONE. Select Feature wake-word to enable microphone handoff to Codex.")
    endif()
endif()

idf_component_register(
    SRCS
        "src/runtime/CODY_device_ui.cpp"
        "src/runtime/CODY_pet_service.cpp"
        "src/rendering/CODY_pixel_avatar.cpp"
        "src/rendering/CODY_muse_frame.cpp"
        "third_party/muse/muse_pixel.c"
        "src/scenes/CODY_pixel_demo.cpp"
        "../LUNASHELL_boot/src/ui/VIBEWARE_boot_animation.c"
        "../../assets/branding/VibeWare/generated/vibeware_boot_data.c"
        "src/runtime/CODY_device_model.cpp"
        "src/runtime/CODY_device_effects.cpp"
        "src/runtime/CODY_pet_audio.cpp"
        "src/model/CODY_battery_alerts.cpp"
        "src/scenes/CODY_scene.cpp"
        "src/scenes/CODY_onboarding.cpp"
        "src/scenes/CODY_device_view.cpp"
        "src/scenes/CODY_mascot_page.cpp"
        "src/scenes/CODY_codex_panels.cpp"
        "src/scenes/CODY_codex_browser.cpp"
        "src/scenes/CODY_system_info.cpp"
        "src/scenes/CODY_audio_view.cpp"
        "src/scenes/CODY_prices_view.cpp"
        "src/scenes/CODY_text_entry.cpp"
        "src/scenes/CODY_screensaver.cpp"
        "src/scenes/CODY_reset_countdown.cpp"
        "src/scenes/CODY_reset_countdown_screen.cpp"
        "src/scenes/CODY_technical_panels.cpp"
        "src/scenes/CODY_home_dashboard.cpp"
        "src/scenes/CODY_home_identity.cpp"
        "../../assets/cody/home-dashboard-fonts/generated/home_dashboard_fonts.cpp"
        "src/runtime/CODY_settings.cpp"
        "src/runtime/CODY_settings_service.cpp"
        "src/model/CODY_settings_view.cpp"
        "src/scenes/CODY_guide_presenter.cpp"
        "src/scenes/CODY_wifi_list_presenter.cpp"
        "src/runtime/CODY_codex_audio.cpp"
        "src/runtime/CODY_notifications.cpp"
        "../../assets/cody/audio/codex-actions/generated/codex_audio_assets.cpp"
        "src/scenes/CODY_account_dashboard.cpp"
        "src/scenes/CODY_token_history.cpp"
        "src/diagnostics/CODY_debug_views.cpp"
        "src/diagnostics/CODY_status_overlay.cpp"
        "../../assets/cody/scenes/generated/scene_font.cpp"
        "../../assets/cody/scenes/generated/scene_body_font.cpp"
    INCLUDE_DIRS "include" "../../assets/cody/personality/generated"
        "../../assets/cody/audio/codex-actions/generated"
    PRIV_INCLUDE_DIRS "third_party/muse" "../../assets/cody/scenes/generated"
        "../LUNASHELL_boot/include"
        "../../assets/branding/VibeWare/generated"
        "../../assets/cody/home-dashboard-fonts/generated"
        "../../assets/cody/rig/generated"
    REQUIRES CODY2D CODY_domain LUNASHELL_platform heap
    PRIV_REQUIRES esp32_s3_touch_amoled_1_75 esp_timer esp_system esp_app_format
)

if(NOT CMAKE_BUILD_EARLY_EXPANSION AND CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION)
    # optional_requires matches admitted managed identities, not registry aliases.
    idf_component_optional_requires(PRIVATE espressif__qrcode)
endif()

if(NOT CMAKE_BUILD_EARLY_EXPANSION AND CONFIG_LUNA_SHELL_CODY_STANDALONE)
    target_sources(${COMPONENT_LIB} PRIVATE
        "src/model/CODY_standalone_pet.cpp"
        "src/model/CODY_choreography.cpp"
        "src/model/CODY_happiness.cpp"
        "src/runtime/CODY_standalone_profile.cpp"
        "src/runtime/CODY_openai_credential.cpp"
        "src/runtime/CODY_codex_pairing.cpp"
        "src/runtime/CODY_openai_setup_page.cpp"
        "src/runtime/CODY_openai_setup_portal.cpp"
        "src/runtime/CODY_recorded_voice.cpp"
        "src/runtime/CODY_recorded_voice_client.cpp"
        "src/scenes/CODY_openai_setup_view.cpp")
    # GTS Root R4 and GlobalSign ECC Root CA - R4 from the SDK trust store.
    # Fingerprints match https://pki.goog/repo/cps/5.22/GTS-CPS.html.
    target_add_binary_data(${COMPONENT_LIB} "${CMAKE_CURRENT_SOURCE_DIR}/tls/meter-roots.pem" TEXT
        RENAME_TO "cody_meter_trusted_roots")
    foreach(slide IN ITEMS controls tilt personalize wifi codex)
        target_add_binary_data(${COMPONENT_LIB}
            "${PROJECT_DIR}/assets/cody/onboarding/generated/oobe-${slide}.rgb565" BINARY
            RENAME_TO "cody_oobe_${slide}")
    endforeach()
    target_add_binary_data(${COMPONENT_LIB}
        "${PROJECT_DIR}/assets/cody/audio/onboarding/generated/oobe-lounge.pcm16le" BINARY
        RENAME_TO "cody_oobe_lounge")
    idf_component_optional_requires(PRIVATE esp_http_server esp_netif esp_hw_support
        lwip mbedtls nvs_flash esp_http_client tcp_transport esp-tls espressif__cjson)
    foreach(asset IN ITEMS index.html login.html feedback.html setup.css setup.js muse.png)
        if(asset STREQUAL "setup.css")
            set(symbol css)
        elseif(asset STREQUAL "setup.js")
            set(symbol js)
        else()
            get_filename_component(symbol "${asset}" NAME_WE)
        endif()
        target_add_binary_data(${COMPONENT_LIB} "${CMAKE_CURRENT_SOURCE_DIR}/web/${asset}" BINARY
            RENAME_TO "cody_setup_${symbol}")
    endforeach()
endif()

if(NOT CMAKE_BUILD_EARLY_EXPANSION AND CONFIG_LUNASHELL_BUILD_ENABLE_TTS)
    idf_component_optional_requires(PRIVATE LUNASHELL_tts)
endif()

if(NOT CMAKE_BUILD_EARLY_EXPANSION AND CONFIG_LUNASHELL_CODY_AUDIO_AUDITION)
    target_sources(${COMPONENT_LIB} PRIVATE "src/runtime/CODY_audio_audition.cpp")
endif()

if(NOT CMAKE_BUILD_EARLY_EXPANSION AND CONFIG_LUNASHELL_CODY_RELAY_PROBE)
    idf_component_optional_requires(PRIVATE esp_http_client mbedtls tcp_transport esp-tls)
    target_sources(${COMPONENT_LIB} PRIVATE "src/runtime/CODY_relay_probe.cpp")
endif()

target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_17)
target_compile_definitions(${COMPONENT_LIB} PUBLIC
    CODY_DEVICE_UI_ONLY=1
    CODY_ENABLE_PEARL_JELLY=0
    CODY_JELLY_SIMD_AVAILABLE=0
)

if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    # Pet cues are a separate immutable catalogue with the same PCM alignment contract.
    set(cody_pet_assembly "${CMAKE_CURRENT_BINARY_DIR}/cody_pet_audio.S")
    set(cody_pet_assembly_content ".section .rodata.cody_pet_audio,\"a\",@progbits\n")
    set(cody_pet_pcm_files "")
    foreach(cody_pet_name boot-ding birth-rise birth-greeting tap jump surprise)
        string(REPLACE "-" "_" cody_pet_symbol "${cody_pet_name}")
        set(cody_pet_pcm "${PROJECT_DIR}/assets/cody/audio/pet/generated/${cody_pet_name}.pcm16le")
        list(APPEND cody_pet_pcm_files "${cody_pet_pcm}")
        string(APPEND cody_pet_assembly_content
            ".balign 4\n.global _binary_cody_pet_${cody_pet_symbol}_start\n_binary_cody_pet_${cody_pet_symbol}_start:\n.incbin \"${cody_pet_pcm}\"\n.global _binary_cody_pet_${cody_pet_symbol}_end\n_binary_cody_pet_${cody_pet_symbol}_end:\n")
    endforeach()
    file(GENERATE OUTPUT "${cody_pet_assembly}" CONTENT "${cody_pet_assembly_content}")
    set_source_files_properties("${cody_pet_assembly}" PROPERTIES OBJECT_DEPENDS "${cody_pet_pcm_files}")
    target_sources(${COMPONENT_LIB} PRIVATE "${cody_pet_assembly}")

    # First-boot music is a separate immutable clip; regular boot cues remain intact.
    set(cody_first_boot_pcm "${PROJECT_DIR}/assets/cody/audio/onboarding/generated/boot-melody.pcm16le")
    set(cody_first_boot_assembly "${CMAKE_CURRENT_BINARY_DIR}/cody_first_boot_music.S")
    file(GENERATE OUTPUT "${cody_first_boot_assembly}" CONTENT
".section .rodata.cody_first_boot_music,\"a\",@progbits
.balign 4
.global _binary_cody_first_boot_music_start
_binary_cody_first_boot_music_start:
.incbin \"${cody_first_boot_pcm}\"
.global _binary_cody_first_boot_music_end
_binary_cody_first_boot_music_end:
")
    set_source_files_properties("${cody_first_boot_assembly}" PROPERTIES OBJECT_DEPENDS "${cody_first_boot_pcm}")
    target_sources(${COMPONENT_LIB} PRIVATE "${cody_first_boot_assembly}")
endif()

# Embed indexed onboarding and surprise images in flash.
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    foreach(name IN ITEMS sofia button)
        set(asset "${PROJECT_DIR}/assets/cody/onboarding/generated/${name}.rgb565")
        set(assembly "${CMAKE_CURRENT_BINARY_DIR}/cody_onboarding_${name}.S")
        file(GENERATE OUTPUT "${assembly}" CONTENT
".section .rodata.cody_onboarding_${name},\"a\",@progbits
.balign 4
.global cody_onboarding_${name}_start
cody_onboarding_${name}_start:
.incbin \"${asset}\"
.global cody_onboarding_${name}_end
cody_onboarding_${name}_end:
")
        set_source_files_properties("${assembly}" PROPERTIES OBJECT_DEPENDS "${asset}")
        target_sources(${COMPONENT_LIB} PRIVATE "${assembly}")
    endforeach()
    foreach(name IN ITEMS portrait vietnam italy)
        set(asset "${PROJECT_DIR}/assets/cody/surprise/generated/${name}.indexed565")
        set(assembly "${CMAKE_CURRENT_BINARY_DIR}/cody_surprise_${name}.S")
        file(GENERATE OUTPUT "${assembly}" CONTENT
".section .rodata.cody_surprise_${name},\"a\",@progbits
.balign 4
.global cody_surprise_${name}_start
cody_surprise_${name}_start:
.incbin \"${asset}\"
.global cody_surprise_${name}_end
cody_surprise_${name}_end:
")
        set_source_files_properties("${assembly}" PROPERTIES OBJECT_DEPENDS "${asset}")
        target_sources(${COMPONENT_LIB} PRIVATE "${assembly}")
    endforeach()
endif()
