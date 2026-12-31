#include "sha256.h"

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

static uint32_t rotate(uint32_t value, unsigned count)
{
    return (value >> count) | (value << (32U - count));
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
        const uint32_t a = w[i - 15U];
        const uint32_t b = w[i - 2U];
        const uint32_t s0 = rotate(a, 7U) ^ rotate(a, 18U) ^ (a >> 3U);
        const uint32_t s1 = rotate(b, 17U) ^ rotate(b, 19U) ^ (b >> 10U);
        w[i] = w[i - 16U] + s0 + w[i - 7U] + s1;
    }
}

static void compress(CpSha256 *hash)
{
    uint32_t w[ROUNDS];
    uint32_t v[CP_SHA256_WORDS];
    expand(hash->block, w);
    for (size_t i = 0U; i < (size_t)CP_SHA256_WORDS; ++i) {
        v[i] = hash->state[i];
    }
    for (size_t i = 0U; i < (size_t)ROUNDS; ++i) {
        const uint32_t s1 = rotate(v[4], 6U) ^ rotate(v[4], 11U)
            ^ rotate(v[4], 25U);
        const uint32_t choose = (v[4] & v[5]) ^ (~v[4] & v[6]);
        const uint32_t t1 = v[7] + s1 + choose + constants[i] + w[i];
        const uint32_t s0 = rotate(v[0], 2U) ^ rotate(v[0], 13U)
            ^ rotate(v[0], 22U);
        const uint32_t most = (v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]);
        v[7] = v[6];
        v[6] = v[5];
        v[5] = v[4];
        v[4] = v[3] + t1;
        v[3] = v[2];
        v[2] = v[1];
        v[1] = v[0];
        v[0] = t1 + s0 + most;
    }
    for (size_t i = 0U; i < (size_t)CP_SHA256_WORDS; ++i) {
        hash->state[i] += v[i];
    }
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

static void add_byte(CpSha256 *hash, unsigned char value)
{
    hash->block[hash->used] = value;
    hash->used++;
    if (hash->used == (size_t)CP_SHA256_BLOCK) {
        compress(hash);
        hash->used = 0U;
    }
}

void cp_sha256_update(CpSha256 *hash, const void *data, size_t length)
{
    if (hash == NULL || (data == NULL && length > 0U)) {
        return;
    }
    const unsigned char *bytes = data;
    for (size_t i = 0U; i < length; ++i) {
        add_byte(hash, bytes[i]);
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
    add_byte(hash, 0x80U);
    for (size_t i = 0U; i < (size_t)CP_SHA256_BLOCK
         && hash->used != (size_t)LENGTH_AT; ++i) {
        add_byte(hash, 0U);
    }
    for (unsigned i = 0U; i < 8U; ++i) {
        add_byte(hash, (unsigned char)((bits >> (56U - 8U * i)) & 0xffU));
    }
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
