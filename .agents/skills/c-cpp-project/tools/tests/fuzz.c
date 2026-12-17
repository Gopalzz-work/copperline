// SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note
#include "../src/verify.h"
#include <stdlib.h>

/* The libFuzzer ABI supplies the buffer. Never invoke tools from this harness. */
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    static Json j;
    if (!data || size > MAX_INPUT_BYTES) {
        return 0;
    }
    for (size_t i = 0; i < size; ++i) {
        if (!data[i]) {
            return 0;
        }
        j.text[i] = (char)data[i];
    }
    j.text[size] = '\0';
    if (!decode(&j)) {
        return 0;
    }
    if (j.end < 2 || j.end > TOKENS || j.token[1].next != j.end) {
        abort();
    }
    for (size_t i = 1; i < j.end; ++i) {
        if (j.token[i].start >= size || j.token[i].next <= i || j.token[i].next > j.end) {
            abort();
        }
    }
    Path detail = {0};
    if ((compare(&j, detail) || lines(&j, 0, detail)) && !*detail) {
        abort();
    }
    return 0;
}
