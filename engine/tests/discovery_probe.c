#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include "status.h"
#include "toolchain.h"

static int print_pair(const char *key, const char *value)
{
    if (fputs(key, stdout) == EOF || fputs(value, stdout) == EOF
        || fputc('\n', stdout) == EOF) {
        return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 3 || argv == NULL || argv[1] == NULL || argv[2] == NULL) {
        return 1;
    }
    if (SetEnvironmentVariableA("ProgramFiles", argv[1]) == 0) {
        return 1;
    }
    CpToolchain toolchain = {0}; // NOLINT(readability-implicit-bool-conversion)
    CpError error = {0};
    if (!cp_toolchain_resolve(&toolchain, argv[2], &error)) {
        if (print_pair("category=", error.category) != 0
            || print_pair("reason=", error.reason) != 0) {
            return 1;
        }
        return (int)error.status;
    }
    if (print_pair("ok=", "true") != 0) {
        return 1;
    }
    char count[32] = {0};
    CpText count_text;
    cp_text_init(&count_text, count, sizeof count);
    cp_text_uint(&count_text, (unsigned long long)toolchain.candidate_count);
    if (count_text.failed || print_pair("available=", count) != 0) {
        return 1;
    }
    if (toolchain.selected_index >= 0
        && (size_t)toolchain.selected_index < toolchain.candidate_count) {
        const CpCandidate *selected =
            &toolchain.candidates[(size_t)toolchain.selected_index];
        if (print_pair("selected=", selected->path) != 0) {
            return 1;
        }
    }
    if (print_pair("reason=", toolchain.selection_reason) != 0) {
        return 1;
    }
    return 0;
}
