#pragma once
/* Compile-time defaults for the FM-1 -> ESP32-S3 -> XR18 controller.

   Anything you want to keep out of git goes in `xr18_config_local.h` (next to this
   file, already in .gitignore); every macro below is guarded with #ifndef so the
   local file wins. A minimal local file looks like:

       #define XR18_WIFI_SSID "XR18-xx-xx-xx"
       #define XR18_WIFI_PASS "12345678"
       #define XR18_HOST      "192.168.1.100"
*/

#if __has_include("xr18_config_local.h")
#include "xr18_config_local.h"
#endif

/* ---- WLAN ---------------------------------------------------------------- */
/* Join an access point that is on the same L2 as the mixer. Do NOT use the mixer's
   own AP for anything you depend on: while the ESP32 talks to the XR18's built-in AP
   the distance is limited, and the mixer's AP drops the connection when it is busy.
   A small external router/AP next to the mixer is the stable setup. */
#ifndef XR18_WIFI_SSID
#define XR18_WIFI_SSID "YOUR_SSID"
#endif
#ifndef XR18_WIFI_PASS
#define XR18_WIFI_PASS "YOUR_PASSWORD"
#endif

/* ---- Mixer --------------------------------------------------------------- */
#ifndef XR18_HOST
#define XR18_HOST "192.168.1.100"
#endif
#ifndef XR18_PORT
#define XR18_PORT 10024
#endif

/* XR18 drops an OSC client from its push list after ~10 s without /xremote.
   8 s keeps a comfortable margin (same value the PC bridge uses). */
#ifndef XR18_XREMOTE_MS
#define XR18_XREMOTE_MS 8000
#endif

/* ---- Panel --------------------------------------------------------------- */
/* FM-1 exposes 4 endless knobs (K1..K4) + its key matrix, so the 7-parameter
   X-Touch pages are split over sub-pages: 4 + 3. */
#ifndef XR18_KNOB_COUNT
#define XR18_KNOB_COUNT 4
#endif

/* Set to 1 once FM-1-side firmware understands the display SysEx frames
   (F0 7D 41 02 ...). Stock FM-1 firmware ignores them. */
#ifndef XR18_DISPLAY_SYSEX
#define XR18_DISPLAY_SYSEX 0
#endif

/* Console baud on the CP2102 ("UART") connector. */
#ifndef XR18_SERIAL_BAUD
#define XR18_SERIAL_BAUD 115200
#endif
