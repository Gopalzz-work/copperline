#include "board_proof.h"
#include "text.h"

/* The checks that use the limits of each constraint type. */
static const struct {
    const char *type;
    const char *check;
} uses[] = {
    {"clearance", "clearance"}, {"physical_clearance", "clearance"},
    {"hole_clearance", "hole_clearance"},
    {"physical_hole_clearance", "hole_clearance"}, {"creepage", "creepage"},
    {"edge_clearance", "copper_edge_clearance"},
    {"hole_size", "drill_out_of_range"},
    {"hole_size", "microvia_drill_out_of_range"}, {"hole_to_hole", "hole_to_hole"},
    {"courtyard_clearance", "courtyards_overlap"},
    {"courtyard_clearance", "pth_inside_courtyard"},
    {"courtyard_clearance", "npth_inside_courtyard"},
    {"silk_clearance", "silk_over_copper"}, {"silk_clearance", "silk_edge_clearance"},
    {"silk_clearance", "silk_overlap"}, {"text_height", "text_height"},
    {"text_thickness", "text_thickness"}, {"track_width", "track_width"},
    {"track_angle", "track_angle"}, {"track_segment_length", "track_segment_length"},
    {"connection_width", "connection_width"}, {"annular_width", "annular_width"},
    {"via_diameter", "via_diameter"}, {"via_dangling", "via_dangling"},
    {"min_resolved_spokes", "starved_thermal"},
    {"solder_mask_sliver", "solder_mask_bridge"},
    {"bridged_mask", "solder_mask_bridge"}, {"length", "length_out_of_range"},
    {"skew", "skew_out_of_range"}, {"via_count", "too_many_vias"},
    {"diff_pair_gap", "diff_pair_gap_out_of_range"},
    {"diff_pair_uncoupled", "diff_pair_uncoupled_length_too_long"},
    {"disallow", "items_not_allowed"}, {"assertion", "assertion_failure"}
};

bool cp_proof_type_limits(const char *type, const char *check)
{
    bool found = false;
    for (size_t i = 0U; !found && i < sizeof uses / sizeof uses[0]; ++i) {
        found = (bool)(cp_text_is(type, uses[i].type)
                       && cp_text_is(check, uses[i].check));
    }
    return found;
}

bool cp_proof_zone_rules(const CpRulesFacts *facts, const CpProofCopyFacts *copy)
{
    bool found = false;
    for (size_t i = 0U; i < (size_t)CP_RULES_TYPES; ++i) {
        const char *name = cp_rules_type_name(i);
        found = (bool)(found || (facts->of_zones[i]
            && (cp_text_is(name, "physical_clearance")
                || (facts->weaker_of[i] && cp_text_is(name, "clearance")))));
    }
    return (bool)(found && copy->fills > 1U);
}

bool cp_proof_moved_rule(const CpRulesFacts *facts, const CpProofCopyFacts *copy,
                         size_t type)
{
    const char *name = cp_rules_type_name(type);
    const bool local = (bool)(copy->overrides > 0U
        && (cp_text_is(name, "clearance") || cp_text_is(name, "hole_clearance")));
    const bool moved = (bool)((facts->of_override[type] && copy->overrides > 0U)
                              || (facts->of_identity[type] && copy->fills > 0U));
    return (bool)(moved && (facts->weaker_of[type] || local));
}

bool cp_proof_class_priority(const CpProofProject *project,
                             const CpDrcReport *limits)
{
    return (bool)(cp_rules_classes_use(&project->classes) == CP_RULES_CLASSES_UNKNOWN
                  || (limits != NULL && limits->classes_fired));
}

bool cp_proof_profile_off(const CpDrcReport *report)
{
    return report->ignored[cp_drc_check_find(CP_PROOF_TUNING_CHECK)];
}

enum {
    /* The steps of a rule value in one nanometre. */
    RULE_STEPS = 1000000
};

/* The largest minimum of a constraint type, or INT64_MIN if no rule has it. A
 * value that Copperline cannot calculate counts as unknown. */
static int64_t largest_minimum(const CpRules *rules, const char *type, int64_t unknown)
{
    int64_t largest = INT64_MIN;
    for (size_t i = 0U; i < rules->constraint_count; ++i) {
        const CpRuleConstraint *c = &rules->constraints[i];
        if (cp_text_is(type, cp_rules_type_name(c->type))) {
            const int64_t value = c->min.known ? c->min.value : unknown;
            largest = value > largest ? value : largest;
        }
    }
    return largest;
}

/* KiCad looks for the board edge only in the largest edge clearance. A rule for
 * the silkscreen hides the limit of the board, and the copy that shows this
 * limit has no edge rule. */
bool cp_proof_silk_range(const CpRules *rules, const CpProofProject *project)
{
    const int64_t silk = largest_minimum(rules, "silk_clearance", INT64_MAX);
    const int64_t rule = largest_minimum(rules, "edge_clearance", INT64_MIN) / RULE_STEPS;
    const int64_t edge = rule > project->edge ? rule : project->edge;
    return (bool)(silk / RULE_STEPS > edge
                  || project->silk > (silk == INT64_MIN ? edge : project->edge));
}

bool cp_proof_uses_type(const CpRules *rules, const char *type)
{
    bool found = false;
    for (size_t i = 0U; !found && i < rules->constraint_count; ++i) {
        found = cp_text_is(type, cp_rules_type_name(rules->constraints[i].type));
    }
    return found;
}

/* KiCad looks for copper in two times the largest expansion of the solder mask,
 * plus the width of a web, or in the clearance if this is larger. The distance
 * that it must examine is the clearance plus the expansion of the object. */
bool cp_proof_mask_range(const CpRules *rules, const CpProofCopyFacts *copy,
                         const CpProofProject *project)
{
    const bool rule = cp_proof_uses_type(rules, "solder_mask_expansion");
    const int64_t least = rule ? 0 : copy->mask_expansion;
    return (bool)((rule || copy->mask_expansion > 0)
                  && project->mask > least + copy->mask_web);
}

/* Mark the checks of one constraint type. */
static void open_type(CpProofNeeds *needs, const char *type)
{
    for (size_t i = 0U; i < sizeof uses / sizeof uses[0]; ++i) {
        if (cp_text_is(type, uses[i].type)) {
            needs->open[cp_drc_check_find(uses[i].check)] = true;
        }
    }
}

/* Without the rules, each check that a rule can change is open. */
static void open_checks(CpProofNeeds *needs, bool all)
{
    for (size_t i = 0U; i < (size_t)CP_DRC_MAX_CHECKS; ++i) {
        const CpDrcCheck *check = cp_drc_check_at(i);
        needs->open[i] = (bool)(all && (check == NULL
                                        || check->rule != CP_DRC_RULE_NONE));
    }
}

/* KiCad stops only through vias at a rule area for vias, and only pads on a
 * copper layer at one for pads. */
size_t cp_proof_free_objects(const CpRules *rules, const CpProofCopyFacts *copy)
{
    const bool pads = (bool)(copy->pad_areas > 0U || cp_proof_uses_type(rules, "disallow"));
    return (copy->via_areas > 0U ? copy->partial_vias : 0U)
           + (pads ? copy->loose_holes : 0U);
}

/* Open the checks that do not examine an object of the board. */
static void open_gaps(CpProofNeeds *needs, const CpRules *rules,
                      const CpProofCopyFacts *copy)
{
    if (copy->pad_stacks + copy->open_holes > 0U) {
        open_type(needs, "annular_width");
    }
    if (copy->text_boxes > 0U) {
        open_type(needs, "clearance");
    }
    if (copy->hidden_rings > 0U) {
        open_type(needs, "edge_clearance");
    }
    if (copy->loose_holes > 0U) {
        open_type(needs, "hole_clearance");
    }
    if (cp_proof_free_objects(rules, copy) > 0U) {
        open_type(needs, "disallow");
    }
}

CpProofNeeds cp_proof_needs(const CpRules *rules, const CpRulesFacts *facts,
                            const CpProofCopyFacts *copy,
                            const CpProofProject *project)
{
    const bool overrides = (bool)(copy->overrides > 0U);
    CpProofNeeds needs;
    needs.tuning_profile = project->tuning_profile;
    needs.limits = (bool)(rules->understood
        && (cp_rules_classes_use(&project->classes) == CP_RULES_CLASSES_TEST
            || facts->limits || facts->weaker || overrides || copy->fills > 1U));
    needs.strictest = (bool)(rules->understood
        && (facts->weaker || (facts->limits && (overrides || copy->fills > 1U))));
    open_checks(&needs, (bool)!rules->understood);
    for (size_t i = 0U; i < (size_t)CP_RULES_TYPES; ++i) {
        if (facts->unordered[i] || cp_proof_moved_rule(facts, copy, i)) {
            open_type(&needs, cp_rules_type_name(i));
        }
    }
    if (project->zero_clearance || copy->other_fills > 0U
        || cp_proof_zone_rules(facts, copy)) {
        open_type(&needs, "clearance");
    }
    if (cp_proof_class_priority(project, NULL)) {
        open_type(&needs, "clearance");
        open_type(&needs, "via_diameter");
        open_type(&needs, "track_width");
        open_type(&needs, CP_PROOF_PAIR_GAP);
    }
    if (project->small_microvia && copy->microvias > 0U) {
        open_type(&needs, "via_diameter");
    }
    open_gaps(&needs, rules, copy);
    if (cp_proof_silk_range(rules, project)) {
        open_type(&needs, "silk_clearance");
    }
    if (cp_proof_mask_range(rules, copy, project)) {
        open_type(&needs, "bridged_mask");
    }
    if (project->edge_off) {
        open_type(&needs, "edge_clearance");
    }
    if (project->silk_off) {
        open_type(&needs, "silk_clearance");
    }
    if (project->pair_profile) {
        open_type(&needs, CP_PROOF_PAIR_GAP);
    }
    return needs;
}

CpProofObjects cp_proof_objects(const CpBoardInfo *info,
                                const CpProofCopyFacts *copy)
{
    CpProofObjects objects = {0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U};
    const size_t count = info->format == NULL ? 0U : info->format->count_total;
    for (size_t i = 0U; i < count; ++i) {
        const char *name = info->format->count_names[i];
        size_t *target = &objects.others;
        if (cp_text_is(name, "segment") || cp_text_is(name, "arc")) {
            target = &objects.tracks;
        } else if (cp_text_is(name, "via")) {
            target = &objects.vias;
        } else if (cp_text_is(name, "pad")) {
            target = &objects.pads;
        } else if (cp_text_is(name, "zone")) {
            target = &objects.zones;
        } else if (cp_text_is(name, "footprint")) {
            target = &objects.footprints;
        }
        *target += info->counts[i];
    }
    objects.holes = objects.vias + copy->plain_holes + copy->plated_holes;
    objects.plated = objects.vias + copy->plated_holes;
    objects.copper_pads = copy->copper_pads;
    objects.fills = copy->fills + copy->other_fills;
    return objects;
}
