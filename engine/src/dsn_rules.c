#include "dsn_rules.h"

#include <string.h>
#include "board_number.h"
#include "dsn_match.h"
#include "json_scan.h"

enum {
    /* The versions of the net class part of a project file that KiCad 10 can
     * read without a change of the names. */
    FIRST_VERSION = 3,
    PRIORITY_VERSION = 4,
    LAST_VERSION = 5,
    /* A class without a priority comes before all others. */
    NO_PRIORITY = -1,
    MAX_WHOLE_DIGITS = 10,
    /* More characters than "(version N)" needs. */
    MAX_VERSION_TEXT = 32
};

/* Each object or array of the file that has values for the router. */
typedef enum {
    PLACE_OTHER = 0,
    PLACE_ROOT,
    PLACE_BOARD,
    PLACE_DESIGN,
    PLACE_MINIMUMS,
    PLACE_NETS,
    PLACE_META,
    PLACE_CLASSES,
    PLACE_CLASS,
    PLACE_PATTERNS,
    PLACE_PATTERN,
    PLACE_ASSIGNMENTS,
    PLACE_ASSIGNMENT
} Place;

typedef enum {
    FIELD_NONE = 0,
    FIELD_VERSION,
    FIELD_NAME,
    FIELD_PRIORITY,
    FIELD_CLEARANCE,
    FIELD_TRACK,
    FIELD_VIA,
    FIELD_DRILL,
    FIELD_PATTERN,
    FIELD_CLASS_NAME,
    FIELD_TUNING
} Field;

typedef struct {
    Place parent;
    const char *key;
    bool object;
    Place place;
} PlaceRow;

typedef struct {
    const char *key;
    Place place;
    Field field;
} FieldRow;

/* As in KiCad, a missing value becomes the standard value, and a value outside
 * its range becomes the replacement. */
typedef struct {
    const char *key;
    int32_t standard;
    int32_t replacement;
    int32_t lowest;
    int32_t highest;
} MinimumRow;

typedef struct {
    CpDsnRules *rules;
    CpError *error;
    CpJsonScanner scanner;
    /* The place of each open object or array. place[0] is outside the file. */
    Place place[CP_JSON_SCAN_DEPTH_CAP + 2];
    size_t depth;
    /* The last key: the value after it belongs to one of these. */
    Place next_object;
    Place next_array;
    Field field;
    const MinimumRow *minimum;
    uint32_t net;
    /* The class or pattern that is open. */
    CpDsnRuleClass open_class;
    bool has_name;
    CpDsnRuleLink open_link;
    bool has_pattern;
    bool has_class;
    bool has_nets;
    int32_t version;
} Reader;

static const PlaceRow PLACES[] = {
    {PLACE_ROOT, "board", true, PLACE_BOARD},
    {PLACE_BOARD, "design_settings", true, PLACE_DESIGN},
    {PLACE_DESIGN, "rules", true, PLACE_MINIMUMS},
    {PLACE_ROOT, "net_settings", true, PLACE_NETS},
    {PLACE_NETS, "meta", true, PLACE_META},
    {PLACE_NETS, "classes", false, PLACE_CLASSES},
    {PLACE_NETS, "netclass_patterns", false, PLACE_PATTERNS},
    {PLACE_NETS, "netclass_assignments", true, PLACE_ASSIGNMENTS}
};

static const FieldRow FIELDS[] = {
    {"version", PLACE_META, FIELD_VERSION},
    {"name", PLACE_CLASS, FIELD_NAME},
    {"priority", PLACE_CLASS, FIELD_PRIORITY},
    {"clearance", PLACE_CLASS, FIELD_CLEARANCE},
    {"track_width", PLACE_CLASS, FIELD_TRACK},
    {"via_diameter", PLACE_CLASS, FIELD_VIA},
    {"via_drill", PLACE_CLASS, FIELD_DRILL},
    {"tuning_profile", PLACE_CLASS, FIELD_TUNING},
    {"pattern", PLACE_PATTERN, FIELD_PATTERN},
    {"netclass", PLACE_PATTERN, FIELD_CLASS_NAME}
};

static const MinimumRow MINIMUMS[] = {
    {"min_clearance", 0, 0, 0, 25000000},
    {"min_track_width", 200000, 200000, 0, 25000000},
    {"min_via_annular_width", 100000, 500000, 0,
     25000000},
    {"min_via_diameter", 500000, 500000, 0, 25000000},
    {"min_through_hole_diameter", 300000, 300000, 0,
     25000000},
    {"min_hole_to_hole", 250000, 250000, 0,
     10000000},
    {"min_hole_clearance", 250000, 250000, 0,
     100000000},
    {"min_copper_edge_clearance", 500000, 500000,
     -10000, 25000000},
    {"max_error", 5000, 5000, 100, 1000000}
};

/* The class "Default" of a new project. */
static const CpDsnNetRule STANDARD = {200000, 200000, 600000, 300000, false};

static const CpDsnNetRule NO_RULE = {CP_DSN_NO_VALUE, CP_DSN_NO_VALUE, CP_DSN_NO_VALUE,
                                     CP_DSN_NO_VALUE, false};

static bool refuse(CpError *error, const char *reason, const char *message, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *recovery)
{
    cp_error_set(error, CP_STATUS_INPUT, "routing", reason, message, recovery);
    return false;
}

static bool too_large(const Reader *reader)
{
    return refuse(reader->error, "limit_exceeded",
                  "The project file has too many net classes or patterns.",
                  "Remove net class patterns that no net uses.");
}

static bool bad_file(const Reader *reader)
{
    return refuse(reader->error, "invalid_project_file",
                  "The KiCad project file is not valid JSON.",
                  "Open the project in KiCad and save it.");
}

/* The order is that of MINIMUMS. */
static void set_minimum(CpDsnMinimums *minimums, const MinimumRow *row, int32_t value)
{
    int32_t *const values[] = {
        &minimums->clearance, &minimums->track_width, &minimums->via_ring,
        &minimums->via_size, &minimums->hole_size, &minimums->hole_to_hole,
        &minimums->hole_clearance, &minimums->edge_clearance, &minimums->max_error
    };
    *values[row - MINIMUMS] = value;
}

static void standard_minimums(CpDsnMinimums *minimums)
{
    for (size_t i = 0U; i < sizeof MINIMUMS / sizeof MINIMUMS[0]; ++i) {
        set_minimum(minimums, &MINIMUMS[i], MINIMUMS[i].standard);
    }
}

/* The scanner wrote the text of the token at the end of the pool. Keep it. */
static bool keep_text(const Reader *reader, const CpJsonToken *token, uint32_t *at)
{
    CpDsnRules *rules = reader->rules;
    if (token->truncated) {
        return too_large(reader);
    }
    if (token->has_nul) {
        return bad_file(reader);
    }
    *at = rules->text_len;
    rules->text_len += (uint32_t)token->decoded_len + 1U;
    return true;
}

static bool whole_number(const CpJsonToken *token, int32_t *value)
{
    size_t at = token->lexeme[0] == '-' ? 1U : 0U;
    int64_t total = 0;
    if (token->lexeme_len - at > (size_t)MAX_WHOLE_DIGITS) {
        return false;
    }
    for (size_t i = at; i < token->lexeme_len; ++i) {
        if (token->lexeme[i] < '0' || token->lexeme[i] > '9') {
            return false;
        }
        total = total * 10 + (token->lexeme[i] - '0');
    }
    total = at == 1U ? -total : total;
    if (total < INT32_MIN || total > INT32_MAX) {
        return false;
    }
    *value = (int32_t)total;
    return true;
}

static bool take_key(Reader *reader, const CpJsonToken *token)
{
    const CpDsnRules *rules = reader->rules;
    const char *key = &rules->text[rules->text_len];
    Place place = reader->place[reader->depth];
    reader->next_object = PLACE_OTHER;
    reader->next_array = PLACE_OTHER;
    reader->field = FIELD_NONE;
    reader->minimum = NULL;
    if (place == PLACE_ASSIGNMENTS) {
        reader->next_array = PLACE_ASSIGNMENT;
        return keep_text(reader, token, &reader->net);
    }
    if (token->truncated || token->has_nul) {
        return true;
    }
    for (size_t i = 0U; i < sizeof PLACES / sizeof PLACES[0]; ++i) {
        if (PLACES[i].parent == place && strcmp(key, PLACES[i].key) == 0) {
            *(PLACES[i].object ? &reader->next_object : &reader->next_array)
                = PLACES[i].place;
        }
    }
    for (size_t i = 0U; i < sizeof FIELDS / sizeof FIELDS[0]; ++i) {
        if (FIELDS[i].place == place && strcmp(key, FIELDS[i].key) == 0) {
            reader->field = FIELDS[i].field;
        }
    }
    for (size_t i = 0U; place == PLACE_MINIMUMS
                        && i < sizeof MINIMUMS / sizeof MINIMUMS[0]; ++i) {
        if (strcmp(key, MINIMUMS[i].key) == 0) {
            reader->minimum = &MINIMUMS[i];
        }
    }
    return true;
}

static void open_place(Reader *reader, bool object)
{
    Place place = reader->place[reader->depth];
    Place next = object ? reader->next_object : reader->next_array;
    if (reader->depth == 0U) {
        next = object ? PLACE_ROOT : PLACE_OTHER;
    } else if (place == PLACE_CLASSES) {
        next = object ? PLACE_CLASS : PLACE_OTHER;
    } else if (place == PLACE_PATTERNS) {
        next = object ? PLACE_PATTERN : PLACE_OTHER;
    }
    reader->next_object = PLACE_OTHER;
    reader->next_array = PLACE_OTHER;
    reader->field = FIELD_NONE;
    reader->minimum = NULL;
    reader->depth++;
    reader->place[reader->depth] = next;
    reader->has_nets = (bool)(reader->has_nets || next == PLACE_NETS);
    reader->has_name = false;
    reader->has_pattern = false;
    reader->has_class = false;
    reader->open_class.priority = NO_PRIORITY;
    reader->open_class.rule = NO_RULE;
}

static bool add_link(const Reader *reader, CpDsnRuleLink link)
{
    CpDsnRules *rules = reader->rules;
    if (rules->link_count >= (uint32_t)CP_DSN_RULES_LINKS) {
        return too_large(reader);
    }
    rules->links[rules->link_count++] = link;
    return true;
}

static bool is_default(const CpDsnRules *rules, const CpDsnRuleClass *one)
{
    return (bool)(strcmp(&rules->text[one->name], "Default") == 0);
}

static bool add_class(const Reader *reader)
{
    CpDsnRules *rules = reader->rules;
    const char *name = &rules->text[reader->open_class.name];
    if (is_default(rules, &reader->open_class)) {
        const CpDsnNetRule *rule = &reader->open_class.rule;
        if (rule->clearance < 0 || rule->track_width < 0 || rule->via_size < 0
            || rule->via_drill < 0) {
            return refuse(reader->error, "invalid_net_class",
                          "The net class \"Default\" does not have all its values.",
                          "Set the values of this class in KiCad and save the project.");
        }
        rules->fallback = *rule;
    }
    for (uint32_t i = 0U; i < rules->class_count; ++i) {
        if (strcmp(&rules->text[rules->classes[i].name], name) == 0) {
            return refuse(reader->error, "invalid_net_class",
                          "The project file has two net classes with the same name.",
                          "Open the project in KiCad and save it.");
        }
    }
    if (rules->class_count >= (uint32_t)CP_DSN_RULES_CLASSES) {
        return too_large(reader);
    }
    rules->classes[rules->class_count++] = reader->open_class;
    return true;
}

static bool close_place(Reader *reader)
{
    Place place = reader->place[reader->depth];
    reader->depth--;
    if (place == PLACE_CLASS && reader->has_name) {
        return add_class(reader);
    }
    if (place == PLACE_PATTERN && reader->has_pattern && reader->has_class) {
        reader->open_link.pattern = true;
        return add_link(reader, reader->open_link);
    }
    return true;
}

static bool take_string(Reader *reader, const CpJsonToken *token)
{
    Place place = reader->place[reader->depth];
    if (reader->field == FIELD_NAME) {
        reader->has_name = true;
        return keep_text(reader, token, &reader->open_class.name);
    }
    if (reader->field == FIELD_PATTERN) {
        reader->has_pattern = true;
        return keep_text(reader, token, &reader->open_link.net);
    }
    if (reader->field == FIELD_CLASS_NAME) {
        reader->has_class = true;
        return keep_text(reader, token, &reader->open_link.class_name);
    }
    if (reader->field == FIELD_TUNING) {
        reader->open_class.rule.tuned = (bool)(token->decoded_len > 0U);
        return true;
    }
    if (place == PLACE_ASSIGNMENT || place == PLACE_ASSIGNMENTS) {
        CpDsnRuleLink link = {reader->net, 0U, false};
        /* Before version 4, a net without a class could have an empty name. */
        if (place == PLACE_ASSIGNMENTS && token->decoded_len == 0U) {
            return true;
        }
        return (bool)(keep_text(reader, token, &link.class_name)
                      && add_link(reader, link));
    }
    return true;
}

static bool take_length(const Reader *reader, const CpJsonToken *token, int32_t *out)
{
    if (!cp_board_length_nm(token->lexeme, token->lexeme_len, out) || *out < 0) {
        return refuse(reader->error, "invalid_net_class",
                      "A length of a net class is negative or too large.",
                      "Correct the net classes in KiCad and save the project.");
    }
    return true;
}

static bool take_whole(const Reader *reader, const CpJsonToken *token, int32_t *out)
{
    if (!whole_number(token, out)) {
        return refuse(reader->error, "invalid_net_class",
                      "A version or priority in the project file is not a whole number.",
                      "Open the project in KiCad and save it.");
    }
    return true;
}

static bool take_minimum(const Reader *reader, const CpJsonToken *token)
{
    const MinimumRow *row = reader->minimum;
    int32_t value = 0;
    if (!cp_board_length_nm(token->lexeme, token->lexeme_len, &value)
        || value < row->lowest || value > row->highest) {
        value = row->replacement;
    }
    set_minimum(&reader->rules->minimums, row, value < 0 ? CP_DSN_NO_VALUE : value);
    return true;
}

static bool take_number(Reader *reader, const CpJsonToken *token)
{
    CpDsnNetRule *rule = &reader->open_class.rule;
    if (reader->minimum != NULL) {
        return take_minimum(reader, token);
    }
    switch (reader->field) {
    case FIELD_VERSION:
        return take_whole(reader, token, &reader->version);
    case FIELD_PRIORITY:
        return take_whole(reader, token, &reader->open_class.priority);
    case FIELD_CLEARANCE:
        return take_length(reader, token, &rule->clearance);
    case FIELD_TRACK:
        return take_length(reader, token, &rule->track_width);
    case FIELD_VIA:
        return take_length(reader, token, &rule->via_size);
    case FIELD_DRILL:
        return take_length(reader, token, &rule->via_drill);
    case FIELD_NONE:
    case FIELD_NAME:
    case FIELD_PATTERN:
    case FIELD_CLASS_NAME:
    case FIELD_TUNING:
    default:
        return true;
    }
}

static bool take_token(Reader *reader, const CpJsonToken *token)
{
    switch (token->kind) {
    case CP_JSON_TOKEN_KEY:
        return take_key(reader, token);
    case CP_JSON_TOKEN_OBJECT_BEGIN:
        open_place(reader, true);
        return true;
    case CP_JSON_TOKEN_ARRAY_BEGIN:
        open_place(reader, false);
        return true;
    case CP_JSON_TOKEN_OBJECT_END:
    case CP_JSON_TOKEN_ARRAY_END:
        return close_place(reader);
    case CP_JSON_TOKEN_STRING:
        return take_string(reader, token);
    case CP_JSON_TOKEN_NUMBER:
        return take_number(reader, token);
    case CP_JSON_TOKEN_TRUE:
    case CP_JSON_TOKEN_FALSE:
    case CP_JSON_TOKEN_NULL:
    default:
        return true;
    }
}

/* Before version 4, the order in the file was the priority, with the class
 * "Default" at the end. */
static bool finish(const Reader *reader)
{
    CpDsnRules *rules = reader->rules;
    if (!reader->has_nets) {
        return true;
    }
    if (reader->version < (int32_t)FIRST_VERSION
        || reader->version > (int32_t)LAST_VERSION) {
        return refuse(reader->error, "unsupported_project_file",
                      "The net classes in the project file are from another KiCad version.",
                      "Open the project in the selected KiCad and save it.");
    }
    for (uint32_t i = 0U; reader->version < (int32_t)PRIORITY_VERSION
                          && i < rules->class_count; ++i) {
        rules->classes[i].priority
            = is_default(rules, &rules->classes[i]) ? INT32_MAX : (int32_t)i;
    }
    return true;
}

static bool read_tokens(Reader *reader)
{
    CpDsnRules *rules = reader->rules;
    CpJsonScanStatus status = CP_JSON_SCAN_OK;
    for (size_t i = 0U; i <= (size_t)CP_JSON_SCAN_TOKEN_CAP
                        && status == CP_JSON_SCAN_OK; ++i) {
        CpJsonToken token = {0};
        status = cp_json_scan_next(&reader->scanner, &token,
                                   &rules->text[rules->text_len],
                                   (size_t)CP_DSN_RULES_TEXT - rules->text_len);
        if (status == CP_JSON_SCAN_OK && !take_token(reader, &token)) {
            return false;
        }
    }
    if (status == CP_JSON_SCAN_LIMIT_TOKENS || status == CP_JSON_SCAN_LIMIT_BYTES) {
        return too_large(reader);
    }
    return status == CP_JSON_SCAN_DONE ? finish(reader) : bad_file(reader);
}

bool cp_dsn_rules_read(CpDsnRules *rules, const char *json, size_t len,
                       CpError *error)
{
    Reader reader = {0};
    rules->class_count = 0U;
    rules->link_count = 0U;
    rules->text_len = 0U;
    rules->custom = CP_DSN_CUSTOM_UNKNOWN;
    rules->fallback = STANDARD;
    standard_minimums(&rules->minimums);
    if (len == 0U) {
        return true;
    }
    reader.rules = rules;
    reader.error = error;
    if (cp_json_scan_init(&reader.scanner, json, len, NULL) != CP_JSON_SCAN_OK) {
        return too_large(&reader);
    }
    return read_tokens(&reader);
}

/* ---- Custom rules ------------------------------------------------------ */

static bool is_space(char c)
{
    return (bool)(c == ' ' || c == '\t' || c == '\r');
}

/* Is this text, without spaces, only "(version N)"? found is the number of its characters. */
static bool is_version(const char *text, size_t found)
{
    static const char start[] = "(version";
    const size_t first = sizeof start - 1U;
    bool good = (bool)(found > first + 1U && memcmp(text, start, first) == 0
                       && text[found - 1U] == ')');
    for (size_t i = first; good && i + 1U < found; ++i) {
        good = (bool)(text[i] >= '0' && text[i] <= '9');
    }
    return good;
}

void cp_dsn_rules_custom(CpDsnRules *rules, const char *text, size_t len)
{
    char kept[MAX_VERSION_TEXT] = {0};
    size_t found = 0U;
    /* The line has no other text until now, or it is a comment. */
    bool empty = true;
    bool comment = false;
    for (size_t i = 0U; text != NULL && i < len && found < sizeof kept; ++i) {
        comment = (bool)(comment || (empty && text[i] == '#'));
        if (text[i] == '\n') {
            empty = true;
            comment = false;
        } else if (!comment && !is_space(text[i])) {
            kept[found] = text[i];
            found++;
            empty = false;
        } else {
            /* This character has no meaning. */
        }
    }
    rules->custom = found == 0U || (found < sizeof kept && is_version(kept, found))
        ? CP_DSN_CUSTOM_NONE : CP_DSN_CUSTOM_NOT_USED;
}

/* ---- The class of a net ------------------------------------------------ */

/* The values of a net until now, and the class that gave each value. The class
 * with the lowest priority comes first, and then the first name. */
typedef struct {
    CpDsnNetRule rule;
    const CpDsnRuleClass *clearance;
    const CpDsnRuleClass *track_width;
    const CpDsnRuleClass *via_size;
    const CpDsnRuleClass *via_drill;
    uint64_t *steps;
    bool any;
} Choice;

static bool spend(uint64_t *steps, uint64_t count)
{
    bool enough = (bool)(count < *steps);
    *steps = enough ? *steps - count : 0U;
    return enough;
}

static bool comes_first(const CpDsnRules *rules, const CpDsnRuleClass *left,
                        const CpDsnRuleClass *right)
{
    if (left->priority != right->priority) {
        return (bool)(left->priority < right->priority);
    }
    return (bool)(strcmp(&rules->text[left->name], &rules->text[right->name]) < 0);
}

static void choose(const CpDsnRules *rules, const CpDsnRuleClass *candidate,
                   int32_t value, const CpDsnRuleClass **from, int32_t *best)
{
    if (value != (int32_t)CP_DSN_NO_VALUE
        && (*from == NULL || comes_first(rules, candidate, *from))) {
        *from = candidate;
        *best = value;
    }
}

static void add_choice(const CpDsnRules *rules, Choice *choice, const char *name)
{
    CpDsnNetRule *best = &choice->rule;
    /* A class name that is not in the project is a class without values. */
    choice->any = true;
    for (uint32_t i = 0U; i < rules->class_count; ++i) {
        const CpDsnRuleClass *one = &rules->classes[i];
        const CpDsnNetRule *rule = &one->rule;
        if (strcmp(&rules->text[one->name], name) != 0) {
            continue;
        }
        choose(rules, one, rule->clearance, &choice->clearance, &best->clearance);
        choose(rules, one, rule->track_width, &choice->track_width, &best->track_width);
        choose(rules, one, rule->via_size, &choice->via_size, &best->via_size);
        choose(rules, one, rule->via_drill, &choice->via_drill, &best->via_drill);
        best->tuned = (bool)(best->tuned || rule->tuned);
    }
}

/* The work to compare a name with one that starts with the same letters. */
static uint64_t name_steps(const char *name)
{
    return 1U + (uint64_t)strlen(name) / 16U;
}

static bool find_classes(const CpDsnRules *rules, const char *net, Choice *choice)
{
    const uint64_t compare = name_steps(net);
    for (uint32_t i = 0U; i < rules->link_count; ++i) {
        const CpDsnRuleLink *link = &rules->links[i];
        const char *text = &rules->text[link->net];
        if (!spend(choice->steps, compare)) {
            return false;
        }
        CpDsnMatch match = strcmp(text, net) == 0 ? CP_DSN_MATCH_YES : CP_DSN_MATCH_NO;
        if (link->pattern) {
            match = cp_dsn_match(text, net, choice->steps);
        }
        if (match == CP_DSN_MATCH_UNKNOWN) {
            return false;
        }
        if (match == CP_DSN_MATCH_YES) {
            const char *name = &rules->text[link->class_name];
            (void)spend(choice->steps, rules->class_count * name_steps(name));
            add_choice(rules, choice, name);
        }
    }
    return true;
}

/* KiCad gives a net without a class the class of the names in its list. */
static bool find_member_classes(const CpDsnRules *rules, const char *net,
                                Choice *choice)
{
    char member[CP_DSN_PATTERN_CAP];
    CpDsnMatch bus = cp_dsn_bus_member(net, member);
    if (choice->any || rules->link_count == 0U || bus == CP_DSN_MATCH_NO) {
        return true;
    }
    return (bool)(bus == CP_DSN_MATCH_YES
                  && (member[0] == '\0' || find_classes(rules, member, choice)));
}

static int32_t larger(int32_t left, int32_t right)
{
    return left > right ? left : right;
}

/* A value that no class of the net has comes from the class "Default". */
static int32_t pick(int32_t value, int32_t fallback, int32_t least) // NOLINT(bugprone-easily-swappable-parameters)
{
    return larger(value == (int32_t)CP_DSN_NO_VALUE ? fallback : value, least);
}

static void complete(const CpDsnRules *rules, CpDsnNetRule *rule)
{
    const CpDsnNetRule *base = &rules->fallback;
    const CpDsnMinimums *least = &rules->minimums;
    rule->clearance = pick(rule->clearance, base->clearance, least->clearance);
    rule->track_width = pick(rule->track_width, base->track_width, least->track_width);
    rule->via_size = pick(rule->via_size, base->via_size, least->via_size);
    rule->via_drill = pick(rule->via_drill, base->via_drill, least->hole_size);
    rule->tuned = (bool)(rule->tuned || base->tuned);
    int64_t size = (int64_t)rule->via_drill + 2 * (int64_t)least->via_ring;
    rule->via_size = larger(rule->via_size, size > INT32_MAX ? INT32_MAX : (int32_t)size);
}

bool cp_dsn_rules_net(const CpDsnRules *rules, const char *net,
                      CpDsnNetRule *rule, uint64_t *steps, CpError *error)
{
    Choice choice = {NO_RULE, NULL, NULL, NULL, NULL, steps, false};
    bool found = (bool)(net[0] == '\0' || (find_classes(rules, net, &choice)
                                           && find_member_classes(rules, net, &choice)));
    if (*steps == 0U) {
        return refuse(error, "limit_exceeded",
                      "The project has too many net class patterns for the nets of the board.",
                      "Use fewer net class patterns.");
    }
    if (!found) {
        return refuse(error, "unsupported_net_pattern",
                      "Copperline cannot read a net class pattern of the project.",
                      "Use only the wildcards * and ? in the net class patterns.");
    }
    *rule = choice.rule;
    complete(rules, rule);
    return true;
}
