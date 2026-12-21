#include <stdio.h>
#include <string.h>
#include "../src/cp_limits.h"
#include "../src/platform/platform.h"
#include "../src/text.h"

enum {
    WRAP_OUT_CAP = 65536,
    WRAP_ARGS_MAX = 8,
    WRAP_TIMEOUT_MS = 30000,
    WRAP_MODE_CAP = 32
};

static void trim_line(char *line)
{
    size_t len = strlen(line);
    while (len > 0U) {
        char c = line[len - 1U];
        if (c != '\n' && c != '\r' && c != ' ' && c != '\t') {
            break;
        }
        line[len - 1U] = '\0';
        len--;
    }
}

static bool read_conf(const char *argv0, char real[CP_PATH_CAP],
                      char mode[WRAP_MODE_CAP])
{
    char path[CP_PATH_CAP];
    const char suffix[] = ".conf";
    size_t len = 0U;
    if (argv0 == NULL) {
        return false;
    }
    while (argv0[len] != '\0') {
        len++;
        if (len + sizeof suffix > sizeof path) {
            return false;
        }
    }
    for (size_t i = 0U; i < len; ++i) {
        path[i] = argv0[i];
    }
    for (size_t i = 0U; i < sizeof suffix; ++i) {
        path[len + i] = suffix[i];
    }
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    char real_line[CP_PATH_CAP];
    char mode_line[WRAP_MODE_CAP];
    bool ok = (bool)(fgets(real_line, (int)sizeof real_line, file) != NULL
                     && fgets(mode_line, (int)sizeof mode_line, file) != NULL);
    if (fclose(file) != 0) {
        ok = false;
    }
    if (!ok) {
        return false;
    }
    trim_line(real_line);
    trim_line(mode_line);
    if (real_line[0] == '\0' || !cp_platform_is_absolute(real_line)) {
        return false;
    }
    if (!cp_copy(real, CP_PATH_CAP, real_line)
        || !cp_copy(mode, WRAP_MODE_CAP, mode_line)) {
        return false;
    }
    return (bool)(mode[0] == '\0' || strcmp(mode, "extra") == 0
                  || strcmp(mode, "drop_net") == 0);
}

static bool append_bytes(char *dst, size_t cap, size_t *used,
                         const char *src, size_t len)
{
    if (*used + len >= cap) {
        return false;
    }
    for (size_t i = 0U; i < len; ++i) {
        dst[*used + i] = src[i];
    }
    *used += len;
    dst[*used] = '\0';
    return true;
}

typedef struct {
    size_t start;
    size_t end;
} WrapRange;

static bool marker_at(const char *in, size_t len, size_t pos,
                      size_t *content_start)
{
    static const char marker[] = "\"supported_operations\":[";
    size_t marker_len = sizeof marker - 1U;
    if (len - pos < marker_len || memcmp(in + pos, marker, marker_len) != 0) {
        return false;
    }
    *content_start = pos + marker_len;
    return true;
}

static bool marker_range(size_t start, const char *in, size_t len,
                         WrapRange *range)
{
    size_t end = start;
    while (end < len && in[end] != ']') {
        end++;
    }
    if (end >= len) {
        return false;
    }
    range->start = start;
    range->end = end;
    return true;
}

static bool find_marker(const char *in, size_t len, WrapRange *range)
{
    for (size_t pos = 0U; pos < len; ++pos) {
        size_t start = 0U;
        if (marker_at(in, len, pos, &start)) {
            return marker_range(start, in, len, range);
        }
    }
    return false;
}

static bool choose_replacement(const char *in, size_t start, size_t end,
                               const char *mode, const char **replacement,
                               size_t *replacement_len)
{
    static const char known[] =
        "\"inspect_project\",\"inspect_sheets\",\"inspect_part\",\"inspect_net\"";
    static const char extra_ops[] =
        "\"inspect_project\",\"inspect_sheets\",\"inspect_part\",\"inspect_net\",\"future_adapter_operation\"";
    static const char dropped_ops[] =
        "\"inspect_project\",\"inspect_sheets\",\"inspect_part\"";
    size_t known_len = sizeof known - 1U;
    if (end - start != known_len
        || memcmp(in + start, known, known_len) != 0) {
        return false;
    }
    if (strcmp(mode, "extra") == 0) {
        *replacement = extra_ops;
        *replacement_len = sizeof extra_ops - 1U;
        return true;
    }
    if (strcmp(mode, "drop_net") == 0) {
        *replacement = dropped_ops;
        *replacement_len = sizeof dropped_ops - 1U;
        return true;
    }
    return false;
}

static bool transform(const char *in, size_t len, const char *mode,
                      char *out, size_t cap, size_t *out_len)
{
    WrapRange range = {0U, 0U};
    const char *replacement = NULL;
    size_t replacement_len = 0U;
    if (mode[0] == '\0' || !find_marker(in, len, &range)) {
        if (len >= cap) {
            return false;
        }
        for (size_t i = 0U; i < len; ++i) {
            out[i] = in[i];
        }
        out[len] = '\0';
        *out_len = len;
        return true;
    }
    if (!choose_replacement(in, range.start, range.end, mode, &replacement,
                            &replacement_len)) {
        return false;
    }
    size_t used = 0U;
    if (!append_bytes(out, cap, &used, in, range.start)
        || !append_bytes(out, cap, &used, replacement, replacement_len)
        || !append_bytes(out, cap, &used, in + range.end, len - range.end)) {
        return false;
    }
    *out_len = used;
    return true;
}

static int report_error(const char *message)
{
    if (fputs(message, stderr) == EOF) {
        return 1;
    }
    return 1;
}

int main(int argc, char **argv)
{
    static char captured[WRAP_OUT_CAP];
    static char modified[WRAP_OUT_CAP];
    char real[CP_PATH_CAP];
    char mode[WRAP_MODE_CAP];
    if (argc < 1 || argc > WRAP_ARGS_MAX || !read_conf(argv[0], real, mode)) {
        return report_error("engine wrapper: missing or invalid configuration\n");
    }
    const char *child[WRAP_ARGS_MAX + 1];
    child[0] = real;
    for (int i = 1; i < argc; ++i) {
        child[i] = argv[i];
    }
    child[argc] = NULL;
    size_t captured_len = 0U;
    int exit_code = 0;
    CpSpawnResult result = cp_platform_spawn_capture(child, WRAP_TIMEOUT_MS,
        NULL, NULL, captured, sizeof captured, &captured_len, &exit_code);
    if (result != CP_SPAWN_OK && result != CP_SPAWN_EXIT) {
        if (fprintf(stderr, "engine wrapper: child spawn failed (%d)\n",
                    (int)result) < 0) {
            return 1;
        }
        return 1;
    }
    size_t modified_len = 0U;
    if (!transform(captured, captured_len, mode, modified, sizeof modified,
                   &modified_len)) {
        return report_error("engine wrapper: cannot modify engine output\n");
    }
    if (modified_len > 0U
        && fwrite(modified, 1U, modified_len, stdout) != modified_len) {
        return 1;
    }
    if (fflush(stdout) != 0) {
        return 1;
    }
    return exit_code;
}
