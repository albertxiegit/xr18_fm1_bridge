#pragma once
/* OSC link to the XR18 over the network (native OSC, port 10024).

   Two things keep this simple and reliable:
     * /xremote has to be re-sent every ~8 s or the mixer forgets the client and
       stops pushing changes; both the keepalive and the meter subscription ride on
       the same timer.
     * The mixer answers a bare address with its current value, so a track change
       just fires a handful of queries and the cache fills itself in. */

#include <stdint.h>
#include <stddef.h>

bool xair_begin(const char* ip, uint16_t port);
void xair_poll(void);                       /* drain the socket; call often */
void xair_service(uint32_t now_ms);         /* keepalive + meter subscription */
void xair_request_resubscribe(void);

bool xair_set_float(const char* addr, float value);
bool xair_set_int(const char* addr, int32_t value);
bool xair_query(const char* addr);

/* Last value the mixer reported (or that we wrote). */
bool xair_cached(const char* addr, float* value);
void xair_cache_put(const char* addr, float value);

/* Meter frame, /meters/1. index 0..15 = CH01..CH16, 36/37 = Main LR. */
float xair_meter_db(int index);
bool  xair_meter_live(void);
bool  xair_clip(void);

uint32_t xair_rx_count(void);
uint32_t xair_last_rx_ms(void);
