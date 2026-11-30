#pragma once
/* Minimal OSC 1.0 codec -- only what the X-Air protocol needs.

   The mixer speaks `,i` / `,f` / `,s` / `,b` and nothing else, so the parser handles
   those four types and rejects everything else instead of guessing. All multi-byte
   scalars are big-endian and every string/blob is NUL-padded to a 4-byte boundary. */

#include <stdint.h>
#include <stddef.h>

#define OSC_MAX_ARGS 8
#define OSC_MSG_MAX  512
#define OSC_ARGS_MAX 320

struct OscMsg {
    const char* address;
    char     tags[OSC_MAX_ARGS + 1];
    int      tag_count;
    uint8_t  args[OSC_ARGS_MAX];
    size_t   args_len;
    uint8_t  out[OSC_MSG_MAX];
    size_t   out_len;
};

struct OscArg {
    char type;            /* 'i' | 'f' | 's' | 'b' */
    int32_t i;
    float   f;
    const char*    s;     /* NUL-terminated inside the received packet */
    const uint8_t* b;     /* blob payload, not the size prefix */
    uint32_t       b_len;
};

void osc_begin(OscMsg* m, const char* address);
bool osc_add_int(OscMsg* m, int32_t v);
bool osc_add_float(OscMsg* m, float v);
bool osc_add_string(OscMsg* m, const char* s);

/* Serialises address + tags + args into m->out. Returns the datagram or nullptr. */
const uint8_t* osc_finish(OscMsg* m, size_t* out_len);

/* Parses one datagram. `address` points into `pkt`. Returns false on malformed input. */
bool osc_parse(const uint8_t* pkt, size_t len, const char** address,
               OscArg* args, int max_args, int* arg_count);
