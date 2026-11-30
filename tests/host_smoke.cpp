/* Host-side regression test for the hardware-independent parts of the bridge.
 *
 *   zig c++ -std=c++17 -Isrc -Iinclude tests/host_smoke.cpp \
 *       src/osc_wire.cpp src/xair_model.cpp src/fm1_map.cpp -o host_smoke.exe
 *   ./host_smoke.exe
 *
 * Keeps the OSC wire format, the XR18 address quirks and the FM-1 panel contract
 * checkable without a board, a mixer, or the ESP32 toolchain.
 */

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "fm1_map.h"
#include "osc_wire.h"
#include "xair_model.h"

static int g_failures = 0;

static void check(bool ok, const char* what) {
    std::printf("%-52s %s\n", what, ok ? "OK" : "FAIL");
    if (!ok) ++g_failures;
}

int main() {
    /* --- OSC codec ------------------------------------------------------- */
    OscMsg m;
    size_t len = 0;
    osc_begin(&m, "/xremote");
    const uint8_t* p = osc_finish(&m, &len);
    check(p && len == 16, "/xremote datagram is 16 bytes");
    check(p && std::memcmp(p, "/xremote\0\0\0\0,\0\0\0", 16) == 0, "/xremote byte layout");

    osc_begin(&m, "/ch/01/mix/fader");
    osc_add_float(&m, 0.5f);
    p = osc_finish(&m, &len);
    const char* addr = nullptr;
    OscArg args[OSC_MAX_ARGS];
    int n = 0;
    check(osc_parse(p, len, &addr, args, OSC_MAX_ARGS, &n), "parse ,f message");
    check(std::strcmp(addr, "/ch/01/mix/fader") == 0, "round-trip address");
    check(n == 1 && args[0].type == 'f' && std::fabs(args[0].f - 0.5f) < 1e-6f,
          "round-trip float value");
    /* 16-byte address including its padding, then a 4-byte type tag */
    check(p[20] == ',' && p[21] == 'f' && p[22] == 0 && p[23] == 0,
          "type tag padded to 4 bytes");

    osc_begin(&m, "/meters");
    osc_add_string(&m, "/meters/1");
    p = osc_finish(&m, &len);
    check(osc_parse(p, len, &addr, args, OSC_MAX_ARGS, &n) && n == 1 && args[0].type == 's',
          "parse ,s message");
    check(std::strcmp(args[0].s, "/meters/1") == 0, "round-trip string arg");

    osc_begin(&m, "/meters");
    osc_add_int(&m, 7);
    osc_add_float(&m, -0.25f);
    p = osc_finish(&m, &len);
    check(osc_parse(p, len, &addr, args, OSC_MAX_ARGS, &n) && n == 2 &&
          args[0].type == 'i' && args[0].i == 7 &&
          args[1].type == 'f' && std::fabs(args[1].f + 0.25f) < 1e-6f,
          "mixed ,if message");

    /* XR18 meter blob: int32 LE count followed by int16 LE values. */
    uint8_t dg[32] = {};
    std::memcpy(dg, "/meters/1", 10);
    std::memcpy(dg + 12, ",b\0\0", 4);
    dg[19] = 8;                                  /* blob size, big-endian */
    dg[20] = 2; dg[21] = 0; dg[22] = 0; dg[23] = 0;   /* count = 2, little-endian */
    dg[24] = 0; dg[25] = 0xFC;                   /* -1024 raw = -4 dB */
    dg[26] = 0; dg[27] = 0;                      /* 0 raw = 0 dBFS (clip) */
    check(osc_parse(dg, 28, &addr, args, OSC_MAX_ARGS, &n) && n == 1 && args[0].type == 'b',
          "parse meter blob");
    int32_t count = (int32_t)((uint32_t)args[0].b[0] | ((uint32_t)args[0].b[1] << 8) |
                              ((uint32_t)args[0].b[2] << 16) | ((uint32_t)args[0].b[3] << 24));
    int16_t v0 = (int16_t)((uint16_t)args[0].b[4] | ((uint16_t)args[0].b[5] << 8));
    int16_t v1 = (int16_t)((uint16_t)args[0].b[6] | ((uint16_t)args[0].b[7] << 8));
    check(count == 2 && v0 == -1024 && v1 == 0, "decode XR18 meter values");
    check(!osc_parse((const uint8_t*)"garbage", 7, &addr, args, OSC_MAX_ARGS, &n),
          "reject non-OSC data");

    /* --- track / parameter model ----------------------------------------- */
    check(std::strcmp(xr_track_label(0), "CH 01") == 0, "track 0 label");
    check(std::strcmp(xr_track_label(15), "CH 16") == 0, "track 15 label");
    check(std::strcmp(xr_track_label(16), "AUX") == 0, "track 16 label");
    check(std::strcmp(xr_track_label(20), "FX SEND 4") == 0, "track 20 label");
    check(std::strcmp(xr_track_base(16), "/rtn/aux") == 0, "AUX base address");
    check(std::strcmp(xr_track_base(17), "/fxsend/1") == 0, "FX1 base address");

    XrSlot s;
    check(xr_layer_slot(0, XR_LAYER_QUICK, 0, &s) &&
          std::strcmp(s.addr, "/ch/01/mix/fader") == 0, "CH01 fader address");
    check(xr_layer_slot(0, XR_LAYER_QUICK, 1, &s) &&
          std::strcmp(s.addr, "/headamp/01/gain") == 0, "CH01 gain uses /headamp");
    check(xr_layer_slot(15, XR_LAYER_QUICK, 6, &s) &&
          std::strcmp(s.addr, "/ch/16/mix/pan") == 0, "CH16 pan address");
    check(!xr_layer_slot(16, XR_LAYER_QUICK, 1, &s) && s.addr[0] == 0,
          "AUX has no headamp gain");
    check(xr_layer_slot(0, XR_LAYER_TRACK, 2, &s) &&
          std::strcmp(s.addr, "/ch/01/mix/07/level") == 0, "FX send 1 is mixbus 07");
    check(xr_layer_slot(0, XR_LAYER_TRACK, 5, &s) &&
          std::strcmp(s.addr, "/ch/01/mix/10/level") == 0, "FX send 4 is mixbus 10");
    check(xr_layer_slot(0, XR_LAYER_TRACK, 6, &s) &&
          std::strcmp(s.addr, "/ch/01/mix/01/level") == 0 &&
          std::strcmp(s.addr2, "/ch/01/mix/02/level") == 0, "AUX send 1+2 mirrors two addresses");
    check(xr_push_slot(0, 1, &s) &&
          std::strcmp(s.addr, "/-stat/solosw/01") == 0, "solo uses /-stat/solosw");
    check(xr_push_slot(0, 6, &s) &&
          std::strcmp(s.addr, "/headamp/01/phantom") == 0, "48V address");
    check(!xr_push_slot(16, 6, &s), "AUX has no 48V");

    /* --- AUX output strips, paired 1+2 / 3+4 / 5+6 ----------------------- */
    check(std::strcmp(xr_track_label(21), "AUX OUT 1") == 0, "AUX OUT 1 label");
    check(std::strcmp(xr_track_label(26), "AUX OUT 6") == 0, "AUX OUT 6 label");
    check(std::strcmp(xr_track_base(20), "/fxsend/4") == 0, "FX4 base unchanged");
    check(std::strcmp(xr_track_base(21), "/bus/1") == 0, "AUX OUT 1 base is /bus/1");
    check(std::strcmp(xr_track_base(26), "/bus/6") == 0, "AUX OUT 6 base is /bus/6");
    check(xr_layer_slot(21, XR_LAYER_QUICK, 0, &s) &&
          std::strcmp(s.addr, "/bus/1/mix/fader") == 0 &&
          std::strcmp(s.addr2, "/bus/2/mix/fader") == 0, "AUX OUT 1+2 fader pair");
    check(xr_layer_slot(22, XR_LAYER_QUICK, 0, &s) &&
          std::strcmp(s.addr, "/bus/2/mix/fader") == 0 &&
          std::strcmp(s.addr2, "/bus/1/mix/fader") == 0, "selecting AUX OUT 2 links back to 1");
    check(xr_layer_slot(23, XR_LAYER_QUICK, 0, &s) &&
          std::strcmp(s.addr, "/bus/3/mix/fader") == 0 &&
          std::strcmp(s.addr2, "/bus/4/mix/fader") == 0, "AUX OUT 3+4 fader pair");
    check(xr_layer_slot(25, XR_LAYER_QUICK, 0, &s) &&
          std::strcmp(s.addr, "/bus/5/mix/fader") == 0 &&
          std::strcmp(s.addr2, "/bus/6/mix/fader") == 0, "AUX OUT 5+6 fader pair");
    check(xr_layer_slot(21, XR_LAYER_QUICK, 6, &s) &&
          std::strcmp(s.addr, "/bus/1/mix/pan") == 0 &&
          std::strcmp(s.addr2, "/bus/2/mix/pan") == 0, "AUX OUT pair pan");
    check(!xr_layer_slot(21, XR_LAYER_QUICK, 1, &s), "AUX OUT has no input gain");
    check(!xr_layer_slot(21, XR_LAYER_TRACK, 0, &s), "AUX OUT has no gate threshold");
    check(xr_push_slot(21, 0, &s) &&
          std::strcmp(s.addr, "/bus/1/mix/on") == 0 &&
          std::strcmp(s.addr2, "/bus/2/mix/on") == 0, "AUX OUT pair mute");
    check(!xr_push_slot(21, 6, &s), "AUX OUT has no 48V");

    /* --- FM-1 MIDI -> action mapping ------------------------------------- */
    Fm1Action a;
    Fm1Event ev = {};
    ev.type = FM1_EV_CC; ev.number = 20; ev.value = 65;
    check(fm1_map_event(ev, &a) && a.type == FM1_ACT_KNOB && a.index == 0 && a.value == -1,
          "CC20 65 -> knob 1, -1 detent");
    ev.value = 3;
    check(fm1_map_event(ev, &a) && a.value == 3, "CC20 3 -> +3 detents");
    ev.value = 64;
    check(!fm1_map_event(ev, &a), "CC20 64 -> no movement");
    ev.type = FM1_EV_NOTE_ON; ev.number = 52; ev.value = 127;
    check(fm1_map_event(ev, &a) && a.type == FM1_ACT_TOGGLE && a.index == 0,
          "note 52 -> MUTE toggle");
    ev.value = 0;
    check(!fm1_map_event(ev, &a), "note-on velocity 0 ignored");

    /* Master volume: absolute CC7 on channel 16 only; groove tracks use 0..9. */
    ev = {};
    ev.type = FM1_EV_CC; ev.number = 7; ev.channel = 15; ev.value = 96;
    check(fm1_map_event(ev, &a) && a.type == FM1_ACT_MASTER && a.value == 96,
          "CC7 ch16 -> master LR value 96");
    ev.channel = 0;
    check(!fm1_map_event(ev, &a), "CC7 on other channels ignored");

    std::printf("%d failure(s)\n", g_failures);
    return g_failures ? 1 : 0;
}
