#include <string.h>
#include "board_proof.h"
#include "board_proof_copy.h"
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
    bool place_text;
    bool library_error;
    bool *ignored;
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

static bool token_is(const Reader *r, const char *word)
{
    const size_t len = strlen(word);
    return (bool)(r->p->token.length == len
                  && memcmp(r->p->scanner.text + r->p->token.offset, word, len) == 0);
}

static void read_severities(Reader *r)
{
    while (cp_json_pull_member(r->p)) {
        const bool library = cp_text_is(r->p->text, "lib_footprint_mismatch");
        const size_t check = cp_drc_check_find(r->p->text);
        if (!cp_json_pull_value(r->p)) {
            return;
        }
        if (check < cp_drc_check_count()) {
            r->ignored[check] = token_is(r, "\"ignore\"");
        }
        r->library_error = library ? token_is(r, "\"error\"") : r->library_error;
        (void)cp_json_pull_skip(r->p);
    }
}

static void read_settings(Reader *r)
{
    while (cp_json_pull_member(r->p)) {
        const bool severities = cp_text_is(r->p->text, "rule_severities");
        if (!enter(r, severities ? "rule_severities" : "rules")) {
            continue;
        }
        if (severities) {
            read_severities(r);
        } else {
            read_rules(r);
        }
    }
}

/* JSON can have a character as a number, for example "\u0024". */
static bool has_number(const char *text, size_t len)
{
    bool found = false;
    for (size_t i = 1U; i < len; ++i) {
        found = (bool)(found || (text[i - 1U] == '\\' && text[i] == 'u'));
    }
    return found;
}

/* The text variables of the project. */
static void read_variables(Reader *r)
{
    while (cp_json_pull_member(r->p)) {
        if (!cp_json_pull_value(r->p)) {
            return;
        }
        if (r->p->token.kind != CP_JSON_TOKEN_STRING) {
            (void)cp_json_pull_skip(r->p);
            continue;
        }
        /* The text between the quotes. */
        const char *text = r->p->scanner.text + r->p->token.offset + 1U;
        const size_t len = r->p->token.length - 2U;
        r->place_text = (bool)(r->place_text || cp_proof_place_text(text, len)
                               || has_number(text, len));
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
    if (cp_text_is(r->p->text, "text_variables")) {
        if (enter(r, "text_variables")) {
            read_variables(r);
        }
        return;
    }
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
                INT64_MAX, false, &project->classes, false, false,
                project->ignored};
    cp_error_clear(error);
    for (size_t i = 0U; i < (size_t)CP_DRC_MAX_CHECKS; ++i) {
        project->ignored[i] = false;
    }
    project->zero_clearance = true;
    project->tuning_profile = true;
    project->pair_profile = true;
    project->small_microvia = true;
    project->edge_off = true;
    project->edge = 0;
    project->silk = 0;
    project->mask = 0;
    project->silk_off = true;
    project->place_text = true;
    project->library_error = true;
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
    project->place_text = r.place_text;
    project->library_error = r.library_error;
    if (!r.standard_seen && r.class_microvia > MICROVIA_DEFAULT) {
        r.class_microvia = MICROVIA_DEFAULT;
    }
    project->small_microvia = (bool)(r.class_microvia < r.board_microvia);
    project->pair_profile = (bool)(r.profile && r.pair_profile);
    return true;
}

/* True if one entry of the list of top-level sheets has only this file name. */
static bool is_root(CpJsonPull *p, const char *file)
{
    bool found = false;
    if (!cp_json_pull_object(p)) {
        return false;
    }
    while (cp_json_pull_member(p)) {
        const bool name = cp_text_is(p->text, "filename");
        if (!cp_json_pull_value(p)) {
            return false;
        }
        if (name && (!cp_json_pull_string(p) || !cp_text_is(p->text, file))) {
            return false;
        }
        found = (bool)(found || name);
        if (!cp_json_pull_skip(p)) {
            return false;
        }
    }
    return found;
}

/* Go to the value of the next member with this name in the open object. */
static bool next_member(CpJsonPull *p, const char *name)
{
    while (cp_json_pull_member(p)) {
        const bool found = cp_text_is(p->text, name);
        if (!cp_json_pull_value(p) || found) {
            return (bool)!p->failed;
        }
        if (!cp_json_pull_skip(p)) {
            return false;
        }
    }
    return false;
}

static bool only_root(CpJsonPull *p, const char *file)
{
    bool good = cp_json_pull_array(p);
    while (good && cp_json_pull_item(p)) {
        good = is_root(p, file);
    }
    return (bool)(good && !p->failed);
}

/* Take the file name from the setting. Return false for a file that the private
 * copy would not have. */
static bool sheet_file(const char *value, char file[CP_SHEET_FILE_CAP]) // NOLINT(bugprone-easily-swappable-parameters)
{
    static const char embedded[] = "kicad-embed://";
    static const char project[] = "${KIPRJMOD}/";
    size_t skipped = strncmp(value, project, sizeof project - 1U) == 0
        ? sizeof project - 1U : 0U;
    skipped += strncmp(&value[skipped], "./", 2U) == 0 ? 2U : 0U;
    /* A file in the board itself is in each copy of it. */
    if (value[0] == '\0'
        || strncmp(value, embedded, sizeof embedded - 1U) == 0) {
        file[0] = '\0';
        return true;
    }
    /* KiCad replaces each variable. */
    return (bool)(cp_is_relative_name(&value[skipped])
                  && strchr(&value[skipped], '$') == NULL
                  && cp_copy(file, (size_t)CP_SHEET_FILE_CAP, &value[skipped]));
}

bool cp_proof_project_drawing_sheet(const char *text, size_t len,
                                    CpJsonPull *pull,
                                    char file[CP_SHEET_FILE_CAP],
                                    CpError *error)
{
    bool good = (bool)(cp_json_pull_init(pull, text, len)
                       && cp_json_pull_object(pull));
    file[0] = '\0';
    while (good && next_member(pull, "pcbnew")) {
        good = cp_json_pull_object(pull);
        while (good && next_member(pull, "page_layout_descr_file")) {
            good = (bool)(cp_json_pull_string(pull)
                          && sheet_file(pull->text, file));
        }
    }
    if (!good || pull->failed) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input",
            "unsupported_drawing_sheet",
            "The drawing sheet file of the board is not in the project directory, or this setting cannot be read.",
            "Put the .kicad_wks file in the project directory, select it in the page settings of the board, save the project, and run the command again.");
        return false;
    }
    return true;
}

bool cp_proof_project_root_only(const char *text, size_t len, CpJsonPull *pull,
                                const char *file, CpError *error)
{
    bool good = (bool)(cp_json_pull_init(pull, text, len)
                       && cp_json_pull_object(pull));
    while (good && next_member(pull, "schematic")) {
        good = cp_json_pull_object(pull);
        while (good && next_member(pull, "top_level_sheets")) {
            good = only_root(pull, file);
        }
    }
    if (!good || pull->failed) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input",
            "unsupported_top_level_sheet",
            "The project file lists another top-level sheet than the root sheet, or this list cannot be read.",
            "Put each sheet below the root sheet of the project in KiCad, save the project, and run the command again.");
        return false;
    }
    return true;
}
