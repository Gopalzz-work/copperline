// SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note
#include <stdio.h>
#include "../src/platform/platform.h"
#include <string.h>

int main(int argc, char *argv[])
{
    const char *updates = setting("ARDUINO_UPDATER_ENABLE_NOTIFICATION");
    if (!updates || strcmp(updates, "false") != 0) {
        return 1;
    }
    Path path;
    if (!copy(path, CAP, setting("FAKE_DATA"))) {
        return 1;
    }
    if (argc == 5 && strcmp(argv[1], "config") == 0) {
        for (size_t i = 0; i < CAP && path[i]; ++i) {
            path[i] = (char)(path[i] == '\\' ? '/' : path[i]);
        }
        return printf("\"%s\"\n", path) < 0;
    }
    if (!append(path, "/compiled")) {
        return 1;
    }
    FILE *f = fopen(path, "wb");
    if (!f || fclose(f) != 0 || argc != 10 || strcmp(argv[1], "compile") != 0
        || strcmp(argv[2], "--json") != 0 || strcmp(argv[3], "--warnings") != 0
        || strcmp(argv[4], "all") != 0 || strcmp(argv[5], "--fqbn") != 0
        || strcmp(argv[6], "arduino:avr:uno") != 0 || strcmp(argv[7], "--build-path") != 0) {
        return 1;
    }
    return puts("{\"success\":true,\"builder_result\":{\"executable_sections_size\":"
                "[{\"name\":\"text\",\"size\":444},{\"name\":\"data\",\"size\":9}]}}") < 0;
}
