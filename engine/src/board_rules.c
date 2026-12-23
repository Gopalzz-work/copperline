#include <string.h>
#include "board_lex.h"
#include "board_rules.h"
#include "text.h"

/* The constraint types of the KiCad rules file. The unit is that of a number
 * without a unit. */
typedef enum {
    UNIT_REQUIRED = 0,
    UNIT_NONE = 1
} UnitRule;

typedef struct {
    const char *name;
    CpRuleKind kind;
    UnitRule unit;
    /* The sum of the CpRuleTrait values. */
    unsigned traits;
    CpRuleScope scope;
} RuleType;

enum {
    OPTIONAL = CP_RULE_OPTIONAL,
    ONE = CP_RULE_ONE_OBJECT,
    GROUP = (unsigned)CP_RULE_GROUPED | (unsigned)CP_RULE_ONE_OBJECT,
    LAYER = CP_RULE_NO_LAYER,
    FRONT = (unsigned)CP_RULE_NO_LAYER | (unsigned)CP_RULE_FRONT,
    VIA = (unsigned)CP_RULE_NO_LAYER | (unsigned)CP_RULE_NO_LIST,
    NEVER = CP_RULE_NEVER,
    MIN = CP_RULE_MIN_ONLY,
    MAX = CP_RULE_MAX_ONLY
};

static const RuleType types[] = {
    {"assertion", CP_RULE_OTHER, UNIT_NONE, ONE | LAYER, CP_RULE_SCOPE_ANY},
    {"clearance", CP_RULE_LIMIT, UNIT_REQUIRED, MIN, CP_RULE_SCOPE_ANY},
    {"creepage", CP_RULE_LIMIT, UNIT_REQUIRED, MIN, CP_RULE_SCOPE_NETS},
    {"hole_clearance", CP_RULE_LIMIT, UNIT_REQUIRED, MIN, CP_RULE_SCOPE_ANY},
    {"edge_clearance", CP_RULE_LIMIT, UNIT_REQUIRED, LAYER | MIN, CP_RULE_SCOPE_ANY},
    {"hole_size", CP_RULE_LIMIT, UNIT_REQUIRED, ONE | LAYER, CP_RULE_SCOPE_ANY},
    {"hole_to_hole", CP_RULE_LIMIT, UNIT_REQUIRED, OPTIONAL | LAYER | MIN, CP_RULE_SCOPE_ANY},
    {"courtyard_clearance", CP_RULE_LIMIT, UNIT_REQUIRED, FRONT | MIN, CP_RULE_SCOPE_ANY},
    {"silk_clearance", CP_RULE_LIMIT, UNIT_REQUIRED, OPTIONAL | FRONT | MIN, CP_RULE_SCOPE_ANY},
    {"text_height", CP_RULE_LIMIT, UNIT_REQUIRED, OPTIONAL | ONE, CP_RULE_SCOPE_ANY},
    {"text_thickness", CP_RULE_LIMIT, UNIT_REQUIRED, OPTIONAL | ONE, CP_RULE_SCOPE_ANY},
    {"track_width", CP_RULE_LIMIT, UNIT_REQUIRED, ONE, CP_RULE_SCOPE_ANY},
    {"track_angle", CP_RULE_LIMIT, UNIT_NONE, 0U, CP_RULE_SCOPE_ANY},
    {"track_segment_length", CP_RULE_LIMIT, UNIT_REQUIRED, ONE, CP_RULE_SCOPE_ANY},
    {"connection_width", CP_RULE_LIMIT, UNIT_REQUIRED, OPTIONAL | MIN, CP_RULE_SCOPE_BOARD},
    {"annular_width", CP_RULE_LIMIT, UNIT_REQUIRED, ONE | FRONT, CP_RULE_SCOPE_ANY},
    {"via_diameter", CP_RULE_LIMIT, UNIT_REQUIRED, ONE | FRONT, CP_RULE_SCOPE_ANY},
    {"via_dangling", CP_RULE_SWITCH, UNIT_NONE, OPTIONAL | ONE | VIA, CP_RULE_SCOPE_ANY},
    {"zone_connection", CP_RULE_OTHER, UNIT_NONE, 0U, CP_RULE_SCOPE_ANY},
    {"thermal_relief_gap", CP_RULE_OTHER, UNIT_REQUIRED, 0U, CP_RULE_SCOPE_ANY},
    {"thermal_spoke_width", CP_RULE_OTHER, UNIT_REQUIRED, 0U, CP_RULE_SCOPE_ANY},
    {"min_resolved_spokes", CP_RULE_LIMIT, UNIT_NONE, 0U, CP_RULE_SCOPE_ANY},
    {"solder_mask_expansion", CP_RULE_OTHER, UNIT_REQUIRED, 0U, CP_RULE_SCOPE_ANY},
    {"solder_mask_sliver", CP_RULE_LIMIT, UNIT_REQUIRED, NEVER, CP_RULE_SCOPE_ANY},
    {"solder_paste_abs_margin", CP_RULE_OTHER, UNIT_REQUIRED, 0U, CP_RULE_SCOPE_ANY},
    {"solder_paste_rel_margin", CP_RULE_OTHER, UNIT_REQUIRED, 0U, CP_RULE_SCOPE_ANY},
    {"disallow", CP_RULE_OTHER, UNIT_NONE, ONE | LAYER, CP_RULE_SCOPE_ANY},
    {"length", CP_RULE_LIMIT, UNIT_REQUIRED, GROUP, CP_RULE_SCOPE_ANY},
    {"skew", CP_RULE_LIMIT, UNIT_REQUIRED, GROUP, CP_RULE_SCOPE_ANY},
    {"via_count", CP_RULE_LIMIT, UNIT_NONE, GROUP | VIA, CP_RULE_SCOPE_ANY},
    {"diff_pair_gap", CP_RULE_LIMIT, UNIT_REQUIRED, ONE, CP_RULE_SCOPE_PAIR},
    {"diff_pair_uncoupled", CP_RULE_LIMIT, UNIT_REQUIRED, GROUP | MAX, CP_RULE_SCOPE_PAIR},
    {"physical_clearance", CP_RULE_LIMIT, UNIT_REQUIRED, MIN, CP_RULE_SCOPE_ANY},
    {"physical_hole_clearance", CP_RULE_LIMIT, UNIT_REQUIRED, MIN, CP_RULE_SCOPE_ANY},
    {"bridged_mask", CP_RULE_SWITCH, UNIT_NONE, ONE, CP_RULE_SCOPE_ANY}
};

enum { TYPE_COUNT = sizeof types / sizeof types[0] };

_Static_assert(sizeof types / sizeof types[0] == (size_t)CP_RULES_TYPES, "the header has the number of types");

const char *cp_rules_type_name(size_t type)
{
    return type < (size_t)TYPE_COUNT ? types[type].name : "";
}

bool cp_rules_type_is(size_t type, CpRuleTrait trait)
{
    return (bool)(type < (size_t)TYPE_COUNT
                  && (types[type].traits & (unsigned)trait) != 0U);
}

CpRuleScope cp_rules_type_scope(size_t type)
{
    return type < (size_t)TYPE_COUNT ? types[type].scope : CP_RULE_SCOPE_ANY;
}

static bool same_letter(char c, char lower)
{
    return (bool)(c == lower
                  || (c >= 'A' && c <= 'Z' && (int)c - 'A' + 'a' == (int)lower));
}

bool cp_rules_text_has(const char *text, size_t len, const char *word, size_t size)
{
    for (size_t i = 0U; i + size <= len; ++i) {
        size_t same = 0U;
        while (same < size && same_letter(text[i + same], word[same])) {
            same++;
        }
        if (same == size) {
            return true;
        }
    }
    return false;
}

typedef struct {
    CpBoardLexer lexer;
    CpBoardToken token;
    CpRules *rules;
    CpError *error;
    bool stop;
} Reader;

static CpBoardTokenKind advance(Reader *r)
{
    cp_board_lex_next(&r->lexer, &r->token);
    return r->token.kind;
}

/* Copperline does not know this form. KiCad decides if the file is valid. */
static bool unknown(Reader *r)
{
    if (r->rules->understood) {
        r->rules->understood = false;
        r->rules->problem_line = r->token.line;
    }
    r->stop = true;
    return false;
}

static bool limit(Reader *r)
{
    r->stop = true;
    cp_error_set(r->error, CP_STATUS_INPUT, "invalid_input", "limit_exceeded",
        "The custom rules file exceeds a documented budget.",
        "Read the limits in docs/board-proof.md.");
    return false;
}

static bool span_is(const char *text, CpRuleSpan span, const char *word)
{
    const size_t len = strlen(word);
    return (bool)(span.len == len && memcmp(text + span.start, word, len) == 0);
}

static CpRuleSpan token_span(const Reader *r)
{
    const CpRuleSpan span = {r->token.start, r->token.len};
    return span;
}

static bool expect(Reader *r, CpBoardTokenKind kind)
{
    return (bool)(advance(r) == kind || unknown(r));
}

/* The current token follows the name of a list. Go to its closing bracket. */
static bool skip_rest(Reader *r)
{
    size_t depth = 0U;
    for (size_t i = 0U; i <= r->lexer.len; ++i) {
        const CpBoardTokenKind kind = r->token.kind;
        if (kind == CP_BOARD_CLOSE && depth == 0U) {
            return true;
        }
        if (kind == CP_BOARD_END || kind == CP_BOARD_BAD) {
            return unknown(r);
        }
        if (kind == CP_BOARD_OPEN) {
            depth++;
        } else if (kind == CP_BOARD_CLOSE) {
            depth--;
        }
        (void)advance(r);
    }
    return unknown(r);
}

/* Values */

typedef struct {
    const char *name;
    int64_t scale;
    bool time;
} Unit;

/* One nanometre, or one femtosecond. */
static const Unit units[] = {
    {"mm", 1000000, false}, {"mil", 25400, false}, {"mils", 25400, false},
    {"in", 25400000, false}, {"um", 1000, false}, {"deg", 1, false},
    {"fs", 1, true}, {"ps", 1000, true}
};

typedef struct {
    int64_t micro;
    size_t decimals;
    bool point;
    bool digits;
} Number;

/* Add one character of a number. At most six decimals have a value. */
static bool add_digit(Number *n, char c)
{
    if (c == '.' && !n->point) {
        n->point = true;
        return true;
    }
    if (c < '0' || c > '9') {
        return false;
    }
    n->digits = true;
    if (n->decimals == 6U) {
        return (bool)(c == '0');
    }
    if (n->micro > 100000000000000LL) {
        return false;
    }
    n->micro = n->micro * 10 + (int64_t)(c - '0');
    n->decimals += n->point ? 1U : 0U;
    return true;
}

static bool find_unit(const char *text, CpRuleSpan span, UnitRule rule,
                      Unit *out)
{
    static const Unit none = {"", 1, false};
    if (span.len == 0U) {
        *out = none;
        return (bool)(rule == UNIT_NONE);
    }
    for (size_t i = 0U; i < sizeof units / sizeof units[0]; ++i) {
        if (span_is(text, span, units[i].name)) {
            *out = units[i];
            /* KiCad takes an angle for a length of some nanometres. */
            return (bool)(rule == UNIT_NONE || strcmp(units[i].name, "deg") != 0);
        }
    }
    return false;
}

static bool is_blank(char c)
{
    return (bool)(c == ' ' || c == '\t' || c == '\r' || c == '\n');
}

static CpRuleSpan trim(const char *text, CpRuleSpan span)
{
    while (span.len > 0U && is_blank(text[span.start])) {
        span.start++;
        span.len--;
    }
    while (span.len > 0U && is_blank(text[span.start + span.len - 1U])) {
        span.len--;
    }
    return span;
}

/* A number and a unit, also in quotes. Each other expression is unknown. */
static void read_number(const char *text, UnitRule rule, CpRuleValue *value)
{
    Number number = {0, 0U, false, false};
    Unit unit = {"", 1, false};
    CpRuleSpan span = value->text;
    if (span.len >= 2U && text[span.start] == '"'
        && text[span.start + span.len - 1U] == '"') {
        span.start++;
        span.len -= 2U;
    }
    span = trim(text, span);
    const bool negative = (bool)(span.len > 0U && text[span.start] == '-');
    size_t at = negative ? 1U : 0U;
    while (at < span.len && add_digit(&number, text[span.start + at])) {
        at++;
    }
    for (; number.decimals < 6U; ++number.decimals) {
        if (number.micro > INT64_MAX / 10) {
            return;
        }
        number.micro *= 10;
    }
    const CpRuleSpan rest = {span.start + at, span.len - at};
    if (!number.digits || !find_unit(text, trim(text, rest), rule, &unit)
        || number.micro > INT64_MAX / unit.scale) {
        return;
    }
    value->value = number.micro * unit.scale * (negative ? -1 : 1);
    value->time = unit.time;
    value->known = true;
}

/* The value is all text up to the closing bracket of its list. */
static bool read_value(Reader *r, UnitRule rule, CpRuleValue *value)
{
    if (value->text.len != 0U || advance(r) == CP_BOARD_CLOSE) {
        return unknown(r);
    }
    value->text.start = r->token.start;
    if (!skip_rest(r)) {
        return false;
    }
    value->text.len = r->token.start - value->text.start;
    value->text = trim(r->lexer.text, value->text);
    read_number(r->lexer.text, rule, value);
    return true;
}

/* Constraints */

static bool find_type(const char *text, CpRuleSpan span, size_t *type)
{
    static const char *const old_names[][2] = {
        {"mechanical_clearance", "physical_clearance"},
        {"mechanical_hole_clearance", "physical_hole_clearance"},
        {"hole", "hole_size"}};
    const char *name = NULL;
    for (size_t i = 0U; i < sizeof old_names / sizeof old_names[0]; ++i) {
        name = span_is(text, span, old_names[i][0]) ? old_names[i][1] : name;
    }
    for (size_t i = 0U; i < (size_t)TYPE_COUNT; ++i) {
        if (name == NULL ? span_is(text, span, types[i].name)
                         : cp_text_is(name, types[i].name)) {
            *type = i;
            return true;
        }
    }
    return false;
}

/* One list in a limit: (min v), (opt v), (max v) or (within_diff_pairs). */
static bool read_part(Reader *r, CpRuleConstraint *c)
{
    CpRuleValue preferred = {{0U, 0U}, 0, false, false};
    const char *text = r->lexer.text;
    if (r->token.kind != CP_BOARD_OPEN || !expect(r, CP_BOARD_SYMBOL)) {
        return unknown(r);
    }
    const CpRuleSpan name = token_span(r);
    const UnitRule unit = types[c->type].unit;
    if (span_is(text, name, "min")) {
        return read_value(r, unit, &c->min);
    }
    if (span_is(text, name, "max")) {
        return read_value(r, unit, &c->max);
    }
    if (span_is(text, name, "opt")) {
        return read_value(r, unit, &preferred);
    }
    if (span_is(text, name, "within_diff_pairs")) {
        c->within_pairs = true;
        return expect(r, CP_BOARD_CLOSE);
    }
    return unknown(r);
}

static bool read_limit(Reader *r, CpRuleConstraint *c)
{
    if (cp_text_is(types[c->type].name, "min_resolved_spokes")) {
        if (!expect(r, CP_BOARD_NUMBER)) {
            return false;
        }
        c->min.text = token_span(r);
        read_number(r->lexer.text, UNIT_NONE, &c->min);
        return expect(r, CP_BOARD_CLOSE);
    }
    for (size_t i = 0U; i <= r->lexer.len; ++i) {
        if (advance(r) == CP_BOARD_CLOSE) {
            return true;
        }
        if (!read_part(r, c)) {
            return false;
        }
    }
    return unknown(r);
}

/* Rules */

static bool read_severity(Reader *r, CpRule *rule)
{
    static const struct {
        const char *name;
        CpRuleSeverity severity;
    } names[] = {{"error", CP_RULE_SEVERITY_ERROR},
                 {"warning", CP_RULE_SEVERITY_WARNING},
                 {"ignore", CP_RULE_SEVERITY_IGNORE},
                 {"exclusion", CP_RULE_SEVERITY_EXCLUDE}};
    if (!expect(r, CP_BOARD_SYMBOL)) {
        return false;
    }
    rule->severity = CP_RULE_SEVERITY_NONE;
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        if (span_is(r->lexer.text, token_span(r), names[i].name)) {
            rule->severity = names[i].severity;
        }
    }
    return (bool)((rule->severity != CP_RULE_SEVERITY_NONE || unknown(r))
                  && expect(r, CP_BOARD_CLOSE));
}

static bool is_word(char c)
{
    return (bool)((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                  || (c >= '0' && c <= '9') || c == '_');
}

/* One property in a condition: the word after "A." or "B.". */
static CpRuleSpan find_word(const char *text, CpRuleSpan rest)
{
    CpRuleSpan word = {rest.start, 0U};
    while (word.len < rest.len && is_word(text[word.start + word.len])) {
        word.len++;
    }
    return word;
}

static bool is_one_of(const char *text, CpRuleSpan span, const char *const *words,
                      size_t count)
{
    bool found = false;
    for (size_t i = 0U; i < count; ++i) {
        const size_t len = strlen(words[i]);
        found = (bool)(found || (span.len == len
            && cp_rules_text_has(text + span.start, len, words[i], len)));
    }
    return found;
}

/* The text after "Type" compares it with a kind of object that is not a zone
 * and not a copied area. */
static bool is_other_kind(const char *text, CpRuleSpan rest)
{
    static const char *const kinds[] = {"track", "via", "pad", "footprint"};
    rest = trim(text, rest);
    if (rest.len < 2U || text[rest.start] != '=' || text[rest.start + 1U] != '=') {
        return false;
    }
    const CpRuleSpan value = {rest.start + 2U, rest.len - 2U};
    rest = trim(text, value);
    if (rest.len == 0U || text[rest.start] != '\'') {
        return false;
    }
    rest.start++;
    rest.len--;
    const CpRuleSpan kind = find_word(text, rest);
    return (bool)(kind.len < rest.len && text[kind.start + kind.len] == '\''
                  && is_one_of(text, kind, kinds, sizeof kinds / sizeof kinds[0]));
}

static bool is_digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

/* The character before a condition is its opening quote, and the one after it is
 * its closing quote. */

/* True if the condition uses only the named properties and functions of its
 * objects. kinds permits a comparison of "Type" too. */
static bool uses_only(const char *text, CpRuleSpan condition,
                      const char *const *names, size_t count, bool kinds)
{
    bool quoted = false;
    for (size_t i = 0U; i < condition.len; ++i) {
        const size_t at = condition.start + i;
        if (text[at] == '\'') {
            quoted = (bool)!quoted;
        }
        /* A point next to a digit is a part of a number. */
        if (quoted || text[at] != '.' || is_digit(text[at - 1U])
            || (i + 1U < condition.len && is_digit(text[at + 1U]))) {
            continue;
        }
        const CpRuleSpan rest = {at + 1U, condition.len - i - 1U};
        const CpRuleSpan word = find_word(text, rest);
        const CpRuleSpan after = {word.start + word.len, rest.len - word.len};
        const bool type = (bool)(kinds && word.len == 4U
            && cp_rules_text_has(text + word.start, 4U, "type", 4U));
        if (type ? !is_other_kind(text, after)
                 : !is_one_of(text, word, names, count)) {
            return false;
        }
    }
    return (bool)!quoted;
}

/* A copied area is a graphic polygon with the net and the shape of the filled
 * area. Each part of the condition must give the same result for the two. The
 * area functions do not: for a zone KiCad uses its outline, which can be larger
 * than the filled area. The zones of the board and the copies are not in a
 * footprint. */
static bool same_for_areas(const char *text, CpRuleSpan condition)
{
    static const char *const same[] = {"netclass", "netname", "hasnetclass",
        "hasexactnetclass", "indiffpair", "memberoffootprint", "memberofsheet",
        "memberofsheetorchildren", "hascomponentclass"};
    return uses_only(text, condition, same, sizeof same / sizeof same[0], true);
}

/* Find a variable: "A" and "B" are the objects, "AB" is the two of them, and "L"
 * is the layer. */
static bool uses_variable(const char *text, CpRuleSpan condition, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *name)
{
    bool quoted = false;
    bool found = false;
    for (size_t i = 0U; i < condition.len; ++i) {
        const size_t at = condition.start + i;
        if (text[at] == '\'') {
            quoted = (bool)!quoted;
        }
        if (!quoted && is_word(text[at]) && !is_word(text[at - 1U])) {
            const CpRuleSpan rest = {at, condition.len - i};
            found = (bool)(found || is_one_of(text, find_word(text, rest), &name, 1U));
        }
    }
    return found;
}

/* The two nets of a pair have different names, but normally the same class. */
static CpRuleScope find_scope(const char *text, CpRuleSpan condition)
{
    static const char *const nets[] = {"netclass", "hasnetclass",
        "hasexactnetclass", "indiffpair", "netname"};
    const size_t count = sizeof nets / sizeof nets[0];
    if (uses_variable(text, condition, "l")) {
        return CP_RULE_SCOPE_ANY;
    }
    if (uses_only(text, condition, nets, count - 1U, false)) {
        return CP_RULE_SCOPE_PAIR;
    }
    return uses_only(text, condition, nets, count, false)
        ? CP_RULE_SCOPE_NETS : CP_RULE_SCOPE_ANY;
}

/* KiCad takes a text of 36 hexadecimal digits and hyphens for a UUID. */
static bool has_uuid(const char *text, CpRuleSpan condition)
{
    static const char digits[] = "0123456789-abcdefABCDEF";
    size_t length = 0U;
    size_t longest = 0U;
    for (size_t i = 0U; i < condition.len; ++i) {
        const char c = text[condition.start + i];
        length = c != '\0' && strchr(digits, c) != NULL ? length + 1U : 0U;
        longest = length > longest ? length : longest;
    }
    return (bool)(longest >= 36U);
}

/* memberOf is the old name of memberOfGroup. fromTo follows the connections of
 * the copper, and a copy is copper too. */
static bool uses_identity(const char *text, CpRuleSpan condition)
{
    return (bool)(has_uuid(text, condition)
                  || uses_variable(text, condition, "memberof")
                  || uses_variable(text, condition, "memberofgroup")
                  || uses_variable(text, condition, "fromto"));
}

/* A condition with a backslash or with an unknown form can contain each
 * property. */
static void read_expression(const char *text, CpRuleSpan expression, CpRule *rule) // NOLINT(bugprone-easily-swappable-parameters)
{
    const bool plain = (bool)(expression.len >= 2U
        && !cp_rules_text_has(text + expression.start, expression.len, "\\", 1U));
    const CpRuleSpan inner = {expression.start + 1U, plain ? expression.len - 2U : 0U};
    rule->of_zones = (bool)(!plain || !same_for_areas(text, inner));
    rule->of_override = (bool)(!plain || uses_variable(text, inner, "clearance_override"));
    rule->of_identity = (bool)(!plain || uses_identity(text, inner));
    rule->scope = plain ? find_scope(text, inner) : CP_RULE_SCOPE_ANY;
    rule->second = (bool)(!plain || uses_variable(text, inner, "b")
                          || uses_variable(text, inner, "ab"));
    rule->by_layer = (bool)(!plain || uses_variable(text, inner, "l"));
    rule->unsafe = (bool)(!plain
        || cp_rules_expression_unsafe(text + inner.start, inner.len));
}

/* The expression of a condition or an assertion. Comments can be around it. */
static bool read_string(Reader *r, CpRuleSpan *expression)
{
    if (advance(r) == CP_BOARD_CLOSE) {
        return unknown(r);
    }
    if (r->token.kind == CP_BOARD_STRING) {
        *expression = token_span(r);
        (void)advance(r);
    }
    return (bool)(r->token.kind == CP_BOARD_CLOSE || unknown(r));
}

/* KiCad gives an assertion one object and the first layer of this object. */
static bool read_assertion(Reader *r, CpRuleConstraint *c)
{
    CpRule rule = {0};
    if (!read_string(r, &c->test)) {
        return false;
    }
    read_expression(r->lexer.text, c->test, &rule);
    c->unsafe_test = (bool)(rule.second || rule.by_layer || rule.unsafe);
    c->test_override = rule.of_override;
    c->test_identity = rule.of_identity;
    return true;
}

/* start is the opening bracket of the list. */
static bool read_constraint(Reader *r, size_t start)
{
    CpRules *rules = r->rules;
    static const CpRuleConstraint none = {0};
    CpRuleConstraint *c = NULL;
    if (rules->constraint_count == (size_t)CP_RULES_MAX_CONSTRAINTS) {
        return limit(r);
    }
    c = &rules->constraints[rules->constraint_count];
    *c = none;
    if (!expect(r, CP_BOARD_SYMBOL)
        || !find_type(r->lexer.text, token_span(r), &c->type)) {
        return unknown(r);
    }
    c->kind = types[c->type].kind;
    c->rule = rules->rule_count;
    if (c->kind == CP_RULE_LIMIT) {
        if (!read_limit(r, c)) {
            return false;
        }
    } else if (cp_text_is(types[c->type].name, "assertion")) {
        if (!read_assertion(r, c)) {
            return false;
        }
    } else {
        (void)advance(r);
        if (!skip_rest(r)) {
            return false;
        }
    }
    c->body.start = start;
    c->body.len = r->token.start + 1U - start;
    rules->constraint_count++;
    return true;
}

static bool read_condition(Reader *r, size_t start, CpRule *rule)
{
    CpRuleSpan expression = {0U, 0U};
    if (rule->condition.len != 0U) {
        return unknown(r);
    }
    if (!read_string(r, &expression)) {
        return false;
    }
    rule->condition.start = start;
    rule->condition.len = r->token.start + 1U - start;
    read_expression(r->lexer.text, expression, rule);
    return true;
}

/* The list has one name: a layer, "outer" or "inner". A second list is unknown. */
static bool read_layer(Reader *r, size_t start, CpRule *rule)
{
    const char *text = r->lexer.text;
    if (rule->layer.len != 0U || advance(r) == CP_BOARD_CLOSE) {
        return unknown(r);
    }
    const CpRuleSpan name = token_span(r);
    rule->front = (bool)(span_is(text, name, "outer") || span_is(text, name, "F.Cu")
                         || span_is(text, name, "\"F.Cu\""));
    (void)advance(r);
    if (r->token.kind != CP_BOARD_CLOSE) {
        return unknown(r);
    }
    rule->layer.start = start;
    rule->layer.len = r->token.start + 1U - start;
    return true;
}

static bool read_rule_part(Reader *r, CpRule *rule)
{
    const char *text = r->lexer.text;
    const size_t start = r->token.start;
    if (r->token.kind != CP_BOARD_OPEN || !expect(r, CP_BOARD_SYMBOL)) {
        return unknown(r);
    }
    const CpRuleSpan name = token_span(r);
    if (span_is(text, name, "constraint")) {
        rule->count++;
        return read_constraint(r, start);
    }
    if (span_is(text, name, "condition")) {
        return read_condition(r, start, rule);
    }
    if (span_is(text, name, "layer")) {
        return read_layer(r, start, rule);
    }
    if (span_is(text, name, "severity") && rule->severity_text.len == 0U
        && read_severity(r, rule)) {
        rule->severity_text.start = start;
        rule->severity_text.len = r->token.start + 1U - start;
        return true;
    }
    return unknown(r);
}

static bool read_rule(Reader *r)
{
    static const CpRule none = {0};
    CpRules *rules = r->rules;
    if (rules->rule_count == (size_t)CP_RULES_MAX_RULES) {
        return limit(r);
    }
    CpRule *rule = &rules->rules[rules->rule_count];
    *rule = none;
    rule->scope = CP_RULE_SCOPE_BOARD;
    rule->line = r->token.line;
    rule->first = rules->constraint_count;
    const CpBoardTokenKind name = advance(r);
    if (name != CP_BOARD_STRING && name != CP_BOARD_SYMBOL) {
        return unknown(r);
    }
    rule->name = token_span(r);
    for (size_t i = 0U; i <= r->lexer.len; ++i) {
        if (advance(r) == CP_BOARD_CLOSE) {
            rules->rule_count++;
            return true;
        }
        if (!read_rule_part(r, rule)) {
            return false;
        }
    }
    return unknown(r);
}

static bool read_version(Reader *r)
{
    return (bool)(expect(r, CP_BOARD_NUMBER) && expect(r, CP_BOARD_CLOSE));
}

/* KiCad replaces "${NAME}" in each line before it reads the rules, also in a
 * comment, so the text of the file is not the text of the rules. */
static void find_variables(const char *text, size_t len, CpRules *rules)
{
    size_t line = 1U;
    for (size_t i = 0U; i + 1U < len && rules->understood; ++i) {
        line += text[i] == '\n' ? 1U : 0U;
        if ((text[i] == '$' || text[i] == '@') && text[i + 1U] == '{') {
            rules->understood = false;
            rules->problem_line = line;
        }
    }
}

static void read_file(Reader *r)
{
    for (size_t i = 0U; i <= r->lexer.len && !r->stop; ++i) {
        const CpBoardTokenKind kind = advance(r);
        if (kind == CP_BOARD_END) {
            return;
        }
        const bool first = (bool)!r->rules->started;
        const bool named = (bool)(kind == CP_BOARD_OPEN && expect(r, CP_BOARD_SYMBOL));
        const char *name = first ? "version" : "rule";
        r->rules->started = true;
        if (!named || !span_is(r->lexer.text, token_span(r), name)) {
            (void)unknown(r);
        } else if (first) {
            (void)read_version(r);
        } else {
            (void)read_rule(r);
        }
    }
}

bool cp_rules_read(const char *text, size_t len, CpRules *rules, CpError *error)
{
    Reader r;
    cp_error_clear(error);
    rules->rule_count = 0U;
    rules->constraint_count = 0U;
    rules->started = false;
    rules->understood = true;
    rules->problem_line = 0U;
    r.rules = rules;
    r.error = error;
    r.stop = false;
    cp_board_lex_init(&r.lexer, text, len);
    if (len > (size_t)CP_RULES_MAX_BYTES) {
        return limit(&r);
    }
    find_variables(text, len, rules);
    read_file(&r);
    return (bool)(error->status == CP_STATUS_OK);
}
