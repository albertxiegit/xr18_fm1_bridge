#include <Arduino.h>
#include <WiFi.h>

#include "fm1_map.h"
#include "fm1_midi.h"
#include "xair_link.h"
#include "xair_model.h"
#include "xr18_config.h"

namespace {

int  g_track = 0;                 /* 0..20 */
int  g_layer = XR_LAYER_QUICK;    /* QUICK / TRACK */
int  g_subpage = 0;               /* 0 = slots 0..3, 1 = slots 4..6 */
bool g_monitor = false;           /* raw MIDI dump on the console */
uint32_t g_next_status = 0;
uint32_t g_next_display = 0;
uint32_t g_next_wifi_retry = 0;

/* ------------------------------------------------------------------ console */

void print_help() {
    Serial.println();
    Serial.println(F("[xr18-fm1] console commands"));
    Serial.println(F("  ch <1-16|aux|fx1-4|auxo1-6>  select track"));
    Serial.println(F("  layer a|b            quick / track-control layer"));
    Serial.println(F("  sub 0|1              knob sub-page"));
    Serial.println(F("  m                    toggle raw MIDI monitor"));
    Serial.println(F("  set <addr> <value>   write a float/int to the mixer"));
    Serial.println(F("  q <addr>             query one address"));
    Serial.println(F("  sync                 re-query the whole current track"));
    Serial.println(F("  st                   status"));
    Serial.println(F("  ?                    this text"));
    Serial.println();
}

void print_map() {
    Serial.printf("[xr18-fm1] track %s  base %s  layer %s  sub %d\n",
                  xr_track_label(g_track), xr_track_base(g_track),
                  g_layer == XR_LAYER_QUICK ? "QUICK" : "TRACK", g_subpage);
    for (int i = 0; i < XR_SLOTS_PER_LAYER; ++i) {
        XrSlot s;
        bool ok = xr_layer_slot(g_track, g_layer, i, &s);
        Serial.printf("  slot %d  K%d  %-12s %-8s %s%s%s\n", i,
                      1 + (i % XR18_KNOB_COUNT), s.label,
                      ok && s.addr[0] ? s.addr : "n/a",
                      (ok && s.addr2[0]) ? " + " : "",
                      (ok && s.addr2[0]) ? s.addr2 : "",
                      (i / XR18_KNOB_COUNT) ? "   (sub 1)" : "");
    }
    for (int i = 0; i < XR_PUSH_COUNT; ++i) {
        XrSlot s;
        bool ok = xr_push_slot(g_track, i, &s);
        Serial.printf("  push %d  %-9s %s\n", i, s.label, (ok && s.addr[0]) ? s.addr : "n/a");
    }
}

/* --------------------------------------------------------------- mixer glue */

void sync_track() {
    for (int i = 0; i < XR_SLOTS_PER_LAYER; ++i) {
        XrSlot s;
        if (!xr_layer_slot(g_track, g_layer, i, &s)) continue;
        if (s.addr[0])  xair_query(s.addr);
        if (s.addr2[0]) xair_query(s.addr2);
    }
    for (int i = 0; i < XR_PUSH_COUNT; ++i) {
        XrSlot s;
        if (!xr_push_slot(g_track, i, &s)) continue;
        if (s.addr[0]) xair_query(s.addr);
    }
}

void select_track(int track) {
    if (track < 0) track = 0;
    if (track >= XR_TRACK_COUNT) track = XR_TRACK_COUNT - 1;
    if (track == g_track) return;
    g_track = track;
    Serial.printf("[xr18-fm1] track -> %s (%s)\n", xr_track_label(g_track), xr_track_base(g_track));
    print_map();
    sync_track();
}

void nudge_param(int slot_index, int delta) {
    XrSlot s;
    if (!xr_layer_slot(g_track, g_layer, slot_index, &s) || !s.addr[0]) {
        Serial.printf("[xr18-fm1] slot %d has no address on %s\n", slot_index, xr_track_label(g_track));
        return;
    }
    float v;
    if (!xair_cached(s.addr, &v)) {     /* first touch after a track change */
        xair_query(s.addr);
        v = 0.5f;
    }
    v += s.step * (float)delta;
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;

    xair_set_float(s.addr, v);
    if (s.addr2[0]) xair_set_float(s.addr2, v);
    Serial.printf("[xr18-fm1] %-8s %-28s %.3f%s\n", s.label, s.addr, (double)v,
                  s.addr2[0] ? " (+mirror)" : "");
}

void toggle_switch(int index) {
    XrSlot s;
    if (!xr_push_slot(g_track, index, &s) || !s.addr[0]) {
        Serial.printf("[xr18-fm1] %s not available on %s\n", s.label, xr_track_label(g_track));
        return;
    }
    float v;
    bool known = xair_cached(s.addr, &v);
    int next = (!known || v < 0.5f) ? 1 : 0;
    xair_set_int(s.addr, next);
    if (s.addr2[0]) xair_set_int(s.addr2, next);
    Serial.printf("[xr18-fm1] %-9s %-28s -> %d%s\n", s.label, s.addr, next,
                  s.addr2[0] ? " (pair)" : "");
}

/* ------------------------------------------------------------- FM-1 display */

#if XR18_DISPLAY_SYSEX
/* F0 7D 41 02 01 <track> <layer> <sub> <valid mask> <7 values> <meter ch>
   <meter main> <flags> F7  -- everything 7-bit; a slot value is 0..127 = 0..100 %.
   The FM-1 side needs matching firmware (see README) before this is useful. */
void send_display_frame() {
    uint8_t frame[20];
    uint8_t n = 0;
    frame[n++] = 0xF0;
    frame[n++] = 0x7D;          /* non-commercial / educational manufacturer id */
    frame[n++] = 0x41;          /* FM-1 bridge product */
    frame[n++] = 0x02;          /* protocol version */
    frame[n++] = 0x01;          /* frame type: console state */
    frame[n++] = (uint8_t)g_track;
    frame[n++] = (uint8_t)g_layer;
    frame[n++] = (uint8_t)g_subpage;

    uint8_t mask = 0;
    for (int i = 0; i < XR_SLOTS_PER_LAYER; ++i) {
        XrSlot s;
        float v;
        if (xr_layer_slot(g_track, g_layer, i, &s) && s.addr[0] && xair_cached(s.addr, &v))
            mask |= (uint8_t)(1u << i);
    }
    frame[n++] = mask;
    for (int i = 0; i < XR_SLOTS_PER_LAYER; ++i) {
        XrSlot s;
        float v = 0.0f;
        if (xr_layer_slot(g_track, g_layer, i, &s) && s.addr[0]) xair_cached(s.addr, &v);
        int scaled = (int)(v * 127.0f + 0.5f);
        if (scaled < 0) scaled = 0;
        if (scaled > 127) scaled = 127;
        frame[n++] = (uint8_t)scaled;
    }
    int ch_db = (int)(xair_meter_db(g_track) + 128.0f);
    if (ch_db < 0) ch_db = 0;
    if (ch_db > 127) ch_db = 127;
    int main_db = (int)(xair_meter_db(36) + 128.0f);
    if (main_db < 0) main_db = 0;
    if (main_db > 127) main_db = 127;
    frame[n++] = (uint8_t)ch_db;
    frame[n++] = (uint8_t)main_db;
    frame[n++] = xair_clip() ? 0x01 : 0x00;
    frame[n++] = 0xF7;
    fm1_midi_send_sysex(frame, n);
}
#endif

/* --------------------------------------------------------------- FM-1 input */

void on_fm1_event(const Fm1Event& ev) {
    const char* kind = "?";
    switch (ev.type) {
        case FM1_EV_NOTE_ON:  kind = "note on "; break;
        case FM1_EV_NOTE_OFF: kind = "note off"; break;
        case FM1_EV_CC:       kind = "cc      "; break;
        case FM1_EV_SYSEX:    kind = "sysex   "; break;
    }
    if (g_monitor)
        Serial.printf("ev %s ch %2d num %3d val %3d\n", kind, ev.channel + 1, ev.number, ev.value);

    Fm1Action act;
    if (!fm1_map_event(ev, &act)) return;
    if (g_monitor) Serial.printf("   -> %s %d %d\n", fm1_action_name(act.type), act.index, act.value);

    switch (act.type) {
        case FM1_ACT_TRACK_NEXT:    select_track(g_track + 1); break;
        case FM1_ACT_TRACK_PREV:    select_track(g_track - 1); break;
        case FM1_ACT_LAYER_TOGGLE:
            g_layer = (g_layer == XR_LAYER_QUICK) ? XR_LAYER_TRACK : XR_LAYER_QUICK;
            print_map();
            sync_track();
            break;
        case FM1_ACT_SUBPAGE_TOGGLE:
            g_subpage ^= 1;
            print_map();
            sync_track();
            break;
        case FM1_ACT_KNOB:
            nudge_param(g_subpage * XR18_KNOB_COUNT + act.index, act.value);
            break;
        case FM1_ACT_PUSH: {
            int idx = g_subpage * XR18_KNOB_COUNT + act.index;
            if (idx < XR_PUSH_COUNT) toggle_switch(idx);
            break;
        }
        case FM1_ACT_TOGGLE:
            toggle_switch(act.index);
            break;
        case FM1_ACT_RESYNC:
            sync_track();
            break;
        case FM1_ACT_MASTER: {
            /* Absolute potentiometer: CC 0..127 maps linearly to 0.0..1.0. */
            float v = act.value / 127.0f;
            if (v < 0.0f) v = 0.0f;
            if (v > 1.0f) v = 1.0f;
            xair_set_float("/lr/mix/fader", v);
            Serial.printf("[xr18-fm1] MASTER LR %-20s %.3f\n", "/lr/mix/fader", (double)v);
            break;
        }
        default:
            break;
    }
}

/* --------------------------------------------------------------------- wifi */

void wifi_connect() {
    if (WiFi.status() == WL_CONNECTED) return;
    Serial.printf("[xr18-fm1] wifi: joining \"%s\"\n", XR18_WIFI_SSID);
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);          /* saves ~30 ms per OSC exchange */
    WiFi.begin(XR18_WIFI_SSID, XR18_WIFI_PASS);

    uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
        delay(200);
    }
    if (WiFi.status() == WL_CONNECTED) {
        Serial.printf("[xr18-fm1] wifi: %s  rssi %d dBm\n",
                      WiFi.localIP().toString().c_str(), WiFi.RSSI());
        xair_request_resubscribe();
    } else {
        Serial.println(F("[xr18-fm1] wifi: not connected, retrying in 5 s"));
        g_next_wifi_retry = millis() + 5000;
    }
}

/* -------------------------------------------------------------- serial CLI */

void serial_cli() {
    static char line[160];
    static size_t len = 0;

    while (Serial.available()) {
        char c = (char)Serial.read();
        if (c == '\r') continue;
        if (c != '\n') {
            if (len < sizeof line - 1) line[len++] = c;
            continue;
        }
        line[len] = '\0';
        len = 0;

        char* cmd = strtok(line, " \t");
        if (!cmd) continue;
        if (!strcmp(cmd, "?")) {
            print_help();
        } else if (!strcmp(cmd, "m")) {
            g_monitor = !g_monitor;
            Serial.printf("[xr18-fm1] monitor %s\n", g_monitor ? "on" : "off");
        } else if (!strcmp(cmd, "sync")) {
            sync_track();
            Serial.println(F("[xr18-fm1] re-queried current track"));
        } else if (!strcmp(cmd, "ch")) {
            char* arg = strtok(nullptr, " \t");
            if (!arg) { Serial.println(F("usage: ch <1-16|aux|fx1-4|auxo1-6>")); continue; }
            if (!strcmp(arg, "aux")) { select_track(XR_TRACK_AUX); continue; }
            if (!strncmp(arg, "auxo", 4) || !strncmp(arg, "ao", 2)) {
                int n = atoi(arg + ((arg[0] == 'a' && arg[1] == 'u') ? 4 : 2));
                if (n >= 1 && n <= 6) select_track(XR_TRACK_AUXOUT1 + n - 1);
                else Serial.println(F("usage: ch auxo1..6"));
                continue;
            }
            if (!strncmp(arg, "fx", 2)) {
                int n = atoi(arg + 2);
                if (n >= 1 && n <= 4) select_track(XR_TRACK_FX1 + n - 1);
                else Serial.println(F("usage: ch fx1..fx4"));
                continue;
            }
            int n = atoi(arg);
            if (n >= 1 && n <= 16) select_track(n - 1);
            else Serial.println(F("usage: ch 1..16"));
        } else if (!strcmp(cmd, "layer")) {
            char* arg = strtok(nullptr, " \t");
            if (arg && (!strcmp(arg, "a") || !strcmp(arg, "b"))) {
                g_layer = (arg[0] == 'a') ? XR_LAYER_QUICK : XR_LAYER_TRACK;
                print_map();
                sync_track();
            } else {
                Serial.println(F("usage: layer a|b"));
            }
        } else if (!strcmp(cmd, "sub")) {
            char* arg = strtok(nullptr, " \t");
            if (arg) {
                g_subpage = atoi(arg) ? 1 : 0;
                print_map();
                sync_track();
            }
        } else if (!strcmp(cmd, "set")) {
            char* addr = strtok(nullptr, " \t");
            char* val = strtok(nullptr, " \t");
            if (!addr || !val) { Serial.println(F("usage: set <addr> <value>")); continue; }
            float v = (float)atof(val);
            bool ok = xair_set_float(addr, v);
            Serial.printf("[xr18-fm1] set %s = %.3f %s\n", addr, (double)v, ok ? "sent" : "FAILED");
        } else if (!strcmp(cmd, "q")) {
            char* addr = strtok(nullptr, " \t");
            if (!addr) { Serial.println(F("usage: q <addr>")); continue; }
            xair_query(addr);
        } else if (!strcmp(cmd, "st")) {
            Serial.printf("[xr18-fm1] wifi %s  ip %s  rssi %d\n",
                          WiFi.status() == WL_CONNECTED ? "up" : "DOWN",
                          WiFi.localIP().toString().c_str(), WiFi.RSSI());
            Serial.printf("[xr18-fm1] mixer %s:%u  rx %u pkts  last %u ms ago  meters %s\n",
                          XR18_HOST, (unsigned)XR18_PORT, (unsigned)xair_rx_count(),
                          (unsigned)(millis() - xair_last_rx_ms()),
                          xair_meter_live() ? "live" : "silent");
            Serial.printf("[xr18-fm1] usb %s  track %s  layer %s  sub %d\n",
                          fm1_midi_status(), xr_track_label(g_track),
                          g_layer == XR_LAYER_QUICK ? "QUICK" : "TRACK", g_subpage);
            for (int i = 0; i < XR_SLOTS_PER_LAYER; ++i) {
                XrSlot s;
                float v = 0.0f;
                if (!xr_layer_slot(g_track, g_layer, i, &s) || !s.addr[0]) continue;
                bool known = xair_cached(s.addr, &v);
                Serial.printf("   %-12s %-28s %s\n", s.label, s.addr,
                              known ? String(v, 3).c_str() : "(unknown)");
            }
            Serial.printf("   %-12s %-28s %6.1f dB\n", "meter ch", "", (double)xair_meter_db(g_track));
            Serial.printf("   %-12s %-28s %6.1f dB\n", "meter LR", "", (double)xair_meter_db(36));
        } else {
            Serial.printf("[xr18-fm1] unknown command '%s', try ?\n", cmd);
        }
    }
}

}  // namespace

void setup() {
    Serial.begin(XR18_SERIAL_BAUD);
    delay(200);
    Serial.println();
    Serial.println(F("[xr18-fm1] FM-1 -> ESP32-S3 -> XR18 OSC bridge"));
    Serial.printf("[xr18-fm1] build %s %s\n", __DATE__, __TIME__);

    fm1_midi_begin(on_fm1_event);

    wifi_connect();
    if (WiFi.status() == WL_CONNECTED) {
        if (!xair_begin(XR18_HOST, XR18_PORT))
            Serial.println(F("[xr18-fm1] osc: could not open the local UDP socket"));
    }

    print_help();
    print_map();
    sync_track();
}

void loop() {
    if (WiFi.status() != WL_CONNECTED) {
        if ((int32_t)(millis() - g_next_wifi_retry) >= 0) wifi_connect();
    } else {
        xair_service(millis());
    }

    xair_poll();
    fm1_midi_poll();
    serial_cli();

#if XR18_DISPLAY_SYSEX
    if ((int32_t)(millis() - g_next_display) >= 0) {
        g_next_display = millis() + 100;
        send_display_frame();
    }
#endif

    if ((int32_t)(millis() - g_next_status) >= 0) {
        g_next_status = millis() + 5000;
        if (WiFi.status() == WL_CONNECTED)
            Serial.printf("[xr18-fm1] ch %s  %s  in %.1f dB  rx %u  usb %s\n",
                          xr_track_label(g_track),
                          g_layer == XR_LAYER_QUICK ? "QUICK" : "TRACK",
                          (double)xair_meter_db(g_track), (unsigned)xair_rx_count(),
                          fm1_midi_status());
    }
}
