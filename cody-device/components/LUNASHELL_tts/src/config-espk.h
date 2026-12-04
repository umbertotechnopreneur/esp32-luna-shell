/* VBWR B
 *
 * Project: ESP32 Luna Shell
 * Repository: https://github.com/umbertotechnopreneur/esp32-luna-shell
 * Creator: Umberto Giacobbi | https://umbertogiacobbi.biz
 *
 * VibeWare: Human intent, AI execution, and plenty of tokens
 * Manifesto: https://umbertogiacobbi.biz/vibeware/manifesto
 *
 * Modified with AI: OpenAI Codex; added VibeWare branding on 2026-10-10.
 * Human guidance: Umberto Giacobbi; requested VibeWare branding.
 *
 * Copyright (c) 2026 Umberto Giacobbi
 *
 * VBWR E */

#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#if defined(CODY_HOST_SIMULATOR) && defined(_WIN32)
#include "CODY_host_espeak_compat.h"
#else
#include <unistd.h>
#include <endian.h>
#endif
#include <errno.h>
#include "asset_registry.h"
#include "mem_alloc.h"
#define PACKAGE_VERSION "1.52-dev"
#define PACKAGE_STRING "eSpeak NG 1.52-dev"
#define VERSION "1.52-dev"
#define ESPEAKNG_DEFAULT_VOICE "en"
#define PATH_ESPEAK_DATA "/luna-tts/espeak-ng-data"
#define USE_ASYNC 0
#define USE_LIBPCAUDIO 0
#define USE_MBROLA 0
#define USE_KLATT 0
#define USE_LIBSONIC 0
// Desktop dictionary tracing depends on the excluded runtime dictionary compiler.
#define LUNASHELL_ESPEAK_DICTIONARY_TRACE 0
#define ESPEAK_HEAP_HACK 1
// Use a bounded large worker stack instead of assert-based transient heap hacks.
#define ESPEAK_STACK_HACK 0
#define STACK_T
#define ESPEAK_ARDUINO_POSIX_FS 0
#define HAVE_ENDIAN_H 1
#define HAVE_GETOPT_H 0
#define HAVE_MKSTEMP 0
#define HAVE_INTTYPES_H 1
#define HAVE_WCHAR_H 1
#define HAVE_WCTYPE_H 1
#define fopen luna_espeak_fopen
#define fclose luna_espeak_fclose
#define strdup luna_espeak_strdup
#define ESPEAK_LOGGING 1
#define ESPK_LOG(...) printf(__VA_ARGS__)
