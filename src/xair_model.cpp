#include "xair_model.h"

#include <stdio.h>
#include <string.h>

static const char* const kTrackLabel[XR_TRACK_COUNT] = {
    "CH 01", "CH 02", "CH 03", "CH 04", "CH 05", "CH 06", "CH 07", "CH 08",
    "CH 09", "CH 10", "CH 11", "CH 12", "CH 13", "CH 14", "CH 15", "CH 16",
    "AUX",
    "FX SEND 1", "FX SEND 2", "FX SEND 3", "FX SEND 4",
    "AUX OUT 1", "AUX OUT 2", "AUX OUT 3", "AUX OUT 4", "AUX OUT 5", "AUX OUT 6",
};

const char* xr_track_label(int track) {
    if (track < 0 || track >= XR_TRACK_COUNT) return "?";
    return kTrackLabel[track];
}

bool xr_track_is_ch(int track) { return track >= 0 && track < XR_TRACK_AUX; }

const char* xr_track_base(int track) {
    static char buf[16];
    if (xr_track_is_ch(track)) {
        snprintf(buf, sizeof buf, "/ch/%02d", track + 1);
    } else if (track == XR_TRACK_AUX) {
        snprintf(buf, sizeof buf, "/rtn/aux");
    } else if (track >= XR_TRACK_FX1 && track < XR_TRACK_AUXOUT1) {
        snprintf(buf, sizeof buf, "/fxsend/%d", track - XR_TRACK_FX1 + 1);
    } else if (track >= XR_TRACK_AUXOUT1 && track < XR_TRACK_COUNT) {
        snprintf(buf, sizeof buf, "/bus/%d", track - XR_TRACK_AUXOUT1 + 1);
    } else {
        buf[0] = '\0';
    }
    return buf;
}

/* AUX output strips are handled as three stereo-like pairs: 1+2, 3+4, 5+6. */
static bool is_aux_out(int track) { return track >= XR_TRACK_AUXOUT1 && track < XR_TRACK_COUNT; }

static int aux_out_partner(int track) {
    int i = track - XR_TRACK_AUXOUT1;
    return XR_TRACK_AUXOUT1 + (i & ~1) + (1 - (i & 1));
}

static void aux_out_address(int track, const char* suffix, char* dst, size_t n) {
    snprintf(dst, n, "/bus/%d%s", track - XR_TRACK_AUXOUT1 + 1, suffix);
}

/* ------------------------------------------------------------------ layers */

struct LayerEntry {
    const char* suffix;     /* appended to the track base */
    const char* label;
    float       step;
    bool        channels_only;
    const char* suffix2;    /* mirrored write, "" = none */
};

/* Layer A -- the "quick" page a live engineer needs first. GAIN is the only entry
   that leaves the channel base: headamps are addressed globally by channel number. */
static const LayerEntry kQuick[XR_SLOTS_PER_LAYER] = {
    {"/mix/fader",     "FADER",    0.01f, false, ""},
    {"/preamp/gain",   "GAIN",     0.04f, true,  ""},   /* never used: see special case */
    {"/eq/4/g",        "EQ HI",    0.01f, false, ""},
    {"/eq/2/g",        "EQ MID",   0.01f, false, ""},
    {"/eq/2/f",        "MID FREQ", 0.01f, false, ""},
    {"/eq/1/g",        "EQ LOW",   0.01f, false, ""},
    {"/mix/pan",       "PAN",      0.01f, false, ""},
};

/* Layer B -- track control, shared by every track kind. */
static const LayerEntry kTrackPage[XR_SLOTS_PER_LAYER] = {
    {"/gate/thr",      "GATE THR",  0.01f, false, ""},
    {"/dyn/thr",       "COMP THR",  0.01f, false, ""},
    {"/mix/07/level",  "FX SEND 1", 0.01f, false, ""},
    {"/mix/08/level",  "FX SEND 2", 0.01f, false, ""},
    {"/mix/09/level",  "FX SEND 3", 0.01f, false, ""},
    {"/mix/10/level",  "FX SEND 4", 0.01f, false, ""},
    {"/mix/01/level",  "AUX SEND 1+2", 0.01f, false, "/mix/02/level"},
};

static void set_empty(XrSlot* out) {
    memset(out, 0, sizeof *out);
    out->label = "n/a";
    out->step = 0.01f;
}

bool xr_layer_slot(int track, int layer, int index, XrSlot* out) {
    if (!out) return false;
    set_empty(out);
    if (track < 0 || track >= XR_TRACK_COUNT) return false;
    if (index < 0 || index >= XR_SLOTS_PER_LAYER) return false;

    if (is_aux_out(track)) {
        /* Only the two mix parameters exist on a bus strip: fader and pan.
           Layer B's gate/dyn/send entries do not apply here. */
        if (layer != XR_LAYER_QUICK || (index != 0 && index != 6)) return false;
        const char* suffix = (index == 0) ? "/mix/fader" : "/mix/pan";
        out->label = (index == 0) ? "PAIR FADER" : "PAIR PAN";
        out->step = 0.01f;
        aux_out_address(track, suffix, out->addr, sizeof out->addr);
        aux_out_address(aux_out_partner(track), suffix, out->addr2, sizeof out->addr2);
        return true;
    }

    const LayerEntry* e = nullptr;
    if (layer == XR_LAYER_QUICK) e = &kQuick[index];
    else if (layer == XR_LAYER_TRACK) e = &kTrackPage[index];
    else return false;

    out->label = e->label;
    out->step = e->step;

    if (e->channels_only && !xr_track_is_ch(track)) return false;

    if (layer == XR_LAYER_QUICK && index == 1) {
        /* /headamp/NN/gain, not /ch/NN/preamp/gain */
        snprintf(out->addr, sizeof out->addr, "/headamp/%02d/gain", track + 1);
        return true;
    }

    snprintf(out->addr, sizeof out->addr, "%s%s", xr_track_base(track), e->suffix);
    if (e->suffix2 && e->suffix2[0]) {
        snprintf(out->addr2, sizeof out->addr2, "%s%s", xr_track_base(track), e->suffix2);
    }
    return true;
}

/* ------------------------------------------------------------------ pushes */

static const char* const kPushLabel[XR_PUSH_COUNT] = {
    "MUTE", "SOLO", "POLARITY", "GATE", "EQ", "COMP", "48V",
};

bool xr_push_slot(int track, int index, XrSlot* out) {
    if (!out) return false;
    set_empty(out);
    if (track < 0 || track >= XR_TRACK_COUNT) return false;
    if (index < 0 || index >= XR_PUSH_COUNT) return false;

    if (is_aux_out(track)) {
        if (index != 0 && index != 1) return false;
        const char* suffix = (index == 0) ? "/mix/on" : "/mix/solo";
        out->label = (index == 0) ? "PAIR MUTE" : "PAIR SOLO";
        aux_out_address(track, suffix, out->addr, sizeof out->addr);
        aux_out_address(aux_out_partner(track), suffix, out->addr2, sizeof out->addr2);
        return true;
    }

    const char* base = xr_track_base(track);
    out->label = kPushLabel[index];
    out->step = 1.0f;
    out->toggle = true;

    switch (index) {
        case 0:
            snprintf(out->addr, sizeof out->addr, "%s/mix/on", base);
            return true;
        case 1:
            if (xr_track_is_ch(track))
                snprintf(out->addr, sizeof out->addr, "/-stat/solosw/%02d", track + 1);
            else
                snprintf(out->addr, sizeof out->addr, "%s/mix/solo", base);
            return true;
        case 2:
            snprintf(out->addr, sizeof out->addr, "%s/preamp/invert", base);
            return true;
        case 3:
            snprintf(out->addr, sizeof out->addr, "%s/gate/on", base);
            return true;
        case 4:
            snprintf(out->addr, sizeof out->addr, "%s/eq/on", base);
            return true;
        case 5:
            snprintf(out->addr, sizeof out->addr, "%s/dyn/on", base);
            return true;
        case 6:
            if (!xr_track_is_ch(track)) return false;
            snprintf(out->addr, sizeof out->addr, "/headamp/%02d/phantom", track + 1);
            return true;
        default:
            return false;
    }
}
