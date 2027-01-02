#include "layout_obligation.h"
#include "layout_obligation_json.h"
#include "layout_profile.h"
#include "text.h"

/* Multiply a length with a multiple in millionths, without an overflow. */
static bool scale_length(int64_t multiple, int64_t length, int64_t *out)
{
    if (multiple < 0 || length < 0
        || (length > 0 && multiple > INT64_MAX / length)) {
        return false;
    }
    *out = (multiple * length) / (int64_t)CP_OBL_SCALE;
    return true;
}

/* Give the limit in the unit of the rule. Only a minimum can be in plane
 * heights. It is rounded up. */
static CpOblLimitState absolute(const CpOblLimit *limit,
                                const CpOblBoardFacts *board, CpOblLimit *out)
{
    *out = *limit;
    if (limit->scale == CP_OBL_ABSOLUTE) {
        return CP_OBL_LIMIT_FOUND;
    }
    if (board == NULL || !board->has_plane_height || board->plane_height <= 0) {
        return CP_OBL_LIMIT_PLANE_HEIGHT;
    }
    out->scale = CP_OBL_ABSOLUTE;
    if (!scale_length(limit->min, board->plane_height, &out->min)) {
        return CP_OBL_LIMIT_OVERFLOW;
    }
    if ((limit->min * board->plane_height) % (int64_t)CP_OBL_SCALE != 0) {
        out->min++;
    }
    return CP_OBL_LIMIT_FOUND;
}

/* Add the bounds of one source. Sources of one kind must all be met. */
static void add_bounds(CpOblChoice *choice, CpOblSourceKind source,
                       const CpOblLimit *limit)
{
    CpOblLimit *into = &choice->limit;
    if (limit->has_min && source == choice->min_source
        && (!into->has_min || limit->min > into->min)) {
        into->has_min = true;
        into->min = limit->min;
    }
    if (limit->has_max && source == choice->max_source
        && (!into->has_max || limit->max < into->max)) {
        into->has_max = true;
        into->max = limit->max;
    }
}

/* A minimum and a maximum of two sources are no contradiction, but the minimum
 * must not be above the maximum. */
static bool bounds_differ(const CpOblLimit *left, const CpOblLimit *right)
{
    return (bool)(left->scale != right->scale
                  || (left->has_min && right->has_min
                      && left->min != right->min)
                  || (left->has_max && right->has_max
                      && left->max != right->max)
                  || (left->has_min && right->has_max
                      && left->min > right->max)
                  || (left->has_max && right->has_min
                      && left->max < right->min));
}

static CpOblView *add_view(CpOblChoice *choice, CpOblSourceKind source,
                           const CpOblLimit *limit, const char *evidence,
                           bool used)
{
    if (choice->view_count >= (size_t)CP_OBL_VIEWS_MAX) {
        return NULL;
    }
    CpOblView *view = &choice->views[choice->view_count];
    view->source = source;
    view->has_limit = (bool)(limit->has_min || limit->has_max);
    view->limit = *limit;
    view->evidence = evidence;
    view->statement = "";
    view->used = used;
    choice->view_count++;
    return view;
}

static bool gives_bound(const CpOblChoice *choice, CpOblSourceKind source,
                        const CpOblLimit *limit)
{
    return (bool)((limit->has_min && source == choice->min_source)
                  || (limit->has_max && source == choice->max_source));
}

static void add_profile(const CpLayoutProfile *profile,
                        const CpObligation *item, CpOblChoice *choice)
{
    if (profile == NULL) {
        return;
    }
    const CpProfileRule *rule = &profile->rules[item->rule];
    for (size_t i = 0U; i < rule->view_count; ++i) {
        const CpProfileView *view = &rule->views[i];
        bool used = (bool)(i == rule->chosen
            && gives_bound(choice, CP_OBL_SOURCE_PROFILE, &view->limit));
        CpOblView *added = add_view(choice, CP_OBL_SOURCE_PROFILE,
                                    &view->limit, view->evidence, used);
        if (added != NULL) {
            added->statement = view->statement;
        }
        /* Two opinions of the profile of which one has no number, such as
         * "separate planes". */
        choice->disagree = (bool)(choice->disagree
            || (i != rule->chosen && (!view->has_limit
                || !rule->views[rule->chosen].has_limit)));
        if (used) {
            choice->reason = rule->reason;
        }
    }
}

/* The best source of each bound decides. */
static void find_sources(const CpOblSet *set, const CpObligation *item,
                         CpOblChoice *choice)
{
    choice->min_source = CP_OBL_SOURCE_PROFILE;
    choice->max_source = CP_OBL_SOURCE_PROFILE;
    for (size_t i = 0U; i < item->limit_count; ++i) {
        const CpOblStated *stated = &set->limits[item->limits[i]];
        if (stated->withdrawn) {
            continue;
        }
        if (stated->limit.has_min && stated->source < choice->min_source) {
            choice->min_source = stated->source;
        }
        if (stated->limit.has_max && stated->source < choice->max_source) {
            choice->max_source = stated->source;
        }
    }
}

static void collect(const CpOblSet *set, const CpObligation *item,
                    const CpLayoutProfile *profile, CpOblChoice *choice)
{
    find_sources(set, item, choice);
    for (size_t i = 0U; i < item->limit_count; ++i) {
        const CpOblStated *stated = &set->limits[item->limits[i]];
        if (stated->withdrawn) {
            continue;
        }
        CpOblView *view = add_view(choice, stated->source, &stated->limit,
            stated->evidence,
            gives_bound(choice, stated->source, &stated->limit));
        if (view != NULL) {
            view->stackup = stated->stackup;
        }
    }
    add_profile(profile, item, choice);
}

bool cp_obl_choice_own(const CpOblChoice *choice)
{
    return (bool)(choice->min_source != CP_OBL_SOURCE_PROFILE
                  || choice->max_source != CP_OBL_SOURCE_PROFILE);
}

bool cp_obl_choice_profile(const CpOblChoice *choice)
{
    bool used = false;
    for (size_t i = 0U; i < choice->view_count; ++i) {
        used = (bool)(used || (choice->views[i].used
            && choice->views[i].source == CP_OBL_SOURCE_PROFILE));
    }
    return (bool)(used || !cp_obl_choice_own(choice));
}

static bool differs_from(const CpOblLimit *list, size_t count,
                         const CpOblLimit *limit)
{
    for (size_t i = 0U; i < count; ++i) {
        if (bounds_differ(&list[i], limit)) {
            return true;
        }
    }
    return false;
}

/* Views that need an unknown plane height are compared as they are written. */
static bool views_disagree(const CpOblChoice *choice,
                           const CpOblBoardFacts *board)
{
    CpOblLimit limits[CP_OBL_VIEWS_MAX];
    size_t count = 0U;
    for (size_t i = 0U; i < choice->view_count; ++i) {
        if (!choice->views[i].has_limit) {
            continue;
        }
        (void)absolute(&choice->views[i].limit, board, &limits[count]);
        if (differs_from(limits, count, &limits[count])) {
            return true;
        }
        count++;
    }
    return false;
}

static bool outdated(const CpOblView *view, const CpOblBoardFacts *board)
{
    return (bool)(view->stackup != 0U
                  && (board == NULL || board->stackup_hash != view->stackup));
}

void cp_obl_choose(const CpOblSet *set, const CpObligation *item,
                   const CpLayoutProfile *profile,
                   const CpOblBoardFacts *board, CpOblChoice *choice)
{
    cp_zero_bytes(choice, sizeof *choice);
    choice->state = CP_OBL_LIMIT_ASKED;
    choice->reason = "";
    collect(set, item, profile, choice);
    choice->disagree = (bool)(choice->disagree
                              || views_disagree(choice, board));
    for (size_t i = 0U; i < choice->view_count; ++i) {
        CpOblLimit limit;
        if (!choice->views[i].used) {
            continue;
        }
        CpOblLimitState state = outdated(&choice->views[i], board)
            ? CP_OBL_LIMIT_OUTDATED
            : absolute(&choice->views[i].limit, board, &limit);
        if (state != CP_OBL_LIMIT_FOUND) {
            choice->state = state;
            choice->limit = choice->views[i].limit;
            return;
        }
        add_bounds(choice, choice->views[i].source, &limit);
    }
    if (choice->limit.has_min || choice->limit.has_max) {
        bool empty = (bool)(choice->limit.has_min && choice->limit.has_max
                            && choice->limit.min > choice->limit.max);
        choice->state = empty ? CP_OBL_LIMIT_CONFLICT : CP_OBL_LIMIT_FOUND;
    }
}

/* ---- Fit --------------------------------------------------------------- */

static int64_t square_root(uint64_t value)
{
    uint64_t low = 0U;
    uint64_t high = UINT64_C(3037000499);
    for (int i = 0; i < 40 && low < high; ++i) {
        uint64_t middle = low + ((high - low + 1U) / 2U);
        if (middle * middle <= value) {
            low = middle;
        } else {
            high = middle - 1U;
        }
    }
    return (int64_t)low;
}

/* The largest minimum with this scale that the choice uses, or 0. */
static int64_t used_minimum(const CpOblChoice *choice, CpOblScale scale)
{
    int64_t minimum = 0;
    for (size_t i = 0U; i < choice->view_count; ++i) {
        const CpOblView *view = &choice->views[i];
        if (view->used && view->limit.scale == scale && view->limit.has_min
            && view->limit.min > minimum) {
            minimum = view->limit.min;
        }
    }
    return minimum;
}

/* A smaller plane height makes a limit in plane heights smaller, but not one in
 * mm of another source. */
static void suggest_height(const CpOblChoice *choice,
                           // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
                           const CpLayoutProfile *profile, int64_t distance,
                           unsigned layers, CpOblFit *fit)
{
    int64_t multiple = used_minimum(choice, CP_OBL_PLANE_HEIGHTS);
    int64_t fixed = used_minimum(choice, CP_OBL_ABSOLUTE);
    const CpProfileView *plane = profile == NULL ? NULL
        : cp_profile_limit(profile, CP_OBL_STACKUP_PLANE_DISTANCE);
    int64_t needed = 0;
    if (multiple <= 0 || fixed > distance) {
        return;
    }
    fit->plane_height_max = (distance * (int64_t)CP_OBL_SCALE) / multiple;
    if (plane != NULL && plane->limit.scale == CP_OBL_ABSOLUTE
        && plane->limit.has_max && plane->limit.max <= fit->plane_height_max
        && scale_length(multiple, plane->limit.max, &needed)) {
        fit->profile_height = plane->limit.max;
        fit->profile_needed = needed > fixed ? needed : fixed;
        fit->more_layers = (bool)(layers == 1U || layers == 2U);
    }
}

static void fit_outline(const CpOblRule *rule, const CpOblChoice *choice,
                        const CpLayoutProfile *profile,
                        const CpOblBoardFacts *board, CpOblFit *fit)
{
    static const int64_t side_max = INT64_C(2000000000);
    bool edge = (bool)(rule->fit_by == CP_OBL_FIT_BY_EDGE);
    int64_t distance = choice->limit.min;
    if (!board->has_outline || !choice->limit.has_min || board->width <= 0
        || board->height <= 0 || board->width > side_max
        || board->height > side_max || distance > INT64_MAX / 2) {
        return;
    }
    if (edge) {
        fit->needed = distance * 2;
        fit->available = board->width < board->height ? board->width
                                                       : board->height;
    } else {
        uint64_t width = (uint64_t)board->width;
        uint64_t height = (uint64_t)board->height;
        fit->needed = distance;
        fit->available = square_root((width * width) + (height * height));
    }
    fit->state = fit->needed > fit->available ? CP_OBL_FIT_IMPOSSIBLE
                                              : CP_OBL_FIT_POSSIBLE;
    if (fit->state == CP_OBL_FIT_IMPOSSIBLE) {
        fit->side_min = fit->needed;
        suggest_height(choice, profile,
                       edge ? fit->available / 2 : fit->available,
                       board->copper_layers, fit);
    }
}

void cp_obl_fit(const CpOblRule *rule, const CpOblChoice *choice,
                const CpLayoutProfile *profile, const CpOblBoardFacts *board,
                CpOblFit *fit)
{
    cp_zero_bytes(fit, sizeof *fit);
    if (rule == NULL || board == NULL || choice->state != CP_OBL_LIMIT_FOUND
        || rule->fit_by == CP_OBL_FIT_BY_NONE) {
        return;
    }
    if (rule->fit_by != CP_OBL_FIT_BY_PLANE) {
        fit_outline(rule, choice, profile, board, fit);
        return;
    }
    if (!board->has_plane_height || !choice->limit.has_max) {
        return;
    }
    fit->needed = choice->limit.max;
    fit->available = board->plane_height;
    fit->state = CP_OBL_FIT_POSSIBLE;
    if (board->plane_height > choice->limit.max) {
        fit->state = CP_OBL_FIT_IMPOSSIBLE;
        fit->plane_height_max = choice->limit.max;
        fit->more_layers = (bool)(board->copper_layers == 1U
                                  || board->copper_layers == 2U);
    }
}

/* ---- State ------------------------------------------------------------- */

static bool proven_decision(const CpOblSet *set, const CpObligation *item,
                            CpOblDecisionKind kind,
                            const CpOblDecision **decision)
{
    *decision = cp_obl_decision(set, item, kind);
    return (bool)(*decision != NULL && (*decision)->proven);
}

static bool has_text(const char *text)
{
    return (bool)(text != NULL && text[0] != '\0');
}

static CpOblReason limit_reason(CpOblLimitState state)
{
    switch (state) {
    case CP_OBL_LIMIT_FOUND:
        return CP_OBL_REASON_NONE;
    case CP_OBL_LIMIT_CONFLICT:
        return CP_OBL_REASON_LIMIT_CONFLICT;
    case CP_OBL_LIMIT_PLANE_HEIGHT:
        return CP_OBL_REASON_NO_PLANE_HEIGHT;
    case CP_OBL_LIMIT_OVERFLOW:
        return CP_OBL_REASON_VALUE_OVERFLOW;
    case CP_OBL_LIMIT_OUTDATED:
        return CP_OBL_REASON_LIMIT_OUTDATED;
    case CP_OBL_LIMIT_ASKED:
    default:
        return CP_OBL_REASON_NO_LIMIT;
    }
}

/* The reasons to have no result, in order. A measurement of an earlier board
 * is no measurement. */
static CpOblReason unchecked_reason(const CpOblResult *result, bool inputs,
                                    uint64_t basis)
{
    const CpOblMeasurement *m = &result->measured;
    if (m->ran && m->board_hash != result->board_hash) {
        return CP_OBL_REASON_OTHER_BOARD;
    }
    if (m->ran && m->basis != basis) {
        return CP_OBL_REASON_OTHER_BASIS;
    }
    if (m->ran && m->object_missing) {
        return CP_OBL_REASON_OBJECT_MISSING;
    }
    if (m->ran && m->not_applicable && has_text(m->note)) {
        return CP_OBL_REASON_NOT_APPLICABLE;
    }
    const bool old_fills = (bool)(m->ran && m->needs_fill);
    CpOblReason reason = limit_reason(result->choice.state);
    /* The fills can give the height of the plane. */
    if (reason != CP_OBL_REASON_NONE && !(old_fills && reason == CP_OBL_REASON_NO_PLANE_HEIGHT)) {
        return reason;
    }
    if (!inputs) {
        return CP_OBL_REASON_NO_INPUT;
    }
    if (!m->ran) {
        return CP_OBL_REASON_NO_MEASUREMENT;
    }
    if (old_fills) {
        return CP_OBL_REASON_OLD_FILLS;
    }
    if (m->not_applicable || m->error < 0
        || (m->none_found && (m->has_value || m->absent))
        || (m->has_value && m->low > m->high)) {
        return CP_OBL_REASON_INCOMPLETE;
    }
    if (m->examined == 0U) {
        return CP_OBL_REASON_NOTHING_EXAMINED;
    }
    if (m->outside_model) {
        return CP_OBL_REASON_OUTSIDE_MODEL;
    }
    return m->estimate ? CP_OBL_REASON_ESTIMATE_ONLY : CP_OBL_REASON_NONE;
}

static bool has_inputs(const CpOblSet *set, const CpObligation *item,
                       unsigned needed)
{
    for (unsigned kind = 0U; kind < (unsigned)CP_OBL_INPUT_COUNT; ++kind) {
        if ((needed & (1U << kind)) != 0U
            && cp_obl_input(set, item, (CpOblInputKind)kind) == NULL) {
            return false;
        }
    }
    return true;
}

/* left is more than right, by more than error. The difference of two values
 * does not fit in int64_t, but it fits in uint64_t. */
static bool exceeds(int64_t left, int64_t right, int64_t error)
{
    return (bool)(left > right
                  && (uint64_t)left - (uint64_t)right > (uint64_t)error);
}

/* left is at most right, also with the error. */
static bool within(int64_t left, int64_t right, int64_t error)
{
    return (bool)(left <= right
                  && (uint64_t)right - (uint64_t)left >= (uint64_t)error);
}

/* A violation is certain, also when a part of the check is missing. */
static void compare(CpOblResult *result, bool none_passes)
{
    const CpOblLimit *limit = &result->choice.limit;
    const CpOblMeasurement *m = &result->measured;
    if (m->absent) {
        result->state = CP_OBL_FAIL;
        result->reason = CP_OBL_REASON_ABSENT;
    } else if (!m->has_value && !(m->none_found && none_passes
                                  && has_text(m->note))) {
        result->reason = CP_OBL_REASON_NO_VALUE;
    } else if (m->has_value && limit->has_max
               && exceeds(m->high, limit->max, m->error)) {
        result->state = CP_OBL_FAIL;
        result->reason = CP_OBL_REASON_ABOVE_MAX;
    } else if (m->has_value && limit->has_min
               && exceeds(limit->min, m->low, m->error)) {
        result->state = CP_OBL_FAIL;
        result->reason = CP_OBL_REASON_BELOW_MIN;
    } else if (m->has_value
               && ((limit->has_max && !within(m->high, limit->max, m->error))
                   || (limit->has_min
                       && !within(limit->min, m->low, m->error)))) {
        result->reason = CP_OBL_REASON_UNDECIDED;
    } else if (m->incomplete || m->skipped > 0U) {
        result->reason = CP_OBL_REASON_INCOMPLETE;
    } else {
        result->state = CP_OBL_PASS;
    }
}

/* KiCad decides: its violation stands, also against a good native value, an
 * estimate or a check that did not run. */
static CpOblKicad kicad_verdict(const CpOblSet *set, const CpObligation *item,
                                const CpOblResult *result)
{
    const CpOblProof *proof = &result->measured.kicad;
    return proof->board_hash == result->board_hash
            && proof->basis == cp_obl_proof_basis(set, item, &result->choice)
        ? proof->verdict : CP_OBL_KICAD_NOT_RUN;
}

static void hash_number(uint64_t *hash, uint64_t value)
{
    unsigned char bytes[8];
    for (unsigned i = 0U; i < 8U; ++i) {
        bytes[i] = (unsigned char)((value >> (8U * i)) & 255U);
    }
    cp_hash_fnv1a_update(hash, bytes, sizeof bytes);
}

uint64_t cp_obl_board_hash(uint64_t board, uint64_t settings)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    hash_number(&hash, board);
    hash_number(&hash, settings);
    return hash == 0U ? 1U : hash;
}

/* No engineer can accept what nobody knows. */
bool cp_obl_objects_known(const CpOblSet *set, const CpObligation *item)
{
    for (size_t i = 0U; i < item->object_count; ++i) {
        if (cp_obl_object(set, item, i)->identity == 0U) {
            return false;
        }
    }
    return true;
}

/* The key has the rule and the objects. */
uint64_t cp_obl_basis(const CpOblSet *set, const CpObligation *item)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    hash_number(&hash, item->key);
    for (size_t i = 0U; i < item->object_count; ++i) {
        hash_number(&hash, cp_obl_object(set, item, i)->identity);
    }
    for (unsigned kind = 0U; kind < (unsigned)CP_OBL_INPUT_COUNT; ++kind) {
        const CpOblInput *input = cp_obl_input(set, item, (CpOblInputKind)kind);
        if (input != NULL) {
            hash_number(&hash, (uint64_t)kind);
            hash_number(&hash, (uint64_t)input->value);
        }
    }
    return hash;
}

uint64_t cp_obl_proof_basis(const CpOblSet *set, const CpObligation *item,
                            const CpOblChoice *choice)
{
    uint64_t hash = cp_obl_basis(set, item);
    hash_number(&hash, (uint64_t)choice->state);
    hash_number(&hash, choice->limit.has_min ? 1U : 0U);
    hash_number(&hash, (uint64_t)choice->limit.min);
    hash_number(&hash, choice->limit.has_max ? 1U : 0U);
    hash_number(&hash, (uint64_t)choice->limit.max);
    return hash;
}

/* A missing check can be waived, but not an old check or one of an object that
 * is not there. */
static bool can_waive(CpOblReason reason)
{
    return (bool)(reason != CP_OBL_REASON_OTHER_BOARD
                  && reason != CP_OBL_REASON_OTHER_BASIS
                  && reason != CP_OBL_REASON_OBJECT_MISSING);
}

/* If a part of the check is not there, a worse value is possible. An object that
 * is not there, an estimate and a value outside the model never give FAIL. */
static bool is_complete(const CpOblMeasurement *m)
{
    return (bool)(m->skipped == 0U && !m->incomplete);
}

static void apply_waiver(const CpOblSet *set, const CpObligation *item,
                         CpOblResult *result)
{
    const CpOblDecision *waiver = NULL;
    if (!proven_decision(set, item, CP_OBL_DECISION_WAIVE, &waiver)
        || waiver->board_hash != result->board_hash
        || waiver->profile_hash != result->profile_hash) {
        return;
    }
    bool covered = false;
    if (result->state == CP_OBL_FAIL && !is_complete(&result->measured)) {
        return;
    }
    if (result->reason == CP_OBL_REASON_ABSENT) {
        covered = waiver->accepts_absent;
    } else if (result->state == CP_OBL_FAIL
        && result->reason != CP_OBL_REASON_KICAD_VIOLATION) {
        const CpOblMeasurement *m = &result->measured;
        covered = (bool)(waiver->has_accepted && result->has_value
                         && within(waiver->accepted_low, m->low, m->error)
                         && within(m->high, waiver->accepted_high, m->error));
    } else if (result->state == CP_OBL_NOT_CHECKED) {
        covered = (bool)(!waiver->has_accepted && !waiver->accepts_absent
                         && can_waive(result->reason));
    }
    if (covered) {
        result->state = CP_OBL_WAIVED;
    }
}

/* A limit is approved when an engineer adopted the profile that has it, or
 * accepted the obligation that states it. */
static bool limit_approved(const CpOblSet *set, const CpObligation *item,
                           const CpLayoutProfile *profile,
                           const CpOblChoice *choice)
{
    const CpOblDecision *accept = NULL;
    bool accepted = proven_decision(set, item, CP_OBL_DECISION_ACCEPT, &accept);
    bool own = (bool)(cp_obl_choice_own(choice)
                      || item->withdrawn || item->input_count > 0U);
    if ((own && !accepted) || !cp_obl_objects_known(set, item)) {
        return false;
    }
    return (bool)(!cp_obl_choice_profile(choice)
                  || (profile != NULL && profile->unconfirmed == 0U
                      && cp_profile_adopted(profile, set)));
}

void cp_obl_judge(const CpOblSet *set, const CpObligation *item,
                  const CpLayoutProfile *profile, const CpOblBoardFacts *board,
                  const CpOblMeasurement *measured, uint64_t board_hash,
                  CpOblResult *result)
{
    const CpOblRule *rule = cp_obl_rule(item->rule);
    cp_zero_bytes(result, sizeof *result);
    result->number = item->number;
    result->change = set->change;
    /* No checker can measure what only a person can examine. */
    if (measured != NULL && item->rule != CP_OBL_GENERAL_PERSON_CHECK) {
        result->measured = *measured;
    }
    result->board_hash = board_hash;
    result->profile_hash = profile == NULL ? 0U : profile->hash;
    if (board != NULL && board->board_hash != board_hash) {
        board = NULL;
    }
    cp_obl_choose(set, item, profile, board, &result->choice);
    cp_obl_fit(rule, &result->choice, profile, board, &result->fit);
    result->advisory = (bool)!limit_approved(set, item, profile,
                                             &result->choice);
    result->kicad = kicad_verdict(set, item, result);
    result->reason = unchecked_reason(result,
        has_inputs(set, item, rule->inputs), cp_obl_basis(set, item));
    if (result->kicad == CP_OBL_KICAD_VIOLATED
        && result->reason != CP_OBL_REASON_OBJECT_MISSING) {
        result->state = CP_OBL_FAIL;
        result->reason = CP_OBL_REASON_KICAD_VIOLATION;
    } else if (result->reason == CP_OBL_REASON_NOT_APPLICABLE) {
        result->state = CP_OBL_NOT_APPLICABLE;
    } else if (result->reason == CP_OBL_REASON_NONE) {
        compare(result, rule->none_passes);
    }
    result->has_value = (bool)(result->measured.ran
        && result->measured.has_value && !result->measured.absent
        && result->measured.examined > 0U && !result->measured.not_applicable
        && result->measured.board_hash == board_hash
        && result->measured.basis == cp_obl_basis(set, item)
        && result->measured.error >= 0
        && result->measured.low <= result->measured.high);
    result->original = result->state;
    apply_waiver(set, item, result);
    /* A waiver of a missing check also covers the proof of KiCad. A waiver of a
     * value does not, because KiCad can find a violation. */
    result->kicad_missing = (bool)(rule->kicad
        && result->kicad != CP_OBL_KICAD_CLEAN
        && (result->state == CP_OBL_PASS
            || (result->state == CP_OBL_WAIVED
                && result->original == CP_OBL_FAIL)));
}
