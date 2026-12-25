#include "board_proof.h"
#include "text.h"

/* The verdict is correct also when the list of problems is full. */
static void add_values(CpProofResult *result, CpProofCode code,
                       CpProofVerdict verdict, const char *subject,
                       size_t count, size_t limit) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (verdict > result->verdict) {
        result->verdict = verdict;
    }
    if (result->problem_count == (size_t)CP_PROOF_MAX_PROBLEMS) {
        return;
    }
    CpProofProblem *problem = &result->problems[result->problem_count];
    problem->code = code;
    problem->verdict = verdict;
    problem->subject = subject;
    problem->count = count;
    problem->limit = limit;
    result->problem_count++;
}

static void add_problem(CpProofResult *result, CpProofCode code,
                        CpProofVerdict verdict, const char *subject)
{
    add_values(result, code, verdict, subject, 0U, 0U);
}

static void add_count(CpProofResult *result, CpProofCode code,
                      CpProofVerdict verdict, const char *subject, size_t count) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (count > 0U) {
        add_values(result, code, verdict, subject, count, 0U);
    }
}

/* Whole board */

static bool list_cut(const CpDrcReport *report, const char *key)
{
    return cp_drc_cut(report, cp_drc_check_find(key));
}

/* A profile for pairs is a gap rule for each layer. */
static void judge_order(const CpProofInput *input, CpProofResult *result)
{
    for (size_t i = 0U; i < (size_t)CP_RULES_TYPES; ++i) {
        const char *name = cp_rules_type_name(i);
        if (input->facts->unordered[i]
            || cp_proof_moved_rule(input->facts, input->copy, i)
            || (input->project.pair_profile && cp_text_is(name, CP_PROOF_PAIR_GAP))
            || (cp_text_is(name, "silk_clearance")
                && cp_proof_silk_range(input->rules, &input->project))) {
            add_problem(result, CP_PROOF_RULE_ORDER, CP_PROOF_NOT_CHECKED, name);
        }
    }
}

static void judge_rules(const CpProofInput *input, CpProofResult *result)
{
    const CpProofReports *reports = &input->reports;
    if (!reports->saved->rule_fired) {
        /* A cut or an ignored list possibly does not show the canary. Each of
         * the two is a problem of its own. */
        if (!list_cut(reports->saved, "assertion_failure")
            && !reports->saved->ignored[cp_drc_check_find("assertion_failure")]) {
            add_problem(result, CP_PROOF_RULES_NOT_LOADED, CP_PROOF_FAIL,
                        input->rules_name);
        }
        return;
    }
    if (!input->rules->understood) {
        add_values(result, CP_PROOF_RULES_NOT_UNDERSTOOD, CP_PROOF_NOT_CHECKED,
                   input->rules_name, input->rules->problem_line, 0U);
    }
    judge_order(input, result);
    if ((reports->needs.limits && reports->limits == NULL)
        || (reports->needs.strictest && reports->strictest == NULL)) {
        add_problem(result, CP_PROOF_STRICTER_NOT_RUN, CP_PROOF_NOT_CHECKED, "");
    }
    if ((reports->limits != NULL && !reports->limits->rule_fired)
        || (reports->strictest != NULL && !reports->strictest->rule_fired)) {
        add_problem(result, CP_PROOF_STRICTER_NOT_LOADED, CP_PROOF_NOT_CHECKED, "");
    }
}

/* A rule area and a zone without a filled area have no copper. */
static bool has_copper(const CpProofObjects *objects)
{
    return (bool)(objects->tracks + objects->vias + objects->copper_pads
                  + objects->fills > 0U);
}

/* Objects that KiCad does not examine in one check. */
static void judge_gaps(const CpProofInput *input, CpProofResult *result)
{
    const CpProofCopyFacts *copy = input->copy;
    const struct {
        const char *check;
        size_t count;
    } gaps[] = {
        {"annular_width", copy->pad_stacks + copy->open_holes},
        {"clearance", copy->text_boxes},
        {"copper_edge_clearance", copy->hidden_rings},
        {"hole_clearance", copy->loose_holes},
        {"items_not_allowed", cp_proof_free_objects(input->rules, copy)}};
    for (size_t i = 0U; i < sizeof gaps / sizeof gaps[0]; ++i) {
        add_count(result, CP_PROOF_NOT_EXAMINED, CP_PROOF_NOT_CHECKED, gaps[i].check,
                  gaps[i].count);
    }
}

/* Texts that can have another content or shape for the project itself. */
static void judge_texts(const CpProofInput *input, CpProofResult *result)
{
    const char *name = "";
    const size_t variables = input->variables == NULL
        ? 0U : cp_proof_variables_undefined(input->variables, &name);
    if (input->copy->place_texts > 0U || input->project.place_text) {
        add_values(result, CP_PROOF_PLACE_TEXT, CP_PROOF_NOT_CHECKED,
                   input->board_name, input->copy->place_texts, 0U);
    }
    add_count(result, CP_PROOF_FONT_TEXT, CP_PROOF_NOT_CHECKED, input->board_name,
              input->copy->font_texts);
    add_count(result, CP_PROOF_VARIANT_TEXT, CP_PROOF_NOT_CHECKED, input->board_name,
              input->copy->variant_texts);
    add_count(result, CP_PROOF_ENVIRONMENT_VARIABLE, CP_PROOF_NOT_CHECKED, name,
              variables);
}

static void judge_board(const CpProofInput *input, CpProofResult *result)
{
    judge_texts(input, result);
    if (!has_copper(&input->objects)) {
        add_problem(result, CP_PROOF_NOTHING_TO_CHECK, CP_PROOF_NOT_CHECKED,
                    input->board_name);
    }
    if (!input->reports.saved->parity_fired
        && !list_cut(input->reports.saved, "extra_footprint")) {
        add_problem(result, CP_PROOF_PARITY_NOT_RUN, CP_PROOF_NOT_CHECKED, "");
    }
    add_count(result, CP_PROOF_FILLS_NOT_COPIED, CP_PROOF_NOT_CHECKED, "",
              input->copy->other_fills);
    judge_gaps(input, result);
    if (cp_proof_mask_range(input->rules, input->copy, &input->project)) {
        add_problem(result, CP_PROOF_NOT_EXAMINED, CP_PROOF_NOT_CHECKED, "solder_mask_bridge");
    }
    /* The copy of a filled area is not a zone for a rule condition. */
    if (cp_proof_zone_rules(input->facts, input->copy)) {
        add_problem(result, CP_PROOF_ZONE_RULES, CP_PROOF_NOT_CHECKED,
                    input->rules_name);
    }
    if (input->project.zero_clearance) {
        add_problem(result, CP_PROOF_ZERO_CLEARANCE, CP_PROOF_NOT_CHECKED,
                    "clearance");
    }
    if (cp_proof_class_priority(&input->project, input->reports.limits)) {
        add_problem(result, CP_PROOF_CLASS_PRIORITY, CP_PROOF_NOT_CHECKED, "clearance");
    }
    if (input->reports.limits != NULL && input->reports.limits->pairs_fired) {
        add_problem(result, CP_PROOF_PAIR_CLEARANCE, CP_PROOF_NOT_CHECKED, "clearance");
    }
    if (input->project.small_microvia && input->copy->microvias > 0U) {
        add_problem(result, CP_PROOF_MICROVIA_SIZE, CP_PROOF_NOT_CHECKED,
                    "via_diameter");
    }
    if (input->project.edge_off) {
        add_problem(result, CP_PROOF_NEGATIVE_CLEARANCE, CP_PROOF_NOT_CHECKED,
                    "copper_edge_clearance");
    }
    if (input->project.silk_off) {
        add_problem(result, CP_PROOF_NEGATIVE_CLEARANCE, CP_PROOF_NOT_CHECKED,
                    "silk_clearance");
    }
    if (input->project.tuning_profile && cp_proof_profile_off(input->reports.saved)) {
        add_problem(result, CP_PROOF_TUNING_PROFILE, CP_PROOF_NOT_CHECKED,
                    CP_PROOF_TUNING_CHECK);
    }
}

/* One check */

typedef struct {
    size_t blocking;
    size_t excluded;
    size_t hidden;
    size_t warnings;
} Counts;

static void count_findings(const CpProofList *list, Counts counts[CP_DRC_MAX_CHECKS])
{
    static const Counts none = {0U, 0U, 0U, 0U};
    for (size_t i = 0U; i < (size_t)CP_DRC_MAX_CHECKS; ++i) {
        counts[i] = none;
    }
    for (size_t i = 0U; i < list->count; ++i) {
        const CpProofFinding *item = &list->items[i];
        Counts *count = &counts[item->finding->check];
        if (!cp_drc_blocks(item->finding)) {
            count->warnings++;
        } else if (item->hidden) {
            count->hidden++;
        } else if (item->finding->excluded) {
            count->excluded++;
        } else {
            count->blocking++;
        }
    }
}

static bool has_objects(const CpProofObjects *objects, unsigned use)
{
    const unsigned copper = CP_DRC_OBJ_TRACK | CP_DRC_OBJ_VIA | CP_DRC_OBJ_PAD
                            | CP_DRC_OBJ_ZONE;
    const size_t counts[] = {objects->tracks, objects->vias, objects->pads,
                             objects->fills, objects->footprints,
                             objects->others, objects->holes, objects->plated};
    if (use == copper) {
        return has_copper(objects);
    }
    bool found = false;
    for (unsigned i = 0U; i < 8U; ++i) {
        found = (bool)(found || ((use & (1U << i)) != 0U && counts[i] > 0U));
    }
    return found;
}

/* A rule area can also forbid objects, and it is a zone. */
static bool has_rule(const CpProofInput *input, const CpDrcCheck *check)
{
    return (bool)(check == NULL || check->constraint == NULL
                  || (input->objects.zones > 0U
                      && cp_text_is(check->constraint, "disallow"))
                  || cp_proof_uses_type(input->rules, check->constraint));
}

/* The length of the longest cut list of all reports, or 0. */
static size_t cut_length(const CpProofReports *reports, size_t check)
{
    const CpDrcReport *const all[] = {reports->saved, reports->limits,
                                      reports->strictest};
    size_t length = 0U;
    for (size_t i = 0U; i < 3U; ++i) {
        if (all[i] != NULL && (i == 0U || check < cp_drc_check_count())
            && cp_drc_cut(all[i], check) && all[i]->listed[check] > length) {
            length = all[i]->listed[check];
        }
    }
    return length;
}

/* True if the board has objects, or the rules have thermal values, that KiCad
 * does not examine in this check. Many usual boards have them, so this is not a
 * problem of the board. */
static bool with_gap(const CpProofInput *input, const char *key)
{
    const CpProofCopyFacts *copy = input->copy;
    if (cp_text_is(key, "hole_to_hole") || cp_text_is(key, "holes_co_located")) {
        return (bool)(copy->slots > 0U || copy->apart_vias);
    }
    /* KiCad can read 30 degrees at a T junction as 60 degrees. */
    if (cp_text_is(key, "track_angle")) {
        return true;
    }
    if (cp_text_is(key, "starved_thermal")) {
        return (bool)(input->objects.fills > 0U
                      && (cp_proof_uses_type(input->rules, "thermal_relief_gap")
                          || cp_proof_uses_type(input->rules, "thermal_spoke_width")));
    }
    if (copy->no_courtyard == 0U) {
        return false;
    }
    if (cp_text_is(key, "items_not_allowed")) {
        return (bool)(copy->part_areas > 0U || cp_proof_uses_type(input->rules, "disallow"));
    }
    return (bool)(cp_text_is(key, "courtyards_overlap")
                  || cp_text_is(key, "pth_inside_courtyard")
                  || cp_text_is(key, "npth_inside_courtyard"));
}

static bool has_findings(const Counts *count)
{
    return (bool)(count->blocking + count->excluded + count->hidden
                  + count->warnings > 0U);
}

/* open: KiCad did not compare each footprint with its library. */
static CpProofExtent extent_of(const CpProofInput *input, size_t check,
                               const Counts *count, bool open)
{
    const CpDrcCheck *known = cp_drc_check_at(check);
    const char *key = cp_drc_key(input->reports.saved, check);
    if (input->reports.saved->ignored[check]) {
        return CP_PROOF_EXTENT_IGNORED;
    }
    if (cut_length(&input->reports, check) > 0U) {
        return CP_PROOF_EXTENT_CUT;
    }
    if (!input->rules->understood || !cp_proof_complete(&input->reports, key)) {
        return CP_PROOF_EXTENT_NOT_PROVEN;
    }
    if (known == NULL) {
        return CP_PROOF_EXTENT_NEW_CHECK;
    }
    if (!has_rule(input, known)) {
        /* A finding shows that something else started the check. */
        return has_findings(count) ? CP_PROOF_EXTENT_SILENT : CP_PROOF_EXTENT_NO_RULE;
    }
    if (open && cp_text_is(key, "lib_footprint_mismatch")) {
        return CP_PROOF_EXTENT_LIBRARY;
    }
    if (with_gap(input, key)) {
        return CP_PROOF_EXTENT_LEFT_OUT;
    }
    if (known->objects == 0U) {
        return CP_PROOF_EXTENT_SILENT;
    }
    if (has_objects(&input->objects, known->objects)) {
        return CP_PROOF_EXTENT_ALL;
    }
    return has_findings(count) ? CP_PROOF_EXTENT_SILENT : CP_PROOF_EXTENT_NO_OBJECTS;
}

/* A finding is stronger than a part that was not examined. */
static CpProofCheckState state_of(const CpDrcReport *saved, size_t check,
                                  const Counts *count, CpProofExtent extent)
{
    if (extent == CP_PROOF_EXTENT_IGNORED) {
        return CP_PROOF_CHECK_IGNORED;
    }
    /* A cut list is not a result, also if it has violations. */
    if (cp_drc_cut(saved, check)) {
        return CP_PROOF_CHECK_NOT_CHECKED;
    }
    if (count->blocking + count->excluded + count->hidden > 0U) {
        return CP_PROOF_CHECK_FAILED;
    }
    if (extent == CP_PROOF_EXTENT_CUT || extent == CP_PROOF_EXTENT_NOT_PROVEN) {
        return CP_PROOF_CHECK_NOT_CHECKED;
    }
    if (count->warnings > 0U) {
        return CP_PROOF_CHECK_WARNED;
    }
    if (extent == CP_PROOF_EXTENT_NO_RULE) {
        return CP_PROOF_CHECK_NO_RULE;
    }
    if (extent == CP_PROOF_EXTENT_NO_OBJECTS) {
        return CP_PROOF_CHECK_NO_OBJECTS;
    }
    return extent == CP_PROOF_EXTENT_ALL ? CP_PROOF_CHECK_PASSED
                                         : CP_PROOF_CHECK_UNPROVEN;
}

static void judge_check(const CpProofInput *input, size_t check,
                        const Counts *count, CpProofResult *result)
{
    const char *key = cp_drc_key(input->reports.saved, check);
    const size_t cut = cut_length(&input->reports, check);
    if (input->reports.saved->ignored[check] && cp_drc_mandatory(check)) {
        add_problem(result, CP_PROOF_MANDATORY_IGNORED, CP_PROOF_FAIL, key);
    }
    /* With a cut list the counts are not known, and a finding that only the
     * stricter check shows is possibly not a hidden one. */
    if (!cp_drc_cut(input->reports.saved, check)) {
        add_count(result, CP_PROOF_VIOLATIONS, CP_PROOF_FAIL, key, count->blocking);
        add_count(result, CP_PROOF_HIDDEN, CP_PROOF_FAIL, key, count->hidden);
    }
    add_count(result, CP_PROOF_EXCLUDED, CP_PROOF_FAIL, key, count->excluded);
    if (cut > 0U) {
        add_values(result, CP_PROOF_LIST_CUT, CP_PROOF_NOT_CHECKED, key, cut,
                   cp_drc_limit(check));
    }
}

/* What each report shows about each check */

CpProofExtent cp_proof_extent(const CpProofResult *result, const char *key)
{
    CpProofExtent extent = CP_PROOF_EXTENT_UNKNOWN;
    for (size_t i = 0U; i < result->examined_count; ++i) {
        if (cp_text_is(result->examined[i].key, key)) {
            extent = result->examined[i].extent;
        }
    }
    return extent;
}

bool cp_proof_extent_full(CpProofExtent extent)
{
    return (bool)(extent == CP_PROOF_EXTENT_ALL
                  || extent == CP_PROOF_EXTENT_NO_OBJECTS
                  || extent == CP_PROOF_EXTENT_NO_RULE);
}

bool cp_proof_explained(const CpProofResult *result, const CpProofProblem *problem)
{
    /* The subject of these codes is not a check. Each of them is a gap in this
     * check. */
    static const struct {
        CpProofCode code;
        const char *check;
    } others[] = {{CP_PROOF_RULES_NOT_LOADED, "clearance"},
                  {CP_PROOF_RULES_NOT_UNDERSTOOD, "clearance"},
                  {CP_PROOF_STRICTER_NOT_RUN, "clearance"},
                  {CP_PROOF_STRICTER_NOT_LOADED, "clearance"},
                  {CP_PROOF_FILLS_NOT_COPIED, "clearance"},
                  {CP_PROOF_ZONE_RULES, "clearance"},
                  {CP_PROOF_PARITY_NOT_RUN, "extra_footprint"}};
    const char *subject = problem->subject;
    for (size_t i = 0U; i < sizeof others / sizeof others[0]; ++i) {
        subject = others[i].code == problem->code ? others[i].check : subject;
    }
    bool found = false;
    for (size_t i = 0U; !found && i < result->examined_count; ++i) {
        const CpProofExamined *item = &result->examined[i];
        found = (bool)(!cp_proof_extent_full(item->extent)
                       && (cp_text_is(item->key, subject)
                           || cp_proof_type_limits(subject, item->key)));
    }
    return found;
}

static void add_examined(CpProofResult *result, const char *key,
                         CpProofExtent extent)
{
    if (result->examined_count < (size_t)CP_PROOF_MAX_CHECKS) {
        CpProofExamined *item = &result->examined[result->examined_count];
        item->key = key;
        item->extent = extent;
        result->examined_count++;
    }
}

/* The judge knows which checks a rule can change. It cannot know this for a
 * new check, also if only a stricter report has it. */
static void judge_new_checks(const CpDrcReport *report, CpProofResult *result)
{
    if (report == NULL || report->new_count == 0U) {
        return;
    }
    add_problem(result, CP_PROOF_UNKNOWN_CHECK, CP_PROOF_NOT_CHECKED,
                report->new_keys[0]);
    for (size_t i = 0U; i < report->new_count; ++i) {
        if (cp_proof_extent(result, report->new_keys[i]) == CP_PROOF_EXTENT_UNKNOWN) {
            add_examined(result, report->new_keys[i], CP_PROOF_EXTENT_NEW_CHECK);
        }
    }
}

/* KiCad compares a footprint with its library only if it finds the library. */
static bool library_open(const CpProofInput *input,
                         const Counts counts[CP_DRC_MAX_CHECKS])
{
    const size_t check = cp_drc_check_find("lib_footprint_issues");
    const Counts *found = &counts[check];
    return (bool)(input->reports.saved->ignored[check]
                  || found->warnings + found->blocking + found->excluded > 0U);
}

static void judge_states(const CpProofInput *input,
                         const Counts counts[CP_DRC_MAX_CHECKS],
                         CpProofResult *result)
{
    const bool open = library_open(input, counts);
    result->examined_count = 0U;
    for (size_t i = 0U; i < result->check_count; ++i) {
        const CpProofExtent extent = extent_of(input, i, &counts[i], open);
        result->states[i] = state_of(input->reports.saved, i, &counts[i], extent);
        add_examined(result, cp_drc_key(input->reports.saved, i), extent);
    }
    if (input->project.library_error && open) {
        add_problem(result, CP_PROOF_LIBRARY_MISSING, CP_PROOF_NOT_CHECKED,
                    "lib_footprint_mismatch");
    }
    judge_new_checks(input->reports.saved, result);
    judge_new_checks(input->reports.limits, result);
    judge_new_checks(input->reports.strictest, result);
}

void cp_proof_judge(const CpProofInput *input, CpProofResult *result)
{
    Counts counts[CP_DRC_MAX_CHECKS];
    result->verdict = CP_PROOF_PASS;
    result->problem_count = 0U;
    result->check_count = cp_drc_check_count() + input->reports.saved->new_count;
    cp_proof_collect(&input->reports, &result->findings, result);
    judge_rules(input, result);
    judge_board(input, result);
    count_findings(&result->findings, counts);
    for (size_t i = 0U; i < result->check_count; ++i) {
        judge_check(input, i, &counts[i], result);
    }
    judge_states(input, counts, result);
    cp_proof_compare(input, result);
}
