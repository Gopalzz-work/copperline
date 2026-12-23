#include "board_batch_input.h"
#include "board_index.h"
#include "text.h"

typedef enum {
    M_EDIT = 0, M_UUID, M_BY, M_TO, M_BY_DEG, M_TO_DEG, M_CENTER, M_TEXT, M_LAYER,
    M_LAST_LAYER, M_NET, M_WIDTH, M_SIZE, M_DRILL, M_POINTS, M_TYPE, M_MICRO, M_FILLED,
    M_ANGLE, M_NAME, M_CLEARANCE, M_MIN_THICKNESS, M_THERMAL_GAP, M_THERMAL_BRIDGE,
    M_PRIORITY, M_FORBID, M_LIBRARY, M_LIMIT, M_VALUE, M_COUNT
} Member;

typedef enum {
    V_TEXT = 0, V_LENGTH, V_ANGLE, V_POINT, V_POINTS, V_FLAG, V_NUMBER, V_ITEMS
} ValueKind;

typedef struct {
    const char *name;
    ValueKind kind;
} MemberRule;

/* In the order of Member. */
static const MemberRule members[M_COUNT] = {
    {"edit", V_TEXT}, {"uuid", V_TEXT}, {"by_nm", V_POINT}, {"to_nm", V_POINT},
    {"by_deg", V_ANGLE}, {"to_deg", V_ANGLE}, {"center_nm", V_POINT}, {"text", V_TEXT},
    {"layer", V_TEXT}, {"last_layer", V_TEXT}, {"net", V_TEXT}, {"width_nm", V_LENGTH},
    {"size_nm", V_LENGTH}, {"drill_nm", V_LENGTH}, {"points_nm", V_POINTS}, {"type", V_TEXT},
    {"micro", V_FLAG}, {"filled", V_FLAG}, {"angle_deg", V_ANGLE}, {"name", V_TEXT},
    {"clearance_nm", V_LENGTH}, {"min_thickness_nm", V_LENGTH}, {"thermal_gap_nm", V_LENGTH},
    {"thermal_bridge_nm", V_LENGTH}, {"priority", V_NUMBER}, {"forbid", V_ITEMS},
    {"library", V_TEXT}, {"limit", V_TEXT}, {"value_nm", V_LENGTH}
};

static const char *const wanted[] = {
    "a text", "a whole number of nanometres",
    "a number of degrees with at most 10 decimals", "a point [x, y] in whole nanometres",
    "a list of points [x, y] in whole nanometres", "true or false",
    "a whole number from 0", "a list of tracks, vias, pads, copper or footprints"
};

#define BIT(member) (1U << (unsigned)(member))

typedef struct {
    uint32_t needs;
    uint32_t can;
    /* The edit needs exactly one of these two. */
    uint32_t one;
} Members;

typedef struct {
    const char *name;
    CpBoardEditKind kind;
    Members members;
} EditRule;

#define ON_OBJECT (BIT(M_EDIT) | BIT(M_UUID))

static const EditRule edit_rules[] = {
    {"move", CP_EDIT_MOVE, {ON_OBJECT, 0U, BIT(M_BY) | BIT(M_TO)}},
    {"rotate", CP_EDIT_ROTATE, {ON_OBJECT, BIT(M_CENTER),
                                 BIT(M_BY_DEG) | BIT(M_TO_DEG)}},
    {"flip", CP_EDIT_FLIP, {ON_OBJECT, BIT(M_CENTER), 0U}},
    {"lock", CP_EDIT_LOCK, {ON_OBJECT, 0U, 0U}},
    {"unlock", CP_EDIT_UNLOCK, {ON_OBJECT, 0U, 0U}},
    {"delete", CP_EDIT_DELETE, {ON_OBJECT, 0U, 0U}},
    {"set_text", CP_EDIT_SET_TEXT, {ON_OBJECT | BIT(M_TEXT), 0U, 0U}},
    {"hide", CP_EDIT_HIDE, {ON_OBJECT, 0U, 0U}},
    {"show", CP_EDIT_SHOW, {ON_OBJECT, 0U, 0U}},
    {"set_layer", CP_EDIT_SET_LAYER, {ON_OBJECT | BIT(M_LAYER), 0U, 0U}},
    {"set_net", CP_EDIT_SET_NET, {ON_OBJECT | BIT(M_NET), 0U, 0U}},
    {"set_width", CP_EDIT_SET_WIDTH, {ON_OBJECT | BIT(M_WIDTH), 0U, 0U}},
    {"set_via", CP_EDIT_SET_VIA, {ON_OBJECT | BIT(M_SIZE) | BIT(M_DRILL), 0U, 0U}},
    {"set_points", CP_EDIT_SET_POINTS, {ON_OBJECT | BIT(M_POINTS), 0U, 0U}},
    {"create", CP_EDIT_CREATE, {BIT(M_EDIT) | BIT(M_TYPE), 0U, 0U}},
    {"replace_footprint", CP_EDIT_REPLACE_FOOTPRINT, {ON_OBJECT | BIT(M_LIBRARY), 0U, 0U}},
    {"set_limit", CP_EDIT_SET_LIMIT, {BIT(M_EDIT) | BIT(M_LIMIT) | BIT(M_VALUE), 0U, 0U}}
};

typedef struct {
    const char *name;
    CpObjectName type;
    Members members;
} TypeRule;

/* Each object can have its UUID. */
#define NEW_OBJECT (BIT(M_EDIT) | BIT(M_TYPE) | BIT(M_POINTS))
#define GRAPHIC (NEW_OBJECT | BIT(M_LAYER) | BIT(M_WIDTH))
#define ZONE_SIZES (BIT(M_UUID) | BIT(M_LAST_LAYER) | BIT(M_NAME) | BIT(M_CLEARANCE) | BIT(M_MIN_THICKNESS) \
    | BIT(M_THERMAL_GAP) | BIT(M_THERMAL_BRIDGE) | BIT(M_PRIORITY))

static const TypeRule type_rules[] = {
    {"segment", CP_NAME_SEGMENT, {GRAPHIC, BIT(M_UUID) | BIT(M_NET), 0U}},
    {"arc", CP_NAME_ARC, {GRAPHIC, BIT(M_UUID) | BIT(M_NET), 0U}},
    {"via", CP_NAME_VIA, {NEW_OBJECT | BIT(M_SIZE) | BIT(M_DRILL),
     BIT(M_UUID) | BIT(M_LAYER) | BIT(M_LAST_LAYER) | BIT(M_NET) | BIT(M_MICRO), 0U}},
    {"zone", CP_NAME_ZONE, {NEW_OBJECT | BIT(M_LAYER) | BIT(M_NET), ZONE_SIZES, 0U}},
    {"rule_area", CP_NAME_ZONE, {NEW_OBJECT | BIT(M_LAYER) | BIT(M_FORBID),
     BIT(M_UUID) | BIT(M_LAST_LAYER) | BIT(M_NAME), 0U}},
    {"gr_line", CP_NAME_GR_LINE, {GRAPHIC, BIT(M_UUID) | BIT(M_NET), 0U}},
    {"gr_rect", CP_NAME_GR_RECT, {GRAPHIC, BIT(M_UUID) | BIT(M_NET) | BIT(M_FILLED), 0U}},
    {"gr_circle", CP_NAME_GR_CIRCLE, {GRAPHIC, BIT(M_UUID) | BIT(M_NET) | BIT(M_FILLED), 0U}},
    {"gr_arc", CP_NAME_GR_ARC, {GRAPHIC, BIT(M_UUID) | BIT(M_NET), 0U}},
    {"gr_poly", CP_NAME_GR_POLY, {GRAPHIC, BIT(M_UUID) | BIT(M_NET) | BIT(M_FILLED), 0U}},
    {"gr_text", CP_NAME_GR_TEXT, {GRAPHIC | BIT(M_TEXT) | BIT(M_SIZE),
     BIT(M_UUID) | BIT(M_ANGLE), 0U}}
};

/* The values of one edit. */
typedef struct {
    uint32_t seen;
    const char *text[M_COUNT];
    int64_t number[M_COUNT];
    CpBoardPoint point[M_COUNT];
    size_t first;
    size_t count;
} Values;

typedef struct {
    CpEditInput *in;
    CpError *error;
} Reader;

void cp_edit_input_init(CpEditInput *input)
{
    input->count = 0U;
    input->point_count = 0U;
    input->text_len = 0U;
    input->library_len = 0U;
    input->failed = SIZE_MAX;
    input->member[0] = '\0';
    input->value[0] = '\0';
}

static size_t length_of(const char *text, size_t cap)
{
    size_t len = 0U;
    while (len < cap && text[len] != '\0') {
        len++;
    }
    return len;
}

/* Keep the start of a text for the report. */
static void keep(char out[CP_NAME_CAP], const char *text, size_t len)
{
    size_t kept = len < (size_t)CP_NAME_CAP ? len : (size_t)CP_NAME_CAP - 1U;
    while (kept > 0U && kept < len && ((unsigned char)text[kept] & 0xC0U) == 0x80U) {
        kept--;
    }
    for (size_t i = 0U; i < kept; ++i) {
        out[i] = text[i];
    }
    out[kept] = '\0';
}

static bool refuse(const Reader *r, const char *reason, const char *message, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *recovery)
{
    r->in->failed = r->in->count;
    cp_error_set(r->error, CP_STATUS_INPUT, "invalid_input", reason, message, recovery);
    return false;
}

/* The text around the edits is wrong, and no edit. */
static bool refuse_around(const Reader *r, const char *message)
{
    r->in->member[0] = '\0';
    r->in->value[0] = '\0';
    cp_error_set(r->error, CP_STATUS_INPUT, "invalid_input", "edits_json", message,
        "Nothing was changed. Send one JSON object for each edit, or a list of such objects.");
    return false;
}

static bool refuse_list(const Reader *r)
{
    return refuse_around(r, "The list of the edits is not complete, or there is more text after it.");
}

static bool refuse_json(const Reader *r)
{
    return refuse(r, "edits_json", "The edits are not valid JSON, or a text or the list is too long.",
        "Nothing was changed. Send one JSON object for each edit, or a list of such objects.");
}

/* Name the member, and say what it needs. */
static bool refuse_member(const Reader *r, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *member, const char *problem)
{
    char message[CP_ERROR_CAP] = {0};
    CpText text;
    if (member != r->in->member) {
        keep(r->in->member, member, length_of(member, (size_t)CP_NAME_CAP));
    }
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, "The member ");
    cp_text_add(&text, r->in->member);
    cp_text_add(&text, problem);
    return refuse(r, reason, message,
        "Nothing was changed. Correct this edit and send the complete batch again.");
}

static bool refuse_value(const Reader *r, Member member)
{
    const CpJsonPull *p = &r->in->pull;
    char problem[CP_NAME_CAP] = {0};
    CpText text;
    if (p->failed) {
        return refuse_json(r);
    }
    if (p->token.kind == CP_JSON_TOKEN_STRING) {
        keep(r->in->value, p->text, length_of(p->text, sizeof p->text));
    } else {
        keep(r->in->value, p->token.lexeme, p->token.lexeme_len);
    }
    cp_text_init(&text, problem, sizeof problem);
    cp_text_add(&text, " needs ");
    cp_text_add(&text, wanted[members[member].kind]);
    cp_text_char(&text, '.');
    return refuse_member(r, "edit_value", members[member].name, problem);
}

/* Values */

/* Read digits with at most decimals after the point. The result has that number
 * of decimals. JSON permits an exponent, but an edit does not need one. */
static bool read_number(const CpJsonPull *p, unsigned decimals, int64_t *out)
{
    /* A length, or an angle of 1000 degrees. The edit has its own limit. */
    const int64_t limit = decimals == 0U ? (int64_t)INT32_MAX : INT64_C(10000000000000);
    const char *text = p->token.lexeme;
    size_t len = p->token.lexeme_len;
    bool minus = (bool)(p->token.kind == CP_JSON_TOKEN_NUMBER && text[0] == '-');
    unsigned left = decimals;
    bool point = false;
    int64_t value = 0;
    if (p->failed || p->token.kind != CP_JSON_TOKEN_NUMBER) {
        return false;
    }
    for (size_t i = minus ? 1U : 0U; i < len; ++i) {
        if (text[i] == '.' && decimals > 0U) {
            point = true;
            continue;
        }
        if (text[i] < '0' || text[i] > '9' || (point && left == 0U) || value > limit) {
            return false;
        }
        value = (value * 10) + (int64_t)(text[i] - '0');
        left -= point ? 1U : 0U;
    }
    for (; left > 0U && value <= limit; --left) {
        value *= 10;
    }
    *out = minus ? -value : value;
    return (bool)(left == 0U && value <= limit);
}

static bool read_length(CpJsonPull *p, int32_t *out)
{
    int64_t value = 0;
    bool good = read_number(p, 0U, &value);
    *out = (int32_t)value;
    return good;
}

/* The current token opens the point. */
static bool read_point(CpJsonPull *p, CpBoardPoint *out)
{
    return (bool)(p->token.kind == CP_JSON_TOKEN_ARRAY_BEGIN && !p->failed
        && cp_json_pull_item(p) && read_length(p, &out->x)
        && cp_json_pull_item(p) && read_length(p, &out->y)
        && !cp_json_pull_item(p) && !p->failed);
}

static bool read_points(const Reader *r, Values *values)
{
    CpEditInput *in = r->in;
    CpJsonPull *p = &in->pull;
    values->first = in->point_count;
    if (p->token.kind != CP_JSON_TOKEN_ARRAY_BEGIN) {
        return refuse_value(r, M_POINTS);
    }
    for (size_t i = 0U; i <= (size_t)CP_EDIT_INPUT_POINTS && cp_json_pull_item(p); ++i) {
        if (in->point_count >= (size_t)CP_EDIT_INPUT_POINTS) {
            return refuse(r, "limit_exceeded", "The edits have more than 262144 points.",
                          "Nothing was changed. Use smaller batches.");
        }
        if (!read_point(p, &in->points[in->point_count])) {
            return refuse_value(r, M_POINTS);
        }
        in->point_count++;
    }
    values->count = in->point_count - values->first;
    return (bool)(!p->failed || refuse_json(r));
}

static bool read_forbid(const Reader *r, Values *values)
{
    static const struct {
        const char *name;
        uint32_t bit;
    } words[] = {{"tracks", CP_BOARD_KEEPOUT_TRACKS}, {"vias", CP_BOARD_KEEPOUT_VIAS},
                 {"pads", CP_BOARD_KEEPOUT_PADS}, {"copper", CP_BOARD_KEEPOUT_COPPER},
                 {"footprints", CP_BOARD_KEEPOUT_FOOTPRINTS}};
    CpJsonPull *p = &r->in->pull;
    uint32_t bits = 0U;
    if (p->token.kind != CP_JSON_TOKEN_ARRAY_BEGIN) {
        return refuse_value(r, M_FORBID);
    }
    for (size_t i = 0U; i < 8U && cp_json_pull_item(p); ++i) {
        uint32_t bit = 0U;
        for (size_t k = 0U; k < sizeof words / sizeof words[0]; ++k) {
            bit |= p->token.kind == CP_JSON_TOKEN_STRING && cp_text_is(p->text, words[k].name)
                ? words[k].bit : 0U;
        }
        if (bit == 0U) {
            return refuse_value(r, M_FORBID);
        }
        bits |= bit;
    }
    values->number[M_FORBID] = (int64_t)bits;
    return (bool)((!p->failed && bits != 0U && p->token.kind == CP_JSON_TOKEN_ARRAY_END)
                  || refuse_value(r, M_FORBID));
}

static bool read_text(const Reader *r, Member member, Values *values)
{
    CpEditInput *in = r->in;
    size_t len = length_of(in->pull.text, sizeof in->pull.text);
    if (in->pull.token.kind != CP_JSON_TOKEN_STRING || !cp_json_pull_string(&in->pull)) {
        return refuse_value(r, member);
    }
    if (len >= sizeof in->text - in->text_len) {
        return refuse(r, "limit_exceeded", "The texts of the edits are too long.",
                      "Nothing was changed. Use smaller batches.");
    }
    values->text[member] = in->text + in->text_len;
    (void)cp_copy(in->text + in->text_len, len + 1U, in->pull.text);
    in->text_len += len + 1U;
    return true;
}

static bool read_value(const Reader *r, Member member, Values *values)
{
    CpJsonPull *p = &r->in->pull;
    bool flag = false;
    bool good = false;
    switch (members[member].kind) {
    case V_TEXT:
        return read_text(r, member, values);
    case V_POINTS:
        return read_points(r, values);
    case V_ITEMS:
        return read_forbid(r, values);
    case V_POINT:
        good = read_point(p, &values->point[member]);
        break;
    case V_ANGLE:
        good = read_number(p, 10U, &values->number[member]);
        break;
    case V_FLAG:
        good = (bool)(p->token.kind == CP_JSON_TOKEN_TRUE || p->token.kind == CP_JSON_TOKEN_FALSE);
        flag = (bool)(p->token.kind == CP_JSON_TOKEN_TRUE);
        values->number[member] = flag ? 1 : 0;
        break;
    case V_NUMBER:
    case V_LENGTH:
    default:
        good = read_number(p, 0U, &values->number[member]);
        good = (bool)(good && (members[member].kind == V_LENGTH || values->number[member] >= 0));
        break;
    }
    return (bool)(good || refuse_value(r, member));
}

static bool read_member(const Reader *r, Values *values)
{
    CpEditInput *in = r->in;
    size_t member = 0U;
    keep(in->member, in->pull.text, length_of(in->pull.text, sizeof in->pull.text));
    while (member < (size_t)M_COUNT && !cp_text_is(in->pull.text, members[member].name)) {
        member++;
    }
    if (member == (size_t)M_COUNT) {
        return refuse_member(r, "edit_member", in->member, " is not known.");
    }
    if ((values->seen & BIT(member)) != 0U) {
        return refuse_member(r, "edit_member", in->member, " is there two times.");
    }
    values->seen |= BIT(member);
    if (!cp_json_pull_value(&in->pull)) {
        return refuse_json(r);
    }
    return read_value(r, (Member)member, values);
}

/* Rules */

/* A list such as "uuid, layer". */
static void add_names(CpText *text, const char *start, uint32_t bits)
{
    bool first = true;
    for (size_t i = 0U; i < (size_t)M_COUNT; ++i) {
        if ((bits & BIT(i)) != 0U) {
            cp_text_add(text, first ? start : ", ");
            cp_text_add(text, members[i].name);
            first = false;
        }
    }
    if (!first) {
        cp_text_char(text, '.');
    }
}

/* Name the first of the members, and say which ones the edit has. */
static bool refuse_members(const Reader *r, uint32_t bits, const char *problem,
                           const Members *rule)
{
    char message[CP_ERROR_CAP] = {0};
    size_t at = 0U;
    CpText text;
    while (at + 1U < (size_t)M_COUNT && (bits & BIT(at)) == 0U) {
        at++;
    }
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, problem);
    add_names(&text, " This edit needs ", rule->needs);
    add_names(&text, " It needs one of ", rule->one);
    add_names(&text, " It can have ", rule->can);
    return refuse_member(r, "edit_member", members[at].name, message);
}

/* Each member that the edit needs is there, and no other one. */
static bool check_members(const Reader *r, uint32_t seen, const Members *rule)
{
    uint32_t missing = rule->needs & ~seen;
    uint32_t other = seen & ~(rule->needs | rule->can | rule->one);
    uint32_t one = seen & rule->one;
    if (missing != 0U) {
        return refuse_members(r, missing, " is missing.", rule);
    }
    if (other != 0U) {
        return refuse_members(r, other, " is not for this edit.", rule);
    }
    if (rule->one != 0U && one == 0U) {
        return refuse_members(r, rule->one, " is missing.", rule);
    }
    return (bool)(rule->one == 0U || one != rule->one
        || refuse_members(r, one, " is there with its other form.", rule));
}

static bool refuse_name(const Reader *r, Member member, const char *value, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *problem)
{
    keep(r->in->value, value, length_of(value, (size_t)CP_NAME_CAP));
    return refuse_member(r, "edit_value", members[member].name, problem);
}

static int32_t length_or(const Values *values, Member member, int32_t standard)
{
    return (values->seen & BIT(member)) != 0U ? (int32_t)values->number[member] : standard;
}

static void fill_spec(const Reader *r, const Values *v, const TypeRule *rule, CpObjectSpec *spec)
{
    static const CpObjectSpec empty = {0};
    /* The values of a new zone in KiCad. */
    enum { CLEARANCE = 500000, MIN_THICKNESS = 250000, THERMAL = 500000 };
    *spec = empty;
    spec->type = rule->type;
    spec->uuid = v->text[M_UUID];
    spec->points = r->in->points + v->first;
    spec->point_count = v->count;
    spec->layer = v->text[M_LAYER];
    spec->last_layer = v->text[M_LAST_LAYER];
    spec->net = v->text[M_NET] != NULL ? v->text[M_NET] : "";
    spec->width = (int32_t)v->number[M_WIDTH];
    spec->size = (int32_t)v->number[M_SIZE];
    spec->drill = (int32_t)v->number[M_DRILL];
    spec->micro = (bool)(v->number[M_MICRO] != 0);
    spec->filled = (bool)(v->number[M_FILLED] != 0);
    spec->text = v->text[M_TEXT];
    spec->angle = v->number[M_ANGLE];
    spec->name = v->text[M_NAME];
    spec->clearance = length_or(v, M_CLEARANCE, CLEARANCE);
    spec->min_thickness = length_or(v, M_MIN_THICKNESS, MIN_THICKNESS);
    spec->thermal_gap = length_or(v, M_THERMAL_GAP, THERMAL);
    spec->thermal_bridge = length_or(v, M_THERMAL_BRIDGE, THERMAL);
    spec->priority = (uint32_t)v->number[M_PRIORITY];
    spec->keepout = (uint32_t)v->number[M_FORBID];
}

static bool finish_create(const Reader *r, const Values *v, CpBoardOp *edit)
{
    const size_t most = sizeof type_rules / sizeof type_rules[0];
    CpObjectSpec *spec = &r->in->specs[r->in->count];
    size_t i = 0U;
    while (i < most && !cp_text_is(v->text[M_TYPE], type_rules[i].name)) {
        i++;
    }
    if (i == most) {
        return refuse_name(r, M_TYPE, v->text[M_TYPE],
            " needs segment, arc, via, zone, rule_area, gr_line, gr_rect, gr_circle, gr_arc, gr_poly or gr_text.");
    }
    if (!check_members(r, v->seen, &type_rules[i].members)) {
        return false;
    }
    if ((v->seen & BIT(M_LAST_LAYER)) != 0U && (v->seen & BIT(M_LAYER)) == 0U) {
        return refuse_members(r, BIT(M_LAYER), " is missing. It is the first layer.",
                              &type_rules[i].members);
    }
    fill_spec(r, v, &type_rules[i], spec);
    edit->create = spec;
    return true;
}

static bool finish_limit(const Reader *r, const Values *v, CpBoardOp *edit)
{
    char message[CP_ERROR_CAP] = {0};
    CpText names;
    size_t limit = 0U;
    while (limit < (size_t)CP_LIMIT_COUNT
           && !cp_text_is(v->text[M_LIMIT], cp_board_limit_name((CpBoardLimit)limit))) {
        limit++;
    }
    edit->limit = (CpBoardLimit)limit;
    edit->width = (int32_t)v->number[M_VALUE];
    if (limit < (size_t)CP_LIMIT_COUNT) {
        return true;
    }
    cp_text_init(&names, message, sizeof message);
    for (size_t i = 0U; i < (size_t)CP_LIMIT_COUNT; ++i) {
        cp_text_add(&names, i == 0U ? " needs one of " : ", ");
        cp_text_add(&names, cp_board_limit_name((CpBoardLimit)i));
    }
    cp_text_char(&names, '.');
    return refuse_name(r, M_LIMIT, v->text[M_LIMIT], message);
}

static void fill_edit(const Reader *r, const Values *v, CpBoardOp *edit)
{
    static const Member texts[] = {M_TEXT, M_LAYER, M_NET, M_LIBRARY};
    edit->uuid = v->text[M_UUID];
    edit->absolute = (bool)((v->seen & (BIT(M_TO) | BIT(M_TO_DEG))) != 0U);
    edit->has_center = (bool)((v->seen & BIT(M_CENTER)) != 0U);
    edit->center = v->point[M_CENTER];
    edit->point = v->point[edit->absolute ? M_TO : M_BY];
    edit->angle = v->number[edit->absolute ? M_TO_DEG : M_BY_DEG];
    for (size_t i = 0U; i < sizeof texts / sizeof texts[0]; ++i) {
        edit->text = v->text[texts[i]] != NULL ? v->text[texts[i]] : edit->text;
    }
    edit->width = (int32_t)v->number[edit->kind == CP_EDIT_SET_VIA ? M_SIZE : M_WIDTH];
    edit->drill = (int32_t)v->number[M_DRILL];
    edit->points = r->in->points + v->first;
    edit->point_count = v->count;
}

static bool finish_edit(const Reader *r, const Values *v)
{
    static const CpBoardOp empty = {0};
    static const Members any = {BIT(M_EDIT), 0U, 0U};
    const size_t most = sizeof edit_rules / sizeof edit_rules[0];
    CpBoardOp *edit = &r->in->edits[r->in->count];
    size_t i = 0U;
    if ((v->seen & BIT(M_EDIT)) == 0U) {
        return refuse_members(r, BIT(M_EDIT), " is missing.", &any);
    }
    while (i < most && !cp_text_is(v->text[M_EDIT], edit_rules[i].name)) {
        i++;
    }
    if (i == most) {
        return refuse_name(r, M_EDIT, v->text[M_EDIT],
            " needs move, rotate, flip, lock, unlock, delete, set_text, hide, show, set_layer, set_net, set_width, set_via, set_points, create, replace_footprint or set_limit.");
    }
    *edit = empty;
    edit->kind = edit_rules[i].kind;
    fill_edit(r, v, edit);
    if (edit->kind == CP_EDIT_CREATE) {
        return (bool)((v->text[M_TYPE] != NULL
                       || refuse_members(r, BIT(M_TYPE), " is missing.", &edit_rules[i].members))
                      && finish_create(r, v, edit));
    }
    return (bool)(check_members(r, v->seen, &edit_rules[i].members)
                  && (edit->kind != CP_EDIT_SET_LIMIT || finish_limit(r, v, edit)));
}

/* The current token opens the edit. */
static bool read_edit(const Reader *r)
{
    static const Values empty = {0};
    CpJsonPull *p = &r->in->pull;
    Values values = empty;
    r->in->member[0] = '\0';
    if (r->in->count >= (size_t)CP_BATCH_MAX_EDITS) {
        return refuse(r, "limit_exceeded", "The batch has more than 16384 edits.",
                      "Nothing was changed. Use smaller batches.");
    }
    if (p->failed || p->token.kind != CP_JSON_TOKEN_OBJECT_BEGIN) {
        return refuse_json(r);
    }
    for (size_t i = 0U; i <= (size_t)M_COUNT && cp_json_pull_member(p); ++i) {
        if (!read_member(r, &values)) {
            return false;
        }
    }
    if (p->failed) {
        return refuse_json(r);
    }
    if (!finish_edit(r, &values)) {
        return false;
    }
    r->in->count++;
    return true;
}

bool cp_edit_input_add(CpEditInput *input, const char *text, size_t len, CpError *error)
{
    const Reader r = {input, error};
    CpJsonPull *p = &input->pull;
    input->value[0] = '\0';
    if (!cp_json_pull_init(p, text, len)) {
        return refuse_around(&r, "The edits are not valid JSON.");
    }
    if (p->token.kind != CP_JSON_TOKEN_ARRAY_BEGIN) {
        return (bool)(read_edit(&r) && (cp_json_pull_finish(p) || refuse_list(&r)));
    }
    for (size_t i = 0U; i <= (size_t)CP_BATCH_MAX_EDITS && cp_json_pull_item(p); ++i) {
        if (!read_edit(&r)) {
            return false;
        }
    }
    return (bool)(cp_json_pull_finish(p) || refuse_list(&r));
}
