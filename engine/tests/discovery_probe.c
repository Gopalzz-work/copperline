#ifdef COPPERLINE_TEST_WINDOWS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include <stdio.h>
#include <string.h>
#include "platform/platform.h"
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

static int print_discovered(void)
{
    static CpDiscoveryWork work; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    CpDiscoveredCli found[CP_MAX_DISCOVERY];
    bool limit_exceeded = false;
    bool scan_error = false;
    size_t count = cp_platform_discover_kicad(&work, found,
        CP_MAX_DISCOVERY, &limit_exceeded, &scan_error);
    char digits[32] = {0};
    CpText text;
    cp_text_init(&text, digits, sizeof digits);
    cp_text_uint(&text, (unsigned long long)count);
    if (text.failed) {
        return 1;
    }
    return print_pair("discovered=", digits);
}

int main(int argc, char **argv)
{
    if (argc == 2 && argv != NULL && argv[1] != NULL
        && strcmp(argv[1], "--discover") == 0) {
        return print_discovered();
    }
    if (argc != 3 || argv == NULL || argv[1] == NULL || argv[2] == NULL) {
        return 1;
    }
#ifdef COPPERLINE_TEST_WINDOWS
    if (SetEnvironmentVariableA("ProgramFiles", argv[1]) == 0) {
        return 1;
    }
#else
    (void)argv[1];
#endif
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
