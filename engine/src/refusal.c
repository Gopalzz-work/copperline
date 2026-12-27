#include "refusal.h"
#include "board.h"
#include "text.h"

/* SHOWN_MAX is the most weight of a text of the caller in an error, and
 * SHOWN_CAP has space for it and its size. */
enum { MAX_TABLES = 4, SHOWN_MAX = 300, SHOWN_CAP = SHOWN_MAX + 40 };

#define NONE_FOUND "0 found"
#define MANY_FOUND "2 or more found"
#define EXACTLY_ONE "exactly 1"

static const CpRefusalRule board_rules[] = {
    /* The file. */
    {"missing_board", NULL, "board_file", CP_REFUSAL_FILE, "no file", "a readable board file"},
    {"unreadable_board", NULL, "board_file", CP_REFUSAL_FILE, "a file that cannot be read",
     "a readable board file that does not change"},
    {"limit_exceeded", "256 MiB", "board_size", CP_REFUSAL_FILE, "more than 268435456 bytes",
     "268435456 bytes"},
    {"limit_exceeded", "nested deeper", "board_depth", CP_REFUSAL_FILE, "65 levels or more",
     "64 levels"},
    {"limit_exceeded", "index of this board", "index_memory", CP_REFUSAL_FILE,
     "more memory than the index can have", "268435456 bytes with the board"},
    {"malformed_board", NULL, "board_text", CP_REFUSAL_FILE, "text that is not a complete board",
     "a board file that KiCad can open"},
    {"not_a_board", NULL, "board_text", CP_REFUSAL_FILE, "a file of another kind",
     "a file that starts with kicad_pcb"},
    {"board_format_newer", NULL, "board_format", CP_REFUSAL_FILE, "a newer format",
     "a format that this version of Copperline knows"},
    {"board_format_older", NULL, "board_format", CP_REFUSAL_FILE, "an older format",
     "a format that this version of Copperline knows"},
    {"unknown_board_items", NULL, "board_items", CP_REFUSAL_FILE, "1 or more unknown items",
     "0 unknown items"},
    {"unsupported_object", NULL, "board_items", CP_REFUSAL_FILE,
     "an object that the index cannot read", "0 such objects"},
    /* The object of the request. */
    {"object_not_found", NULL, "object_exists", CP_REFUSAL_QUERY, NONE_FOUND, EXACTLY_ONE},
    {"object_ambiguous", NULL, "object_unique", CP_REFUSAL_QUERY, MANY_FOUND, EXACTLY_ONE},
    {"object_not_a_track", NULL, "object_kind", CP_REFUSAL_QUERY, "another kind of object",
     "a track segment or arc"},
    {"object_incomplete", NULL, "object_fields", CP_REFUSAL_QUERY,
     "not one start, one end and one width", "one start, one end and one width"},
    /* The edit. */
    {"invalid_width", NULL, "track_width", CP_REFUSAL_ARGUMENT, NULL,
     "0.000001 to 2147.483637 mm, as KiCad writes it"},
    {"read_only_board", NULL, "edit_permitted", CP_REFUSAL_FILE, "a board that is read-only",
     "a board of a KiCad version in the format profile"},
    {"edit_refused", NULL, "edit_permitted", CP_REFUSAL_QUERY,
     "an edit that changes more than the width", "only the width of one track"},
    {"edit_mismatch", NULL, "edit_result", CP_REFUSAL_QUERY, "another width than requested",
     "the requested width"},
    /* The copy. */
    {"invalid_destination", NULL, "destination", CP_REFUSAL_OUTPUT, "a name that cannot be used",
     "a new .kicad_pcb file in an existing directory"},
    {"limit_exceeded", "path of the copy", "destination", CP_REFUSAL_OUTPUT,
     "a path that is too long", "1001 bytes, and 110 for the name"},
    {"destination_exists", NULL, "destination", CP_REFUSAL_OUTPUT, "a file with this name",
     "no file with this name"},
    {"staging_exists", NULL, "destination", CP_REFUSAL_OUTPUT, "a directory of an earlier copy",
     "no such directory"},
    {"source_changed", NULL, "board_file", CP_REFUSAL_FILE, "other bytes than at the start",
     "the same bytes during the copy"},
    {"write_failed", NULL, "write", CP_REFUSAL_OUTPUT, "not all bytes written", "all bytes"},
    {"publish_failed", NULL, "write", CP_REFUSAL_OUTPUT, "a copy without its name",
     "a copy with its name"},
    {"verify_failed", NULL, "write", CP_REFUSAL_OUTPUT, "a copy that is different",
     "a copy with equal bytes"},
    {"cleanup_failed", "directory handle", "write", CP_REFUSAL_OUTPUT,
     "a directory that did not close", "a directory that closes without an error"},
    {"cleanup_failed", NULL, "write", CP_REFUSAL_OUTPUT, "a temporary directory that stays",
     "no temporary directory"},
    /* The machine and the engine. */
    {"out_of_memory", NULL, "memory", CP_REFUSAL_FILE, "not sufficient memory",
     "memory for the board and its index"},
    {"read_close_failed", NULL, "board_file", CP_REFUSAL_FILE, "a file that did not close",
     "a file that closes without an error"},
    {"index_mismatch", NULL, "index_result", CP_REFUSAL_FILE,
     "an index that does not agree with the board", "an equal number of objects"},
    /* The arguments. */
    {"usage", "--from and --limit need", "arguments", CP_REFUSAL_ARGUMENT, NULL,
     "only with a question, such as --net"},
    {"usage", "--from needs", "arguments", CP_REFUSAL_ARGUMENT, NULL,
     "a whole number, and from 1 for --limit"},
    {"usage", "--list accepts", "arguments", CP_REFUSAL_ARGUMENT, NULL,
     "parts, nets, layers or zones"},
    {"usage", NULL, "arguments", CP_REFUSAL_ARGUMENT, NULL,
     "the options of the usage line, each one time with a value of 1 to 1023 bytes"}
};

const CpRefusalTable cp_board_refusals = {
    board_rules, sizeof board_rules / sizeof board_rules[0], NULL
};

static bool contains(const char *text, const char *part)
{
    for (size_t at = 0U; at < (size_t)CP_ERROR_CAP && text[at] != '\0'; ++at) {
        size_t i = 0U;
        while (part[i] != '\0' && text[at + i] == part[i]) {
            i++;
        }
        if (part[i] == '\0') {
            return true;
        }
    }
    return false;
}

static const CpRefusalRule *find_in(const CpRefusalTable *table, const CpError *error)
{
    for (size_t i = 0U; i < table->count; ++i) {
        const CpRefusalRule *rule = &table->rules[i];
        if (cp_text_is(error->reason, rule->reason)
            && (rule->message == NULL || contains(error->message, rule->message))) {
            return rule;
        }
    }
    return NULL;
}

const CpRefusalRule *cp_refusal_find(const CpRefusalTable *table, const CpError *error)
{
    const CpRefusalTable *from = table;
    for (size_t step = 0U; step < (size_t)MAX_TABLES && from != NULL; ++step) {
        const CpRefusalRule *rule = find_in(from, error);
        if (rule != NULL) {
            return rule;
        }
        from = from->next;
    }
    return NULL;
}

static const char *name_of(CpRefusalObject object, const CpRefusalFacts *facts)
{
    switch (object) {
    case CP_REFUSAL_QUERY:
        return facts->query;
    case CP_REFUSAL_ARGUMENT:
        return facts->argument;
    case CP_REFUSAL_OUTPUT:
        return facts->output;
    case CP_REFUSAL_FILE:
    default:
        return facts->file;
    }
}

/* A request about the complete board has no other object than the file. */
static const char *object_name(CpRefusalObject object, const CpRefusalFacts *facts)
{
    const char *name = name_of(object, facts);
    return name == NULL || name[0] == '\0' ? facts->file : name;
}

static void put_text(CpBoardJson *json, const char *name, const char *value) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_board_json_field(json, name);
    cp_board_json_string(json, value == NULL || value[0] == '\0' ? "none" : value);
}

/* The size of a byte in the report. */
static size_t weight_of(char letter)
{
    unsigned char code = (unsigned char)letter;
    if (code < 32U || code == 127U) {
        return 6U;
    }
    return code > 127U || letter == '"' || letter == '\\' ? 2U : 1U;
}

/* Write a text of the caller. A long one ends with "..." and its size, so that
 * the reply stays short and the caller can compare the size with the limit. */
static void put_given(CpBoardJson *json, const char *name, const char *value) // NOLINT(bugprone-easily-swappable-parameters)
{
    char shown[SHOWN_CAP];
    CpText text;
    size_t size = 0U;
    size_t kept = 0U;
    for (size_t weight = 0U; value[size] != '\0'; ++size) {
        weight += weight_of(value[size]);
        kept += weight <= (size_t)SHOWN_MAX ? 1U : 0U;
    }
    if (kept == size) {
        put_text(json, name, size == 0U ? "an empty text" : value);
        return;
    }
    /* Do not cut a letter that has several bytes. */
    while (kept > 0U && ((unsigned char)value[kept] & 0xC0U) == 0x80U) {
        kept--;
    }
    cp_text_init(&text, shown, sizeof shown);
    for (size_t i = 0U; i < kept; ++i) {
        cp_text_char(&text, value[i]);
    }
    cp_text_add(&text, "... (");
    cp_text_uint(&text, size);
    cp_text_add(&text, " bytes)");
    put_text(json, name, shown);
}

/* A path of a file stays complete. Without a file, an empty name is the object. */
static void put_object(CpBoardJson *json, CpRefusalObject object, const CpRefusalFacts *facts)
{
    const char *name = object_name(object, facts);
    bool given = (bool)(object == CP_REFUSAL_QUERY || object == CP_REFUSAL_ARGUMENT);
    if (given && (name == NULL || name != facts->file)) {
        put_given(json, "object", name == NULL ? "" : name);
    } else {
        put_text(json, "object", name);
    }
}

void cp_refusal_write(CpBoardJson *json, const CpRefusalTable *table,
                      const CpError *error, const CpRefusalFacts *facts)
{
    static const CpRefusalRule unknown = {NULL, NULL, "internal", CP_REFUSAL_FILE,
                                          "an error without a rule", "no such error"};
    const CpRefusalRule *rule = cp_refusal_find(table, error);
    if (rule == NULL) {
        rule = &unknown;
    }
    cp_board_json_field(json, "error");
    cp_board_json_first(json, "category");
    cp_board_json_string(json, error->category);
    cp_board_json_field(json, "code");
    cp_board_json_uint(json, (unsigned long long)error->status);
    cp_board_json_field(json, "reason");
    cp_board_json_string(json, error->reason);
    put_text(json, "check", rule->check);
    put_object(json, rule->object, facts);
    if (facts->measured != NULL) {
        put_given(json, "measured", facts->measured);
    } else {
        put_text(json, "measured", rule->measured);
    }
    put_text(json, "limit", rule->limit);
    put_text(json, "message", error->message);
    put_text(json, "recovery", error->recovery);
}
