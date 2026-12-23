#include <string.h>
#include "board_proof.h"
#include "text.h"

/* A missing or repeated minimum clearance counts as 0 when it was not above 0
 * each time. */
typedef struct {
    CpJsonPull *p;
    bool minimum_seen;
    bool minimum_zero;
    bool class_zero;
    bool profile;
    bool pair_profile;
    bool edge_off;
    bool silk_off;
    int64_t edge;
    int64_t silk;
    int64_t mask;
    /* The minimum of the board, and the smallest value of a net class. */
    int64_t board_microvia;
    int64_t class_microvia;
    bool standard_seen;
    CpRulesClasses *classes;
} Reader;

/* The values of KiCad for a project without these members. */
enum { MICROVIA_MINIMUM = 200000, MICROVIA_DEFAULT = 300000,
       EDGE_DEFAULT = 500000 };

/* Read the value of the current member. Return true for an object with this
 * name, and skip each other value. */
static bool enter(const Reader *r, const char *name)
{
    const bool same = cp_text_is(r->p->text, name);
    if (!cp_json_pull_value(r->p)) {
        return false;
    }
    if (same && r->p->token.kind == CP_JSON_TOKEN_OBJECT_BEGIN) {
        return true;
    }
    (void)cp_json_pull_skip(r->p);
    return false;
}

/* The number after the letter "e". 100 is sufficient for each length. */
static int read_exponent(const char *text, size_t len)
{
    const size_t start = len > 0U && (text[0] == '-' || text[0] == '+') ? 1U : 0U;
    int value = 0;
    for (size_t i = start; i < len && value < 100; ++i) {
        value = value * 10 + (int)(text[i] - '0');
    }
    return start == 1U && text[0] == '-' ? -value : value;
}

/* The value times a power of ten, as a rounded number. */
static int64_t scale_length(int64_t value, int power) // NOLINT(bugprone-easily-swappable-parameters)
{
    int64_t result = value;
    for (int i = power; i > 0 && result > 0; --i) {
        if (result > INT64_MAX / 10) {
            return INT64_MAX;
        }
        result *= 10;
    }
    for (int i = power; i < -1 && result > 0; ++i) {
        result /= 10;
    }
    return power < 0 ? (result + 5) / 10 : result;
}

/* The current token in nanometres. KiCad rounds it. A negative one counts as 0. */
static int64_t read_length(const Reader *r)
{
    const char *text = r->p->scanner.text + r->p->token.offset;
    const size_t len = r->p->token.length;
    int64_t value = 0;
    /* The value is in millimetres. */
    int power = 6;
    bool point = false;
    for (size_t i = 0U; i < len; ++i) {
        const char c = text[i];
        if (c == '-') {
            return 0;
        }
        if (c == 'e' || c == 'E') {
            power += read_exponent(text + i + 1U, len - i - 1U);
            break;
        }
        if (c == '.') {
            point = true;
        } else if (value < INT64_MAX / 100) {
            value = value * 10 + (int64_t)(c - '0');
            power -= point ? 1 : 0;
        } else {
            power += point ? 0 : 1;
        }
    }
    return scale_length(value, power);
}

/* KiCad gives a class without its own clearance that of the class Default, so
 * a missing or null value has no effect. */
static bool read_value(const Reader *r, const char *name, int64_t *value)
{
    const bool same = cp_text_is(r->p->text, name);
    if (!cp_json_pull_value(r->p)) {
        return false;
    }
    if (same && r->p->token.kind == CP_JSON_TOKEN_NUMBER) {
        *value = read_length(r);
        return true;
    }
    (void)cp_json_pull_skip(r->p);
    return false;
}

/* True if the value of the current member is below 0. KiCad does not do a check
 * with such a clearance. */
static bool read_negative(const Reader *r)
{
    if (!cp_json_pull_value(r->p)) {
        return false;
    }
    if (r->p->token.kind != CP_JSON_TOKEN_NUMBER) {
        (void)cp_json_pull_skip(r->p);
        return false;
    }
    const char *text = r->p->scanner.text + r->p->token.offset;
    bool negative = false;
    for (size_t i = 1U; i < r->p->token.length && text[0] == '-'; ++i) {
        if (text[i] == 'e' || text[i] == 'E') {
            break;
        }
        negative = (bool)(negative || (text[i] >= '1' && text[i] <= '9'));
    }
    return negative;
}

/* Read a clearance that can be below 0. */
static void read_clearance(const Reader *r, bool *off, int64_t *value)
{
    const bool negative = read_negative(r);
    *off = (bool)(*off || negative);
    if (r->p->token.kind == CP_JSON_TOKEN_NUMBER) {
        *value = read_length(r);
    }
}

static void read_rules(Reader *r)
{
    while (cp_json_pull_member(r->p)) {
        int64_t value = 0;
        if (cp_text_is(r->p->text, "min_copper_edge_clearance")) {
            read_clearance(r, &r->edge_off, &r->edge);
            continue;
        }
        if (cp_text_is(r->p->text, "min_silk_clearance")) {
            read_clearance(r, &r->silk_off, &r->silk);
            continue;
        }
        if (cp_text_is(r->p->text, "min_microvia_diameter")) {
            (void)read_value(r, "min_microvia_diameter", &r->board_microvia);
        } else if (cp_text_is(r->p->text, "solder_mask_to_copper_clearance")) {
            (void)read_value(r, "solder_mask_to_copper_clearance", &r->mask);
        } else if (read_value(r, "min_clearance", &value)) {
            r->minimum_seen = true;
            r->minimum_zero = (bool)(r->minimum_zero || value == 0);
            r->classes->minimum = value;
        }
    }
}

static void read_settings(Reader *r)
{
    while (cp_json_pull_member(r->p)) {
        if (enter(r, "rules")) {
            read_rules(r);
        }
    }
}

static void read_board(Reader *r)
{
    while (cp_json_pull_member(r->p)) {
        if (enter(r, "design_settings")) {
            read_settings(r);
        }
    }
}

/* Read a string value of a class. Another value is an empty text. Return false for
 * an empty text. */
static bool read_word(const Reader *r, char *word)
{
    if (!cp_json_pull_value(r->p)) {
        return false;
    }
    if (r->p->token.kind != CP_JSON_TOKEN_STRING) {
        (void)cp_json_pull_skip(r->p);
        return false;
    }
    if (!cp_json_pull_string(r->p)) {
        return false;
    }
    const size_t len = strlen(r->p->text);
    if (len >= (size_t)CP_RULES_CLASS_NAME) {
        r->classes->too_many = true;
        return true;
    }
    for (size_t i = 0U; i <= len; ++i) {
        word[i] = r->p->text[i];
    }
    return (bool)(len > 0U);
}

/* KiCad writes a priority as digits only. */
static void read_priority(const Reader *r, CpRulesClass *item)
{
    if (!cp_json_pull_value(r->p)) {
        return;
    }
    if (r->p->token.kind == CP_JSON_TOKEN_NUMBER) {
        item->priority = read_length(r);
        item->has_priority = true;
        for (size_t i = 0U; i < r->p->token.length; ++i) {
            const char c = r->p->scanner.text[r->p->token.offset + i];
            item->has_priority = (bool)(item->has_priority && c >= '0' && c <= '9');
        }
    } else {
        (void)cp_json_pull_skip(r->p);
    }
}

/* The gap of a differential pair is also the clearance between its two tracks. */
static void read_class_part(Reader *r, CpRulesClass *item)
{
    if (cp_text_is(r->p->text, "name")) {
        (void)read_word(r, item->name);
    } else if (cp_text_is(r->p->text, "priority")) {
        read_priority(r, item);
    } else if (cp_text_is(r->p->text, "tuning_profile")) {
        const bool named = read_word(r, item->profile);
        r->profile = (bool)(r->profile || named);
    } else if (cp_text_is(r->p->text, "clearance")) {
        (void)read_value(r, "clearance", &item->clearance);
    } else if (cp_text_is(r->p->text, "microvia_diameter")) {
        (void)read_value(r, "microvia_diameter", &item->microvia);
    } else {
        (void)read_value(r, "diff_pair_gap", &item->gap);
    }
}

/* A missing value of the class Default is not a value above 0 in KiCad. Each
 * other class then takes the value of the class Default. */
static void keep_class(Reader *r, const CpRulesClass *item)
{
    const bool standard = cp_text_is(item->name, "Default");
    r->standard_seen = (bool)(r->standard_seen || standard);
    r->class_zero = (bool)(r->class_zero || item->clearance == 0 || item->gap == 0
                           || (standard && (item->clearance < 0 || item->gap < 0)));
    if ((standard || item->microvia >= 0) && item->microvia < r->class_microvia) {
        r->class_microvia = item->microvia;
    }
    if (r->classes->count == (size_t)CP_RULES_MAX_CLASSES) {
        r->classes->too_many = true;
        return;
    }
    r->classes->items[r->classes->count] = *item;
    r->classes->count++;
}

static void read_class(Reader *r)
{
    static const CpRulesClass none = {"", 0, false, -1, -1, -1, ""};
    CpRulesClass item = none;
    while (cp_json_pull_member(r->p)) {
        read_class_part(r, &item);
    }
    keep_class(r, &item);
}

/* The type 0 is a profile for one track, and the type 1 is one for a pair. */
static void read_profile_part(Reader *r)
{
    const bool type = cp_text_is(r->p->text, "type");
    if (!cp_json_pull_value(r->p)) {
        return;
    }
    if (type && r->p->token.kind == CP_JSON_TOKEN_NUMBER) {
        r->pair_profile = (bool)(r->pair_profile || r->p->token.length != 1U
            || r->p->scanner.text[r->p->token.offset] != '0');
    } else {
        (void)cp_json_pull_skip(r->p);
    }
}

static void read_profile(Reader *r)
{
    while (cp_json_pull_member(r->p)) {
        read_profile_part(r);
    }
}

static void read_items(Reader *r, bool profiles)
{
    while (cp_json_pull_item(r->p) && cp_json_pull_object(r->p)) {
        if (profiles) {
            read_profile(r);
        } else {
            read_class(r);
        }
    }
}

/* Read the list of the net classes or of the tuning profiles. */
static void read_lists(Reader *r, bool profiles)
{
    const char *name = profiles ? "tuning_profiles_impedance_geometric" : "classes";
    while (cp_json_pull_member(r->p)) {
        const bool wanted = cp_text_is(r->p->text, name);
        if (!cp_json_pull_value(r->p)) {
            return;
        }
        if (wanted && r->p->token.kind == CP_JSON_TOKEN_ARRAY_BEGIN) {
            read_items(r, profiles);
        } else {
            (void)cp_json_pull_skip(r->p);
        }
    }
}

static void read_part(Reader *r)
{
    const bool board = cp_text_is(r->p->text, "board");
    const bool profiles = cp_text_is(r->p->text, "tuning_profiles");
    const char *name = profiles ? "tuning_profiles" : "net_settings";
    if (!enter(r, board ? "board" : name)) {
        return;
    }
    if (board) {
        read_board(r);
    } else {
        read_lists(r, profiles);
    }
}

bool cp_proof_project_read(const char *text, size_t len, CpJsonPull *pull,
                           CpProofProject *project, CpError *error)
{
    Reader r = {pull, false, false, false, false, false, false, false, EDGE_DEFAULT, 0, 0,
                MICROVIA_MINIMUM,
                INT64_MAX, false, &project->classes};
    cp_error_clear(error);
    project->zero_clearance = true;
    project->tuning_profile = true;
    project->pair_profile = true;
    project->small_microvia = true;
    project->edge_off = true;
    project->edge = 0;
    project->silk = 0;
    project->mask = 0;
    project->silk_off = true;
    project->classes.minimum = 0;
    project->classes.count = 0U;
    project->classes.too_many = false;
    if (cp_json_pull_init(pull, text, len) && cp_json_pull_object(pull)) {
        while (cp_json_pull_member(pull)) {
            read_part(&r);
        }
    }
    if (!cp_json_pull_finish(pull)) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "invalid_project",
            "The project file is not a complete JSON document.",
            "Open and save the project in KiCad.");
        return false;
    }
    project->zero_clearance = (bool)((!r.minimum_seen || r.minimum_zero)
                                     && r.class_zero);
    project->tuning_profile = r.profile;
    project->edge_off = r.edge_off;
    project->edge = r.edge;
    project->silk = r.silk;
    project->mask = r.mask;
    project->silk_off = r.silk_off;
    if (!r.standard_seen && r.class_microvia > MICROVIA_DEFAULT) {
        r.class_microvia = MICROVIA_DEFAULT;
    }
    project->small_microvia = (bool)(r.class_microvia < r.board_microvia);
    project->pair_profile = (bool)(r.profile && r.pair_profile);
    return true;
}
