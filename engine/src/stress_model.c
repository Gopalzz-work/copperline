#include "stress_model.h"
#include "copperline/copperline.h"
#include "stress_read.h"
#include "text.h"

enum { MICRO = 1000000 };

static const char *const kind_names[CP_STRESS_DECL_COUNT] = {
    "environment", "policy", "part", "network", "withstand", "protection",
    "fault", "exclusion"};
static const char *const array_names[CP_STRESS_DECL_COUNT] = {
    "environment", "policies", "parts", "networks", "withstands",
    "protections", "faults", "exclusions"};
static const char *const quantity_words[] = {"", "voltage", "current", "power",
                                             "temperature", NULL};
static const char *const network_words[] = {"", "feedback", "divider", NULL};
static const char *const protection_words[] = {"", "clamp", "barrier",
                                               "current_limit", NULL};
static const char *const fault_words[] = {"", "open", "short", "reverse_input",
                                          "surge", "esd", NULL};

const char *cp_stress_kind_name(CpStressDeclKind kind)
{
    return (size_t)kind < sizeof kind_names / sizeof kind_names[0]
        ? kind_names[kind] : "";
}

const char *cp_stress_quantity_name(CpStressQuantityKind quantity)
{
    return (size_t)quantity < (size_t)CP_STRESS_QUANTITY_COUNT
        ? quantity_words[(size_t)quantity + 1U] : "";
}

const char *cp_stress_fault_name(unsigned kind)
{
    return kind <= (unsigned)CP_STRESS_FAULT_KINDS ? fault_words[kind] : "";
}

const char *cp_stress_choice_name(const CpStressDeclaration *d)
{
    switch (d->kind) {
    case CP_STRESS_DECL_POLICY:
        return d->choice <= (unsigned)CP_STRESS_QUANTITY_COUNT
            ? quantity_words[d->choice] : "";
    case CP_STRESS_DECL_NETWORK:
        return d->choice <= (unsigned)CP_STRESS_NETWORK_DIVIDER
            ? network_words[d->choice] : "";
    case CP_STRESS_DECL_PROTECTION:
        return d->choice <= (unsigned)CP_STRESS_CURRENT_LIMIT
            ? protection_words[d->choice] : "";
    case CP_STRESS_DECL_FAULT:
    case CP_STRESS_DECL_EXCLUSION:
        return cp_stress_fault_name(d->choice);
    case CP_STRESS_DECL_ENVIRONMENT:
    case CP_STRESS_DECL_PART:
    case CP_STRESS_DECL_WITHSTAND:
    case CP_STRESS_DECL_COUNT:
    default:
        return "";
    }
}

const char *cp_stress_name(const CpStressModel *model, const CpRailSpan *span,
                           size_t index)
{
    return index < span->count ? model->names[span->start + index] : "";
}

int cp_stress_find(const CpStressModel *model, CpStressDeclKind kind,
                   const char *id)
{
    for (size_t i = 0U; i < model->count; ++i) {
        if (model->items[i].kind == kind
            && cp_text_is(model->items[i].id, id)) {
            return (int)i;
        }
    }
    return CP_STRESS_MODEL_NONE;
}

/* Members that most declarations have. */
static bool read_common(const CpStressReader *r, int node,
                        CpStressDeclaration *d)
{
    return (bool)(cp_stress_text(r, &(CpStressMember){node, "evidence",
                                                      CP_STRESS_OPTIONAL},
                                 d->evidence, sizeof d->evidence)
        && cp_stress_review(r, &(CpStressMember){node, "review",
                                                 CP_STRESS_OPTIONAL}, d));
}

static bool read_id(const CpStressReader *r, int node, CpStressDeclaration *d)
{
    return cp_stress_token(r, &(CpStressMember){node, "id",
                                                CP_STRESS_NECESSARY},
                           d->id, sizeof d->id);
}

static bool read_components(const CpStressReader *r, int node,
                            CpStressDeclaration *d)
{
    return cp_stress_names(r, &(CpStressMember){node, "components",
                                                CP_STRESS_NECESSARY},
                           &d->components);
}

/* Environment and policies */

static bool read_environment(const CpStressReader *r, int node,
                             CpStressDeclaration *d)
{
    static const char *const keys[] = {"ambient", "evidence", "review", NULL};
    return (bool)(cp_stress_known(r, node, keys)
        && cp_copy(d->id, sizeof d->id, "ambient")
        && cp_stress_numbers(r, &(CpStressMember){node, "ambient",
                                                  CP_STRESS_NECESSARY},
                             CP_STRESS_SLOT_AMBIENT)
        && read_common(r, node, d));
}

/* A temperature has a margin in K. Each other quantity has a factor. */
static bool read_policy(const CpStressReader *r, int node,
                        CpStressDeclaration *d)
{
    static const char *const keys[] = {"id", "quantity", "factor", "margin_k",
                                       "evidence", "review", NULL};
    if (!cp_stress_known(r, node, keys) || !read_id(r, node, d)
        || !cp_stress_word(r, &(CpStressMember){node, keys[1],
                                                CP_STRESS_NECESSARY},
                           quantity_words, &d->choice)) {
        return false;
    }
    bool margin = (bool)(d->choice == (unsigned)CP_STRESS_TEMPERATURE + 1U);
    const char *other = margin ? keys[2] : keys[3];
    if (cp_json_tree_member(r->tree, node, other) >= 0) {
        return cp_stress_fail(r, node, "conflicting_fields");
    }
    d->factor = (int64_t)MICRO;
    if (!cp_stress_ratio(r, &(CpStressMember){node, margin ? keys[3] : keys[2],
                                              CP_STRESS_NECESSARY},
                         margin ? &d->margin : &d->factor)) {
        return false;
    }
    if (d->margin < 0 || d->factor <= 0 || d->factor > (int64_t)MICRO) {
        return cp_stress_fail(r, node, "invalid_value");
    }
    return read_common(r, node, d);
}

/* Parts */

static bool read_mode(const CpStressReader *r, int node, CpStressQuantity *q)
{
    static const char *const words[] = {"", "continuous", "startup", "peak",
                                        NULL};
    unsigned word = 0U;
    if (!cp_stress_word(r, &(CpStressMember){node, "mode",
                                             CP_STRESS_NECESSARY},
                        words, &word) || word == 0U) {
        return false;
    }
    q->mode = (CpRailSlot)(word - 1U);
    return true;
}

static bool read_between(const CpStressReader *r, int node, CpStressQuantity *q)
{
    CpRailSpan span = {0U, 0U};
    if (!cp_stress_names(r, &(CpStressMember){node, "between",
                                              CP_STRESS_NECESSARY}, &span)) {
        return false;
    }
    if (span.count != 2U) {
        return cp_stress_fail(r, node, "malformed_field");
    }
    return cp_copy(q->pins[0], sizeof q->pins[0],
                   cp_stress_name(r->model, &span, 0U))
            && cp_copy(q->pins[1], sizeof q->pins[1],
                       cp_stress_name(r->model, &span, 1U))
        ? true : cp_stress_fail(r, node, "limit_exceeded");
}

static bool read_from(const CpStressReader *r, int node, CpStressQuantity *q)
{
    static const char *const words[] = {"", "voltage", "current",
                                        "voltage_and_current", NULL};
    unsigned word = 0U;
    if (!cp_stress_word(r, &(CpStressMember){node, "from",
                                             CP_STRESS_NECESSARY},
                        words, &word)) {
        return false;
    }
    q->method = (CpStressMethod)((unsigned)CP_STRESS_FROM_VOLTAGE + word - 1U);
    return true;
}

typedef struct {
    const char *key;
    CpStressMethod method;
    unsigned quantities; /* One bit for each quantity. */
} MethodKey;

static const MethodKey methods[] = {
    {"applied", CP_STRESS_FROM_NUMBER, 7U},
    {"between", CP_STRESS_FROM_PINS, 1U},
    {"source", CP_STRESS_FROM_SOURCE, 6U},
    {"from", CP_STRESS_FROM_VOLTAGE, 4U}
};

/* A quantity has at most one method. The temperature has none, because the
 * engine calculates it from the ambient temperature and the loss. */
static bool read_method(const CpStressReader *r, int node,
                        CpStressQuantityKind kind, CpStressQuantity *q)
{
    const char *key = NULL;
    for (size_t i = 0U; i < sizeof methods / sizeof methods[0]; ++i) {
        int member = cp_json_tree_member(r->tree, node, methods[i].key);
        if (member < 0) {
            continue;
        }
        if ((methods[i].quantities & (1U << (unsigned)kind)) == 0U) {
            return cp_stress_fail(r, member, "unsupported_field");
        }
        if (key != NULL) {
            return cp_stress_fail(r, node, "conflicting_fields");
        }
        key = methods[i].key;
        q->method = methods[i].method;
    }
    const CpStressMember member = {node, key, CP_STRESS_NECESSARY};
    switch (q->method) {
    case CP_STRESS_FROM_NUMBER:
        return cp_stress_numbers(r, &member,
            (CpStressSlot)((unsigned)CP_STRESS_SLOT_APPLIED + (unsigned)kind));
    case CP_STRESS_FROM_PINS:
        return read_between(r, node, q);
    case CP_STRESS_FROM_SOURCE:
        return (bool)(cp_stress_token(r, &member, q->source, sizeof q->source)
                      && read_mode(r, node, q));
    case CP_STRESS_FROM_VOLTAGE:
        return read_from(r, node, q);
    case CP_STRESS_FROM_NOTHING:
    case CP_STRESS_FROM_CURRENT:
    case CP_STRESS_FROM_PRODUCT:
    default:
        return kind == CP_STRESS_TEMPERATURE
            ? true : cp_stress_fail(r, node, "missing_field");
    }
}

static bool read_limits(const CpStressReader *r, int node, // NOLINT(bugprone-easily-swappable-parameters)
                        CpStressQuantityKind kind, CpStressQuantity *q)
{
    unsigned slot = (unsigned)CP_STRESS_SLOT_LIMIT + (unsigned)kind;
    unsigned curve = (unsigned)CP_STRESS_SLOT_CURVE + (unsigned)kind;
    if (!cp_stress_numbers(r, &(CpStressMember){node, "limit",
                                                CP_STRESS_OPTIONAL},
                           (CpStressSlot)slot)
        || !cp_stress_token(r, &(CpStressMember){node, "policy",
                                                 CP_STRESS_OPTIONAL},
                            q->policy, sizeof q->policy)) {
        return false;
    }
    if (kind == CP_STRESS_TEMPERATURE) {
        return cp_stress_numbers(r, &(CpStressMember){node,
            "thermal_resistance", CP_STRESS_OPTIONAL}, CP_STRESS_SLOT_THERMAL);
    }
    return cp_stress_curve(r, &(CpStressMember){node, "curve",
                                                CP_STRESS_OPTIONAL},
                           (CpStressSlot)curve);
}

/* A quantity that does not apply has a reason and nothing else. */
static bool read_quantity(const CpStressReader *r, int part,
                          CpStressQuantityKind kind, CpStressQuantity *q)
{
    static const char *const keys[] = {"applied", "between", "source", "mode",
        "from", "limit", "curve", "policy", NULL};
    static const char *const thermal[] = {"thermal_resistance", "limit",
                                          "policy", NULL};
    static const char *const excluded[] = {"not_relevant", NULL};
    int node = cp_json_tree_member(r->tree, part,
                                   cp_stress_quantity_name(kind));
    if (node < 0) {
        return true;
    }
    q->stated = true;
    q->excluded = (bool)(cp_json_tree_member(r->tree, node, excluded[0]) >= 0);
    if (q->excluded) {
        return (bool)(cp_stress_known(r, node, excluded)
            && cp_stress_text(r, &(CpStressMember){node, excluded[0],
                                                   CP_STRESS_NECESSARY},
                              q->reason, sizeof q->reason));
    }
    if (!cp_stress_known(r, node,
                         kind == CP_STRESS_TEMPERATURE ? thermal : keys)
        || !read_method(r, node, kind, q)) {
        return false;
    }
    if (q->method != CP_STRESS_FROM_SOURCE
        && cp_json_tree_member(r->tree, node, "mode") >= 0) {
        return cp_stress_fail(r, node, "conflicting_fields");
    }
    return read_limits(r, node, kind, q);
}

static bool read_part(const CpStressReader *r, int node, CpStressDeclaration *d)
{
    static const char *const keys[] = {"id", "components", "resistance",
        "voltage", "current", "power", "temperature", "evidence", "review",
        NULL};
    if (!cp_stress_known(r, node, keys) || !read_id(r, node, d)
        || !read_components(r, node, d)
        || !cp_stress_resistor(r, &(CpStressMember){node, keys[2],
                                                    CP_STRESS_OPTIONAL},
                               &d->resistor)) {
        return false;
    }
    for (int i = 0; i < CP_STRESS_QUANTITY_COUNT; ++i) {
        if (!read_quantity(r, node, (CpStressQuantityKind)i,
                           &d->quantities[i])) {
            return false;
        }
    }
    CpStressMethod power = d->quantities[CP_STRESS_POWER].method;
    if (!d->resistor.stated && (power == CP_STRESS_FROM_VOLTAGE
                                || power == CP_STRESS_FROM_CURRENT)) {
        return cp_stress_fail(r, node, "missing_field");
    }
    return read_common(r, node, d);
}

/* Networks */

static bool read_network(const CpStressReader *r, int node,
                         CpStressDeclaration *d)
{
    static const char *const keys[] = {"id", "kind", "top", "bottom",
        "reference", "output", "evidence", "review", "no_current", NULL};
    CpRailSpan others = {0U, 0U};
    if (!cp_stress_known(r, node, keys) || !read_id(r, node, d)
        || !cp_stress_word(r, &(CpStressMember){node, keys[1],
                                                CP_STRESS_NECESSARY},
                           network_words, &d->choice)
        || !cp_stress_add_name(r, &(CpStressMember){node, keys[2],
                                                    CP_STRESS_NECESSARY},
                               &d->components)
        || !cp_stress_add_name(r, &(CpStressMember){node, keys[3],
                                                    CP_STRESS_NECESSARY},
                               &d->components)
        || !cp_stress_names(r, &(CpStressMember){node, "no_current",
                                                 CP_STRESS_OPTIONAL},
                            &others)) {
        return false;
    }
    /* The names are directly after the two resistors. */
    d->components.count += others.count;
    bool feedback = (bool)(d->choice == (unsigned)CP_STRESS_NETWORK_FEEDBACK);
    if (!feedback && cp_json_tree_member(r->tree, node, keys[4]) >= 0) {
        return cp_stress_fail(r, node, "conflicting_fields");
    }
    return (bool)(cp_stress_numbers(r, &(CpStressMember){node, keys[4],
                      feedback ? CP_STRESS_NECESSARY : CP_STRESS_OPTIONAL},
                      CP_STRESS_SLOT_REFERENCE)
        && cp_stress_numbers(r, &(CpStressMember){node, keys[5],
                      feedback ? CP_STRESS_OPTIONAL : CP_STRESS_NECESSARY},
                      CP_STRESS_SLOT_OUTPUT)
        && read_common(r, node, d));
}

/* Protection and faults */

static bool read_withstand(const CpStressReader *r, int node,
                           CpStressDeclaration *d)
{
    static const char *const keys[] = {"id", "components", "pins", "survives",
        "esd", "standard", "not_exposed", "evidence", "review", NULL};
    if (!cp_stress_known(r, node, keys) || !read_id(r, node, d)
        || !read_components(r, node, d)
        || !cp_stress_names(r, &(CpStressMember){node, keys[2],
                                                 CP_STRESS_NECESSARY},
                            &d->pins)
        || !cp_stress_numbers(r, &(CpStressMember){node, keys[3],
                                                   CP_STRESS_OPTIONAL},
                              CP_STRESS_SLOT_SURVIVES)
        || !cp_stress_numbers(r, &(CpStressMember){node, keys[4],
                                                   CP_STRESS_OPTIONAL},
                              CP_STRESS_SLOT_ESD_RATING)
        || !cp_stress_text(r, &(CpStressMember){node, keys[5],
                                                CP_STRESS_OPTIONAL},
                           d->standard, sizeof d->standard)
        || !cp_stress_text(r, &(CpStressMember){node, keys[6],
                                                CP_STRESS_OPTIONAL},
                           d->reason, sizeof d->reason)) {
        return false;
    }
    bool open = (bool)(cp_json_tree_member(r->tree, node, keys[6]) >= 0);
    bool rated = (bool)(cp_json_tree_member(r->tree, node, keys[3]) >= 0
                        || cp_json_tree_member(r->tree, node, keys[4]) >= 0);
    if (open == rated || (open && d->reason[0] == '\0')) {
        return cp_stress_fail(r, node, "conflicting_fields");
    }
    return read_common(r, node, d);
}

static bool read_fault_mask(const CpStressReader *r, int node,
                            CpStressDeclaration *d)
{
    CpRailSpan span = {0U, 0U};
    if (!cp_stress_names(r, &(CpStressMember){node, "faults",
                                              CP_STRESS_NECESSARY}, &span)) {
        return false;
    }
    for (size_t i = 0U; i < span.count; ++i) {
        unsigned found = 0U;
        for (unsigned k = 1U; k <= (unsigned)CP_STRESS_FAULT_KINDS; ++k) {
            found = cp_text_is(fault_words[k],
                               cp_stress_name(r->model, &span, i)) ? k : found;
        }
        if (found == 0U) {
            return cp_stress_fail(r, node, "invalid_value");
        }
        d->faults |= 1U << found;
    }
    return true;
}

typedef struct {
    const char *key;
    CpStressSlot slot;
    unsigned kind;
    CpStressNeed need;
} ProtectionKey;

static const ProtectionKey protection_keys[] = {
    {"clamp", CP_STRESS_SLOT_CLAMP, (unsigned)CP_STRESS_CLAMP,
     CP_STRESS_NECESSARY},
    {"pulse_current", CP_STRESS_SLOT_PULSE, (unsigned)CP_STRESS_CLAMP,
     CP_STRESS_OPTIONAL},
    {"esd", CP_STRESS_SLOT_ESD_RATING, (unsigned)CP_STRESS_CLAMP,
     CP_STRESS_OPTIONAL},
    {"blocks", CP_STRESS_SLOT_BLOCKS, (unsigned)CP_STRESS_BARRIER,
     CP_STRESS_NECESSARY},
    {"let_through", CP_STRESS_SLOT_LET_THROUGH, (unsigned)CP_STRESS_BARRIER,
     CP_STRESS_NECESSARY},
    {"fault_current", CP_STRESS_SLOT_FAULT_CURRENT,
     (unsigned)CP_STRESS_CURRENT_LIMIT, CP_STRESS_NECESSARY},
    {"path_current", CP_STRESS_SLOT_PATH_CURRENT,
     (unsigned)CP_STRESS_CURRENT_LIMIT, CP_STRESS_NECESSARY}
};

static bool read_protection_numbers(const CpStressReader *r, int node,
                                    const CpStressDeclaration *d)
{
    for (size_t i = 0U;
         i < sizeof protection_keys / sizeof protection_keys[0]; ++i) {
        const ProtectionKey *key = &protection_keys[i];
        const CpStressMember member = {node, key->key, key->need};
        int at = cp_json_tree_member(r->tree, node, key->key);
        bool own = (bool)(key->kind == d->choice);
        if (!own && at >= 0) {
            return cp_stress_fail(r, at, "unsupported_field");
        }
        if (own && !cp_stress_numbers(r, &member, key->slot)) {
            return false;
        }
    }
    return true;
}

/* The faults that a protection part of each kind can affect. A clamp absorbs a
 * short pulse and not a permanent fault. */
static bool mask_ok(const CpStressDeclaration *d)
{
    static const unsigned masks[] = {0U,
        (1U << (unsigned)CP_STRESS_SURGE) | (1U << (unsigned)CP_STRESS_ESD),
        (1U << (unsigned)CP_STRESS_SHORT) | (1U << (unsigned)CP_STRESS_REVERSE)
            | (1U << (unsigned)CP_STRESS_SURGE)
            | (1U << (unsigned)CP_STRESS_ESD) | (1U << (unsigned)CP_STRESS_OPEN),
        1U << (unsigned)CP_STRESS_SHORT};
    return (bool)(d->choice < sizeof masks / sizeof masks[0]
                  && (d->faults & ~masks[d->choice]) == 0U);
}

static bool read_protection(const CpStressReader *r, int node,
                            CpStressDeclaration *d)
{
    static const char *const keys[] = {"id", "component", "kind", "faults",
        "standard", "clamp", "pulse_current", "esd", "blocks", "let_through",
        "fault_current", "path_current", "evidence", "review", NULL};
    if (!cp_stress_known(r, node, keys) || !read_id(r, node, d)
        || !cp_stress_add_name(r, &(CpStressMember){node, keys[1],
                                                    CP_STRESS_NECESSARY},
                               &d->components)
        || !cp_stress_word(r, &(CpStressMember){node, keys[2],
                                                CP_STRESS_NECESSARY},
                           protection_words, &d->choice)
        || !read_fault_mask(r, node, d)
        || !cp_stress_text(r, &(CpStressMember){node, keys[4],
                                                CP_STRESS_OPTIONAL},
                           d->standard, sizeof d->standard)
        || !read_protection_numbers(r, node, d)) {
        return false;
    }
    if (!mask_ok(d)) {
        return cp_stress_fail(r, node, "conflicting_fields");
    }
    return read_common(r, node, d);
}

/* An open or a short has pins. A surge and a discharge have a level. The level
 * of a reversed input is the voltage of its source. */
static bool read_fault(const CpStressReader *r, int node,
                       CpStressDeclaration *d)
{
    static const char *const keys[] = {"id", "kind", "component", "pins",
        "level", "impedance", "standard", "evidence", "review", NULL};
    if (!cp_stress_known(r, node, keys) || !read_id(r, node, d)
        || !cp_stress_word(r, &(CpStressMember){node, keys[1],
                                                CP_STRESS_NECESSARY},
                           fault_words, &d->choice)
        || !cp_stress_add_name(r, &(CpStressMember){node, keys[2],
                                                    CP_STRESS_NECESSARY},
                               &d->components)
        || !cp_stress_names(r, &(CpStressMember){node, keys[3],
                                                 CP_STRESS_NECESSARY},
                            &d->pins)
        || !cp_stress_text(r, &(CpStressMember){node, keys[6],
                                                CP_STRESS_OPTIONAL},
                           d->standard, sizeof d->standard)) {
        return false;
    }
    bool level = (bool)(d->choice == (unsigned)CP_STRESS_SURGE
                        || d->choice == (unsigned)CP_STRESS_ESD);
    bool surge = (bool)(d->choice == (unsigned)CP_STRESS_SURGE);
    if ((!level && cp_json_tree_member(r->tree, node, keys[4]) >= 0)
        || (!surge && cp_json_tree_member(r->tree, node, keys[5]) >= 0)
        || (d->choice == (unsigned)CP_STRESS_SHORT && d->pins.count != 2U)) {
        return cp_stress_fail(r, node, "conflicting_fields");
    }
    return (bool)(cp_stress_numbers(r, &(CpStressMember){node, keys[4],
                      level ? CP_STRESS_NECESSARY : CP_STRESS_OPTIONAL},
                      CP_STRESS_SLOT_LEVEL)
        && cp_stress_numbers(r, &(CpStressMember){node, keys[5],
                                                  CP_STRESS_OPTIONAL},
                             CP_STRESS_SLOT_IMPEDANCE)
        && read_common(r, node, d));
}

/* An exclusion of a net that the rail model excludes. */
static bool read_excluded_net(const CpStressReader *r, int node, // NOLINT(bugprone-easily-swappable-parameters)
                              CpStressDeclaration *d)
{
    static const char *const keys[] = {"net", "reason", "review", NULL};
    d->choice = (unsigned)CP_STRESS_EXCLUDED_NET;
    return (bool)(cp_stress_known(r, node, keys)
        && cp_stress_text(r, &(CpStressMember){node, keys[0],
                                               CP_STRESS_NECESSARY},
                          d->id, sizeof d->id)
        && cp_stress_text(r, &(CpStressMember){node, keys[1],
                                               CP_STRESS_NECESSARY},
                          d->reason, sizeof d->reason)
        && read_common(r, node, d));
}

/* An exclusion of a passive pin without a port. */
static bool read_excluded_pin(const CpStressReader *r, int node, // NOLINT(bugprone-easily-swappable-parameters)
                              CpStressDeclaration *d)
{
    static const char *const keys[] = {"component", "pin", "reason", "review",
                                       NULL};
    CpText text;
    d->choice = (unsigned)CP_STRESS_EXCLUDED_PIN;
    if (!cp_stress_known(r, node, keys)
        || !cp_stress_add_name(r, &(CpStressMember){node, keys[0],
                                                    CP_STRESS_NECESSARY},
                               &d->components)
        || !cp_stress_add_name(r, &(CpStressMember){node, keys[1],
                                                    CP_STRESS_NECESSARY},
                               &d->pins)
        || !cp_stress_text(r, &(CpStressMember){node, keys[2],
                                                CP_STRESS_NECESSARY},
                           d->reason, sizeof d->reason)
        || !read_common(r, node, d)) {
        return false;
    }
    cp_text_init(&text, d->id, sizeof d->id);
    cp_text_add(&text, cp_stress_name(r->model, &d->components, 0U));
    cp_text_char(&text, '.');
    cp_text_add(&text, cp_stress_name(r->model, &d->pins, 0U));
    return !text.failed ? true : cp_stress_fail(r, node, "limit_exceeded");
}

/* The identifier is the component, and the kind of the fault or "derating". */
static bool read_exclusion(const CpStressReader *r, int node,
                           CpStressDeclaration *d)
{
    static const char *const keys[] = {"component", "fault", "reason",
                                       "review", NULL};
    if (cp_json_tree_member(r->tree, node, "net") >= 0) {
        return read_excluded_net(r, node, d);
    }
    if (cp_json_tree_member(r->tree, node, "pin") >= 0) {
        return read_excluded_pin(r, node, d);
    }
    if (!cp_stress_known(r, node, keys)
        || !cp_stress_add_name(r, &(CpStressMember){node, keys[0],
                                                    CP_STRESS_NECESSARY},
                               &d->components)
        || !cp_stress_word(r, &(CpStressMember){node, keys[1],
                                                CP_STRESS_OPTIONAL},
                           fault_words, &d->choice)
        || !cp_stress_text(r, &(CpStressMember){node, keys[2],
                                                CP_STRESS_NECESSARY},
                           d->reason, sizeof d->reason)
        || !read_common(r, node, d)) {
        return false;
    }
    return cp_copy(d->id, sizeof d->id,
                   cp_stress_name(r->model, &d->components, 0U));
}

/* Declarations */

static bool read_kind(const CpStressReader *r, int node, CpStressDeclaration *d)
{
    switch (d->kind) {
    case CP_STRESS_DECL_ENVIRONMENT: return read_environment(r, node, d);
    case CP_STRESS_DECL_POLICY: return read_policy(r, node, d);
    case CP_STRESS_DECL_PART: return read_part(r, node, d);
    case CP_STRESS_DECL_NETWORK: return read_network(r, node, d);
    case CP_STRESS_DECL_WITHSTAND: return read_withstand(r, node, d);
    case CP_STRESS_DECL_PROTECTION: return read_protection(r, node, d);
    case CP_STRESS_DECL_FAULT: return read_fault(r, node, d);
    case CP_STRESS_DECL_EXCLUSION: return read_exclusion(r, node, d);
    case CP_STRESS_DECL_COUNT:
    default: return false;
    }
}

/* Two exclusions of one component can have different kinds of faults. */
static bool duplicate(const CpStressModel *m, const CpStressDeclaration *d)
{
    for (size_t i = 0U; i < m->count; ++i) {
        if (m->items[i].kind == d->kind && cp_text_is(m->items[i].id, d->id)
            && (d->kind != CP_STRESS_DECL_EXCLUSION
                || m->items[i].choice == d->choice)) {
            return true;
        }
    }
    return false;
}

/* Two protection declarations of one part must not apply to one fault. Two
 * clamp ratings for different tests are not in conflict. */
static bool competes(const CpStressModel *m, const CpStressDeclaration *d)
{
    for (size_t i = 0U; d->kind == CP_STRESS_DECL_PROTECTION && i < m->count;
         ++i) {
        const CpStressDeclaration *other = &m->items[i];
        if (other->kind == d->kind && other->choice == d->choice
            && (other->faults & d->faults) != 0U
            && cp_text_is(cp_stress_name(m, &other->components, 0U),
                          cp_stress_name(m, &d->components, 0U))
            && (d->choice != (unsigned)CP_STRESS_CLAMP
                || cp_text_is(other->standard, d->standard))) {
            return true;
        }
    }
    return false;
}

static bool read_declaration(const CpStressReader *r, int node, // NOLINT(bugprone-easily-swappable-parameters)
                             CpStressDeclKind kind)
{
    CpStressModel *m = r->model;
    if (m->count >= (size_t)CP_STRESS_MAX_DECLARATIONS) {
        return cp_stress_fail(r, node, "limit_exceeded");
    }
    CpStressDeclaration *d = &m->items[m->count];
    d->kind = kind;
    d->numbers.start = m->number_count;
    if (!read_kind(r, node, d)) {
        return cp_stress_fail(r, node, "malformed_field");
    }
    d->numbers.count = m->number_count - d->numbers.start;
    if (duplicate(m, d)) {
        return cp_stress_fail(r, node, "duplicate_id");
    }
    if (competes(m, d)) {
        return cp_stress_fail(r, node, "duplicate_component");
    }
    d->hash = 14695981039346656037ULL;
    cp_part_digest_text(&d->hash, kind_names[kind]);
    cp_part_digest_json(&d->hash, r->tree, node, "review");
    m->count++;
    return true;
}

static bool read_declarations(const CpStressReader *r, CpStressDeclKind kind)
{
    int array = cp_json_tree_member(r->tree, 0, array_names[kind]);
    if (array < 0) {
        return true;
    }
    if (kind == CP_STRESS_DECL_ENVIRONMENT) {
        return read_declaration(r, array, kind);
    }
    const CpJsonNode *node = cp_json_tree_node(r->tree, array);
    if (node == NULL || node->kind != CP_JSON_TOKEN_ARRAY_BEGIN) {
        return cp_stress_fail(r, array, "malformed_field");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!read_declaration(r, child, kind)) {
            return false;
        }
        child = cp_json_tree_node(r->tree, child)->next;
    }
    return true;
}

static bool read_document(const CpStressReader *r)
{
    static const char *const keys[] = {"schema", "rails", "environment",
        "policies", "parts", "networks", "withstands", "protections", "faults",
        "exclusions", NULL};
    char schema[CP_PART_NAME_CAP] = {0};
    if (!cp_stress_known(r, 0, keys)
        || !cp_stress_token(r, &(CpStressMember){0, keys[0],
                                                 CP_STRESS_NECESSARY},
                            schema, sizeof schema)) {
        return false;
    }
    if (!cp_text_is(schema, COPPERLINE_STRESS_MODEL_SCHEMA)) {
        return cp_stress_fail(r, cp_json_tree_member(r->tree, 0, keys[0]),
                              "unsupported_schema");
    }
    if (!cp_stress_text(r, &(CpStressMember){0, keys[1], CP_STRESS_NECESSARY},
                        r->model->rails, sizeof r->model->rails)) {
        return false;
    }
    if (!cp_is_relative_name(r->model->rails)) {
        return cp_stress_fail(r, cp_json_tree_member(r->tree, 0, keys[1]),
                              "invalid_path");
    }
    for (int i = 0; i < CP_STRESS_DECL_COUNT; ++i) {
        if (!read_declarations(r, (CpStressDeclKind)i)) {
            return false;
        }
    }
    return true;
}

bool cp_stress_model_load(const char *text, size_t len, CpJsonTree *tree,
                          CpStressModel *model, CpPlanError *error)
{
    if (text == NULL || tree == NULL || model == NULL || error == NULL) {
        return false;
    }
    cp_zero_bytes(model, sizeof *model);
    cp_zero_bytes(error, sizeof *error);
    const CpStressReader reader = {tree, model, error};
    CpJsonTreeStatus status = cp_json_tree_parse(tree, text, len);
    if (status != CP_JSON_TREE_OK) {
        return cp_stress_fail(&reader,
            tree->error_node < 0 ? 0 : tree->error_node,
            status == CP_JSON_TREE_LIMIT ? "limit_exceeded"
            : status == CP_JSON_TREE_DUPLICATE_KEY ? "duplicate_field"
                                                   : "invalid_json");
    }
    return read_document(&reader);
}
