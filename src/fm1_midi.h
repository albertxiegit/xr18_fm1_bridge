#pragma once
/* USB-MIDI input from the FM-1.

   The FM-1 is a USB device; the S3 is the host. Everything above this layer works on
   plain note/CC events, so the transport can be swapped (USB host now, UART/5DIN or
   BLE MIDI later) without touching the mapping or the mixer code. */

#include <stdint.h>
#include <stddef.h>

enum Fm1EventType : uint8_t {
    FM1_EV_NOTE_ON = 0,
    FM1_EV_NOTE_OFF,
    FM1_EV_CC,
    FM1_EV_SYSEX,
};

struct Fm1Event {
    uint8_t  type;
    uint8_t  channel;   /* 0-based */
    uint8_t  number;    /* note or CC number */
    int16_t  value;     /* velocity / CC value */
};

typedef void (*Fm1EventHandler)(const Fm1Event& ev);

void        fm1_midi_begin(Fm1EventHandler handler);
void        fm1_midi_poll(void);
bool        fm1_midi_connected(void);
const char* fm1_midi_status(void);

/* SysEx to the FM-1 (display frames). Returns false when no device is mounted. */
bool        fm1_midi_send_sysex(const uint8_t* data, size_t len);
