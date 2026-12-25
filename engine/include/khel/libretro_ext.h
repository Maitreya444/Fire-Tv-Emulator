// libretro_ext.h — the libretro API header plus the few newer constants we use.
//
// third_party/libretro/libretro.h is the official MIT-licensed header from 2015.
// The values below were added to libretro later and are part of its stable ABI.
// If you replace the header with a newer copy, these #ifndef guards keep working.
#pragma once

#include "libretro.h"

// Newer headers define these; the 2015 one doesn't. Cores use the platform's
// default C calling convention, so an empty RETRO_CALLCONV is correct.
#ifndef RETRO_CALLCONV
#define RETRO_CALLCONV
#endif
#ifndef RETRO_API
#if defined(_WIN32)
#define RETRO_API __declspec(dllexport)
#else
#define RETRO_API __attribute__((visibility("default")))
#endif
#endif

// Lets a core skip drawing or mixing on frames whose output we throw away (run-ahead).
#ifndef RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE
#define RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE (47 | RETRO_ENVIRONMENT_EXPERIMENTAL)
#endif

// Lets a core ask for all buttons of a port in one call instead of 16.
#ifndef RETRO_ENVIRONMENT_GET_INPUT_BITMASKS
#define RETRO_ENVIRONMENT_GET_INPUT_BITMASKS (51 | RETRO_ENVIRONMENT_EXPERIMENTAL)
#endif
#ifndef RETRO_DEVICE_ID_JOYPAD_MASK
#define RETRO_DEVICE_ID_JOYPAD_MASK 256
#endif

// We answer 0, which tells cores to use the original RETRO_ENVIRONMENT_SET_VARIABLES.
#ifndef RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION
#define RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION 52
#endif
