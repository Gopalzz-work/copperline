#include "board_drc.h"
#include "text.h"

enum {
    COPPER = CP_DRC_OBJ_TRACK | CP_DRC_OBJ_VIA | CP_DRC_OBJ_PAD | CP_DRC_OBJ_ZONE,
    HOLES = CP_DRC_OBJ_HOLE,
    PADSTACKS = CP_DRC_OBJ_VIA | CP_DRC_OBJ_PAD,
    PARTS = CP_DRC_OBJ_FOOTPRINT,
    ANY = (unsigned)COPPER | (unsigned)PARTS | (unsigned)CP_DRC_OBJ_OTHER
};

/* The checks of KiCad. A check is mandatory when KiCad gives it the severity
 * "error" by default, or when it compares the board with the schematic. The
 * columns are: key, objects, long list, mandatory, use of custom rules,
 * comparison with the schematic, necessary constraint. The use of custom rules
 * comes from the KiCad source. KiCad reports crossing tracks and holes in a
 * courtyard only if the clearance rule permits it. */
static const CpDrcCheck checks[] = {
    {"unconnected_items", COPPER, true, true, CP_DRC_RULE_NONE, false, NULL},
    {"shorting_items", COPPER, false, true, CP_DRC_RULE_LIMIT, false, NULL},
    {"items_not_allowed", ANY, false, true, CP_DRC_RULE_SEVERITY, false, "disallow"},
    {"text_on_edge_cuts", ANY, false, true, CP_DRC_RULE_NONE, false, NULL},
    {"clearance", COPPER, true, true, CP_DRC_RULE_LIMIT, false, NULL},
    {"creepage", COPPER, false, true, CP_DRC_RULE_LIMIT, false, "creepage"},
    {"tracks_crossing", CP_DRC_OBJ_TRACK, false, true, CP_DRC_RULE_LIMIT, false, NULL},
    {"copper_edge_clearance", COPPER, false, true, CP_DRC_RULE_LIMIT, false, NULL},
    {"zones_intersect", CP_DRC_OBJ_ZONE, false, true, CP_DRC_RULE_NONE, false, NULL},
    {"isolated_copper", CP_DRC_OBJ_ZONE, false, false, CP_DRC_RULE_NONE, false, NULL},
    {"starved_thermal", CP_DRC_OBJ_ZONE, false, true, CP_DRC_RULE_LIMIT, false, NULL},
    {"via_dangling", CP_DRC_OBJ_VIA, false, false, CP_DRC_RULE_LIMIT, false, NULL},
    {"track_dangling", CP_DRC_OBJ_TRACK, false, false, CP_DRC_RULE_NONE, false, NULL},
    {"hole_clearance", HOLES, false, true, CP_DRC_RULE_LIMIT, false, NULL},
    {"hole_to_hole", HOLES, false, false, CP_DRC_RULE_LIMIT, false, NULL},
    {"holes_co_located", HOLES, false, false, CP_DRC_RULE_NONE, false, NULL},
    {"connection_width", 0U, false, false, CP_DRC_RULE_LIMIT, false, NULL},
    {"track_width", CP_DRC_OBJ_TRACK, false, true, CP_DRC_RULE_LIMIT, false, NULL},
    {"track_angle", CP_DRC_OBJ_TRACK, false, true,
     CP_DRC_RULE_LIMIT, false, "track_angle"},
    {"track_segment_length", CP_DRC_OBJ_TRACK, false, true,
     CP_DRC_RULE_LIMIT, false, "track_segment_length"},
    {"annular_width", CP_DRC_OBJ_PLATED, false, true, CP_DRC_RULE_LIMIT, false, NULL},
    {"drill_out_of_range", HOLES, false, true, CP_DRC_RULE_LIMIT, false, NULL},
    {"via_diameter", CP_DRC_OBJ_VIA, false, true, CP_DRC_RULE_LIMIT, false, NULL},
    {"padstack", PADSTACKS, false, false, CP_DRC_RULE_NONE, false, NULL},
    {"padstack_invalid", PADSTACKS, false, true, CP_DRC_RULE_NONE, false, NULL},
    {"microvia_drill_out_of_range", 0U, false, true,
     CP_DRC_RULE_LIMIT, false, NULL},
    {"courtyards_overlap", PARTS, false, true, CP_DRC_RULE_LIMIT, false, NULL},
    {"missing_courtyard", PARTS, false, false, CP_DRC_RULE_NONE, false, NULL},
    {"malformed_courtyard", PARTS, false, true, CP_DRC_RULE_NONE, false, NULL},
    {"pth_inside_courtyard", PARTS, false, true, CP_DRC_RULE_LIMIT, false, NULL},
    {"npth_inside_courtyard", PARTS, false, true, CP_DRC_RULE_LIMIT, false, NULL},
    {"item_on_disabled_layer", ANY, false, true, CP_DRC_RULE_NONE, false, NULL},
    {"invalid_outline", ANY, false, true, CP_DRC_RULE_NONE, false, NULL},
    {"duplicate_footprints", PARTS, false, true, CP_DRC_RULE_NONE, true, NULL},
    {"missing_footprint", PARTS, false, true, CP_DRC_RULE_NONE, true, NULL},
    {"extra_footprint", PARTS, false, true, CP_DRC_RULE_NONE, true, NULL},
    {"net_conflict", CP_DRC_OBJ_PAD, false, true, CP_DRC_RULE_NONE, true, NULL},
    {"footprint_symbol_mismatch", PARTS, false, true, CP_DRC_RULE_NONE, true, NULL},
    {"footprint_filters_mismatch", PARTS, false, false, CP_DRC_RULE_NONE, true, NULL},
    {"footprint_symbol_field_mismatch", PARTS, false, false,
     CP_DRC_RULE_NONE, true, NULL},
    {"lib_footprint_issues", PARTS, false, false, CP_DRC_RULE_NONE, false, NULL},
    {"lib_footprint_mismatch", 0U, false, false, CP_DRC_RULE_NONE, false, NULL},
    {"unresolved_variable", 0U, false, true, CP_DRC_RULE_NONE, false, NULL},
    {"assertion_failure", ANY, false, true, CP_DRC_RULE_SEVERITY, false, "assertion"},
    {"generic_warning", 0U, false, false, CP_DRC_RULE_NONE, false, NULL},
    {"generic_error", 0U, false, true, CP_DRC_RULE_NONE, false, NULL},
    {"copper_sliver", COPPER, false, false, CP_DRC_RULE_NONE, false, NULL},
    {"solder_mask_bridge", COPPER, false, true, CP_DRC_RULE_LIMIT, false, NULL},
    {"silk_over_copper", 0U, false, false, CP_DRC_RULE_LIMIT, false, NULL},
    {"silk_edge_clearance", 0U, false, false, CP_DRC_RULE_LIMIT, false, NULL},
    {"silk_overlap", 0U, false, false, CP_DRC_RULE_LIMIT, false, NULL},
    {"text_height", 0U, false, false, CP_DRC_RULE_LIMIT, false, NULL},
    {"text_thickness", 0U, false, false, CP_DRC_RULE_LIMIT, false, NULL},
    {"length_out_of_range", 0U, false, true, CP_DRC_RULE_LIMIT, false, "length"},
    {"skew_out_of_range", 0U, false, true, CP_DRC_RULE_LIMIT, false, "skew"},
    {"too_many_vias", 0U, false, true, CP_DRC_RULE_LIMIT, false, "via_count"},
    {"diff_pair_gap_out_of_range", 0U, false, true,
     CP_DRC_RULE_LIMIT, false, NULL},
    {"diff_pair_uncoupled_length_too_long", 0U, false, true,
     CP_DRC_RULE_LIMIT, false, "diff_pair_uncoupled"},
    {"footprint", PARTS, false, true, CP_DRC_RULE_NONE, false, NULL},
    {"footprint_type_mismatch", PARTS, false, false, CP_DRC_RULE_NONE, false, NULL},
    {"through_hole_pad_without_hole", CP_DRC_OBJ_PAD, false, true,
     CP_DRC_RULE_NONE, false, NULL},
    {"mirrored_text_on_front_layer", 0U, false, false, CP_DRC_RULE_NONE, false, NULL},
    {"nonmirrored_text_on_back_layer", 0U, false, false,
     CP_DRC_RULE_NONE, false, NULL},
    {"missing_tuning_profile", 0U, false, false, CP_DRC_RULE_NONE, false, NULL},
    {"tuning_profile_track_geometries", COPPER, false, false,
     CP_DRC_RULE_NONE, false, NULL},
    {"track_on_post_machined_layer", 0U, false, true,
     CP_DRC_RULE_NONE, false, NULL},
    {"track_not_centered_on_via", CP_DRC_OBJ_TRACK, false, false,
     CP_DRC_RULE_NONE, false, NULL}
};

enum { CHECK_COUNT = sizeof checks / sizeof checks[0] };

_Static_assert((size_t)CHECK_COUNT + (size_t)CP_DRC_MAX_NEW_CHECKS
                   <= (size_t)CP_DRC_MAX_CHECKS,
               "each check needs a place in the report");

size_t cp_drc_check_count(void)
{
    return (size_t)CHECK_COUNT;
}

const CpDrcCheck *cp_drc_check_at(size_t index)
{
    return index < (size_t)CHECK_COUNT ? &checks[index] : NULL;
}

size_t cp_drc_check_find(const char *key)
{
    size_t index = 0U;
    while (index < (size_t)CHECK_COUNT && !cp_text_is(key, checks[index].key)) {
        index++;
    }
    return index;
}

size_t cp_drc_limit(size_t check)
{
    return check < (size_t)CHECK_COUNT && checks[check].long_list
        ? (size_t)CP_DRC_LONG_LIMIT : (size_t)CP_DRC_LIMIT;
}

bool cp_drc_mandatory(size_t check)
{
    return (bool)(check >= (size_t)CHECK_COUNT || checks[check].mandatory);
}
