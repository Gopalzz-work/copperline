/* Fuzz mode "obligation" of copperline-fuzz-parser. */
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "../src/layout_obligation_file.h"
#include "parts_fuzz.h"

CpPartsFuzz cp_fuzz_layout_obligation;

/* The text of a set is at most a small multiple of its input, because each
 * escape has six bytes at most. */
enum { TEXT_CAP = 16 * 1024 * 1024 };

/* A file that the reader accepts gives the same bytes after a second round. */
int cp_fuzz_layout_obligation(const CpFuzzInput *input, unsigned *sink)
{
    static CpOblSet set; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static CpLayoutProfile profile; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static CpJsonTree tree; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static char first[TEXT_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static char second[TEXT_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    CpError error;
    CpSink out;
    bool ok = cp_profile_load(&profile, input->data, input->len, &tree, &error);
    *sink ^= (unsigned)ok;
    if (!cp_obl_load(&set, input->data, input->len, &tree, &error)) {
        *sink ^= (unsigned)set.count;
        if (set.count != 0U) {
            abort();
        }
        return 0;
    }
    cp_sink_buffer(&out, first, sizeof first);
    if (!cp_obl_write(&set, &out)) {
        abort();
    }
    size_t len = out.len;
    if (!cp_obl_load(&set, first, len, &tree, &error)) {
        abort();
    }
    cp_sink_buffer(&out, second, sizeof second);
    if (!cp_obl_write(&set, &out) || out.len != len
        || memcmp(first, second, len) != 0) {
        abort();
    }
    return 0;
}
