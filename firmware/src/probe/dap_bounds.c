#include "dap_bounds.h"

/* Bound input and maximum output before executing the packet. */
static bool command(const uint8_t *p, size_t avail, size_t *used, size_t *reply)
{
    if (!avail) return false;
    size_t n = 1, r = 2;
    switch (p[0]) {
    case 0x00:
        n = 2;
        r = 35;
        break; // Info. Longest string is the 32-digit serial plus NUL.
    case 0x01:
        n = 3;
        break;
    case 0x02:
    case 0x13:
        n = 2;
        break;
    case 0x03:
        break;
    case 0x04:
        n = 6;
        break;
    case 0x05: // Transfer
        if (avail < 3) return false;
        n = 3;
        r = 3;
        for (unsigned i = 0; i < p[2]; i++) {
            if (n >= avail) return false;
            uint8_t op = p[n++];
            if ((op & 2) && !(op & 16))
                r += 4;
            else
                n += 4;
            if (op & 128) r += 4;
        }
        break;
    case 0x06: { // TransferBlock
        if (avail < 5) return false;
        size_t words = p[2] + 256u * p[3];
        n = 5;
        r = 4;
        if (p[4] & 2)
            r += words * 4;
        else
            n += words * 4;
        break;
    }
    case 0x08:
        n = 6;
        break;
    case 0x09:
        n = 3;
        break;
    case 0x0a:
        r = 3;
        break;
    case 0x10:
        n = 7;
        break;
    case 0x11: {
        if (avail < 5) return false;
        uint32_t hz = p[1] | p[2] << 8 | p[3] << 16 | (uint32_t)p[4] << 24;
        if (hz < 1000 || hz > 50000000) return false;
        n = 5;
        break;
    }
    case 0x12:
        if (avail < 2) return false;
        n = 2 + (p[1] ? (p[1] + 7) / 8 : 32);
        break;
    case 0x14:
    case 0x1d:
        if (avail < 2) return false;
        n = 2;
        for (unsigned i = 0; i < p[1]; i++) {
            if (n >= avail) return false;
            uint8_t f = p[n++];
            unsigned bits = (f & 63) ? f & 63 : 64;
            size_t bytes = (bits + 7) / 8;
            if (p[0] == 0x14 || !(f & 128)) n += bytes;
            if (f & 128) r += bytes;
        }
        break;
    case 0x15:
        if (avail < 2 || p[1] > 8 || avail < 2u + p[1]) return false;
        n = 2 + p[1];
        for (size_t i = 2; i < n; i++)
            if (!p[i] || p[i] > 32) return false;
        break;
    case 0x16:
        n = 2;
        r = 6;
        break;
    default:
        return false;
    }
    *used = n;
    *reply = r;
    return n <= avail;
}

bool dm_valid_command(const uint8_t *p, size_t bytes)
{
    if (!bytes || bytes > 512) return false;
    unsigned count = 1;
    size_t n = 0, r = 0;
    if (p[0] == 0x7e || p[0] == 0x7f) {
        if (bytes < 2) return false;
        count = p[1];
        n = r = 2;
    }
    for (unsigned i = 0; i < count; i++) {
        size_t in, out;
        if (!command(p + n, bytes - n, &in, &out)) return false;
        n += in;
        r += out;
        if (r > 512) return false;
    }
    return true;
}
