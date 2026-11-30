#include "fm1_map.h"

#include "xr18_config.h"

/* Relative encoders report 1..63 for clockwise and 65..127 for counter-clockwise
   deviations from 64 on the X-Touch family. Clamp the per-message magnitude so a
   fast spin cannot jump a fader across the whole range in one packet. */
static int clamp_delta(int raw) {
    int d = 0;
    if (raw > 64) d = -(raw - 64);
    else if (raw > 0 && raw < 64) d = raw;
    if (d > 4) d = 4;
    if (d < -4) d = -4;
    return d;
}

static const Fm1Binding kBindings[] = {
    /* --- keys (momentary notes on channel 1) --- */
    {FM1_EV_NOTE_ON, 48, FM1_ACT_TRACK_PREV,   0, false, 0xFF},
    {FM1_EV_NOTE_ON, 49, FM1_ACT_TRACK_NEXT,   0, false, 0xFF},
    {FM1_EV_NOTE_ON, 50, FM1_ACT_LAYER_TOGGLE, 0, false, 0xFF},
    {FM1_EV_NOTE_ON, 51, FM1_ACT_SUBPAGE_TOGGLE, 0, false, 0xFF},
    {FM1_EV_NOTE_ON, 52, FM1_ACT_TOGGLE, 0, false, 0xFF},   /* MUTE   */
    {FM1_EV_NOTE_ON, 53, FM1_ACT_TOGGLE, 1, false, 0xFF},   /* SOLO   */
    {FM1_EV_NOTE_ON, 54, FM1_ACT_TOGGLE, 2, false, 0xFF},   /* POLAR  */
    {FM1_EV_NOTE_ON, 55, FM1_ACT_TOGGLE, 3, false, 0xFF},   /* GATE   */
    {FM1_EV_NOTE_ON, 56, FM1_ACT_TOGGLE, 4, false, 0xFF},   /* EQ     */
    {FM1_EV_NOTE_ON, 57, FM1_ACT_TOGGLE, 5, false, 0xFF},   /* COMP   */
    {FM1_EV_NOTE_ON, 58, FM1_ACT_TOGGLE, 6, false, 0xFF},   /* 48V    */
    {FM1_EV_NOTE_ON, 59, FM1_ACT_RESYNC,   0, false, 0xFF},

    /* --- knob presses --- */
    {FM1_EV_NOTE_ON, 32, FM1_ACT_PUSH, 0, false, 0xFF},
    {FM1_EV_NOTE_ON, 33, FM1_ACT_PUSH, 1, false, 0xFF},
    {FM1_EV_NOTE_ON, 34, FM1_ACT_PUSH, 2, false, 0xFF},
    {FM1_EV_NOTE_ON, 35, FM1_ACT_PUSH, 3, false, 0xFF},

    /* --- endless knobs K1..K4 --- */
    {FM1_EV_CC, 20, FM1_ACT_KNOB, 0, true, 0xFF},
    {FM1_EV_CC, 21, FM1_ACT_KNOB, 1, true, 0xFF},
    {FM1_EV_CC, 22, FM1_ACT_KNOB, 2, true, 0xFF},
    {FM1_EV_CC, 23, FM1_ACT_KNOB, 3, true, 0xFF},

    /* --- master volume potentiometer: absolute CC7 on MIDI channel 16 (0-based 15),
           sent by groove_midi_master() in fm1_open; no groove track uses ch16. --- */
    {FM1_EV_CC, 7, FM1_ACT_MASTER, 0, false, 15},
};

static const char* const kActionName[] = {
    "none", "track+", "track-", "layer", "subpage", "knob", "push", "toggle", "resync", "master",
};

const char* fm1_action_name(uint8_t action) {
    if (action >= sizeof kActionName / sizeof kActionName[0]) return "?";
    return kActionName[action];
}

bool fm1_map_event(const Fm1Event& ev, Fm1Action* out) {
    out->type = FM1_ACT_NONE;
    out->index = 0;
    out->value = 0;

    if (ev.type != FM1_EV_CC && ev.type != FM1_EV_NOTE_ON) return false;

    for (const Fm1Binding& b : kBindings) {
        if (b.event != ev.type || b.number != ev.number) continue;
        if (b.channel != 0xFF && ev.channel != b.channel) continue;
        out->type = b.action;
        out->index = b.index;
        if (b.event == FM1_EV_CC && b.relative) {
            int d = clamp_delta(ev.value);
            if (d == 0) return false;     /* 64 = no movement */
            out->value = (int16_t)d;
        } else if (b.event == FM1_EV_CC) {
            out->value = ev.value;
        } else {
            if (ev.value == 0) return false;   /* note off */
            out->value = ev.value;
        }
        return true;
    }
    return false;
}
