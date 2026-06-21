#include "b64.h"
#include "util.h"

static char *encode(const uint8_t *data, size_t len, const char *alpha, int pad)
{
    size_t groups = (len + 2) / 3;
    size_t out_len = groups * 4;
    char *out = xmalloc(out_len + 1);
    size_t o = 0;
    size_t i = 0;
    while (i + 3 <= len) {
        uint32_t n = (uint32_t)data[i] << 16 | (uint32_t)data[i+1] << 8 | data[i+2];
        out[o++] = alpha[(n >> 18) & 0x3f];
        out[o++] = alpha[(n >> 12) & 0x3f];
        out[o++] = alpha[(n >> 6) & 0x3f];
        out[o++] = alpha[n & 0x3f];
        i += 3;
    }
    size_t rem = len - i;
    if (rem == 1) {
        uint32_t n = (uint32_t)data[i] << 16;
        out[o++] = alpha[(n >> 18) & 0x3f];
        out[o++] = alpha[(n >> 12) & 0x3f];
        if (pad) { out[o++] = '='; out[o++] = '='; }
    } else if (rem == 2) {
        uint32_t n = (uint32_t)data[i] << 16 | (uint32_t)data[i+1] << 8;
        out[o++] = alpha[(n >> 18) & 0x3f];
        out[o++] = alpha[(n >> 12) & 0x3f];
        out[o++] = alpha[(n >> 6) & 0x3f];
        if (pad) out[o++] = '=';
    }
    out[o] = '\0';
    return out;
}

static const char STD[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
static const char URL[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

char *b64_encode(const uint8_t *data, size_t len)
{
    return encode(data, len, STD, 1);
}

char *b64url_encode(const uint8_t *data, size_t len)
{
    return encode(data, len, URL, 0);
}
