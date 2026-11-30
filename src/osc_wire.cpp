#include "osc_wire.h"

#include <math.h>
#include <string.h>

static constexpr size_t pad4(size_t n) { return (n + 3u) & ~(size_t)3u; }

static void put_be32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static uint32_t get_be32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

void osc_begin(OscMsg* m, const char* address) {
    m->address = address;
    m->tag_count = 0;
    m->args_len = 0;
    m->out_len = 0;
    m->tags[0] = '\0';
}

static bool push_arg(OscMsg* m, char type, const uint8_t* data, size_t n) {
    if (m->tag_count >= OSC_MAX_ARGS) return false;
    if (m->args_len + n > OSC_ARGS_MAX) return false;
    m->tags[m->tag_count++] = type;
    m->tags[m->tag_count] = '\0';
    memcpy(m->args + m->args_len, data, n);
    m->args_len += n;
    return true;
}

bool osc_add_int(OscMsg* m, int32_t v) {
    uint8_t tmp[4];
    put_be32(tmp, (uint32_t)v);
    return push_arg(m, 'i', tmp, 4);
}

bool osc_add_float(OscMsg* m, float v) {
    uint8_t tmp[4];
    uint32_t bits;
    memcpy(&bits, &v, 4);
    put_be32(tmp, bits);
    return push_arg(m, 'f', tmp, 4);
}

bool osc_add_string(OscMsg* m, const char* s) {
    size_t n = strlen(s) + 1;          /* the terminator is part of the payload */
    size_t padded = pad4(n);
    uint8_t tmp[pad4(128)];
    if (n > sizeof tmp) return false;
    memset(tmp, 0, padded);
    memcpy(tmp, s, n);
    return push_arg(m, 's', tmp, padded);
}

const uint8_t* osc_finish(OscMsg* m, size_t* out_len) {
    if (!m->address) return nullptr;

    size_t alen = pad4(strlen(m->address) + 1);
    /* type-tag string always starts with ',' and is NUL-padded as well */
    size_t tlen = pad4((size_t)m->tag_count + 2);
    size_t total = alen + tlen + m->args_len;
    if (total > OSC_MSG_MAX) return nullptr;

    memset(m->out, 0, total);
    memcpy(m->out, m->address, strlen(m->address));
    char* tags = (char*)m->out + alen;
    tags[0] = ',';
    memcpy(tags + 1, m->tags, (size_t)m->tag_count);
    memcpy(m->out + alen + tlen, m->args, m->args_len);

    m->out_len = total;
    if (out_len) *out_len = total;
    return m->out;
}

/* Reads a NUL-terminated padded string; returns the next offset or 0 on failure. */
static size_t read_str(const uint8_t* pkt, size_t len, size_t off, const char** out) {
    if (off >= len) return 0;
    const char* s = (const char*)pkt + off;
    size_t n = strnlen(s, len - off);
    if (n == len - off) return 0;      /* no terminator inside the packet */
    *out = s;
    size_t next = off + pad4(n + 1);
    return next <= len ? next : 0;
}

bool osc_parse(const uint8_t* pkt, size_t len, const char** address,
               OscArg* args, int max_args, int* arg_count) {
    *address = nullptr;
    *arg_count = 0;
    if (!pkt || len < 4) return false;

    size_t off = read_str(pkt, len, 0, address);
    if (off == 0 || (*address)[0] != '/') return false;

    const char* tags = nullptr;
    off = read_str(pkt, len, off, &tags);
    if (off == 0 || tags[0] != ',') return false;

    int n = 0;
    for (const char* t = tags + 1; *t; ++t) {
        if (n >= max_args) return false;
        OscArg& a = args[n];
        memset(&a, 0, sizeof a);
        a.type = *t;
        switch (*t) {
            case 'i':
            case 'f': {
                if (off + 4 > len) return false;
                uint32_t raw = get_be32(pkt + off);
                off += 4;
                if (*t == 'i') a.i = (int32_t)raw;
                else           memcpy(&a.f, &raw, 4);
                break;
            }
            case 's': {
                const char* s = nullptr;
                off = read_str(pkt, len, off, &s);
                if (off == 0) return false;
                a.s = s;
                break;
            }
            case 'b': {
                if (off + 4 > len) return false;
                uint32_t blen = get_be32(pkt + off);
                off += 4;
                if (blen > len - off) return false;
                a.b = pkt + off;
                a.b_len = blen;
                off += pad4(blen);
                break;
            }
            case 'T':
            case 'F':
            case 'N':
            case 'I':
                break;             /* no payload; kept for completeness */
            default:
                return false;      /* unsupported tag: better to drop than misread */
        }
        ++n;
    }
    *arg_count = n;
    return true;
}
