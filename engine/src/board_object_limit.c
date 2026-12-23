#include "board_object.h"
#include "json_parse.h"
#include "text.h"

enum {
    RULE_DEPTH = 4,
    NM_IN_MM = 1000000,
    MAX_JSON_DEPTH = 64
};

static const char *const limit_names[CP_LIMIT_COUNT] = {
    "pad_to_mask_clearance", "solder_mask_min_width", "pad_to_paste_clearance",
    "min_clearance", "min_connection", "min_copper_edge_clearance", "min_hole_clearance",
    "min_hole_to_hole", "min_microvia_diameter", "min_microvia_drill",
    "min_silk_clearance", "min_text_height", "min_text_thickness",
    "min_through_hole_diameter", "min_track_width", "min_via_annular_width",
    "min_via_diameter"
};

/* KiCad uses its default instead of a rule above this value in millimetres. The
 * first three limits are in the board file. */
static const int32_t largest_mm[CP_LIMIT_COUNT] = {0, 0, 0, 25, 100, 25, 100, 10, 10, 10, 100,
                                                   100, 25, 25, 25, 25, 25};

const char *cp_board_limit_name(CpBoardLimit limit)
{
    return limit < CP_LIMIT_COUNT ? limit_names[limit] : "";
}

bool cp_board_limit_in_project(CpBoardLimit limit)
{
    return (bool)(limit >= CP_LIMIT_MIN_CLEARANCE);
}

static bool refuse(CpError *error, const char *reason, const char *message)
{
    return cp_object_refuse(error, reason, message,
        "Nothing was changed. Save the board and its project with KiCad, then retry.");
}

/* KiCad writes the lists of the setup in this order after the stackup. */
static bool setup_place(CpObjectText setup, CpBoardLimit limit, CpObjectSpan *place)
{
    static const CpObjectName order[] = {CP_NAME_PAD_TO_MASK_CLEARANCE,
                                         CP_NAME_SOLDER_MASK_MIN_WIDTH};
    size_t before = (size_t)limit;
    for (size_t i = before; i > 0U; --i) {
        if (cp_object_child(setup, order[i - 1U], 0U, place)) {
            place->start = place->end;
            return true;
        }
    }
    if (cp_object_child(setup, CP_NAME_STACKUP, 0U, place)
        || cp_object_value(setup, 0U, place)) {
        place->start = place->end;
        return true;
    }
    /* After the name of the list. */
    place->start = sizeof "(setup" - 1U;
    place->end = place->start;
    return (bool)(cp_object_type(setup) == CP_NAME_SETUP && setup.len > place->start
                  && setup.data[1] == 's');
}

bool cp_object_set_limit(CpObjectText setup, CpBoardLimit limit, int32_t nm,
                         CpText *out, CpError *error)
{
    static const CpObjectName lists[] = {CP_NAME_PAD_TO_MASK_CLEARANCE,
        CP_NAME_SOLDER_MASK_MIN_WIDTH, CP_NAME_PAD_TO_PASTE_CLEARANCE};
    CpObjectSpan span;
    /* KiCad writes no list for a value of 0, except for the first one. */
    bool absent = (bool)(nm == 0 && limit != CP_LIMIT_MASK_CLEARANCE);
    if (limit > CP_LIMIT_PASTE_CLEARANCE || (limit == CP_LIMIT_MASK_MIN_WIDTH && nm < 0)
        || !cp_object_length_valid(nm)) {
        return refuse(error, "invalid_limit", "The board file cannot have this limit.");
    }
    if (absent) {
        bool listed = cp_object_child(setup, lists[limit], 0U, &span);
        span = listed ? cp_object_with_space(setup.data, span) : (CpObjectSpan){0U, 0U};
        cp_object_splice(setup, span, "", out);
        return true;
    }
    if (cp_object_child_value(setup, lists[limit], 0U, &span)) {
        cp_object_add(out, setup.data, 0U, span.start);
        cp_object_length_add(out, nm);
        cp_object_add(out, setup.data, span.end, setup.len);
        return true;
    }
    if (!setup_place(setup, limit, &span)) {
        return refuse(error, "object_incomplete", "The board has no setup list.");
    }
    cp_object_add(out, setup.data, 0U, span.start);
    cp_text_add(out, "\n\t\t(");
    cp_text_add(out, limit_names[limit]);
    cp_text_char(out, ' ');
    cp_object_length_add(out, nm);
    cp_text_char(out, ')');
    cp_object_add(out, setup.data, span.end, setup.len);
    return true;
}

/* A step through a valid JSON text. matched counts the objects of the path to
 * the rules that are open: the document, "board", "design_settings", "rules". */
typedef struct {
    CpObjectText text;
    size_t pos;
    size_t depth;
    size_t matched;
    /* The token: a mark such as '{', a string or another value. */
    char kind;
    CpObjectSpan token;
    bool key;
} JsonWalk;

typedef struct {
    const char *name;
    size_t rules;
    size_t found;
    CpObjectSpan value;
    /* The end of the opening brace, or the start of the key that follows. */
    size_t place;
    bool before_key;
    bool empty;
} RuleSearch;

static bool is_space(char c)
{
    return (bool)(c == ' ' || c == '\t' || c == '\n' || c == '\r');
}

static size_t skip_space(CpObjectText text, size_t pos)
{
    size_t i = pos;
    while (i < text.len && is_space(text.data[i])) {
        i++;
    }
    return i;
}

static size_t string_end(CpObjectText text, size_t start)
{
    size_t i = start + 1U;
    while (i < text.len && text.data[i] != '"') {
        i += text.data[i] == '\\' ? 2U : 1U;
    }
    return i < text.len ? i + 1U : text.len;
}

static bool is_mark(char c)
{
    return (bool)(c == '{' || c == '}' || c == '[' || c == ']' || c == ',' || c == ':');
}

/* Read the next token. Return false at the end. */
static bool json_next(JsonWalk *walk)
{
    size_t start = skip_space(walk->text, walk->pos);
    size_t end = start + 1U;
    if (start >= walk->text.len) {
        return false;
    }
    char c = walk->text.data[start];
    walk->kind = c;
    walk->key = false;
    if (c == '"') {
        end = string_end(walk->text, start);
        size_t next = skip_space(walk->text, end);
        walk->key = (bool)(next < walk->text.len && walk->text.data[next] == ':');
    } else if (!is_mark(c)) {
        walk->kind = '0';
        while (end < walk->text.len && !is_space(walk->text.data[end])
               && !is_mark(walk->text.data[end])) {
            end++;
        }
    }
    walk->token.start = start;
    walk->token.end = end;
    walk->pos = end;
    return true;
}

/* A key of the rules. Remember its value, and the place for a new key: KiCad
 * writes the keys in alphabetical order. */
static void visit_rule(JsonWalk *walk, RuleSearch *search)
{
    CpObjectSpan key = walk->token;
    CpObjectText name = {walk->text.data + key.start + 1U, key.end - key.start - 2U};
    size_t i = 0U;
    while (i < name.len && search->name[i] != '\0' && name.data[i] == search->name[i]) {
        i++;
    }
    search->empty = false;
    if (i == name.len && search->name[i] == '\0') {
        search->found++;
        if (json_next(walk) && json_next(walk)) {
            search->value = walk->token;
        }
        if (walk->kind != '0') {
            search->found = 2U;
        }
        return;
    }
    if (!search->before_key && i < name.len && name.data[i] > search->name[i]) {
        search->place = key.start;
        search->before_key = true;
    }
}

static void open_object(JsonWalk *walk, RuleSearch *search, bool wanted)
{
    walk->depth++;
    if (wanted) {
        walk->matched++;
        if (walk->matched == (size_t)RULE_DEPTH) {
            search->rules++;
            search->place = walk->token.end;
        }
    }
}

static bool find_rules(CpObjectText project, RuleSearch *search)
{
    static const char *const path[RULE_DEPTH - 1] = {"board", "design_settings", "rules"};
    JsonWalk walk = {project, 0U, 0U, 0U, '\0', {0U, 0U}, false};
    bool wanted = true;
    for (size_t step = 0U; step <= project.len && json_next(&walk); ++step) {
        bool direct = (bool)(walk.depth == walk.matched && walk.depth > 0U);
        if (walk.kind == '{') {
            open_object(&walk, search, wanted);
        } else if (walk.kind == '[') {
            walk.depth++;
        } else if ((walk.kind == '}' || walk.kind == ']') && walk.depth > 0U) {
            walk.matched -= direct ? 1U : 0U;
            walk.depth--;
        } else if (walk.key && direct && walk.matched == (size_t)RULE_DEPTH) {
            visit_rule(&walk, search);
        }
        wanted = (bool)((walk.key && direct && walk.matched < (size_t)RULE_DEPTH
                         && cp_object_is(project, walk.token, path[walk.matched - 1U]))
                        || (walk.kind == ':' && wanted));
    }
    return (bool)(search->rules == 1U && search->found <= 1U);
}

/* Write millimetres as KiCad writes a JSON number: always with a decimal. */
static void add_number(CpText *out, int32_t nm)
{
    cp_object_length_add(out, nm);
    if (nm % 1000000 == 0) {
        cp_text_add(out, ".0");
    }
}

/* Add a rule in front of another one, or after the opening brace of the rules
 * when no rule follows. */
static void insert_rule(CpObjectText project, const RuleSearch *search, int32_t nm,
                        CpText *out)
{
    size_t next = skip_space(project, search->place);
    size_t space = search->place;
    while (search->before_key && space > 0U && is_space(project.data[space - 1U])) {
        space--;
    }
    cp_object_add(out, project.data, 0U, space);
    cp_object_add(out, project.data, space, next);
    cp_text_char(out, '"');
    cp_text_add(out, search->name);
    cp_text_add(out, "\": ");
    add_number(out, nm);
    if (!search->empty) {
        cp_text_char(out, ',');
        cp_object_add(out, project.data, space, next);
    }
    cp_object_add(out, project.data, next, project.len);
}

static bool valid_json(CpObjectText text)
{
    JsonFacts facts;
    return (bool)(cp_json_parse(text.data, text.len, CP_JSON_PROJECT, &facts)
                  && facts.root_object && !facts.invalid && !facts.duplicate
                  && !facts.limit_exceeded);
}

bool cp_project_set_limit(CpObjectText project, CpBoardLimit limit, int32_t nm,
                          CpText *out, CpError *error)
{
    RuleSearch search = {"", 0U, 0U, {0U, 0U}, 0U, false, true};
    size_t start = out->len;
    if (!cp_board_limit_in_project(limit) || limit >= CP_LIMIT_COUNT || nm < 0
        || nm > largest_mm[limit] * (int32_t)NM_IN_MM) {
        return refuse(error, "invalid_limit",
            "The project cannot have this limit. A rule of the project is 0 or more, and at most 10, 25 or 100 mm.");
    }
    search.name = limit_names[limit];
    if (!valid_json(project)) {
        return refuse(error, "invalid_project", "The project file is not valid JSON.");
    }
    if (!find_rules(project, &search)) {
        return refuse(error, "rules_missing",
            "The project file does not have exactly one list of board rules, or the rule is not a number.");
    }
    if (search.found == 1U) {
        cp_object_add(out, project.data, 0U, search.value.start);
        add_number(out, nm);
        cp_object_add(out, project.data, search.value.end, project.len);
    } else {
        insert_rule(project, &search, nm, out);
    }
    CpObjectText result = {out->data + start, out->len - start};
    if (!out->failed && !valid_json(result)) {
        return refuse(error, "invalid_project", "The changed project file is not valid JSON.");
    }
    return true;
}
