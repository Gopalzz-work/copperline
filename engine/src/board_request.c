#include "board_request.h"
#include "board_args.h"
#include "board_json.h"
#include "platform/platform.h"
#include "text.h"

#define FILE_SUFFIX ".json"
#define NEW_SUFFIX ".new"

static const char schema[] = "copperline.decision-request.v1";
static const char *const action_names[] = {"approve", "waive", "accept", "remove", "adopt"};

enum {
    DIGITS = 4,
    FILE_NAME_CAP = 16,
    /* Another command can take a number at the same time. */
    ATTEMPTS = 10
};

const char *cp_request_action_name(CpRequestAction action)
{
    size_t i = (size_t)action;
    return i < (size_t)CP_REQUEST_ACTION_COUNT ? action_names[i] : "";
}

bool cp_request_action_find(const char *name, CpRequestAction *action)
{
    for (int i = 0; i < (int)CP_REQUEST_ACTION_COUNT; ++i) {
        if (cp_text_is(name, action_names[i])) {
            *action = (CpRequestAction)i;
            return true;
        }
    }
    return false;
}

static bool unreadable(CpError *error)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "requests_unreadable",
        "The directory with the requests of this board cannot be read.",
        "Check the rights of the '.requests' directory beside the board.");
    return false;
}

static bool not_written(CpError *error)
{
    cp_error_set(error, CP_STATUS_INTERNAL, "io_error", "request_not_written",
        "The request cannot be written, so the engineer does not see it.",
        "Make the directory of the board writable, or tell the engineer about the request yourself.");
    return false;
}

static bool too_many(CpError *error)
{
    cp_error_set(error, CP_STATUS_GATE, "human_gate", "too_many_requests",
        "The board has too many open requests, so this one was not added.",
        "Ask the engineer to decide about the open requests and to delete their files.");
    return false;
}

/* Reading */

/* "0012.json" is 12. Return 0 for another name. */
static uint32_t name_number(const char *name)
{
    uint32_t number = 0U;
    for (size_t i = 0U; i < (size_t)DIGITS; ++i) {
        if (name[i] < '0' || name[i] > '9') {
            return 0U;
        }
        number = (number * 10U) + (uint32_t)(unsigned char)(name[i] - '0');
    }
    return cp_text_is(&name[DIGITS], FILE_SUFFIX) ? number : 0U;
}

static bool read_text(const CpJsonTree *tree, const char *key, char *out, size_t cap)
{
    int index = cp_json_tree_member(tree, 0, key);
    const CpJsonNode *node = cp_json_tree_node(tree, index);
    return (bool)(node != NULL && node->kind == CP_JSON_TOKEN_STRING
                  && cp_text_clean(cp_json_tree_text(tree, index), cap, CP_TEXT_FIELD)
                  && cp_copy(out, cap, cp_json_tree_text(tree, index)));
}

/* Read "fnv1a64:0123456789abcdef". */
static bool read_hash(const CpJsonTree *tree, uint64_t *hash)
{
    char text[32];
    char again[32];
    uint64_t value = 0U;
    size_t start = 0U;
    if (!read_text(tree, "board_hash", text, sizeof text)) {
        return false;
    }
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        start = text[i] == ':' ? i + 1U : start;
    }
    for (size_t i = start; i < start + 16U && text[i] != '\0'; ++i) {
        bool digit = (bool)(text[i] >= '0' && text[i] <= '9');
        unsigned nibble = digit ? (unsigned)(text[i] - '0') : (unsigned)(text[i] - 'a') + 10U;
        value = (value << 4U) | (uint64_t)(nibble & 15U);
    }
    *hash = value;
    /* The same text again proves that each character was correct. */
    return (bool)(cp_hash_format(again, value) && cp_text_is(text, again));
}

static bool parse(const CpJsonTree *tree, CpBoardRequest *item)
{
    char value[CP_NAME_CAP];
    return (bool)(read_text(tree, "schema", value, sizeof value) && cp_text_is(value, schema)
                  && read_text(tree, "action", value, sizeof value)
                  && cp_request_action_find(value, &item->action)
                  && read_text(tree, "target", item->target, sizeof item->target)
                  && read_text(tree, "statement", item->statement, sizeof item->statement)
                  && read_text(tree, "reason", item->reason, sizeof item->reason)
                  && read_hash(tree, &item->board_hash));
}

static bool read_file(CpBoardRequests *requests, const CpDirRef *dir, const char *name,
                      size_t *len)
{
    CpPlatformFile file = {-1, NULL, false, {0}};
    size_t got = 1U;
    bool good = true;
    *len = 0U;
    if (cp_platform_file_open_at(&file, dir, name) != CP_FILE_OK) {
        return false;
    }
    for (size_t step = 0U; step < sizeof requests->text && good && got > 0U
         && *len < sizeof requests->text; ++step) {
        good = (bool)(cp_platform_file_read(&file, requests->text + *len,
            sizeof requests->text - *len, &got) == CP_FILE_OK);
        *len += got;
    }
    return (bool)(cp_platform_file_close(&file) && good && *len < sizeof requests->text);
}

/* A file that is not a request stays in the list, so that the engineer sees
 * that something is wrong with it. */
static void load_item(CpBoardRequests *requests, const CpDirRef *dir, const char *name)
{
    uint32_t number = name_number(name);
    CpBoardRequest *item = &requests->items[requests->count];
    size_t len = 0U;
    if (number == 0U) {
        return;
    }
    cp_zero_bytes(item, sizeof *item);
    item->readable = (bool)(read_file(requests, dir, name, &len)
                            && cp_json_tree_parse(&requests->tree, requests->text, len)
                                == CP_JSON_TREE_OK
                            && parse(&requests->tree, item));
    item->number = number;
    requests->last = number > requests->last ? number : requests->last;
    requests->count++;
}

/* The files of the requests come first, in the order of their numbers. The
 * platform sorts only a part of a long list. */
static void sort_names(CpBoardRequests *requests, size_t count)
{
    char name[CP_NAME_CAP];
    for (size_t i = 1U; i < count; ++i) {
        size_t at = i;
        uint32_t number = name_number(requests->names[i]);
        cp_copy_bytes(name, requests->names[i], sizeof name);
        for (; at > 0U && name_number(requests->names[at - 1U]) > number; --at) {
            cp_copy_bytes(requests->names[at], requests->names[at - 1U], sizeof name);
        }
        cp_copy_bytes(requests->names[at], name, sizeof name);
    }
}

bool cp_requests_load(CpBoardRequests *requests, const char *board, CpError *error)
{
    CpDirRef dir;
    size_t found = 0U;
    requests->count = 0U;
    requests->last = 0U;
    cp_platform_dir_init(&dir);
    if (!cp_board_args_beside(board, CP_REQUEST_SUFFIX, requests->directory)) {
        return unreadable(error);
    }
    if (cp_platform_entry_kind(requests->directory) == CP_ENTRY_NONE) {
        return true;
    }
    if (!cp_platform_dir_open(&dir, requests->directory)) {
        return unreadable(error);
    }
    CpScanStatus scan = cp_platform_list_matching(requests->directory, FILE_SUFFIX,
        requests->names, (size_t)CP_REQUEST_MAX + 1U, &found);
    if (scan == CP_SCAN_OK && found <= (size_t)CP_REQUEST_MAX) {
        sort_names(requests, found);
        for (size_t i = 0U; i < found; ++i) {
            load_item(requests, &dir, requests->names[i]);
        }
    }
    bool closed = cp_platform_dir_close(&dir);
    if (scan == CP_SCAN_TRUNCATED || found > (size_t)CP_REQUEST_MAX) {
        return too_many(error);
    }
    /* After a stop, each file looks as if it cannot be read. */
    return scan == CP_SCAN_OK && closed && !cp_platform_interrupted() ? true
        : unreadable(error);
}

/* Writing */

static void file_name(uint32_t number, const char *suffix, char out[FILE_NAME_CAP])
{
    CpText text;
    cp_text_init(&text, out, FILE_NAME_CAP);
    for (uint32_t scale = 1000U; scale > 0U; scale /= 10U) {
        cp_text_char(&text, (char)('0' + (int)(number / scale % 10U)));
    }
    cp_text_add(&text, suffix);
}

static size_t write_text(CpBoardRequests *requests, const CpBoardRequest *item)
{
    CpSink sink;
    CpBoardJson json;
    cp_sink_buffer(&sink, requests->text, sizeof requests->text);
    cp_board_json_init(&json, &sink);
    cp_board_json_first(&json, "schema");
    cp_board_json_string(&json, schema);
    cp_board_json_field(&json, "action");
    cp_board_json_string(&json, cp_request_action_name(item->action));
    cp_board_json_field(&json, "target");
    cp_board_json_string(&json, item->target);
    cp_board_json_field(&json, "statement");
    cp_board_json_string(&json, item->statement);
    cp_board_json_field(&json, "reason");
    cp_board_json_string(&json, item->reason);
    cp_board_json_field(&json, "board_hash");
    cp_board_json_hash(&json, item->board_hash);
    return cp_board_json_finish(&json) && !cp_sink_overflowed(&sink) ? sink.len : 0U;
}

/* The board can be in a directory behind a link. The directory of the requests
 * cannot be a link. */
static bool open_directory(const CpBoardRequests *requests, CpDirRef *dir)
{
    char full[CP_PATH_CAP];
    char parent[CP_PATH_CAP];
    char real[CP_PATH_CAP];
    char name[CP_NAME_CAP];
    CpDirRef above;
    CpText text;
    cp_text_init(&text, full, sizeof full);
    cp_text_add(&text, cp_platform_is_absolute(requests->directory) ? "" : "./");
    cp_text_add(&text, requests->directory);
    cp_platform_dir_init(&above);
    if (text.failed || !cp_path_split_parent(parent, name, full)
        || !cp_platform_canonical(real, parent) || !cp_platform_dir_open(&above, real)) {
        return false;
    }
    CpDirResult made = cp_platform_dir_make_at(&above, name);
    bool good = (bool)((made == CP_DIR_OK || made == CP_DIR_EXISTS)
                       && cp_platform_dir_open_at(&above, name, dir));
    return (bool)(cp_platform_dir_close(&above) && good);
}

/* made says if this command created the file, so that it can delete it again. */
static bool write_new(const CpBoardRequests *requests, const CpDirRef *dir, const char *name,
                      size_t len, bool *made)
{
    CpPlatformFile file = {-1, NULL, false, {0}};
    *made = (bool)(cp_platform_file_create_at(&file, dir, name) == CP_FILE_OK);
    if (!*made) {
        return false;
    }
    bool good = (bool)(cp_platform_file_write(&file, requests->text, len) == CP_FILE_OK
                       && cp_platform_file_flush(&file));
    return (bool)(cp_platform_file_close(&file) && good);
}

/* Write a complete file with another name first, then give it its number. The
 * move refuses an existing file, so no request replaces another one. Return the
 * number, or 0. */
static uint32_t add_file(const CpBoardRequests *requests, const CpDirRef *dir, size_t len)
{
    char before[FILE_NAME_CAP];
    char after[FILE_NAME_CAP];
    for (uint32_t i = 1U; i <= (uint32_t)ATTEMPTS; ++i) {
        uint32_t number = requests->last + i;
        if (number > (uint32_t)CP_REQUEST_NUMBER_MAX) {
            return 0U;
        }
        file_name(number, NEW_SUFFIX, before);
        file_name(number, FILE_SUFFIX, after);
        bool made = false;
        bool wrote = write_new(requests, dir, before, len, &made);
        if (wrote && cp_platform_file_move_at(dir, before, dir, after)) {
            return cp_platform_dir_flush(dir) ? number : 0U;
        }
        if (made) {
            (void)cp_platform_unlink_at(dir, before);
        }
        /* Another command has this file or completed it, or an interrupted one
         * left it. Then use the next number. */
        if (!wrote && (made || (cp_platform_entry_kind_at(dir, before) == CP_ENTRY_NONE
                                && cp_platform_entry_kind_at(dir, after) == CP_ENTRY_NONE))) {
            return 0U;
        }
    }
    return 0U;
}

static bool same(const CpBoardRequest *left, const CpBoardRequest *right)
{
    return (bool)(left->readable && left->action == right->action
                  && cp_text_is(left->target, right->target)
                  && cp_text_is(left->statement, right->statement)
                  && cp_text_is(left->reason, right->reason)
                  && left->board_hash == right->board_hash);
}

static bool give_file(const CpBoardRequests *requests, uint32_t number, char file[CP_PATH_CAP])
{
    char name[FILE_NAME_CAP];
    file_name(number, FILE_SUFFIX, name);
    return cp_path_join(file, requests->directory, name);
}

bool cp_requests_add(CpBoardRequests *requests, CpBoardRequest *request, bool *repeated,
                     char file[CP_PATH_CAP], CpError *error)
{
    CpDirRef dir;
    *repeated = false;
    for (size_t i = 0U; i < requests->count; ++i) {
        if (same(&requests->items[i], request)) {
            *repeated = true;
            request->number = requests->items[i].number;
            return give_file(requests, request->number, file) ? true : not_written(error);
        }
    }
    if (requests->count >= (size_t)CP_REQUEST_MAX) {
        return too_many(error);
    }
    size_t len = write_text(requests, request);
    cp_platform_dir_init(&dir);
    request->number = 0U;
    if (len > 0U && open_directory(requests, &dir)) {
        request->number = add_file(requests, &dir, len);
    }
    bool closed = cp_platform_dir_close(&dir);
    return request->number > 0U && closed && give_file(requests, request->number, file)
        ? true : not_written(error);
}
