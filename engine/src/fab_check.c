#include "fab.h"
#include "platform/platform.h"
#include "text.h"

static bool input_error(CpError *error, const char *path, const char *message)
{
    char full[CP_ERROR_CAP];
    CpText text;
    cp_text_init(&text, full, sizeof full);
    cp_text_add(&text, path);
    cp_text_add(&text, ": ");
    cp_text_add(&text, message);
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "unreadable_input",
                 text.failed ? message : full, "Correct the path and try again.");
    return false;
}

bool cp_fab_read_input(CpFabWork *work, const char *path, size_t *len, CpError *error)
{
    CpPlatformFile file;
    size_t got = 1U;
    bool ok = true;
    *len = 0U;
    if (cp_platform_file_open(&file, NULL, path) != CP_FILE_OK) {
        return input_error(error, path, "The file does not exist or cannot be read.");
    }
    while (ok && got > 0U && *len < (size_t)CP_FAB_TEXT_BYTES) {
        ok = (bool)(cp_platform_file_read(&file, work->text + *len,
                                          (size_t)CP_FAB_TEXT_BYTES - *len, &got) == CP_FILE_OK);
        *len += got;
    }
    ok = (bool)(cp_platform_file_close(&file) && ok && got == 0U);
    return ok ? true : input_error(error, path, "The file cannot be read completely.");
}

bool cp_fab_load_profile(CpFabWork *work, const char *path, CpError *error)
{
    size_t len = 0U;
    return (bool)(cp_fab_read_input(work, path, &len, error)
        && cp_fab_profile_read(work->text, len, &work->tree, &work->profile, error));
}

/* Without a kind of board, no limit applies. */
static void select_board(CpFabWork *work)
{
    if (cp_fab_profile_select(&work->profile, &work->stack, work->thickness)) {
        return;
    }
    char stack[CP_FAB_OBJECT_CAP];
    CpText text;
    cp_text_init(&text, stack, sizeof stack);
    cp_text_add(&text, "the profile has no board with ");
    cp_text_uint(&text, work->stack.layers);
    cp_text_add(&text, " layers and this copper: outer ");
    cp_text_uint(&text, (unsigned long long)(work->stack.outer / 1000));
    cp_text_add(&text, " um, inner ");
    cp_text_uint(&text, (unsigned long long)(work->stack.inner / 1000));
    cp_text_add(&text, work->stack.mixed ? " um, and other copper" : " um");
    for (size_t i = (size_t)CP_FAB_BOARD_LENGTH; i < (size_t)CP_FAB_CHECK_COUNT; ++i) {
        cp_fab_block(&work->results, (CpFabCheckId)i, CP_FAB_MISSING_LIMIT, stack);
    }
}

static void check_copper(CpFabWork *work)
{
    cp_fab_read_netlist(work);
    cp_fab_read_drills(work);
    cp_fab_read_copper(work);
    cp_fab_align_netlist(work);
    cp_fab_check_holes(work);
    cp_fab_find_ties(work);
    cp_fab_connect(work);
    cp_fab_check_sizes(work);
    cp_fab_check_hole_pairs(work);
    cp_fab_read_outline(work);
    cp_fab_check_spacing(work);
    cp_fab_read_sides(work);
    cp_fab_check_silk(work);
}

static bool run(CpFabWork *work, const CpFabInputs *inputs, CpError *error)
{
    cp_fab_results_init(&work->results);
    cp_gerber_store_init(&work->store);
    cp_gerber_grid_init(&work->grid, &work->store);
    if (inputs->step_limit > 0U && inputs->step_limit < work->grid.step_limit) {
        work->grid.step_limit = inputs->step_limit;
    }
    work->results.search_ended = &work->grid.incomplete;
    work->stack.layers = 0U;
    work->stack.outer = 0;
    work->stack.inner = 0;
    work->stack.mixed = false;
    work->thickness = 0;
    work->job_project[0] = '\0';
    work->exceptions = 0U;
    if (!cp_fab_load_profile(work, inputs->profile, error)
        || !cp_fab_load_rotations(work, inputs->rotations, error)) {
        return false;
    }
    if (!cp_fab_files_scan(&work->files, inputs->directory, work->text, &work->results)) {
        return input_error(error, inputs->directory,
            "The package must be a directory with at most 128 files, and their names must have at most 127 bytes.");
    }
    cp_fab_check_files(work);
    cp_fab_check_record(work);
    select_board(work);
    check_copper(work);
    cp_fab_check_copper(work);
    cp_fab_check_openings(work);
    cp_fab_read_placement(work);
    cp_fab_read_bom(work);
    cp_fab_check_placement(work);
    cp_fab_check_bom(work);
    cp_fab_check_board_bom(work);
    cp_fab_check_rotation(work);
    cp_fab_block(&work->results, CP_FAB_KICAD, CP_FAB_NO_KICAD_PROOF, "");
    bool ok = cp_fab_check_access(work, inputs->access, error);
    cp_fab_check_search(work);
    return ok;
}

/* Give each position in the coordinates of the board. */
static void use_board_positions(CpFabWork *work)
{
    for (size_t i = 0U; i < work->results.finding_count; ++i) {
        CpFabFinding *finding = &work->results.findings[i];
        if (finding->has_position && finding->in_file) {
            finding->x += work->origin.x;
            finding->y += work->origin.y;
            finding->in_file = false;
        }
    }
}

bool cp_fab_check(CpFabWork *work, const CpFabInputs *inputs, CpError *error)
{
    if (!cp_fab_open_board(work, inputs->board, error)) {
        return false;
    }
    bool ok = run(work, inputs, error);
    use_board_positions(work);
    cp_fab_close_board(work);
    return ok;
}

bool cp_fab_ok(const CpFabResults *results)
{
    for (size_t i = 0U; i < (size_t)CP_FAB_CHECK_COUNT; ++i) {
        if (cp_fab_state(results, (CpFabCheckId)i) == CP_FAB_FAIL) {
            return false;
        }
    }
    return true;
}

bool cp_fab_complete(const CpFabResults *results)
{
    for (size_t i = 0U; i < (size_t)CP_FAB_CHECK_COUNT; ++i) {
        CpFabState state = cp_fab_state(results, (CpFabCheckId)i);
        if (state != CP_FAB_PASS && state != CP_FAB_NOT_APPLICABLE) {
            return false;
        }
    }
    return true;
}
