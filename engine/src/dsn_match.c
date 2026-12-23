#include "dsn_match.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "text.h"

/* The regular expression becomes a list of states. A state reads one character,
 * or it goes to one or two other states without a character. All possible states
 * move together through the name, so the time is at most the number of states
 * for each character. */

enum {
    MAX_STATES = 2 * CP_DSN_PATTERN_CAP + 8,
    STATE_WORDS = MAX_STATES / 32 + 1,
    MAX_GROUPS = 32,
    NO_STATE = -1
};

typedef enum {
    STATE_CHARACTER = 0,
    STATE_ANY = 1,
    STATE_CLASS = 2,
    STATE_SPLIT = 3,
    STATE_END = 4,
    STATE_DIGIT = 5,
    STATE_WORD = 6
} StateKind;

/* class_at is the start of a class such as [a-f] in the pattern. */
typedef struct {
    StateKind kind;
    uint32_t character;
    size_t class_at;
    int next;
    int other;
} State;

/* A part of the expression. The end of each part is an empty state, so that the
 * next part has one place to start from. */
typedef struct {
    int first;
    int last;
} Part;

/* One open group. before is the sequence before the group. choices joins the
 * alternatives that are complete. */
typedef struct {
    Part before;
    Part choices;
    bool has_choices;
} Group;

typedef struct {
    const char *pattern;
    size_t len;
    size_t at;
    State states[MAX_STATES];
    int count;
    Group groups[MAX_GROUPS];
    size_t depth;
    /* The sequence that is open, and its last item for a repetition. */
    Part sequence;
    Part item;
    bool has_item;
    CpDsnMatch problem;
    uint64_t *steps;
} Expression;

typedef struct {
    uint32_t bits[STATE_WORDS];
    int list[MAX_STATES];
    size_t count;
} StateSet;

static bool is_digit(char value)
{
    return (bool)(value >= '0' && value <= '9');
}

static bool is_letter(char value)
{
    return (bool)((value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z'));
}

/* Read one character. A byte that is not UTF-8 counts as one character. */
static size_t next_character(const char *text, size_t left, uint32_t *code)
{
    size_t used = cp_utf8_next(text, left, code);
    if (used == 0U) {
        *code = (uint32_t)(unsigned char)text[0];
        return 1U;
    }
    return used;
}

/* Use some of the work that is left. */
static bool spend(uint64_t *steps, size_t count)
{
    bool enough = (bool)(count < *steps);
    *steps = enough ? *steps - count : 0U;
    return enough;
}

/* ---- Text with the wildcards * and ? ----------------------------------- */

static bool wildcard_match(const char *pattern, const char *name, uint64_t *steps)
{
    size_t pattern_len = strlen(pattern);
    size_t name_len = strlen(name);
    size_t p = 0U;
    size_t n = 0U;
    size_t star = pattern_len;
    size_t retry = 0U;
    bool has_star = false;
    /* Each step moves n or retry, and retry never moves back. */
    while (n < name_len && spend(steps, 1U)) {
        uint32_t want = 0U;
        uint32_t have = 0U;
        size_t used = next_character(&name[n], name_len - n, &have);
        size_t step = p < pattern_len
            ? next_character(&pattern[p], pattern_len - p, &want) : 0U;
        if (step > 0U && want == (uint32_t)'*') {
            star = p + step;
            retry = n;
            has_star = true;
            p = star;
        } else if (step > 0U && (want == (uint32_t)'?' || want == have)) {
            p += step;
            n += used;
        } else if (has_star) {
            retry += next_character(&name[retry], name_len - retry, &have);
            n = retry;
            p = star;
        } else {
            return false;
        }
    }
    while (p < pattern_len && pattern[p] == '*') {
        p++;
    }
    return (bool)(n >= name_len && p == pattern_len);
}

/* ---- Regular expression ------------------------------------------------ */

static int add_state(Expression *work, StateKind kind)
{
    if (work->count >= (int)MAX_STATES) {
        work->problem = CP_DSN_MATCH_UNKNOWN;
        return 0;
    }
    State *state = &work->states[work->count];
    state->kind = kind;
    state->character = 0U;
    state->class_at = 0U;
    state->next = NO_STATE;
    state->other = NO_STATE;
    return work->count++;
}

static Part empty_part(Expression *work)
{
    int state = add_state(work, STATE_SPLIT);
    Part part = {state, state};
    return part;
}

static void join(Expression *work, Part *left, Part right)
{
    work->states[left->last].next = right.first;
    left->last = right.last;
}

/* Put the open item into the sequence. */
static void close_item(Expression *work)
{
    if (work->has_item) {
        join(work, &work->sequence, work->item);
        work->has_item = false;
    }
}

static void open_item(Expression *work, StateKind kind, uint32_t character) // NOLINT(bugprone-easily-swappable-parameters)
{
    close_item(work);
    int state = add_state(work, kind);
    Part end = empty_part(work);
    work->states[state].character = character;
    work->states[state].class_at = work->at;
    work->states[state].next = end.first;
    work->item.first = state;
    work->item.last = end.last;
    work->has_item = true;
}

/* The expression is not valid. KiCad then uses only the wildcards. */
static void no_expression(Expression *work)
{
    if (work->problem == CP_DSN_MATCH_YES) {
        work->problem = CP_DSN_MATCH_NO;
    }
}

static void repeat_item(Expression *work, char sign)
{
    if (!work->has_item) {
        no_expression(work);
        return;
    }
    Part start = empty_part(work);
    Part end = empty_part(work);
    State *first = &work->states[start.first];
    first->next = work->item.first;
    /* Zero times. */
    first->other = sign == '+' ? NO_STATE : end.first;
    State *last = &work->states[work->item.last];
    last->next = end.first;
    /* One more time. */
    last->other = sign == '?' ? NO_STATE : work->item.first;
    work->item.first = start.first;
    work->item.last = end.last;
    close_item(work);
    /* A ? after a repetition changes only the order of the search. */
    char after = work->pattern[work->at + 1U];
    if (after == '?') {
        work->at++;
    } else if (after == '+') {
        work->problem = CP_DSN_MATCH_UNKNOWN;
    }
}

static void open_group(Expression *work)
{
    close_item(work);
    if (work->depth >= (size_t)MAX_GROUPS || work->pattern[work->at + 1U] == '?'
        || work->pattern[work->at + 1U] == '*') {
        work->problem = CP_DSN_MATCH_UNKNOWN;
        return;
    }
    Group *group = &work->groups[work->depth++];
    group->before = work->sequence;
    group->has_choices = false;
    work->sequence = empty_part(work);
}

/* Join the open sequence with the alternatives before it. */
static void close_choice(Expression *work)
{
    close_item(work);
    if (work->depth == 0U) {
        return;
    }
    Group *group = &work->groups[work->depth - 1U];
    if (!group->has_choices) {
        group->choices = work->sequence;
        group->has_choices = true;
        return;
    }
    Part start = empty_part(work);
    Part end = empty_part(work);
    work->states[start.first].next = group->choices.first;
    work->states[start.first].other = work->sequence.first;
    work->states[group->choices.last].next = end.first;
    work->states[work->sequence.last].next = end.first;
    group->choices.first = start.first;
    group->choices.last = end.last;
}

static void close_group(Expression *work)
{
    if (work->depth == 0U) {
        no_expression(work);
        return;
    }
    close_choice(work);
    Group *group = &work->groups[--work->depth];
    work->sequence = group->before;
    work->item = group->choices;
    work->has_item = true;
}

/* The position of the ] of a class that starts at the position of its [, or the
 * length of the pattern. A ] at the start is a character of the class. */
static size_t class_end(const Expression *work, size_t start)
{
    size_t at = start + 1U;
    at += work->pattern[at] == '^' ? 1U : 0U;
    at += work->pattern[at] == ']' ? 1U : 0U;
    while (at < work->len && work->pattern[at] != ']') {
        at++;
    }
    return at < work->len ? at : work->len;
}

/* Read the next range of a class. A single character is a range of one. Return
 * the position after it. */
static size_t next_range(const Expression *work, size_t at, size_t end, uint32_t range[2]) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t next = at + next_character(&work->pattern[at], end - at, &range[0]);
    range[1] = range[0];
    if (next + 1U < end && work->pattern[next] == '-') {
        next++;
        next += next_character(&work->pattern[next], end - next, &range[1]);
    }
    return next;
}

static void read_class(Expression *work)
{
    size_t end = class_end(work, work->at);
    if (end >= work->len) {
        no_expression(work);
        return;
    }
    size_t at = work->at + (work->pattern[work->at + 1U] == '^' ? 2U : 1U);
    for (size_t i = at; i < end; ++i) {
        if (work->pattern[i] == '\\' || work->pattern[i] == '[') {
            work->problem = CP_DSN_MATCH_UNKNOWN;
        }
    }
    while (at < end) {
        uint32_t range[2] = {0U, 0U};
        at = next_range(work, at, end, range);
        if (range[0] > range[1]) {
            no_expression(work);
        }
    }
    open_item(work, STATE_CLASS, 0U);
    work->at = end;
}

static bool in_class(const Expression *work, size_t start, uint32_t character) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t end = class_end(work, start);
    (void)spend(work->steps, end - start);
    bool other = (bool)(work->pattern[start + 1U] == '^');
    size_t at = start + (other ? 2U : 1U);
    bool found = false;
    while (at < end) {
        uint32_t range[2] = {0U, 0U};
        at = next_range(work, at, end, range);
        found = (bool)(found || (character >= range[0] && character <= range[1]));
    }
    return (bool)(found != other);
}

static void read_escape(Expression *work)
{
    char after = work->pattern[work->at + 1U];
    if (after == '\0') {
        no_expression(work);
        return;
    }
    if (after == 'd' || after == 'w') {
        work->at++;
        open_item(work, after == 'd' ? STATE_DIGIT : STATE_WORD, 0U);
        return;
    }
    if (is_letter(after) || is_digit(after) || (unsigned char)after >= 128U) {
        work->problem = CP_DSN_MATCH_UNKNOWN;
        return;
    }
    work->at++;
    open_item(work, STATE_CHARACTER, (uint32_t)(unsigned char)after);
}

/* A{2} is a counted repetition. Without a number, the brace is a character. */
static void read_brace(Expression *work)
{
    char after = work->pattern[work->at + 1U];
    if (is_digit(after) || after == ',' || after == ' ') {
        work->problem = CP_DSN_MATCH_UNKNOWN;
        return;
    }
    open_item(work, STATE_CHARACTER, (uint32_t)'{');
}

/* Read one element at work->at. Afterwards, work->at is its last byte. */
static void read_element(Expression *work)
{
    char value = work->pattern[work->at];
    uint32_t code = 0U;
    switch (value) {
    case '*':
    case '+':
    case '?':
        repeat_item(work, value);
        break;
    case '(':
        open_group(work);
        break;
    case ')':
        close_group(work);
        break;
    case '|':
        /* Outside a group, each half has only one end of the name. */
        work->problem = work->depth == 0U ? CP_DSN_MATCH_UNKNOWN : work->problem;
        close_choice(work);
        work->sequence = empty_part(work);
        break;
    case '[':
        read_class(work);
        break;
    case '\\':
        read_escape(work);
        break;
    case '.':
        open_item(work, STATE_ANY, 0U);
        break;
    case '^':
    case '$':
        /* The start or the end of the name, at a position inside the pattern. */
        work->problem = CP_DSN_MATCH_UNKNOWN;
        break;
    case '{':
        read_brace(work);
        break;
    default:
        work->at += next_character(&work->pattern[work->at], work->len - work->at, &code)
            - 1U;
        open_item(work, STATE_CHARACTER, code);
        break;
    }
}

/* Make the states. KiCad adds ^ and $ if the pattern does not have them. */
static void read_expression(Expression *work)
{
    work->at = work->pattern[0] == '^' ? 1U : 0U;
    if (work->len > work->at && work->pattern[work->len - 1U] == '$') {
        work->len--;
    }
    work->sequence = empty_part(work);
    while (work->at < work->len && work->problem == CP_DSN_MATCH_YES) {
        read_element(work);
        work->at++;
    }
    if (work->depth > 0U) {
        no_expression(work);
    }
    close_item(work);
    int end = add_state(work, STATE_END);
    work->states[work->sequence.last].next = end;
}

static void put_state(StateSet *set, int state)
{
    if (state < 0) {
        return;
    }
    uint32_t bit = (uint32_t)1U << ((uint32_t)state % 32U);
    if ((set->bits[(uint32_t)state / 32U] & bit) == 0U) {
        set->bits[(uint32_t)state / 32U] |= bit;
        set->list[set->count++] = state;
    }
}

static void clear_set(StateSet *set)
{
    for (size_t i = 0U; i < (size_t)STATE_WORDS; ++i) {
        set->bits[i] = 0U;
    }
    set->count = 0U;
}

/* Add the states that need no character. The list grows during the loop, and
 * each state is in it at most one time. */
static void follow(const Expression *work, StateSet *set)
{
    for (size_t i = 0U; i < set->count; ++i) {
        const State *state = &work->states[set->list[i]];
        if (state->kind == STATE_SPLIT) {
            put_state(set, state->next);
            put_state(set, state->other);
        }
    }
}

static bool accepts(const Expression *work, const State *state, uint32_t character)
{
    switch (state->kind) {
    case STATE_CHARACTER:
        return (bool)(state->character == character);
    case STATE_ANY:
        return (bool)(character != (uint32_t)'\n');
    case STATE_CLASS:
        return in_class(work, state->class_at, character);
    case STATE_DIGIT:
        return (bool)(character < 128U && is_digit((char)character));
    case STATE_WORD:
        return (bool)(character < 128U
                      && (is_digit((char)character) || is_letter((char)character)
                          || character == (uint32_t)'_'));
    case STATE_SPLIT:
    case STATE_END:
    default:
        return false;
    }
}

/* Move each state over one character. */
static void step_over(const Expression *work, const StateSet *from, uint32_t character,
                      StateSet *to)
{
    clear_set(to);
    for (size_t i = 0U; i < from->count; ++i) {
        const State *state = &work->states[from->list[i]];
        if (accepts(work, state, character)) {
            put_state(to, state->next);
        }
    }
    follow(work, to);
}

static bool run_expression(const Expression *work, const char *name)
{
    StateSet sets[2];
    size_t now = 0U;
    size_t len = strlen(name);
    clear_set(&sets[0]);
    put_state(&sets[0], 0);
    follow(work, &sets[0]);
    for (size_t at = 0U; at < len && spend(work->steps, sets[now].count + 1U);) {
        uint32_t character = 0U;
        at += next_character(&name[at], len - at, &character);
        step_over(work, &sets[now], character, &sets[1U - now]);
        now = 1U - now;
    }
    for (size_t i = 0U; i < sets[now].count; ++i) {
        if (work->states[sets[now].list[i]].kind == STATE_END) {
            return true;
        }
    }
    return false;
}

/* ---- Buses ------------------------------------------------------------- */

/* The position of the brace that opens the list of a bus such as MEM{A B}, or
 * the length of the text. ~{ ^{ and _{ are signs in a name, not a list. */
static size_t list_start(const char *text, size_t len)
{
    int depth = 0;
    for (size_t i = 0U; i < len; ++i) {
        bool sign = (bool)(i > 0U && strchr("~^_", text[i - 1U]) != NULL);
        if (text[i] == ' ' || text[i] == '[' || text[i] == ']') {
            return len;
        }
        if (text[i] == '{' && !sign) {
            return depth == 0 ? i : len;
        }
        if (text[i] == '{') {
            depth++;
        } else if (text[i] == '}') {
            depth--;
        }
    }
    return len;
}

/* Is there a range such as [0..7] in the text? */
static bool has_range(const char *text)
{
    for (const char *at = strchr(text, '['); at != NULL; at = strchr(at + 1, '[')) {
        const char *next = at + 1;
        while (is_digit(*next)) {
            next++;
        }
        if (next[0] == '.' && next[1] == '.') {
            return true;
        }
    }
    return false;
}

CpDsnMatch cp_dsn_bus_member(const char *text, char member[CP_DSN_PATTERN_CAP])
{
    size_t len = strlen(text);
    size_t start = list_start(text, len) + 1U;
    size_t count = 0U;
    member[0] = '\0';
    if (has_range(text)) {
        return CP_DSN_MATCH_UNKNOWN;
    }
    if (strchr(text, '{') != NULL
        && (strchr(text, '"') != NULL || strstr(text, "\\ ") != NULL)) {
        return CP_DSN_MATCH_UNKNOWN;
    }
    if (start >= len || strchr(&text[start], '}') == NULL) {
        return CP_DSN_MATCH_NO;
    }
    while (is_letter(text[start + count]) || is_digit(text[start + count])) {
        count++;
    }
    if (text[start + count] != '}' || count >= (size_t)CP_DSN_PATTERN_CAP) {
        return CP_DSN_MATCH_UNKNOWN;
    }
    for (size_t i = 0U; i < count; ++i) {
        member[i] = text[start + i];
    }
    member[count] = '\0';
    return CP_DSN_MATCH_YES;
}

/* ---- Complete match ---------------------------------------------------- */

/* Has the text a backslash before this position that is a sign of its own? */
static bool is_escaped(const char *text, size_t at)
{
    size_t count = 0U;
    while (count < at && text[at - count - 1U] == '\\') {
        count++;
    }
    return (bool)(count % 2U == 1U);
}

static CpDsnMatch match_expression(const char *pattern, const char *name, uint64_t *steps) // NOLINT(bugprone-easily-swappable-parameters)
{
    /* The structure is too large for the stack. */
    static Expression work;
    work.pattern = pattern;
    work.len = strlen(pattern);
    work.count = 0;
    work.depth = 0U;
    work.has_item = false;
    work.problem = CP_DSN_MATCH_YES;
    work.steps = steps;
    /* KiCad then puts its $ after the backslash, or it adds none. */
    if (is_escaped(pattern, work.len)
        || (pattern[work.len - 1U] == '$' && is_escaped(pattern, work.len - 1U))) {
        return CP_DSN_MATCH_UNKNOWN;
    }
    read_expression(&work);
    if (work.problem != CP_DSN_MATCH_YES) {
        return work.problem;
    }
    bool found = run_expression(&work, name);
    if (*steps == 0U) {
        return CP_DSN_MATCH_UNKNOWN;
    }
    return found ? CP_DSN_MATCH_YES : CP_DSN_MATCH_NO;
}

CpDsnMatch cp_dsn_match(const char *pattern, const char *name, uint64_t *steps)
{
    char member[CP_DSN_PATTERN_CAP];
    CpDsnMatch bus = cp_dsn_bus_member(pattern, member);
    if (strlen(pattern) >= (size_t)CP_DSN_PATTERN_CAP || bus == CP_DSN_MATCH_UNKNOWN) {
        return CP_DSN_MATCH_UNKNOWN;
    }
    if (bus == CP_DSN_MATCH_YES) {
        return member[0] != '\0' && strcmp(member, name) == 0
            ? CP_DSN_MATCH_YES : CP_DSN_MATCH_NO;
    }
    if (pattern[0] == '\0') {
        return CP_DSN_MATCH_NO;
    }
    if (!spend(steps, 1U + strlen(pattern) + strlen(name))) {
        return CP_DSN_MATCH_UNKNOWN;
    }
    if (wildcard_match(pattern, name, steps)) {
        return CP_DSN_MATCH_YES;
    }
    if (*steps == 0U) {
        return CP_DSN_MATCH_UNKNOWN;
    }
    if (strpbrk(pattern, ".*+?^${}()|[]/\\") == NULL) {
        return CP_DSN_MATCH_NO;
    }
    return match_expression(pattern, name, steps);
}
