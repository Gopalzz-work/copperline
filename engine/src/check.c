#include "check.h"
#include "library_guard.h"
#include "text.h"

static bool refuse(CpCheck *c, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (c->error.status == CP_STATUS_OK) {
        cp_error_set(&c->error, CP_STATUS_INPUT, "invalid_input", reason,
            message,
            "Use a file that 'copperline generate expectation' wrote, inside the permitted directory.");
    }
    return false;
}

static void start(CpCheck *c, const CpCheckRequest *request,
                  CpContext *context)
{
    c->mode = request->mode;
    c->context = context;
    c->allowed_root = request->allowed_root;
    c->has_expectation = false;
    c->basis = CP_SOURCE_NONE;
    c->evidence_problem[0] = '\0';
    c->file_count = 0U;
    c->complete = false;
    c->board_elsewhere = request->board_elsewhere;
    c->verdict = CP_VERDICT_INCOMPLETE;
    c->summary[0] = '\0';
    c->kicad.open = false;
    c->kicad.tool.version[0] = '\0';
    cp_error_clear(&c->error);
    cp_zero_bytes(&c->recorded, sizeof c->recorded);
    cp_zero_bytes(c->done, sizeof c->done);
    cp_zero_bytes(c->parts, sizeof c->parts);
    cp_zero_bytes(c->file_differs, sizeof c->file_differs);
    cp_zero_bytes(c->ids_added, sizeof c->ids_added);
    cp_expect_reset(&c->expectation);
    cp_snap_reset(&c->expected);
    const CpComparePurpose purpose = request->mode == CP_CHECK_UPGRADE
        ? CP_COMPARE_UPGRADE : CP_COMPARE_DESIGN;
    cp_compare_reset(&c->comparison, purpose);
    cp_compare_reset(&c->resave, CP_COMPARE_UPGRADE);
    static const char *const design[2] = {"project", "saved"};
    static const char *const upgrade[2] = {"source", "target"};
    for (size_t i = 0U; i < 2U; ++i) {
        CpCheckSide *side = &c->sides[i];
        (void)cp_copy(side->name, sizeof side->name,
            request->mode == CP_CHECK_UPGRADE ? upgrade[i] : design[i]);
        side->digest[0] = '\0';
        side->project[0] = '\0';
        side->files.count = 0U;
        side->older = false;
        side->board = false;
        cp_snap_reset(&side->snapshot);
    }
}

/* Expectation */

static bool load_expectation(CpCheck *c, const char *file)
{
    char path[CP_PATH_CAP];
    size_t length = 0U;
    if (!cp_platform_canonical(path, file)
        || cp_project_read_bounded(c->allowed_root, path, c->text,
                                   (size_t)CP_EXPECT_MAX_BYTES, &length)
            != CP_READ_OK) {
        return refuse(c, "unreadable_expectation",
                      "The expectation file cannot be read.");
    }
    c->has_expectation = cp_expect_read(c->text, length, &c->expected,
        &c->expectation, &c->expect_work, &c->error);
    return c->has_expectation;
}

/* Comparison of the sheet files */

static bool compare_marks(CpCheck *c, size_t index, CpComparison *out)
{
    const char *file = c->files[index];
    const size_t before = out->blocking + out->review;
    if (!cp_side_marks(c, &c->sides[1], file, &c->marks[1])) {
        return false;
    }
    cp_marks_check(&c->marks[0], file, out);
    cp_marks_check(&c->marks[1], file, out);
    cp_marks_compare(&c->marks[0], &c->marks[1], file, out);
    c->file_differs[index] = (bool)(out->blocking + out->review != before);
    c->ids_added[index] = (bool)(c->marks[1].id_count > c->marks[0].id_count);
    return true;
}

/* Save each sheet file of a side again, and compare its objects before and
 * after. The second side is this side after the save. */
static bool save_files(CpCheck *c, const CpCheckSide *side)
{
    for (size_t i = 0U; i < c->file_count; ++i) {
        if (!cp_side_marks(c, side, c->files[i], &c->marks[0])
            || !cp_side_resave(c, side, c->files[i])
            || !compare_marks(c, i, &c->resave)) {
            return false;
        }
    }
    return true;
}

/* Copperline does not use a relative directory for temporary files, but KiCad
 * does, and it reads these three variables on each system. */
static bool has_temporary(const char *root)
{
    static const char *const names[] = {"TMPDIR", "TMP", "TEMP"};
    char value[CP_PATH_CAP];
    char path[CP_PATH_CAP];
    if (cp_platform_temp_directory(path) && cp_guard_is_inside(root, path)) {
        return true;
    }
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        if (cp_platform_env_get(names[i], value, sizeof value) == CP_ENV_OK
            && value[0] != '\0' && cp_platform_canonical(path, value)
            && cp_guard_is_inside(root, path)) {
            return true;
        }
    }
    return false;
}

bool cp_check_temporary(const char *root, CpError *error)
{
    if (has_temporary(root)) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input",
            "temporary_in_project",
            "The directory for temporary files is in the project directory.",
            "Set TMPDIR, TMP and TEMP to a directory outside the project.");
        return false;
    }
    return true;
}

bool cp_check_open_kicad(CpCheck *c, const char *const projects[],
                         size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        if (projects[i] == NULL) {
            continue;
        }
        cp_context_init(c->context);
        if (!cp_project_locate(c->context, projects[i], &c->error)
            || !cp_check_temporary(c->context->root_dir, &c->error)) {
            return false;
        }
    }
    return cp_kicad_open(&c->kicad, &c->error);
}

static bool open_kicad(CpCheck *c, const CpCheckRequest *request)
{
    const char *const projects[2] = {request->project, request->second};
    return cp_check_open_kicad(c, projects, 2U);
}

/* Check of a design */

static size_t last_step(const char *path)
{
    size_t at = 0U;
    for (size_t i = 0U; path[i] != '\0'; ++i) {
        at = path[i] == '/' ? i : at;
    }
    return at;
}

/* The state of a unit in KiCad is that of its symbol, of each sheet symbol above
 * it, and of each rule area around it. */
enum {
    UNIT_STATES = CP_STATE_NOT_FITTED | CP_STATE_NOT_IN_BOM
        | CP_STATE_NOT_ON_BOARD
};

static bool unit_error(CpCheck *c, const char *reason, const char *message, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *subject)
{
    char text[CP_ERROR_CAP];
    CpText out;
    cp_text_init(&out, text, sizeof text);
    cp_text_add(&out, message);
    cp_text_add(&out, subject);
    cp_error_set(&c->error, CP_STATUS_GATE, "incomplete_check", reason,
        out.failed ? message : text,
        "Correct the project in KiCad, and run the check again. For a rule area, set the attributes on the symbols and not on the area.");
    return false;
}

static bool unit_absent(CpCheck *c, const char *path)
{
    return unit_error(c, "unit_not_found",
        "The sheet files do not have a symbol or a sheet with this path: ",
        path);
}

/* The sheet that has the object with this path, or the number of sheets. */
static size_t find_sheet(const CpSnapshot *s, const char *path)
{
    char sheet[CP_INSTANCE_CAP + CP_UUID_CAP];
    if (!cp_copy(sheet, sizeof sheet, path)) {
        return s->sheet_count;
    }
    sheet[last_step(sheet)] = '\0';
    for (size_t i = 0U; i < s->sheet_count; ++i) {
        if (cp_text_is(cp_snap_text(s, s->sheets[i].path), sheet)) {
            return i;
        }
    }
    return s->sheet_count;
}

/* Only the root sheet has a path of one step and no sheet above it. */
static bool find_parents(CpCheck *c)
{
    const CpSnapshot *s = &c->sides[0].snapshot;
    for (size_t i = 0U; i < s->sheet_count; ++i) {
        const char *path = cp_snap_text(s, s->sheets[i].path);
        c->sheet_parent[i] = find_sheet(s, path);
        c->sheet_state[i] = 0U;
        c->area_state[i] = 0U;
        if (c->sheet_parent[i] >= s->sheet_count && last_step(path) > 0U) {
            return unit_absent(c, path);
        }
    }
    for (size_t i = 0U; i < s->unit_count; ++i) {
        c->unit_sheet[i] = find_sheet(s, cp_snap_text(s, s->units[i].path));
        c->unit_state[i] = 0U;
    }
    return true;
}

static bool is_in_file(const CpSnapshot *s, size_t sheet, const char *file)
{
    return (bool)(sheet < s->sheet_count
                  && cp_text_is(cp_snap_text(s, s->sheets[sheet].file), file));
}

/* An absent object has no known state, and that is not the usual state. */
static bool read_state(CpCheck *c, const char *path, CpMarkKind kind,
                       unsigned *out)
{
    const CpMark *mark = cp_marks_find(&c->marks[0],
                                       &path[last_step(path) + 1U], kind);
    if (mark == NULL) {
        return unit_absent(c, path);
    }
    *out = mark->state & c->unit_states;
    return true;
}

static bool read_sheet_states(CpCheck *c, const char *file)
{
    const CpSnapshot *s = &c->sides[0].snapshot;
    unsigned areas = 0U;
    for (size_t i = 0U; i < c->marks[0].count; ++i) {
        const CpMark *mark = &c->marks[0].marks[i];
        areas |= mark->kind == CP_MARK_RULE_AREA
            ? mark->state & c->unit_states : 0U;
    }
    for (size_t i = 0U; i < s->sheet_count; ++i) {
        if (is_in_file(s, i, file)) {
            c->area_state[i] = areas;
        }
        if (is_in_file(s, c->sheet_parent[i], file)
            && !read_state(c, cp_snap_text(s, s->sheets[i].path),
                           CP_MARK_SHEET, &c->sheet_state[i])) {
            return false;
        }
    }
    return true;
}

static bool read_unit_states(CpCheck *c, const CpSnapComponent *part,
                             const char *file)
{
    const CpSnapshot *s = &c->sides[0].snapshot;
    for (size_t k = 0U; k < part->units.count; ++k) {
        const size_t unit = part->units.start + k;
        const char *path = cp_snap_text(s, s->units[unit].path);
        if (c->unit_sheet[unit] >= s->sheet_count) {
            return unit_absent(c, path);
        }
        if (is_in_file(s, c->unit_sheet[unit], file)
            && !read_state(c, path, CP_MARK_SYMBOL, &c->unit_state[unit])) {
            return false;
        }
    }
    return true;
}

/* A part with one unit has nothing to compare, and KiCad states it. */
static bool read_part_states(CpCheck *c, const char *file)
{
    const CpSnapshot *s = &c->sides[0].snapshot;
    for (size_t i = 0U; i < s->component_count; ++i) {
        if (s->components[i].units.count > 1U
            && !read_unit_states(c, &s->components[i], file)) {
            return false;
        }
    }
    return true;
}

/* Add the states of the sheets above the unit. KiCad finds with the drawn body
 * of a symbol if it is in an area. Copperline does not have that shape, so an
 * area that can change the result gives no result. */
static bool settle_unit(CpCheck *c, const CpSnapComponent *part, size_t unit)
{
    const CpSnapshot *s = &c->sides[0].snapshot;
    const size_t own = c->unit_sheet[unit];
    size_t sheet = own;
    for (size_t i = 0U; i < s->sheet_count && sheet < s->sheet_count; ++i) {
        c->unit_state[unit] |= c->sheet_state[sheet];
        sheet = c->sheet_parent[sheet];
    }
    if ((c->area_state[own] & ~c->unit_state[unit]) != 0U) {
        return unit_error(c, "rule_area_units",
            "A sheet has a rule area with attributes and a unit of a part with more units, and the check cannot find which units are in the area: ",
            cp_snap_text(s, part->reference));
    }
    return true;
}

static void compare_unit(CpCheck *c, const CpSnapComponent *part, size_t unit)
{
    const CpSnapshot *s = &c->sides[0].snapshot;
    const unsigned first = c->unit_state[part->units.start];
    char left[CP_COMPARE_TEXT_CAP];
    char right[CP_COMPARE_TEXT_CAP];
    if (first == c->unit_state[unit]) {
        return;
    }
    cp_marks_state(first, left, sizeof left);
    cp_marks_state(c->unit_state[unit], right, sizeof right);
    CpDifference *item = cp_compare_add(&c->comparison, CP_DIFF_UNIT_STATE,
        cp_snap_text(s, part->reference), left, right);
    (void)cp_copy(item->path, sizeof item->path,
                  cp_snap_text(s, s->units[unit].path));
}

static bool compare_part(CpCheck *c, const CpSnapComponent *part)
{
    for (size_t k = 0U; k < part->units.count; ++k) {
        if (!settle_unit(c, part, part->units.start + k)) {
            return false;
        }
    }
    for (size_t k = 1U; k < part->units.count; ++k) {
        compare_unit(c, part, part->units.start + k);
    }
    return true;
}

/* The netlist of KiCad has the statements of one unit only. If another unit
 * has others, it depends on KiCad which part is fitted. */
bool cp_check_units(CpCheck *c, unsigned states)
{
    c->unit_states = states;
    const CpSnapshot *s = &c->sides[0].snapshot;
    if (!find_parents(c)) {
        return false;
    }
    for (size_t i = 0U; i < c->file_count; ++i) {
        if (!cp_side_marks(c, &c->sides[0], c->files[i], &c->marks[0])
            || !read_sheet_states(c, c->files[i])
            || !read_part_states(c, c->files[i])) {
            return false;
        }
    }
    for (size_t i = 0U; i < s->component_count; ++i) {
        if (s->components[i].units.count > 1U
            && !compare_part(c, &s->components[i])) {
            return false;
        }
    }
    return true;
}

/* Save each sheet of the copy again. The second side is the same copy after
 * the save. */
static bool save_again(CpCheck *c)
{
    CpCheckSide *first = &c->sides[0];
    CpCheckSide *second = &c->sides[1];
    (void)cp_copy(second->directory, sizeof second->directory,
                  first->directory);
    (void)cp_copy(second->project, sizeof second->project, first->project);
    if (!save_files(c, first) || !cp_side_netlist(c, second, "netlist")) {
        return false;
    }
    cp_compare_design(&first->snapshot, &second->snapshot, &c->compare_work,
                      &c->resave);
    return true;
}

static void compare_snapshots(CpCheck *c, CpSnapshot *left, CpSnapshot *right)
{
    cp_compare_design(left, right, &c->compare_work, &c->comparison);
    c->done[CP_PART_HIERARCHY] = true;
    c->done[CP_PART_COMPONENTS] = true;
    c->done[CP_PART_FIELDS] = true;
    c->done[CP_PART_FITTED] = true;
    c->done[CP_PART_CONNECTIVITY] = true;
}

/* The numbers of identifiers in the files belong to the check of the save. */
static bool check_design(CpCheck *c, const CpCheckRequest *request)
{
    CpCheckSide *side = &c->sides[0];
    if (!load_expectation(c, request->expectation)
        || !open_kicad(c, request)
        || !cp_side_copy(c, side, request->project, CP_RT_MODE_ROUND_TRIP,
                         false)
        || !cp_side_open(c, side) || !cp_kicad_configure(&c->kicad, &c->error)
        || !cp_side_netlist(c, side, "netlist")) {
        return false;
    }
    compare_snapshots(c, &c->expected, &side->snapshot);
    if (!cp_side_rules(c, side, "rules")) {
        return false;
    }
    cp_compare_findings(&c->expected, &side->snapshot, &c->compare_work,
                        &c->comparison);
    c->done[CP_PART_FINDINGS] = true;
    if (!cp_side_draw(c, side, "drawings")) {
        return false;
    }
    if (c->expected.drawing_count > 0U) {
        cp_compare_drawings(&c->expected, &side->snapshot, &c->compare_work,
                            &c->comparison);
    }
    /* The intent has no drawings. Each sheet must still have a complete one. */
    if (c->expected.drawing_count == 0U) {
        c->comparison.compared[CP_PART_DRAWINGS] =
            side->snapshot.drawing_count;
    }
    c->done[CP_PART_DRAWINGS] = true;
    if (!cp_check_units(c, (unsigned)UNIT_STATES) || !save_again(c)) {
        return false;
    }
    c->done[CP_PART_IDENTIFIERS] = true;
    c->done[CP_PART_PLACEMENT] = true;
    c->done[CP_PART_RESAVE] = true;
    return true;
}

/* Upgrade */

static bool make_target(CpCheck *c, const CpCheckRequest *request)
{
    CpCheckSide *target = &c->sides[1];
    char converted[CP_PATH_CAP];
    if (request->second != NULL) {
        return cp_side_copy(c, target, request->second, CP_RT_MODE_ROUND_TRIP,
                            false);
    }
    if (!c->sides[0].older) {
        return cp_side_copy(c, target, request->project,
                            CP_RT_MODE_ROUND_TRIP, false);
    }
    (void)cp_copy(target->name, sizeof target->name, "converted");
    if (!cp_side_copy(c, target, request->project, CP_RT_MODE_CONVERT, false)
        || !cp_copy(converted, sizeof converted, target->directory)) {
        return false;
    }
    (void)cp_copy(target->name, sizeof target->name, "target");
    return cp_side_copy(c, target, converted, CP_RT_MODE_ROUND_TRIP, false);
}

static bool same_inputs(const CpCheck *c)
{
    const CpCopyList *files = &c->sides[0].files;
    size_t count = 0U;
    for (size_t i = 0U; i < files->count; ++i) {
        char hash[32];
        if (cp_side_is_local_state(files->names[i])) {
            continue;
        }
        if (count >= c->expectation.input_count
            || !cp_hash_format(hash, files->hashes[i])
            || !cp_text_is(c->expectation.inputs[count].name, files->names[i])
            || !cp_text_is(c->expectation.inputs[count].hash, hash)) {
            return false;
        }
        count++;
    }
    return (bool)(count > 0U && count == c->expectation.input_count);
}

/* Stored evidence speaks for the source only if it is for these bytes, and
 * comes from the KiCad and the libraries that the source records. */
static const char *evidence_problem(const CpCheck *c)
{
    const CpExpectation *e = &c->expectation;
    const RecordedProfile *r = &c->recorded;
    if (!cp_text_is(e->kind, "project") || !c->expected.has_findings
        || !c->expected.all_fields) {
        return "not_a_project_baseline";
    }
    if (!same_inputs(c)) {
        return "other_inputs";
    }
    if (!r->present) {
        return "no_recorded_toolchain";
    }
    if (!cp_text_is(e->version, r->build_version)
        || !cp_hex_equals_ci(e->commit, r->build_commit)) {
        return "other_toolchain";
    }
    return cp_text_is(e->symbols, r->symbols_fingerprint)
        && cp_text_is(e->footprints, r->footprints_fingerprint)
        ? NULL : "other_libraries";
}

/* Without a record, no one knows which KiCad wrote the source. The formats of
 * the files do not say which build and which libraries it had. */
static void find_basis(CpCheck *c)
{
    const CpCandidate *tool = &c->kicad.tool;
    const RecordedProfile *r = &c->recorded;
    const char *problem = "no_evidence";
    if (c->has_expectation) {
        problem = evidence_problem(c);
    } else if (!r->present && !c->sides[0].older) {
        problem = "no_recorded_toolchain";
    }
    if (problem == NULL) {
        c->basis = CP_SOURCE_EVIDENCE;
        return;
    }
    (void)cp_copy(c->evidence_problem, sizeof c->evidence_problem, problem);
    if (c->has_expectation || c->sides[0].older || !r->present) {
        return;
    }
    if (cp_text_is(r->build_version, tool->version)
               && cp_hex_equals_ci(r->build_commit, tool->commit)
               && cp_text_is(r->symbols_fingerprint,
                             tool->symbols.fingerprint)
               && cp_text_is(r->footprints_fingerprint,
                             tool->footprints.fingerprint)) {
        c->basis = CP_SOURCE_RECORDED;
    }
}

static bool open_sides(CpCheck *c, const CpCheckRequest *request)
{
    if (!open_kicad(c, request)
        || !cp_side_copy(c, &c->sides[0], request->project,
                         CP_RT_MODE_ROUND_TRIP, true)
        || !make_target(c, request) || !cp_side_open(c, &c->sides[0])) {
        return false;
    }
    c->recorded = c->context->toolchain.recorded;
    if (!cp_side_open(c, &c->sides[1])) {
        return false;
    }
    find_basis(c);
    return cp_kicad_configure(&c->kicad, &c->error);
}

static bool read_side(CpCheck *c, CpCheckSide *side)
{
    return (bool)(cp_side_netlist(c, side, "netlist")
                  && cp_side_rules(c, side, "rules")
                  && cp_side_draw(c, side, "drawings"));
}

/* The target is read after its new save. The comparison of that save has each
 * difference between the target and the files that this function reads. */
static bool compare_objects(CpCheck *c)
{
    for (size_t i = 0U; i < c->file_count; ++i) {
        /* A sheet that only the target has is a difference of the hierarchy. */
        if (cp_side_has_file(&c->sides[0], c->files[i])
            && (!cp_side_marks(c, &c->sides[0], c->files[i], &c->marks[0])
                || !compare_marks(c, i, &c->comparison))) {
            return false;
        }
    }
    c->done[CP_PART_IDENTIFIERS] = true;
    c->done[CP_PART_PLACEMENT] = true;
    return true;
}

static bool check_upgrade(CpCheck *c, const CpCheckRequest *request)
{
    if ((request->expectation != NULL
         && !load_expectation(c, request->expectation))
        || !open_sides(c, request) || !save_files(c, &c->sides[1])) {
        return false;
    }
    c->done[CP_PART_RESAVE] = true;
    if (!read_side(c, &c->sides[0]) || !read_side(c, &c->sides[1])) {
        return false;
    }
    CpSnapshot *source = c->basis == CP_SOURCE_EVIDENCE
        ? &c->expected : &c->sides[0].snapshot;
    compare_snapshots(c, source, &c->sides[1].snapshot);
    cp_compare_findings(source, &c->sides[1].snapshot, &c->compare_work,
                        &c->comparison);
    cp_compare_drawings(source, &c->sides[1].snapshot, &c->compare_work,
                        &c->comparison);
    c->done[CP_PART_FINDINGS] = true;
    c->done[CP_PART_DRAWINGS] = true;
    if (!compare_objects(c)) {
        return false;
    }
    c->done[CP_PART_FILES] = cp_check_files(c);
    return c->done[CP_PART_FILES];
}

CpStatus cp_check_run(const CpCheckRequest *request, CpContext *context,
                      CpCheck *c)
{
    if (request == NULL || context == NULL || c == NULL
        || request->project == NULL
        || (request->mode == CP_CHECK_DESIGN
            && request->expectation == NULL)) {
        return CP_STATUS_INTERNAL;
    }
    cp_toolchain_reuse(true);
    start(c, request, context);
    const bool good = request->mode == CP_CHECK_UPGRADE
        ? check_upgrade(c, request) : check_design(c, request);
    if (!good && c->error.status == CP_STATUS_OK) {
        cp_error_set(&c->error, CP_STATUS_INTERNAL, "internal", "check_failed",
            "The check stopped without a stated reason.",
            "Report this defect with the command that you used.");
    }
    (void)cp_kicad_close(&c->kicad, &c->error);
    cp_toolchain_reuse(false);
    return cp_check_conclude(c);
}

/* Baseline */

static bool describe_origin(CpCheck *c)
{
    CpExpectation *e = &c->expectation;
    const CpCandidate *tool = &c->kicad.tool;
    const CpCopyList *files = &c->sides[0].files;
    bool good = (bool)(cp_copy(e->kind, sizeof e->kind, "project")
        && cp_copy(e->project, sizeof e->project, c->sides[0].project)
        && cp_copy(e->version, sizeof e->version, tool->version)
        && cp_copy(e->commit, sizeof e->commit, tool->commit)
        && cp_copy(e->symbols, sizeof e->symbols, tool->symbols.fingerprint)
        && cp_copy(e->footprints, sizeof e->footprints,
                   tool->footprints.fingerprint));
    for (size_t i = 0U; i < files->count && good; ++i) {
        char hash[32];
        good = (bool)(cp_side_is_local_state(files->names[i])
                      || (cp_hash_format(hash, files->hashes[i])
                          && cp_expect_add_input(e, files->names[i], hash)));
    }
    return (bool)(good || refuse(c, "limit_exceeded",
        "The origin of the expectation exceeds a documented budget."));
}

static bool read_netlist(CpCheck *c, const CpCheckRequest *request)
{
    CpCheckSide *side = &c->sides[0];
    return (bool)(open_kicad(c, request)
        && cp_side_copy(c, side, request->project, CP_RT_MODE_ROUND_TRIP,
                        false)
        && cp_side_open(c, side) && cp_kicad_configure(&c->kicad, &c->error)
        && cp_side_netlist(c, side, "netlist"));
}

static bool read_baseline(CpCheck *c, const CpCheckRequest *request)
{
    CpCheckSide *side = &c->sides[0];
    if (!read_netlist(c, request) || !cp_side_rules(c, side, "rules")
        || !cp_side_draw(c, side, "drawings")) {
        return false;
    }
    if (side->snapshot.component_count == 0U
        || side->snapshot.pin_count == 0U) {
        return refuse(c, "nothing_to_compare",
            "The project has no part or no connected pin, so it cannot be an expectation.");
    }
    return describe_origin(c);
}

static CpStatus read_project(const CpCheckRequest *request, CpContext *context,
                             CpCheck *c, bool baseline)
{
    if (request == NULL || context == NULL || c == NULL
        || request->project == NULL) {
        return CP_STATUS_INTERNAL;
    }
    cp_toolchain_reuse(true);
    start(c, request, context);
    const bool good = baseline ? read_baseline(c, request)
                               : read_netlist(c, request);
    (void)cp_kicad_close(&c->kicad, &c->error);
    cp_toolchain_reuse(false);
    if (!good && c->error.status == CP_STATUS_OK) {
        return CP_STATUS_INTERNAL;
    }
    return c->error.status;
}

CpStatus cp_check_baseline(const CpCheckRequest *request, CpContext *context,
                           CpCheck *c)
{
    return read_project(request, context, c, true);
}

CpStatus cp_check_netlist(const CpCheckRequest *request, CpContext *context,
                          CpCheck *c)
{
    return read_project(request, context, c, false);
}
