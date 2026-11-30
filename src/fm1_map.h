#pragma once
/* MIDI -> action table for the FM-1 panel.

   THIS IS THE ONE FILE TO EDIT once the real FM-1 USB-MIDI map is known. Run the
   firmware with `m` toggled on (serial console) and turn/press everything: every
   incoming message is printed as `ev cc ch num val` / `ev note ch num vel`, so the
   table below can be filled with measured numbers instead of guesses.

   Current defaults follow the conventions used by the FM-1 autopilot-panel firmware
   (D:/GIT/fm1_bridge.py): matrix keys as notes 48..59 on channel 1, the four endless
   knobs as relative CC 20..23 (64-centred, 1..63 = up, 65..127 = down). **Unverified
   on stock FM-1 firmware** -- treat them as placeholders. */

#include <stdint.h>
#include <stddef.h>

#include "fm1_midi.h"

enum Fm1ActionType : uint8_t {
    FM1_ACT_NONE = 0,
    FM1_ACT_TRACK_NEXT,
    FM1_ACT_TRACK_PREV,
    FM1_ACT_LAYER_TOGGLE,
    FM1_ACT_SUBPAGE_TOGGLE,
    FM1_ACT_KNOB,          /* index = knob 0..N, value = signed detents */
    FM1_ACT_PUSH,          /* index = knob 0..N (knob press) */
    FM1_ACT_TOGGLE,        /* index = 0..6 -> MUTE..48V */
    FM1_ACT_RESYNC,
    FM1_ACT_MASTER,        /* value = absolute 0..127 -> Main LR fader */
};

struct Fm1Action {
    uint8_t type;
    int8_t  index;
    int16_t value;
};

struct Fm1Binding {
    uint8_t event;      /* FM1_EV_CC or FM1_EV_NOTE_ON */
    uint8_t number;     /* CC number / note number */
    uint8_t action;
    int8_t  index;
    bool    relative;   /* CC only: 64-centred endless encoder */
    uint8_t channel;    /* 0..15 (0-based), 0xFF = any channel */
};

bool fm1_map_event(const Fm1Event& ev, Fm1Action* out);
const char* fm1_action_name(uint8_t action);
