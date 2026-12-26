#include "sha256.h"

#include "text.h"

enum { ROUNDS = 64, LENGTH_AT = 56 };

static const uint32_t constants[ROUNDS] = {
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU,
    0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U, 0xd807aa98U, 0x12835b01U,
    0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U,
    0xc19bf174U, 0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
    0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU, 0x983e5152U,
    0xa831c66dU, 0xb00327c8U, 0xbf597fc7U, 0xc6e00bf3U, 0xd5a79147U,
    0x06ca6351U, 0x14292967U, 0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU,
    0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
    0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U, 0xd192e819U,
    0xd6990624U, 0xf40e3585U, 0x106aa070U, 0x19a4c116U, 0x1e376c08U,
    0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU,
    0x682e6ff3U, 0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
    0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U};

/* The functions of FIPS 180-4, section 4.1.2. Each one has its three rotations in
 * one expression. A function for one rotation needed the largest part of the time of a
 * build without optimization, because a digest calls it 576 times for 64 bytes. */
static uint32_t small_0(uint32_t x)
{
    return ((x >> 7U) | (x << 25U)) ^ ((x >> 18U) | (x << 14U)) ^ (x >> 3U);
}

static uint32_t small_1(uint32_t x)
{
    return ((x >> 17U) | (x << 15U)) ^ ((x >> 19U) | (x << 13U)) ^ (x >> 10U);
}

static uint32_t large_0(uint32_t x)
{
    return ((x >> 2U) | (x << 30U)) ^ ((x >> 13U) | (x << 19U)) ^ ((x >> 22U) | (x << 10U));
}

static uint32_t large_1(uint32_t x)
{
    return ((x >> 6U) | (x << 26U)) ^ ((x >> 11U) | (x << 21U)) ^ ((x >> 25U) | (x << 7U));
}

static void expand(const unsigned char *block, uint32_t w[ROUNDS])
{
    for (size_t i = 0U; i < 16U; ++i) {
        w[i] = ((uint32_t)block[4U * i] << 24U)
            | ((uint32_t)block[4U * i + 1U] << 16U)
            | ((uint32_t)block[4U * i + 2U] << 8U)
            | (uint32_t)block[4U * i + 3U];
    }
    for (size_t i = 16U; i < (size_t)ROUNDS; ++i) {
        w[i] = w[i - 16U] + small_0(w[i - 15U]) + w[i - 7U] + small_1(w[i - 2U]);
    }
}

/* Add the 64 bytes at "block" to the state. */
static void compress(uint32_t state[CP_SHA256_WORDS], const unsigned char *block)
{
    uint32_t w[ROUNDS];
    expand(block, w);
    uint32_t a = state[0];
    uint32_t b = state[1];
    uint32_t c = state[2];
    uint32_t d = state[3];
    uint32_t e = state[4];
    uint32_t f = state[5];
    uint32_t g = state[6];
    uint32_t h = state[7];
    for (size_t i = 0U; i < (size_t)ROUNDS; ++i) {
        const uint32_t t1 = h + large_1(e) + ((e & f) ^ (~e & g)) + constants[i] + w[i];
        const uint32_t t2 = large_0(a) + ((a & b) ^ (a & c) ^ (b & c));
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }
    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
}

void cp_sha256_init(CpSha256 *hash)
{
    static const uint32_t start[CP_SHA256_WORDS] = {
        0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
        0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U};
    if (hash == NULL) {
        return;
    }
    for (size_t i = 0U; i < (size_t)CP_SHA256_WORDS; ++i) {
        hash->state[i] = start[i];
    }
    hash->used = 0U;
    hash->bytes = 0U;
}

/* Add bytes to the block that is not complete. They have space in it. */
static void add_part(CpSha256 *hash, const unsigned char *bytes, size_t count)
{
    cp_copy_bytes(hash->block + hash->used, bytes, count);
    hash->used += count;
    if (hash->used == (size_t)CP_SHA256_BLOCK) {
        compress(hash->state, hash->block);
        hash->used = 0U;
    }
}

void cp_sha256_update(CpSha256 *hash, const void *data, size_t length)
{
    if (hash == NULL || (data == NULL && length > 0U)) {
        return;
    }
    const unsigned char *bytes = data;
    size_t at = 0U;
    while (at < length) {
        const size_t left = length - at;
        if (hash->used == 0U && left >= (size_t)CP_SHA256_BLOCK) {
            /* A complete block needs no copy. */
            compress(hash->state, bytes + at);
            at += (size_t)CP_SHA256_BLOCK;
        } else {
            const size_t room = (size_t)CP_SHA256_BLOCK - hash->used;
            const size_t count = left < room ? left : room;
            add_part(hash, bytes + at, count);
            at += count;
        }
    }
    hash->bytes += (uint64_t)length;
}

void cp_sha256_line(CpSha256 *hash, const char *text)
{
    if (text == NULL) {
        return;
    }
    size_t length = 0U;
    while (text[length] != '\0') {
        length++;
    }
    cp_sha256_update(hash, text, length);
    cp_sha256_update(hash, "\n", 1U);
}

void cp_sha256_final(CpSha256 *hash, char out[CP_SHA256_CAP])
{
    static const char digits[] = "0123456789abcdef";
    if (hash == NULL || out == NULL) {
        return;
    }
    const uint64_t bits = hash->bytes * 8U;
    /* The end is one byte 0x80, zeros, and the number of bits in the last 8 bytes. */
    size_t used = hash->used;
    hash->block[used] = 0x80U;
    used++;
    if (used > (size_t)LENGTH_AT) {
        cp_zero_bytes(hash->block + used, (size_t)CP_SHA256_BLOCK - used);
        compress(hash->state, hash->block);
        used = 0U;
    }
    cp_zero_bytes(hash->block + used, (size_t)LENGTH_AT - used);
    for (unsigned i = 0U; i < 8U; ++i) {
        hash->block[(size_t)LENGTH_AT + i] =
            (unsigned char)((bits >> (56U - 8U * i)) & 0xffU);
    }
    compress(hash->state, hash->block);
    hash->used = 0U;
    for (size_t i = 0U; i < (size_t)CP_SHA256_BLOCK; ++i) {
        const uint32_t word = hash->state[i / 8U];
        const unsigned shift = 28U - 4U * (unsigned)(i % 8U);
        out[i] = digits[(word >> shift) & 15U];
    }
    out[CP_SHA256_BLOCK] = '\0';
}

bool cp_sha256_text_ok(const char *text)
{
    size_t length = 0U;
    if (text == NULL) {
        return false;
    }
    while (length < (size_t)CP_SHA256_CAP && text[length] != '\0') {
        const char c = text[length];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return false;
        }
        length++;
    }
    return (bool)(length == (size_t)CP_SHA256_CAP - 1U);
}
