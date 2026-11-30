#pragma once
/* Track / parameter model for the XR18.

   Deliberately identical to the proven X-Touch mapping used by xair-remote-full so
   both control surfaces drive the mixer the same way:

     tracks   CH01..CH16, AUX (/rtn/aux), FX SEND 1..4 (/fxsend/1..4),
              AUX OUT 1..6 (/bus/1..6, two adjacent buses linked)          -> 27
     layer A  QUICK : FADER GAIN EQ-HI EQ-MID MID-FREQ EQ-LOW PAN
     layer B  TRACK : GATE-THR COMP-THR FX-SEND1..4 AUX-SEND1+2
     pushes         : MUTE SOLO POLARITY GATE EQ COMP 48V

   Address quirks that must not be "cleaned up":
     * FX 1..4 are mix buses 7..10        -> /mix/07..10/level
     * AUX/BUS send 1..6 are mix buses 1..6 -> /mix/01/level
     * solo is /-stat/solosw/NN; /ch/NN/mix/solo does nothing
     * 48V is /headamp/NN/phantom, and only input channels have it
     * AUX outputs are /bus/1..6; adjacent strips are paired (1+2, 3+4, 5+6),
       so selecting AUX OUT 1 and turning the fader writes both /bus/1 and /bus/2
*/

#include <stdint.h>
#include <stddef.h>

#define XR_TRACK_COUNT    27
#define XR_TRACK_AUX      16
#define XR_TRACK_FX1      17
#define XR_TRACK_AUXOUT1  21   /* /bus/1 .. /bus/6 (the AUX output strips) */

#define XR_LAYER_QUICK 0
#define XR_LAYER_TRACK 1
#define XR_LAYER_COUNT 2

#define XR_SLOTS_PER_LAYER 7
#define XR_PUSH_COUNT      7

struct XrSlot {
    char        addr[44];    /* primary OSC address, "" when the slot is unused */
    char        addr2[44];   /* optional mirrored write, e.g. AUX SEND 1+2 */
    const char* label;
    float       step;        /* normalised increment per knob detent */
    bool        toggle;      /* writes 1.0/0.0 instead of a continuous value */
};

const char* xr_track_label(int track);
const char* xr_track_base(int track);
bool        xr_track_is_ch(int track);

/* Fills `out` for one layer slot. Returns false when the track has no such parameter
   (e.g. GAIN on an FX send), so callers can leave the knob inert instead of sending
   an address the mixer would ignore. */
bool xr_layer_slot(int track, int layer, int index, XrSlot* out);

/* Knob-press functions, same index order as the X-Touch page. */
bool xr_push_slot(int track, int index, XrSlot* out);
