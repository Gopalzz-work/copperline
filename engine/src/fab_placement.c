#include "fab.h"
#include "platform/platform.h"
#include "text.h"

enum { MICRO = 1000000, TURN = 360 };

/* Write value / 1000000 with 6 decimals. */
static void add_decimal(CpText *text, int32_t value)
{
    int64_t wide = value;
    int64_t size = wide < 0 ? -wide : wide;
    int64_t part = size % MICRO;
    cp_text_add(text, wide < 0 ? "-" : "");
    cp_text_uint(text, (unsigned long long)(size / MICRO));
    cp_text_char(text, '.');
    for (int64_t digit = MICRO / 10; digit > 0; digit /= 10) {
        cp_text_char(text, (char)('0' + (part / digit) % 10));
    }
}

static void add_quoted(CpText *text, const char *value)
{
    cp_text_char(text, '"');
    for (size_t i = 0U; value[i] != '\0'; ++i) {
        if (value[i] == '"') {
            cp_text_char(text, '"');
        }
        cp_text_char(text, value[i]);
    }
    cp_text_char(text, '"');
}

static void add_part(const CpFabWork *work, const CpFabPlaced *placed, CpText *text)
{
    int64_t turn = (int64_t)TURN * MICRO;
    int64_t angle = ((int64_t)placed->angle + cp_fab_correction(work, placed)) % turn;
    angle += angle < 0 ? turn : 0;
    add_quoted(text, &work->store.names[placed->reference]);
    cp_text_char(text, ',');
    add_quoted(text, &work->store.names[placed->value]);
    cp_text_char(text, ',');
    add_quoted(text, &work->store.names[placed->footprint]);
    cp_text_char(text, ',');
    add_decimal(text, placed->at.x);
    cp_text_char(text, ',');
    add_decimal(text, placed->at.y);
    cp_text_char(text, ',');
    add_decimal(text, (int32_t)angle);
    cp_text_add(text, placed->bottom ? ",Bottom\n" : ",Top\n");
}

static bool write_error(CpError *error, const char *reason, const char *message)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason, message,
                 "Name a new file in an existing directory.");
    return false;
}

/* A name without a directory is in the current one. */
static bool find_target(const char *path, char root[CP_PATH_CAP], char target[CP_PATH_CAP])
{
    char full[CP_PATH_CAP];
    char parent[CP_PATH_CAP];
    char base[CP_NAME_CAP];
    CpText text;
    bool has_parent = false;
    for (size_t i = 0U; path[i] != '\0'; ++i) {
        has_parent = (bool)(has_parent || cp_platform_is_path_separator(path[i]));
    }
    cp_text_init(&text, full, sizeof full);
    cp_text_add(&text, has_parent ? "" : "./");
    cp_text_add(&text, path);
    return (bool)(!text.failed && cp_path_split_parent(parent, base, full)
                  && cp_platform_canonical(root, parent) && cp_path_join(target, root, base));
}

bool cp_fab_placement_write(CpFabWork *work, const char *path, CpError *error)
{
    char root[CP_PATH_CAP];
    char target[CP_PATH_CAP];
    CpPlatformFile file;
    CpText text;
    /* The rows are in the store, so the buffer of the input is free. */
    cp_text_init(&text, work->text, sizeof work->text);
    cp_text_add(&text, "Designator,Val,Package,Mid X,Mid Y,Rotation,Layer\n");
    for (size_t i = 0U; i < work->placed_count; ++i) {
        add_part(work, &work->placed[i], &text);
    }
    if (text.failed || !find_target(path, root, target)) {
        return write_error(error, "invalid_output", "The output path is not valid.");
    }
    if (cp_platform_entry_kind(target) != CP_ENTRY_NONE) {
        return write_error(error, "output_exists", "The output file already exists. Copperline does not replace it.");
    }
    if (cp_platform_file_create(&file, root, target) != CP_FILE_OK) {
        return write_error(error, "output_failed", "The output file cannot be created.");
    }
    bool written = (bool)(cp_platform_file_write(&file, work->text, text.len) == CP_FILE_OK);
    bool closed = cp_platform_file_close(&file);
    if (!written || !closed) {
        const char *message = cp_platform_unlink(target)
            ? "The output file cannot be written completely. It was removed."
            : "The output file cannot be written completely. Remove it.";
        return write_error(error, "output_failed", message);
    }
    return true;
}
