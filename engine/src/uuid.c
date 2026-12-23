#include "uuid.h"
#include <stdint.h>
#include "text.h"

/* SHA-1 as RFC 9562 requires it for version 5. It only derives identifiers. It
 * is not a security function here. */

enum { BLOCK = 64, WORDS = 80 };

typedef struct {
    uint32_t state[5];
    uint64_t length;
    unsigned char block[BLOCK];
    size_t used;
} Sha1;

static const unsigned char name_space[16] = {
    0x6F, 0x1D, 0x3A, 0x52, 0x8C, 0x47, 0x4B, 0x0E,
    0x9A, 0x61, 0x2D, 0x7C, 0x40, 0xE8, 0xB9, 0x13};

const char *cp_uuid_namespace(void)
{
    return "6f1d3a52-8c47-4b0e-9a61-2d7c40e8b913";
}

static uint32_t rotate(uint32_t value, unsigned bits)
{
    return (value << bits) | (value >> (32U - bits));
}

typedef struct {
    uint32_t mix;
    uint32_t constant;
} Round;

static Round round_of(unsigned step, const uint32_t v[5])
{
    Round r = {(v[1] & v[2]) | (~v[1] & v[3]), 0x5A827999U};
    if (step >= 60U) {
        r.mix = v[1] ^ v[2] ^ v[3];
        r.constant = 0xCA62C1D6U;
    } else if (step >= 40U) {
        r.mix = (v[1] & v[2]) | (v[1] & v[3]) | (v[2] & v[3]);
        r.constant = 0x8F1BBCDCU;
    } else if (step >= 20U) {
        r.mix = v[1] ^ v[2] ^ v[3];
        r.constant = 0x6ED9EBA1U;
    }
    return r;
}

static void compress(Sha1 *sha)
{
    uint32_t w[WORDS] = {0U};
    for (size_t i = 0U; i < 16U; ++i) {
        w[i] = ((uint32_t)sha->block[4U * i] << 24U)
            | ((uint32_t)sha->block[4U * i + 1U] << 16U)
            | ((uint32_t)sha->block[4U * i + 2U] << 8U)
            | (uint32_t)sha->block[4U * i + 3U];
    }
    for (size_t i = 16U; i < (size_t)WORDS; ++i) {
        w[i] = rotate(w[i - 3U] ^ w[i - 8U] ^ w[i - 14U] ^ w[i - 16U], 1U);
    }
    uint32_t v[5];
    for (size_t i = 0U; i < 5U; ++i) {
        v[i] = sha->state[i];
    }
    for (unsigned step = 0U; step < (unsigned)WORDS; ++step) {
        const Round r = round_of(step, v);
        uint32_t next = rotate(v[0], 5U) + r.mix + v[4] + r.constant + w[step];
        v[4] = v[3];
        v[3] = v[2];
        v[2] = rotate(v[1], 30U);
        v[1] = v[0];
        v[0] = next;
    }
    for (size_t i = 0U; i < 5U; ++i) {
        sha->state[i] += v[i];
    }
}

static void put_byte(Sha1 *sha, unsigned char value)
{
    sha->block[sha->used] = value;
    sha->used++;
    if (sha->used == (size_t)BLOCK) {
        compress(sha);
        sha->used = 0U;
    }
}

static void put_data(Sha1 *sha, unsigned char value)
{
    put_byte(sha, value);
    sha->length += 8U;
}

static void finish(Sha1 *sha)
{
    uint64_t length = sha->length;
    put_byte(sha, 0x80U);
    for (size_t i = 0U; i < (size_t)BLOCK && sha->used != 56U; ++i) {
        put_byte(sha, 0U);
    }
    for (unsigned i = 0U; i < 8U; ++i) {
        put_byte(sha, (unsigned char)((length >> (56U - 8U * i)) & 0xFFU));
    }
}

static void format(const Sha1 *sha, char out[CP_UUID_TEXT_CAP])
{
    static const char digits[] = "0123456789abcdef";
    size_t at = 0U;
    for (size_t i = 0U; i < 16U; ++i) {
        unsigned value = (unsigned)(sha->state[i / 4U]
                                    >> (24U - 8U * (unsigned)(i % 4U))) & 0xFFU;
        if (i == 6U) {
            value = (value & 0x0FU) | 0x50U;
        } else if (i == 8U) {
            value = (value & 0x3FU) | 0x80U;
        }
        if (i == 4U || i == 6U || i == 8U || i == 10U) {
            out[at] = '-';
            at++;
        }
        out[at] = digits[value >> 4U];
        out[at + 1U] = digits[value & 0x0FU];
        at += 2U;
    }
    out[at] = '\0';
}

/* A line feed separates the parts, so a part cannot contain one. */
static bool put_part(Sha1 *sha, const char *part)
{
    for (size_t i = 0U; part[i] != '\0'; ++i) {
        if (part[i] == '\n') {
            return false;
        }
        put_data(sha, (unsigned char)part[i]);
    }
    return true;
}

bool cp_uuid_v5(const char *const *parts, size_t count,
                char out[CP_UUID_TEXT_CAP])
{
    if (parts == NULL || out == NULL) {
        return false;
    }
    Sha1 sha;
    cp_zero_bytes(&sha, sizeof sha);
    static const uint32_t start[5] = {0x67452301U, 0xEFCDAB89U, 0x98BADCFEU,
                                      0x10325476U, 0xC3D2E1F0U};
    for (size_t i = 0U; i < 5U; ++i) {
        sha.state[i] = start[i];
    }
    for (size_t i = 0U; i < sizeof name_space; ++i) {
        put_data(&sha, name_space[i]);
    }
    for (size_t i = 0U; i < count; ++i) {
        if (i > 0U) {
            put_data(&sha, (unsigned char)'\n');
        }
        if (!put_part(&sha, parts[i])) {
            return false;
        }
    }
    finish(&sha);
    format(&sha, out);
    return true;
}
