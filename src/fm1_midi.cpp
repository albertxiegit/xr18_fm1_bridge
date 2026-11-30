#include "fm1_midi.h"

#include "xr18_config.h"

#if !defined(XR18_NO_USB_HOST) && defined(ARDUINO)
#define FM1_MIDI_AVAILABLE 1
#include <ESP32_Host_MIDI.h>
#include <MIDIHandler.h>
#include <USBConnection.h>
#else
#define FM1_MIDI_AVAILABLE 0
#endif

namespace {

Fm1EventHandler s_handler = nullptr;
int64_t         s_last_event_index = -1;
int64_t         s_last_sysex_index = -1;
const char*     s_status = "not started";

#if FM1_MIDI_AVAILABLE
USBConnection s_usb;
#endif

}  // namespace

void fm1_midi_begin(Fm1EventHandler handler) {
    s_handler = handler;

#if FM1_MIDI_AVAILABLE
    /* USBConnection runs the USB host event task on core 0; begin() before
       addTransport() is what the library requires. */
    if (!s_usb.begin()) {
        s_status = "usb host init failed";
        return;
    }
    midiHandler.addTransport(&s_usb);
    midiHandler.begin();
    s_status = "searching for FM-1";
#else
    s_status = "usb host compiled out";
#endif
}

void fm1_midi_poll(void) {
#if FM1_MIDI_AVAILABLE
    /* task() pumps every registered transport and parses the raw bytes into
       MIDIEventData. The queue is a deque that the handler trims on its own, so
       events are consumed by index rather than by clearing it, which keeps a
       burst from being dropped mid-iteration. */
    midiHandler.task();

    s_status = s_usb.isConnected() ? "FM-1 mounted" : "no device";

    for (const MIDIEventData& ev : midiHandler.getQueue()) {
        if (ev.index <= s_last_event_index) continue;
        s_last_event_index = ev.index;

        Fm1Event out = {};
        out.channel = ev.channel0;
        switch (ev.statusCode) {
            case MIDI_NOTE_ON:
                /* velocity 0 is the canonical note-off; the mapping table only
                   acts on real presses, so keep the distinction honest. */
                out.type = ev.velocity7 ? FM1_EV_NOTE_ON : FM1_EV_NOTE_OFF;
                out.number = ev.noteNumber;
                out.value = ev.velocity7;
                break;
            case MIDI_NOTE_OFF:
                out.type = FM1_EV_NOTE_OFF;
                out.number = ev.noteNumber;
                out.value = ev.velocity7;
                break;
            case MIDI_CONTROL_CHANGE:
                out.type = FM1_EV_CC;
                out.number = ev.noteNumber;   /* controller number */
                out.value = ev.velocity7;     /* CC value */
                break;
            default:
                continue;                     /* pitch bend / pressure: unused */
        }
        if (s_handler) s_handler(out);
    }

    for (const MIDISysExEvent& sx : midiHandler.getSysExQueue()) {
        if (sx.index <= s_last_sysex_index) continue;
        s_last_sysex_index = sx.index;
        if (!s_handler || sx.data.size() < 2) continue;
        Fm1Event out = {};
        out.type = FM1_EV_SYSEX;
        out.number = (uint8_t)sx.data.size();
        out.value = 0;
        s_handler(out);
    }
#endif
}

bool fm1_midi_connected(void) {
#if FM1_MIDI_AVAILABLE
    return s_usb.isConnected();
#else
    return false;
#endif
}

const char* fm1_midi_status(void) { return s_status; }

bool fm1_midi_send_sysex(const uint8_t* data, size_t len) {
#if FM1_MIDI_AVAILABLE
    if (!s_usb.isConnected()) return false;
    return midiHandler.sendSysEx(data, len);
#else
    (void)data;
    (void)len;
    return false;
#endif
}
