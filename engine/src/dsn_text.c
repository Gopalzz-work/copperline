#include "dsn_build.h"
#include "board_lex.h"
#include "board_number.h"

#include <string.h>

/* Values of the board file that the index does not have. Each one comes from the
 * text of its object. The index accepted this text, so it has no errors. */

/* ---- Words ------------------------------------------------------------- */

/* The words of one object. word is a value with its quotes, if it has them. depth
 * is 1 for a word of the object, and 2 for a word of a list in it. list is the
 * name of that list. first is true when the word is the name of its list. */
typedef struct {
    const CpBoardIndex *index;
    CpBoardLexer lexer;
    uint32_t start;
    uint32_t depth;
    CpBoardText list;
    CpBoardText word;
    bool opened;
    bool first;
} Words;

static Words words_of(const CpDsnBuild *build, const CpBoardSource *source)
{
    Words words = {0};
    words.index = build->index;
    words.start = source->start;
    cp_board_lex_init(&words.lexer, &build->index->text[source->start],
                      (size_t)source->end - source->start);
    return words;
}

/* Move to the next word. Return false at the end of the object. */
static bool next_word(Words *words)
{
    CpBoardToken token;
    for (;;) {
        cp_board_lex_next(&words->lexer, &token);
        if (token.kind == CP_BOARD_END || token.kind == CP_BOARD_BAD) {
            return false;
        }
        if (token.kind != CP_BOARD_OPEN && token.kind != CP_BOARD_CLOSE) {
            break;
        }
        words->depth += token.kind == CP_BOARD_OPEN ? 1U : 0U;
        words->depth -= token.kind == CP_BOARD_CLOSE && words->depth > 0U ? 1U : 0U;
        words->opened = (bool)(token.kind == CP_BOARD_OPEN);
    }
    words->word.start = words->start + (uint32_t)token.start;
    words->word.len = (uint32_t)token.len;
    words->first = words->opened;
    words->opened = false;
    if (words->first && words->depth == 2U) {
        words->list = words->word;
    }
    return true;
}

static bool word_is(const Words *words, CpBoardText word, const char *value)
{
    size_t len = strlen(value);
    return (bool)(word.len == len
                  && memcmp(&words->index->text[word.start], value, len) == 0);
}

/* ---- Fields ------------------------------------------------------------ */

/* The word is a value of the open list. */
static void keep_value(const Words *words, CpDsnField *fields, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        if (word_is(words, words->list, fields[i].name)) {
            fields[i].value = words->word;
        }
    }
}

void cp_dsn_fields(const CpDsnBuild *build, const CpBoardSource *source,
                   CpDsnField *fields, size_t count)
{
    Words words = words_of(build, source);
    while (next_word(&words)) {
        if (words.depth == 2U && !words.first) {
            keep_value(&words, fields, count);
        }
    }
}

bool cp_dsn_field_length(const CpDsnBuild *build, const CpDsnField *field, int32_t *nm)
{
    return (bool)(field->value.len > 0U
                  && cp_board_length_nm(&build->index->text[field->value.start],
                                        field->value.len, nm));
}

void cp_dsn_contact_margin(CpDsnBuild *build, int32_t margin)
{
    build->contact_margin = margin > build->contact_margin ? margin : build->contact_margin;
}

void cp_dsn_mask_margin(CpDsnBuild *build, const CpDsnField *field)
{
    int32_t margin = 0;
    if (cp_dsn_field_length(build, field, &margin)) {
        cp_dsn_contact_margin(build, margin);
    }
}

bool cp_dsn_has_list(const CpDsnBuild *build, const CpBoardSource *source,
                     const char *name)
{
    Words words = words_of(build, source);
    while (next_word(&words)) {
        if (words.first && word_is(&words, words.word, name)) {
            return true;
        }
    }
    return false;
}

/* ---- Locked groups ----------------------------------------------------- */

enum {
    /* Groups in groups. KiCad has no limit, but no real board needs more. */
    MAX_NESTED = 64,
    /* The hash table is at most half full, so a longer search is an attack. */
    MAX_PROBES = 4096
};

static uint32_t lower(char value)
{
    uint32_t code = (uint32_t)(unsigned char)value;
    return code >= (uint32_t)'A' && code <= (uint32_t)'Z' ? code + 32U : code;
}

/* As in KiCad, letter case has no meaning in a UUID. */
static bool same_uuid(const CpBoardIndex *index, CpBoardText left, CpBoardText right)
{
    if (left.len != right.len) {
        return false;
    }
    for (uint32_t i = 0U; i < left.len; ++i) {
        if (lower(index->text[left.start + i]) != lower(index->text[right.start + i])) {
            return false;
        }
    }
    return true;
}

/* Find the place of a UUID in the table: its own one, or a free one. Return NULL
 * when the search is too long. */
static CpBoardText *find_slot(CpDsnBuild *build, CpBoardText uuid)
{
    if (!cp_dsn_spend(build, uuid.len)) {
        return NULL;
    }
    uint32_t hash = 2166136261U;
    for (uint32_t i = 0U; i < uuid.len; ++i) {
        hash = (hash ^ lower(build->index->text[uuid.start + i])) * 16777619U;
    }
    for (uint32_t i = 0U; i < (uint32_t)MAX_PROBES; ++i) {
        CpBoardText *slot = &build->locked[(hash + i) & (build->locked_slots - 1U)];
        if (!cp_dsn_spend(build, 1U + (slot->len == uuid.len ? uuid.len : 0U))) {
            return NULL;
        }
        if (slot->len == 0U || same_uuid(build->index, *slot, uuid)) {
            return slot;
        }
    }
    return NULL;
}

bool cp_dsn_in_locked_group(CpDsnBuild *build, CpBoardText uuid)
{
    if (build->locked_slots == 0U || uuid.len == 0U) {
        return false;
    }
    const CpBoardText *slot = find_slot(build, uuid);
    return (bool)(slot != NULL && slot->len > 0U);
}

/* A group, or an object such as a tuning pattern, which is a group too. */
static bool is_group(const CpBoardIndex *index, const CpBoardOther *other)
{
    return (bool)(other->footprint == CP_BOARD_NONE
                  && (cp_board_text_is(index, other->type, "group")
                      || cp_board_text_is(index, other->type, "generated")));
}

static bool is_no(const Words *words)
{
    return (bool)(word_is(words, words->word, "no") || word_is(words, words->word, "false"));
}

/* Read a group. members is the number of its members. */
static bool read_group(const CpDsnBuild *build, const CpBoardSource *source,
                       uint32_t *members)
{
    Words words = words_of(build, source);
    bool locked = false;
    *members = 0U;
    while (next_word(&words)) {
        if (words.depth == 1U) {
            /* The form of older files. */
            locked = (bool)(locked || word_is(&words, words.word, "locked"));
        } else if (words.depth == 2U && word_is(&words, words.list, "locked")) {
            locked = (bool)(words.first || !is_no(&words));
        } else if (words.depth == 2U && !words.first
                   && word_is(&words, words.list, "members")) {
            ++*members;
        } else {
            /* This word has no effect on the members. */
        }
    }
    return locked;
}

uint32_t cp_dsn_locked_slots(const CpDsnBuild *build)
{
    const CpBoardIndex *index = build->index;
    uint32_t members = 0U;
    uint32_t slots = 2U;
    bool locked = false;
    for (uint32_t i = 0U; i < index->counts.others; ++i) {
        uint32_t count = 0U;
        if (is_group(index, &index->others[i])) {
            locked = (bool)(read_group(build, &index->others[i].source, &count) || locked);
            members += count;
        }
    }
    while (slots / 2U < members) {
        slots *= 2U;
    }
    return locked && members > 0U ? slots : 0U;
}

/* Put the members of a locked group into the table. */
static bool lock_members(CpDsnBuild *build, const CpBoardSource *source)
{
    Words words = words_of(build, source);
    while (next_word(&words)) {
        if (words.depth != 2U || words.first || !word_is(&words, words.list, "members")) {
            continue;
        }
        CpBoardText uuid = words.word;
        if (uuid.len >= 2U && build->index->text[uuid.start] == '"') {
            uuid.start += 1U;
            uuid.len -= 2U;
        }
        CpBoardText *slot = find_slot(build, uuid);
        if (slot == NULL) {
            return false;
        }
        *slot = uuid;
    }
    return true;
}

/* Lock the members of each group that is locked now. */
static bool lock_groups(CpDsnBuild *build, unsigned char *done, bool *changed)
{
    const CpBoardIndex *index = build->index;
    *changed = false;
    for (uint32_t i = 0U; i < index->counts.others; ++i) {
        const CpBoardOther *group = &index->others[i];
        uint32_t members = 0U;
        if (done[i] != 0U || !is_group(index, group)) {
            continue;
        }
        if (!cp_dsn_spend(build, (uint64_t)group->source.end - group->source.start)) {
            return false;
        }
        if (!cp_dsn_in_locked_group(build, group->source.uuid)
            && !read_group(build, &group->source, &members)) {
            continue;
        }
        done[i] = 1U;
        *changed = true;
        if (!lock_members(build, &group->source)) {
            return false;
        }
    }
    return true;
}

bool cp_dsn_lock_groups(CpDsnBuild *build, unsigned char *done)
{
    static const CpBoardText none = {0U, 0U};
    bool changed = (bool)(build->locked_slots > 0U);
    for (uint32_t i = 0U; i < build->locked_slots; ++i) {
        build->locked[i] = none;
    }
    for (uint32_t i = 0U; i < build->index->counts.others; ++i) {
        done[i] = 0U;
    }
    for (uint32_t i = 0U; changed; ++i) {
        if (i > (uint32_t)MAX_NESTED || !lock_groups(build, done, &changed)) {
            return cp_dsn_refuse(build, "limit_exceeded",
                                 "The locked groups of the board are too complex.");
        }
    }
    return true;
}
