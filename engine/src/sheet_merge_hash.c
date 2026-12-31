#include "requirements_internal.h"
#include "sheet_merge_internal.h"
#include "text.h"

/* Two forms of one statement have the same hash. KiCad writes a file again
 * with other numbers, with other places of a statement, and with each default
 * that the file did not state. */

enum { HASH_STEP = 100, DEFAULT_COUNT = 26 };

/* A group that is equal to a missing one. */
static const char *const defaults[DEFAULT_COUNT] = {
    "(show_name no)", "(do_not_autoplace no)", "(hide no)",
    "(exclude_from_sim no)", "(dnp no)", "(in_bom yes)", "(on_board yes)",
    "(in_pos_files yes)", "(body_style 1)", "(convert 1)", "(locked no)",
    "(embedded_fonts no)", "(duplicate_pin_numbers_are_jumpers no)",
    "(fields_autoplaced yes)", "(fields_autoplaced no)", "(fields_autoplaced)",
    "(effects (font (size 1.27 1.27)))", "(bold no)", "(italic no)",
    "(stroke (width 0) (type default))", "(stroke (width 0) (type solid))",
    "(stroke (width 0))", "(color 0 0 0 0)", "(diameter 0)", "(fill)",
    "(fill (type none))"};

typedef struct {
    uint64_t words;
    uint64_t sum;
    uint64_t raw;
    uint64_t name;
    uint32_t count;
    uint32_t groups;
    bool empty;
} Frame;

uint64_t cp_merge_mix(uint64_t left, uint64_t right)
{
    uint64_t x = left * 0x9e3779b97f4a7c15ULL + right + 0x632be59bd9b4e019ULL;
    x ^= x >> 30U;
    x *= 0xbf58476d1ce4e5b9ULL;
    x ^= x >> 27U;
    x *= 0x94d049bb133111ebULL;
    x ^= x >> 31U;
    return x;
}

static uint64_t start_text(void)
{
    return 14695981039346656037ULL;
}

static uint64_t add_byte(uint64_t hash, char value)
{
    return (hash ^ (uint64_t)(unsigned char)value) * 1099511628211ULL;
}

uint64_t cp_merge_hash_text(const char *text)
{
    uint64_t hash = start_text();
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        hash = add_byte(hash, text[i]);
    }
    return cp_merge_mix(hash, 1U);
}

static char unescape(char value)
{
    static const char from[] = "nrt";
    static const char to[] = "\n\r\t";
    for (size_t i = 0U; from[i] != '\0'; ++i) {
        if (from[i] == value) {
            return to[i];
        }
    }
    return value;
}

uint64_t cp_merge_hash_word(const char *text, const CpSexprToken *token)
{
    int64_t value = 0;
    const char *word = &text[token->start];
    if (token->kind == CP_SEXPR_TOKEN_ATOM
        && cp_json_number_micro(word, token->len, &value)) {
        const int64_t half = value < 0 ? -(HASH_STEP / 2) : HASH_STEP / 2;
        return cp_merge_mix((uint64_t)((value + half) / HASH_STEP), 2U);
    }
    uint64_t hash = start_text();
    for (size_t i = 0U; i < token->len; ++i) {
        char c = word[i];
        if (token->kind == CP_SEXPR_TOKEN_STRING && c == '\\'
            && i + 1U < token->len) {
            i++;
            c = unescape(word[i]);
        }
        if (word[i] != '\r') { /* The line ends of a text can change. */
            hash = add_byte(hash, c);
        }
    }
    return cp_merge_mix(hash, 1U);
}

static void open_frame(Frame *frame, uint64_t word)
{
    cp_zero_bytes(frame, sizeof *frame);
    frame->words = word;
    frame->name = word;
}

/* A field without a text says nothing. KiCad adds such fields. */
static bool is_empty_field(const Frame *frame)
{
    return (bool)(frame->empty && frame->count == 2U
                  && frame->name == cp_merge_hash_text("property"));
}

static uint64_t frame_hash(const Frame *frame, uint64_t sum)
{
    return cp_merge_mix(frame->words, sum);
}

/* known is NULL while the table of the defaults is made. */
static bool is_known(const uint64_t *known, uint64_t hash)
{
    for (size_t i = 0U; known != NULL && i < (size_t)DEFAULT_COUNT; ++i) {
        if (known[i] == hash) {
            return true;
        }
    }
    return false;
}

static void close_frame(const Frame *frame, Frame *parent,
                        const uint64_t *known)
{
    uint64_t hash = frame_hash(frame, frame->sum);
    uint64_t raw = frame_hash(frame, frame->raw);
    parent->groups++;
    if (frame->name == cp_merge_hash_text("xy")) {
        hash = cp_merge_mix(hash, parent->groups);
        raw = cp_merge_mix(raw, parent->groups);
    }
    parent->raw += raw;
    if (!is_known(known, hash) && !is_empty_field(frame)) {
        parent->sum += hash;
    }
}

static CpKlibStatus open_group(CpSexprReader *r, Frame *frames, size_t *used)
{
    CpSexprToken token;
    const CpKlibStatus status = cp_walk_next(r, &token);
    if (status != CP_KLIB_OK) {
        return status;
    }
    if (token.kind != CP_SEXPR_TOKEN_ATOM) {
        return CP_KLIB_MALFORMED;
    }
    if (*used > (size_t)CP_MAX_SEXPR_DEPTH) {
        return CP_KLIB_LIMIT;
    }
    open_frame(&frames[*used], cp_merge_hash_word(r->text, &token));
    (*used)++;
    return CP_KLIB_OK;
}

static CpKlibStatus read_frames(CpSexprReader *r, uint64_t word,
                                const uint64_t *known, Frame *root)
{
    Frame frames[CP_MAX_SEXPR_DEPTH + 1];
    size_t used = 1U;
    CpKlibStatus status = CP_KLIB_OK;
    open_frame(&frames[0], word);
    for (size_t i = 0U; i <= r->max_tokens && status == CP_KLIB_OK; ++i) {
        CpSexprToken token;
        status = cp_walk_next(r, &token);
        if (status != CP_KLIB_OK) {
            break;
        }
        Frame *top = &frames[used - 1U];
        if (token.kind == CP_SEXPR_TOKEN_OPEN) {
            status = open_group(r, frames, &used);
        } else if (token.kind != CP_SEXPR_TOKEN_CLOSE) {
            top->words = cp_merge_mix(top->words,
                                      cp_merge_hash_word(r->text, &token));
            top->count++;
            top->empty = (bool)(token.len == 0U
                || (token.len == 1U && r->text[token.start] == '~'));
        } else if (used == 1U) {
            *root = *top;
            return CP_KLIB_OK;
        } else {
            used--;
            close_frame(top, &frames[used - 1U], known);
        }
    }
    return status == CP_KLIB_OK ? CP_KLIB_LIMIT : status;
}

/* The hash of one text of the table. */
static uint64_t hash_default(const char *text)
{
    CpSexprReader r;
    CpSexprToken token;
    Frame frame;
    size_t length = 0U;
    while (text[length] != '\0') {
        length++;
    }
    open_frame(&frame, 0U);
    if (!cp_sexpr_reader_init(&r, text, length, length)
        || cp_walk_next(&r, &token) != CP_KLIB_OK
        || cp_walk_next(&r, &token) != CP_KLIB_OK
        || read_frames(&r, cp_merge_hash_word(text, &token), NULL, &frame)
            != CP_KLIB_OK) {
        return 0U;
    }
    return frame_hash(&frame, frame.sum);
}

/* The first call makes the table. A default does not contain another one,
 * except the colour of a filling. */
static const uint64_t *known_defaults(void)
{
    static uint64_t known[DEFAULT_COUNT]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static size_t ready; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    for (; ready < (size_t)DEFAULT_COUNT; ++ready) {
        known[ready] = hash_default(defaults[ready]);
    }
    return known;
}

CpKlibStatus cp_merge_hash_group(CpSexprReader *reader, uint64_t word,
                                 uint64_t *hash, uint64_t *raw) // NOLINT(bugprone-easily-swappable-parameters)
{
    const uint64_t *known = known_defaults();
    Frame frame;
    open_frame(&frame, word);
    const CpKlibStatus status = read_frames(reader, word, known, &frame);
    if (status != CP_KLIB_OK) {
        return status;
    }
    *raw = frame_hash(&frame, frame.raw);
    *hash = frame_hash(&frame, frame.sum);
    if (is_known(known, *hash)) {
        *hash = 0U;
    }
    return CP_KLIB_OK;
}
