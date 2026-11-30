#include "xair_link.h"

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>

#include <string.h>

#include "osc_wire.h"
#include "xr18_config.h"

namespace {

WiFiUDP  s_udp;
IPAddress s_host;
uint16_t  s_port = XR18_PORT;

bool      s_socket_open = false;
bool      s_need_subscribe = true;
uint32_t  s_next_keepalive = 0;
uint32_t  s_rx_count = 0;
uint32_t  s_last_rx_ms = 0;
uint32_t  s_stamp = 0;

constexpr int kCacheSize = 48;
struct CacheEntry {
    char     addr[44];
    float    value;
    bool     used;
    uint32_t stamp;
};
CacheEntry s_cache[kCacheSize];

constexpr int kMeterMax = 64;
int16_t   s_meter[kMeterMax];
int       s_meter_count = 0;
uint32_t  s_meter_ms = 0;
uint32_t  s_clip_until = 0;

constexpr int kMeterChannels = 16;
constexpr int kMeterMain = 36;
constexpr uint32_t kClipHoldMs = 1500;

OscMsg s_msg;
uint8_t s_rx[1024];

CacheEntry* find_entry(const char* addr, bool create) {
    CacheEntry* free_slot = nullptr;
    CacheEntry* oldest = nullptr;
    for (int i = 0; i < kCacheSize; ++i) {
        CacheEntry& e = s_cache[i];
        if (e.used && strcmp(e.addr, addr) == 0) return &e;
        if (!e.used && !free_slot) free_slot = &e;
        if (e.used && (!oldest || e.stamp < oldest->stamp)) oldest = &e;
    }
    if (!create) return nullptr;
    CacheEntry* dst = free_slot ? free_slot : oldest;
    if (!dst) return nullptr;
    memset(dst, 0, sizeof *dst);
    strncpy(dst->addr, addr, sizeof(dst->addr) - 1);
    dst->used = true;
    dst->value = 0.0f;
    dst->stamp = 0;                 /* deliberately "ancient" so it is replaced first */
    return dst;
}

bool send_msg() {
    size_t len = 0;
    const uint8_t* pkt = osc_finish(&s_msg, &len);
    if (!pkt || !s_socket_open) return false;
    s_udp.beginPacket(s_host, s_port);
    s_udp.write(pkt, len);
    return s_udp.endPacket() == 1;
}

void subscribe() {
    osc_begin(&s_msg, "/xremote");
    send_msg();

    osc_begin(&s_msg, "/meters");
    osc_add_string(&s_msg, "/meters/1");
    send_msg();

    s_need_subscribe = false;
    s_next_keepalive = millis() + XR18_XREMOTE_MS;
}

void handle_meter_blob(const OscArg& arg) {
    if (!arg.b || arg.b_len < 4) return;
    int32_t count = (int32_t)((uint32_t)arg.b[0] | ((uint32_t)arg.b[1] << 8) |
                              ((uint32_t)arg.b[2] << 16) | ((uint32_t)arg.b[3] << 24));
    if (count <= 0) return;
    if ((uint32_t)count * 2u + 4u > arg.b_len) return;
    if (count > kMeterMax) count = kMeterMax;

    for (int i = 0; i < count; ++i) {
        const uint8_t* p = arg.b + 4 + i * 2;
        s_meter[i] = (int16_t)(uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
    }
    for (int i = count; i < kMeterMax; ++i) s_meter[i] = -32768;
    s_meter_count = count;
    s_meter_ms = millis();

    bool clip = false;
    for (int i = 0; i < kMeterChannels && i < count; ++i)
        if (s_meter[i] >= 0) clip = true;
    if (kMeterMain < count && s_meter[kMeterMain] >= 0) clip = true;
    if (clip) s_clip_until = s_meter_ms + kClipHoldMs;
}

void handle_packet(const uint8_t* pkt, size_t len) {
    const char* addr = nullptr;
    OscArg args[OSC_MAX_ARGS];
    int n = 0;
    if (!osc_parse(pkt, len, &addr, args, OSC_MAX_ARGS, &n)) return;

    if (strcmp(addr, "/meters/1") == 0) {
        if (n >= 1) handle_meter_blob(args[0]);
        return;
    }
    if (n < 1) return;

    float value = 0.0f;
    if (args[0].type == 'f')      value = args[0].f;
    else if (args[0].type == 'i') value = (float)args[0].i;
    else                          return;

    CacheEntry* e = find_entry(addr, true);
    if (!e) return;
    e->value = value;
    e->stamp = ++s_stamp;         /* monotonic-ish, only used for LRU ordering */
}

}  // namespace

bool xair_begin(const char* ip, uint16_t port) {
    s_host.fromString(ip);
    s_port = port;
    s_socket_open = s_udp.begin(0) == 1;
    s_need_subscribe = true;
    memset(s_cache, 0, sizeof s_cache);
    s_meter_count = 0;
    s_meter_ms = 0;
    s_clip_until = 0;
    s_rx_count = 0;
    return s_socket_open;
}

void xair_request_resubscribe(void) { s_need_subscribe = true; }

void xair_service(uint32_t now_ms) {
    if (!s_socket_open) {
        s_socket_open = s_udp.begin(0) == 1;
        if (!s_socket_open) return;
        s_need_subscribe = true;
    }
    if (s_need_subscribe) {
        subscribe();
        return;
    }
    if ((int32_t)(now_ms - s_next_keepalive) >= 0) subscribe();
}

void xair_poll(void) {
    if (!s_socket_open) return;
    for (int guard = 0; guard < 16; ++guard) {
        int size = s_udp.parsePacket();
        if (size <= 0) return;
        if (size > (int)sizeof s_rx) {
            s_udp.flush();
            continue;
        }
        int got = s_udp.read(s_rx, sizeof s_rx);
        if (got <= 0) return;
        s_last_rx_ms = millis();
        handle_packet(s_rx, (size_t)got);
    }
}

bool xair_set_float(const char* addr, float value) {
    osc_begin(&s_msg, addr);
    osc_add_float(&s_msg, value);
    bool ok = send_msg();
    if (ok) xair_cache_put(addr, value);
    return ok;
}

bool xair_set_int(const char* addr, int32_t value) {
    osc_begin(&s_msg, addr);
    osc_add_int(&s_msg, value);
    bool ok = send_msg();
    if (ok) xair_cache_put(addr, (float)value);
    return ok;
}

bool xair_query(const char* addr) {
    osc_begin(&s_msg, addr);
    return send_msg();
}

bool xair_cached(const char* addr, float* value) {
    CacheEntry* e = find_entry(addr, false);
    if (!e) return false;
    if (value) *value = e->value;
    return true;
}

void xair_cache_put(const char* addr, float value) {
    CacheEntry* e = find_entry(addr, true);
    if (!e) return;
    e->value = value;
    e->stamp = ++s_stamp;
}

float xair_meter_db(int index) {
    if (index < 0 || index >= s_meter_count) return -128.0f;
    return s_meter[index] / 256.0f;
}

bool xair_meter_live(void) {
    return s_meter_count > 0 && (millis() - s_meter_ms) < 3000;
}

bool xair_clip(void) { return (int32_t)(millis() - s_clip_until) < 0; }

uint32_t xair_rx_count(void) { return s_rx_count; }
uint32_t xair_last_rx_ms(void) { return s_last_rx_ms; }
