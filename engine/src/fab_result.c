#include "fab_result.h"
#include "text.h"

typedef struct {
    const char *name;
    const char *message;
    const char *next;
} Word;

static const char *const check_names[CP_FAB_CHECK_COUNT] = {
    "files", "record", "layers", "export", "drill", "connections", "copper",
    "outline", "openings", "placement", "rotation", "bom", "test_access", "kicad_proof",
    "board_length", "board_width", "board_thickness", "track_width", "clearance",
    "hole_size", "npth_hole_size", "slot_width", "npth_slot_width",
    "via_diameter", "annular_width", "via_annular_width", "hole_to_hole",
    "via_hole_to_hole", "hole_clearance", "via_hole_clearance",
    "npth_hole_clearance", "inner_hole_clearance", "inner_via_hole_clearance",
    "edge_clearance", "silk_line_width", "silk_clearance",
    "plated_hole_tolerance", "npth_hole_tolerance"};

static const char export_again[] =
    "Export the complete package again from the approved board.";
static const char change_board[] =
    "Change the board, or use a profile of a process that can make it.";

/* docs/fabrication-check.md has the same table. */
static const Word words[CP_FAB_CODE_COUNT] = {
    {"", "", ""},
    {"missing_file", "The package does not have this file.", export_again},
    {"duplicate_file", "Two files of the package have the same function.",
     "Remove the old file, or export the package to an empty directory."},
    {"unexpected_file", "The file is not a part of a fabrication package.",
     "Remove the file, or export the package to an empty directory."},
    {"unreadable_file", "The file cannot be read completely.", export_again},
    {"hash_mismatch", "The file is not the one in the package record.", export_again},
    {"not_in_record", "The package record does not list this file.",
     "Remove the file, or export the package to an empty directory."},
    {"board_changed", "The package record is for other bytes of the board.",
     export_again},
    {"job_mismatch", "The file and the Gerber job file do not agree.", export_again},
    {"layer_order", "The copper layers are not a complete sequence from top to bottom.",
     export_again},
    {"other_export", "The file comes from another project or revision, or it uses another origin.",
     export_again},
    {"hole_missing", "No drill file has this hole of the netlist or the board.", export_again},
    {"hole_extra", "The netlist or the board does not have this hole.", export_again},
    {"point_without_copper", "The Gerber file has no copper at this pad of the netlist.",
     "Look for exchanged or old Gerber files, then export the package again."},
    {"point_missing", "The netlist does not have this pad of the Gerber files.", export_again},
    {"open_net", "The copper in the Gerber and drill files does not connect all pads of the net.",
     "Complete the connection on the board, then export the package again."},
    {"short_circuit", "The copper in the Gerber and drill files connects two nets.",
     "Separate the nets on the board. If a net tie connects them, use --board to name the board."},
    {"track_missing", "The Gerber file does not have this track of the board.", export_again},
    {"fill_differs", "The Gerber file does not have this filled zone or teardrop of the board.",
     "Export the approved board without a new zone fill, or approve the new fill."},
    {"via_differs", "The drill or Gerber files do not have this via of the board.", export_again},
    {"pad_differs", "The Gerber file does not have this pad of the board.", export_again},
    {"copper_extra", "The Gerber file has copper that is not on the board.", export_again},
    {"net_differs", "The net of this copper is not the net on the board or in the netlist.", export_again},
    {"outline_missing", "The outline file does not have this line of the board outline with its width.",
     export_again},
    {"outline_extra", "The outline file has a line that is not on the board, or a line with another width.",
     export_again},
    {"opening_missing", "The mask or paste file has no opening at this pad or via of the board.", export_again},
    {"opening_extra", "The mask or paste file has an opening that the board does not have.",
     export_again},
    {"part_missing", "The placement file does not have this part of the board.", export_again},
    {"part_extra", "The board does not have this part of the placement file.", export_again},
    {"part_position", "The part has another position on the board.", export_again},
    {"part_side", "The part is on the other side of the board.", export_again},
    {"part_rotation", "The part has another rotation on the board.",
     "Export the placement file again. When there are rotation records, use export placement to correct it."},
    {"part_not_fitted", "The board says that this part must not be in this file, but the file has it.",
     "Export the file without the parts that are not fitted."},
    {"part_value", "The part has another value or footprint on the board.", export_again},
    {"pin_1_mismatch", "The rotation and its record do not put pin 1 on the pad of pin 1.",
     "Compare the record with the part model of the assembler, then correct and review the record."},
    {"bom_part_missing", "The BOM does not have this part of the board.", "Export the BOM again."},
    {"bom_part_extra", "The board does not have this part of the BOM.", "Export the BOM again."},
    {"bom_field_empty", "A necessary field of the BOM is empty.",
     "Complete the field in the schematic, then export the BOM again."},
    {"bom_footprint", "The BOM and the placement file have different footprints for this part.",
     export_again},
    {"bom_quantity", "The quantity of the BOM row is not the number of its references.", "Export the BOM again."},
    {"no_test_access", "No open test pad, plated pad or via of this net is large enough for a probe, or the package does not have the net.",
     "Add a test point, or record another method that finds the fault."},
    {"below_limit", "The value is below the limit of the fabrication profile.", change_board},
    {"above_limit", "The value is above the limit of the fabrication profile.", change_board},
    {"not_offered", "The fabrication profile does not offer this value.", change_board},
    {"outside_board", "The object is outside the board outline.", change_board},
    {"open_outline", "The board outline is not one closed line.",
     "Close the outline on the Edge.Cuts layer, then export the package again."},
    {"content_differs", "The file has other content in the second export, not only another date.",
     "Look for a change of the board, the settings or the KiCad version between the exports."},
    {"not_run", "The check did not run.", "Correct the other findings first."},
    {"nothing_examined", "The package has no object for this check.",
     "Make sure that the package is complete."},
    {"missing_input", "The check needs an input that is not there.",
     "Give the named input."},
    {"missing_limit", "The fabrication profile does not state this limit.",
     "Ask the fabricator, then add the limit with its source to the profile."},
    {"blocked_by_file", "The check needs a file that is missing or cannot be read.",
     "Correct the named file first."},
    {"clear_image", "A Gerber file removes material from its image. Copperline does not calculate such an image.",
     "Examine the named file in a Gerber viewer."},
    {"outline_form", "The outline file has an area or a flash. KiCad writes an outline only with lines and arcs.",
     "Remove the filled shape from the layer Edge.Cuts, then export the package again."},
    {"arc_radius", "The board has an arc with a radius of about 2 m or more. KiCad cannot write its middle, so the arc in the file is another one.",
     "Use a straight line for this arc, then export the package again."},
    {"rounded_coordinates", "The Gerber file has fewer than 6 decimals, so it cannot be equal to the board.",
     "Export the Gerber files with a precision of 6."},
    {"copper_graphics", "The board has drawings on a copper layer. Copperline does not compare them.",
     "Examine the drawings in a Gerber viewer."},
    {"copper_shape",
     "The check cannot decide if the image of the pad has its shape, for example near a curve or with pieces that overlap.",
     "Compare the pad with its image in a Gerber viewer."},
    {"opening_graphics", "The board has drawings on a mask or paste layer, or a least width of the mask. Copperline does not compare them.",
     "Examine the openings in a Gerber viewer."},
    {"opening_size", "The opening does not have the size that the margins of the board give.",
     "Look for a design rule with another margin, and examine the opening in a Gerber viewer."},
    {"legend_position", "No line of the legend on the board is at its place in the file.",
     "Compare the legend with the copper in a Gerber viewer."},
    {"unknown_rotation", "No rotation record covers this part.",
     "Compare the part with the model of the assembler, then add a reviewed record."},
    {"rotation_not_reviewed", "The rotation record of this part has no valid review.",
     "Compare the record with the part model of the assembler, then review it."},
    {"no_pin_direction", "The part has no pad of the pin in the record, or the pad is in the middle of the part.",
     "Name another pin in the rotation record."},
    {"limit_reached", "The package is larger than a documented limit of this check.",
     "Use another tool for this check."},
    {"no_kicad_proof", "The package has no proof of the ERC, the DRC, the unrouted connections and the schematic parity.",
     "Do these checks in KiCad before you release the package."}};

void cp_fab_results_init(CpFabResults *results)
{
    cp_zero_bytes(results, sizeof *results);
    results->search_ended = NULL;
}

bool cp_fab_needs_search(CpFabCheckId check)
{
    static const CpFabCheckId checks[] = {
        CP_FAB_DRILL, CP_FAB_CONNECTIONS, CP_FAB_COPPER, CP_FAB_OUTLINE, CP_FAB_OPENINGS,
        CP_FAB_TEST_ACCESS, CP_FAB_TRACK_WIDTH, CP_FAB_CLEARANCE, CP_FAB_VIA_DIAMETER,
        CP_FAB_ANNULAR_WIDTH, CP_FAB_VIA_ANNULAR_WIDTH, CP_FAB_HOLE_TO_HOLE,
        CP_FAB_VIA_HOLE_TO_HOLE, CP_FAB_HOLE_CLEARANCE, CP_FAB_VIA_HOLE_CLEARANCE,
        CP_FAB_NPTH_HOLE_CLEARANCE, CP_FAB_INNER_HOLE_CLEARANCE,
        CP_FAB_INNER_VIA_HOLE_CLEARANCE, CP_FAB_EDGE_CLEARANCE, CP_FAB_SILK_LINE_WIDTH,
        CP_FAB_SILK_CLEARANCE, CP_FAB_PLATED_HOLE_TOLERANCE, CP_FAB_NPTH_HOLE_TOLERANCE};
    bool found = false;
    for (size_t i = 0U; i < sizeof checks / sizeof checks[0]; ++i) {
        found = (bool)(found || checks[i] == check);
    }
    return found;
}

bool cp_fab_search_ended(const CpFabResults *results, CpFabCheckId check)
{
    return (bool)(results->search_ended != NULL && *results->search_ended
                  && cp_fab_needs_search(check));
}

void cp_fab_finding_init(CpFabFinding *finding, CpFabCheckId check, CpFabCode code)
{
    cp_zero_bytes(finding, sizeof *finding);
    finding->check = check;
    finding->code = code;
}

void cp_fab_text(char out[CP_FAB_OBJECT_CAP], const char *text)
{
    size_t used = 0U;
    while (used + 1U < (size_t)CP_FAB_OBJECT_CAP && text[used] != '\0') {
        out[used] = text[used];
        used++;
    }
    out[used] = '\0';
}

static void list_finding(CpFabResults *results, const CpFabFinding *finding)
{
    CpFabCheckResult *check = &results->checks[finding->check];
    size_t *listed = finding->open ? &check->listed_open : &check->listed;
    size_t most = finding->check == CP_FAB_ROTATION ? (size_t)CP_FAB_ROTATION_FINDINGS
        : (size_t)CP_FAB_CHECK_FINDINGS;
    if (*listed < most && results->finding_count < (size_t)CP_FAB_MAX_FINDINGS) {
        results->findings[results->finding_count] = *finding;
        results->finding_count++;
        (*listed)++;
    }
}

void cp_fab_fail(CpFabResults *results, const CpFabFinding *finding)
{
    results->checks[finding->check].run = true;
    static const char search[CP_FAB_OBJECT_CAP] = "objects near each other";
    /* These two do not need a search. */
    bool sure = (bool)(finding->code == CP_FAB_OPEN_OUTLINE || finding->code == CP_FAB_LAYER_ORDER);
    if (!sure && cp_fab_search_ended(results, finding->check)) {
        cp_fab_block(results, finding->check, CP_FAB_LIMIT_REACHED, search);
        return;
    }
    results->checks[finding->check].failed++;
    list_finding(results, finding);
}

void cp_fab_skip(CpFabResults *results, const CpFabFinding *finding)
{
    results->checks[finding->check].run = true;
    results->checks[finding->check].skipped++;
    cp_fab_block(results, finding->check, finding->code, finding->object);
    CpFabFinding item = *finding;
    item.open = true;
    list_finding(results, &item);
}

void cp_fab_block(CpFabResults *results, CpFabCheckId check, CpFabCode reason,
                  const char *object)
{
    CpFabCheckResult *result = &results->checks[check];
    if (result->reason != CP_FAB_CODE_NONE) {
        return;
    }
    result->reason = reason;
    cp_fab_text(result->reason_object, object);
}

/* A limit applies only to boards that have such an object. */
static bool optional(CpFabCheckId check)
{
    return (bool)(check >= CP_FAB_BOARD_LENGTH || check == CP_FAB_ROTATION
                  || check == CP_FAB_PLACEMENT || check == CP_FAB_DRILL);
}

CpFabState cp_fab_state(const CpFabResults *results, CpFabCheckId check)
{
    const CpFabCheckResult *result = &results->checks[check];
    if (result->failed > 0U) {
        return CP_FAB_FAIL;
    }
    if (result->reason != CP_FAB_CODE_NONE || !result->run) {
        return CP_FAB_NOT_CHECKED;
    }
    if (result->examined == 0U) {
        return optional(check) ? CP_FAB_NOT_APPLICABLE : CP_FAB_NOT_CHECKED;
    }
    return CP_FAB_PASS;
}

CpFabCode cp_fab_reason(const CpFabResults *results, CpFabCheckId check)
{
    const CpFabCheckResult *result = &results->checks[check];
    if (result->reason != CP_FAB_CODE_NONE) {
        return result->reason;
    }
    return result->run ? CP_FAB_NOTHING_EXAMINED : CP_FAB_NOT_RUN;
}

const char *cp_fab_check_name(CpFabCheckId check)
{
    return check < CP_FAB_CHECK_COUNT ? check_names[check] : "";
}

const char *cp_fab_state_name(CpFabState state)
{
    static const char *const names[] = {"pass", "fail", "not_checked",
                                        "not_applicable"};
    return names[state];
}

const char *cp_fab_code_name(CpFabCode code)
{
    return code < CP_FAB_CODE_COUNT ? words[code].name : "";
}

const char *cp_fab_code_message(CpFabCode code)
{
    return code < CP_FAB_CODE_COUNT ? words[code].message : "";
}

const char *cp_fab_code_next(CpFabCode code)
{
    return code < CP_FAB_CODE_COUNT ? words[code].next : "";
}
