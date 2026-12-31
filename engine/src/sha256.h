#ifndef COPPERLINE_SHA256_H
#define COPPERLINE_SHA256_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* SHA-256 of FIPS 180-4. The digest of a preview binds a decision to exact
 * bytes, so it needs more than the hash that finds accidents. It is not a
 * signature: it does not show who made or confirmed the preview. */
enum {
    CP_SHA256_BLOCK = 64,
    CP_SHA256_WORDS = 8,
    CP_SHA256_CAP = 65
};

typedef struct {
    uint32_t state[CP_SHA256_WORDS];
    unsigned char block[CP_SHA256_BLOCK];
    size_t used;
    uint64_t bytes;
} CpSha256;

void cp_sha256_init(CpSha256 *hash);
void cp_sha256_update(CpSha256 *hash, const void *data, size_t length);
/* Add a text and one line feed. */
void cp_sha256_line(CpSha256 *hash, const char *text);
/* Write 64 lowercase hexadecimal digits. The object needs a new init. */
void cp_sha256_final(CpSha256 *hash, char out[CP_SHA256_CAP]);
/* True for 64 lowercase hexadecimal digits. */
bool cp_sha256_text_ok(const char *text);

#endif
