#include "drawings.h"
#include "library_guard.h"
#include "schem_expect.h"
#include "text.h"

/* The steps of a review. Each step that KiCad or a damaged project stops makes
 * the review incomplete. The other steps still give their findings. */

enum { FRAME = 10000000, ZONE = 50000000, LETTERS = 26 };

static const CpRvRuleText rules[CP_RULE_COUNT] = {
    [CP_RULE_BROKEN_LINK] = {"broken_sheet_link", true,
        "The file of this child sheet does not exist in the project."},
    [CP_RULE_PIN_WITHOUT_PORT] = {"sheet_pin_without_port", true,
        "This pin of a child sheet has no port with its name in the file of the sheet."},
    [CP_RULE_PORT_WITHOUT_PIN] = {"port_without_sheet_pin", true,
        "This port has no pin with its name on the child sheet in the sheet above."},
    [CP_RULE_PAGE_LINK] = {"broken_page_link", true,
        "This text has a link to a page that the project does not have."},
    [CP_RULE_REPEATED_REFERENCE] = {"repeated_reference", true,
        "Another component has the same reference."},
    [CP_RULE_NO_REFERENCE] = {"no_reference", true,
        "This component has no number in its reference on this page."},
    [CP_RULE_FALSE_JUNCTION] = {"false_junction", true,
        "This dot has fewer than three branches, so it connects nothing that the wires do not already connect."},
    [CP_RULE_FOUR_WAY] = {"four_way_junction", false,
        "Four or more branches meet at this dot. Two dots with three branches each are clear, also on a copy."},
    [CP_RULE_NOT_CONNECTED] = {"looks_connected", true,
        "This end is on a wire or a bus, but KiCad does not connect it, or it connects only one of the lines here. The middle of a wire needs a dot, and a bus needs a bus entry."},
    [CP_RULE_NO_DOT] = {"missing_dot", false,
        "Three or more ends meet here without a dot. KiCad connects them, but a reader can doubt it."},
    [CP_RULE_NEAR_MISS] = {"near_miss", true,
        "This end touches nothing, and another object is one grid step away or less."},
    [CP_RULE_OFF_GRID] = {"off_grid", false,
        "This object is not on the grid of 1.27 mm. A wire from the grid does not reach it."},
    [CP_RULE_SLANTED] = {"slanted_wire", false,
        "This wire is not horizontal or vertical."},
    [CP_RULE_TEXT_OVERLAP] = {"text_overlap", false,
        "Two texts touch or overlap."},
    [CP_RULE_TEXT_ON_BODY] = {"text_on_symbol", false,
        "This text is on another symbol or sheet."},
    [CP_RULE_WIRE_THROUGH_TEXT] = {"wire_through_text", false,
        "A wire goes through this text."},
    [CP_RULE_TITLE_BLOCK] = {"title_block_covered", false,
        "This object is in the space of the title block."},
    [CP_RULE_OFF_PAGE] = {"off_page", false,
        "This object is outside the frame of the page, so a print can lose it."},
    [CP_RULE_STALE_INDEX] = {"stale_index", true,
        "A line of this pin index does not agree with the netlist."},
    [CP_RULE_UNREADABLE_INDEX] = {"unreadable_index", true,
        "This pin index cannot be compared with the netlist."},
    [CP_RULE_SMALL_TEXT] = {"small_text", false,
        "The smallest text of this sheet is below 1.27 mm at the print size."},
    [CP_RULE_COLOUR] = {"own_colour", false,
        "This object has its own colour. A print in black and white does not show it."},
    [CP_RULE_IMAGE] = {"picture", false,
        "Copperline does not check the content of a picture."},
    [CP_RULE_HIDDEN_JOIN] = {"looks_separate", true,
        "Two wires cross here without a dot, but KiCad connects them, because a label is at the crossing."},
    [CP_RULE_PAPER] = {"unknown_paper", false,
        "The size of this paper is not known. The frame, the title block and the print size of this sheet are not checked, and its drawing has no marks."},
    [CP_RULE_FACT_CONFLICT] = {"fact_conflict", true,
        "The facts file does not agree with the netlist or with itself."},
    [CP_RULE_FACT_WITHOUT_OBJECT] = {"fact_without_object", true,
        "The facts file names an object that the netlist does not have."}};

const CpRvRuleText *cp_drawings_rule(CpRvRule rule)
{
    return &rules[(size_t)rule];
}

/* Texts and errors */

const char *cp_drawings_word(const CpDrawings *drawings, CpRvName name)
{
    return &drawings->words[name];
}

CpRvName cp_drawings_keep_two(CpDrawings *drawings, const char *first, // NOLINT(bugprone-easily-swappable-parameters)
                              const char *second)
{
    CpText text;
    if (first[0] == '\0' && second[0] == '\0') {
        return 0U;
    }
    const size_t start = drawings->word_used;
    cp_text_init(&text, &drawings->words[start], sizeof drawings->words - start);
    cp_text_add(&text, first);
    cp_text_add(&text, second);
    if (text.failed || start + text.len + 1U >= sizeof drawings->words) {
        drawings->words[start] = '\0';
        (void)cp_drawings_limit(drawings, "texts");
        return 0U;
    }
    drawings->word_used = start + text.len + 1U;
    return start;
}

CpRvName cp_drawings_keep(CpDrawings *drawings, const char *text)
{
    return cp_drawings_keep_two(drawings, text, "");
}

bool cp_drawings_refuse(CpDrawings *drawings, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *subject, const char *message)
{
    if (drawings->error.status == CP_STATUS_OK) {
        CpText text;
        cp_error_set(&drawings->error, CP_STATUS_INPUT, "invalid_input", reason,
            message,
            "Correct the named object and run the command again. The project is unchanged.");
        cp_text_init(&text, drawings->subject, sizeof drawings->subject);
        cp_text_add(&text, subject);
    }
    return false;
}

bool cp_drawings_limit(CpDrawings *drawings, const char *subject)
{
    return cp_drawings_refuse(drawings, "limit_exceeded", subject,
        "The project exceeds a documented budget of the review.");
}

/* The last warning of a full list gives its place to an error. */
static void replace_warning(CpDrawings *drawings, const CpRvFinding *finding)
{
    size_t i = drawings->finding_count;
    while (i > 0U && cp_drawings_rule(drawings->findings[i - 1U].rule)->error) {
        i--;
    }
    if (i > 0U) {
        drawings->findings[i - 1U] = *finding;
        drawings->listed_warnings--;
    }
}

void cp_drawings_find(CpDrawings *drawings, const CpRvFinding *finding)
{
    const bool error = cp_drawings_rule(finding->rule)->error;
    drawings->error_total += error ? 1U : 0U;
    drawings->warning_total += error ? 0U : 1U;
    if (drawings->finding_count < (size_t)CP_RV_MAX_FINDINGS) {
        drawings->findings[drawings->finding_count] = *finding;
        drawings->finding_count++;
        drawings->listed_warnings += error ? 0U : 1U;
    } else if (error && drawings->listed_warnings > 0U) {
        replace_warning(drawings, finding);
    }
}

/* The frame of the default drawing sheet of KiCad has zones of 50 mm. */
void cp_drawings_zone(const CpRvFile *file, int64_t x, int64_t y, // NOLINT(bugprone-easily-swappable-parameters)
                      char out[CP_RV_ZONE_CAP])
{
    CpText text;
    cp_text_init(&text, out, (size_t)CP_RV_ZONE_CAP);
    if (x < FRAME || y < FRAME || x > file->width - FRAME
        || y > file->height - FRAME) {
        return;
    }
    const int64_t row = (y - FRAME) / ZONE;
    cp_text_char(&text, (char)('A' + (char)(row % LETTERS)));
    cp_text_uint(&text, (unsigned long long)((x - FRAME) / ZONE) + 1ULL);
}

/* Files of the source */

bool cp_drawings_load(CpDrawings *drawings, size_t file)
{
    char path[CP_PATH_CAP];
    size_t length = 0U;
    CpRvFile *f = &drawings->files[file];
    char *text = drawings->context->sheet_buffer;
    if (!cp_path_join(path, drawings->root_dir, f->name)
        || cp_project_read_bounded(drawings->root_dir, path, text,
                                   (size_t)CP_MAX_SHEET_BYTES, &length)
            != CP_READ_OK) {
        return cp_drawings_refuse(drawings, "unreadable_sheet", f->name,
                                  "A sheet file cannot be read.");
    }
    uint64_t hash = 14695981039346656037ULL;
    cp_hash_fnv1a_update(&hash, (const unsigned char *)text, length);
    if (f->hash != 0U && f->hash != hash) {
        return cp_drawings_refuse(drawings, "source_changed", f->name,
            "A sheet file changed during the review.");
    }
    f->hash = hash;
    f->length = length;
    const CpKlibStatus status = cp_rv_map_read(&drawings->map, text, length);
    if (status == CP_KLIB_LIMIT) {
        return cp_drawings_limit(drawings, f->name);
    }
    return status == CP_KLIB_OK ? true
        : cp_drawings_refuse(drawings, "malformed_sheet", f->name,
              "A sheet file is not a KiCad 10 schematic that Copperline can read.");
}

static bool locate(CpDrawings *r, const char *project)
{
    CpContext *x = r->context;
    cp_context_init(x);
    if (!cp_project_locate(x, project, &x->error)) {
        r->error = x->error;
        return false;
    }
    return (bool)((cp_copy(r->root_dir, sizeof r->root_dir, x->root_dir)
                   && cp_copy(r->project, sizeof r->project, x->project_name))
                  || cp_drawings_limit(r, "project path"));
}

/* KiCad */

static void start_check(CpDrawings *r)
{
    CpCheck *c = &r->check;
    CpCheckSide *side = &c->sides[0];
    c->mode = CP_CHECK_BASELINE;
    c->context = r->context;
    c->allowed_root = NULL;
    c->file_count = 0U;
    c->kicad.open = false;
    c->kicad.tool.version[0] = '\0';
    cp_error_clear(&c->error);
    (void)cp_copy(side->name, sizeof side->name, "project");
    side->digest[0] = '\0';
    side->project[0] = '\0';
    side->files.count = 0U;
    cp_snap_reset(&side->snapshot);
    cp_compare_reset(&c->comparison, CP_COMPARE_DESIGN);
}

/* The review read the source, and KiCad reads a copy. Both must be the same. */
static bool same_source(CpDrawings *r)
{
    const CpCopyList *copied = &r->check.sides[0].files;
    for (size_t i = 0U; i < r->file_count; ++i) {
        size_t k = 0U;
        while (k < copied->count
               && !cp_text_is(copied->names[k], r->files[i].name)) {
            k++;
        }
        if (k >= copied->count || copied->hashes[k] != r->files[i].hash) {
            return cp_drawings_refuse(r, "source_changed", r->files[i].name,
                "A sheet file changed during the review.");
        }
    }
    return true;
}

static bool any_missing(const CpDrawings *r)
{
    for (size_t i = 0U; i < r->file_count; ++i) {
        if (r->files[i].missing) {
            return true;
        }
    }
    return false;
}

/* A part of the check failed. The next part starts without its error. */
static bool note(CpDrawings *r, CpError *part, bool good)
{
    if (!good) {
        *part = r->check.error;
        if (part->status == CP_STATUS_OK) {
            cp_error_set(part, CP_STATUS_INTERNAL, "internal", "review_failed",
                "A part of the review stopped without a stated reason.",
                "Report this defect with the command that you used.");
        }
        cp_error_clear(&r->check.error);
    }
    return good;
}

static void count_rules(CpDrawings *r)
{
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    for (size_t i = 0U; i < s->finding_count; ++i) {
        const CpSnapFinding *f = &s->findings[i];
        if (f->excluded) {
            r->rule_excluded++;
        } else if (cp_text_is(cp_snap_text(s, f->severity), "error")) {
            r->rule_errors++;
        } else {
            r->rule_warnings++;
        }
    }
    for (size_t i = 0U; i < s->ignored_count; ++i) {
        r->rules_off += cp_schem_default_ignored(
            cp_snap_text(s, s->ignored[i])) ? 0U : 1U;
    }
    if (r->rules_off > 0U && r->electrical.status == CP_STATUS_OK) {
        cp_error_set(&r->electrical, CP_STATUS_INPUT, "invalid_input",
            "rules_turned_off",
            "The project turns off rules of the KiCad rules check, so an electrical error can be hidden.",
            "Turn on the rules in the schematic setup of KiCad. The review has the list of the ignored rules.");
    }
}

static bool open_copy(CpDrawings *r)
{
    CpCheck *c = &r->check;
    CpCheckSide *side = &c->sides[0];
    const bool good = (bool)(
        cp_side_copy(c, side, r->root_file, CP_RT_MODE_ROUND_TRIP, false)
        && cp_side_open(c, side)
        && cp_kicad_configure(&c->kicad, &c->error));
    if (!good) {
        r->error = c->error;
        return false;
    }
    return same_source(r);
}

/* KiCad states one unit of a part. If "do not populate" is not the same on all
 * units, the list of unfitted parts is not certain. */
static void check_units(CpDrawings *r)
{
    CpCheck *c = &r->check;
    if (note(r, &r->units, cp_check_units(c, (unsigned)CP_STATE_NOT_FITTED))
        && c->comparison.count > 0U) {
        cp_error_set(&r->units, CP_STATUS_GATE, "incomplete_check",
            "unit_attributes_differ",
            "The units of a part do not have the same attribute \"do not populate\", so it depends on KiCad if the part is fitted.",
            "Give each unit of the part the same attribute \"do not populate\" in KiCad. Examine the sheets above the unit too.");
    }
}

/* The electrical part: the netlist and the rules check of KiCad. */
static bool run_electrical(CpDrawings *r)
{
    CpCheck *c = &r->check;
    CpCheckSide *side = &c->sides[0];
    if (!open_copy(r)) {
        return false;
    }
    r->has_netlist = note(r, &r->electrical,
                          cp_side_netlist(c, side, "netlist"));
    if (r->has_netlist) {
        check_units(r);
    }
    CpError rules_error;
    cp_error_clear(&rules_error);
    r->has_rules = note(r, &rules_error, cp_side_rules(c, side, "rules"));
    if (r->electrical.status == CP_STATUS_OK) {
        r->electrical = rules_error;
    }
    if (r->has_rules) {
        count_rules(r);
    }
    return true;
}

/* Without a sheet file there is no netlist. KiCad can still draw the sheets
 * that exist, from a copy with only the files that it needs. */
static bool copy_sheets(CpDrawings *r)
{
    CpCheck *c = &r->check;
    CpCheckSide *side = &c->sides[0];
    CpError *error = &c->error;
    if (!cp_kicad_path(&c->kicad, side->name, side->directory, error)
        || cp_platform_dir_make_at(&c->kicad.root, side->name) != CP_DIR_OK
        || !cp_path_join(side->schematic, side->directory,
                         r->files[0].name)) {
        return false;
    }
    for (size_t i = 0U; i < r->file_count; ++i) {
        if (!r->files[i].missing && !cp_drawings_copy_sheet(r, i)) {
            return false;
        }
    }
    return true;
}

static bool select_tool(CpDrawings *r)
{
    CpContext *x = r->context;
    CpKicadRun *kicad = &r->check.kicad;
    cp_context_init(x);
    if (!cp_project_locate(x, r->root_file, &x->error)
        || !cp_project_load_profile(x, &x->error)
        || !cp_toolchain_resolve(&x->toolchain, x->root_dir, &x->error)) {
        r->error = x->error;
        return false;
    }
    /* The other reviews copy the project with cp_side_copy, which asks this. */
    if (!cp_guard_private(&x->toolchain, kicad->path, &r->error)
        || !cp_kicad_use(kicad, x, &r->error)) {
        return false;
    }
    for (size_t i = 0U; i < r->reference_count; ++i) {
        cp_kicad_use_symbol(kicad,
                            cp_drawings_word(r, r->references[i].library));
    }
    return cp_kicad_configure(kicad, &r->error);
}

static bool run_without_netlist(CpDrawings *r)
{
    cp_error_set(&r->electrical, CP_STATUS_INPUT, "invalid_input",
        "missing_sheet",
        "A sheet file is missing, so the netlist and the rules check are not possible.",
        "Restore the sheet file, or remove the child sheet.");
    if (!select_tool(r)) {
        return false;
    }
    if (!copy_sheets(r)) {
        if (r->error.status == CP_STATUS_OK) {
            cp_error_set(&r->error, CP_STATUS_INTERNAL, "internal",
                "write_failed", "A private copy of the sheets cannot be made.",
                "Check the free space of the directory for temporary files.");
        }
        return false;
    }
    return true;
}

static void check_files(CpDrawings *r)
{
    for (size_t i = 0U; i < r->file_count; ++i) {
        if (r->files[i].missing || (!r->has_netlist && !r->has_rules)) {
            continue;
        }
        if (!cp_drawings_load(r, i)) {
            return;
        }
        if (r->has_rules) {
            cp_drawings_place_rules(r, i);
        }
        if (r->has_netlist && !cp_drawings_spots(r, i)) {
            return;
        }
    }
    if (r->has_netlist) {
        cp_drawings_open_pins(r);
        if (!cp_drawings_groups(r)) {
            return;
        }
    }
    /* An index can name a pin of another sheet, so all places come first. */
    for (size_t i = 0U; i < r->file_count; ++i) {
        if (r->files[i].missing || !r->has_netlist) {
            continue;
        }
        if (!cp_drawings_load(r, i)) {
            return;
        }
        cp_drawings_indexes(r, i);
    }
}

/* Result */

static int order_findings(const void *context, size_t left, size_t right)
{
    const CpDrawings *r = context;
    const CpRvFinding *a = &r->findings[left];
    const CpRvFinding *b = &r->findings[right];
    const bool first = cp_drawings_rule(a->rule)->error;
    if (first != cp_drawings_rule(b->rule)->error) {
        return first ? -1 : 1;
    }
    if (a->file != b->file) {
        return a->file < b->file ? -1 : 1;
    }
    if (a->rule != b->rule) {
        return a->rule < b->rule ? -1 : 1;
    }
    if (a->y != b->y) {
        return a->y < b->y ? -1 : 1;
    }
    if (a->x != b->x) {
        return a->x < b->x ? -1 : 1;
    }
    return left < right ? -1 : (int)(left > right);
}

bool cp_drawings_finding_here(const CpDrawings *drawings, // NOLINT(bugprone-easily-swappable-parameters)
                              const CpRvFinding *finding, size_t instance)
{
    return (bool)(finding->placed
        && finding->file == drawings->instances[instance].file
        && (finding->instance < 0 || finding->instance == (int)instance));
}

/* One hash for the inputs: the sheets, the project file and the facts. */
static bool make_digest(CpDrawings *r)
{
    uint64_t hash = 14695981039346656037ULL;
    for (size_t i = 0U; i < r->file_count; ++i) {
        char item[32];
        if (!cp_hash_format(item, r->files[i].hash)) {
            return false;
        }
        cp_hash_fnv1a_text(&hash, r->files[i].name);
        cp_hash_fnv1a_text(&hash, "\n");
        cp_hash_fnv1a_text(&hash, item);
        cp_hash_fnv1a_text(&hash, "\n");
    }
    cp_hash_fnv1a_text(&hash, r->check.sides[0].digest);
    cp_hash_fnv1a_text(&hash, "\n");
    cp_hash_fnv1a_text(&hash, r->facts.digest);
    return cp_hash_format(r->digest, hash);
}

/* An electrical failure and a drawing error give the same status. No count of
 * good items can change it. */
static CpStatus conclude(CpDrawings *r)
{
    if (r->error.status == CP_STATUS_OK && !r->published) {
        cp_error_set(&r->error, CP_STATUS_INTERNAL, "internal",
            "review_failed", "The review stopped without a stated reason.",
            "Report this defect with the command that you used.");
    }
    if (r->error.status != CP_STATUS_OK) {
        r->complete = false;
        r->status = r->error.status;
        return r->status;
    }
    r->status = r->complete && r->rule_errors == 0U && r->error_total == 0U
        ? CP_STATUS_OK : CP_STATUS_GATE;
    return r->status;
}

static bool read_source(CpDrawings *r, const CpDrawingsRequest *request)
{
    if (!locate(r, request->project)
        || !cp_path_join(r->root_file, r->root_dir, r->project)
        || !cp_append(r->root_file, sizeof r->root_file, ".kicad_pro")
        || !cp_drawings_destination(r)
        || !cp_drawings_facts_load(r, request->facts) || !cp_drawings_scan(r)) {
        return false;
    }
    cp_drawings_links(r);
    cp_drawings_references(r);
    return (bool)(r->error.status == CP_STATUS_OK);
}

static bool make_review(CpDrawings *r)
{
    const bool opened = any_missing(r) ? run_without_netlist(r)
                                       : run_electrical(r);
    if (!opened) {
        return false;
    }
    if (r->has_netlist) {
        cp_drawings_nets(r);
        cp_drawings_facts_join(r);
    }
    if (r->has_rules) {
        cp_drawings_rules_start(r);
    }
    cp_drawings_facts_count(r);
    check_files(r);
    if (r->error.status != CP_STATUS_OK) {
        return false;
    }
    cp_index_order(r->finding_order, r->finding_count, order_findings, r);
    (void)note(r, &r->drawing, cp_drawings_draw(r));
    r->complete = (bool)(r->has_netlist && r->has_rules && r->rules_off == 0U
                         && r->units.status == CP_STATUS_OK
                         && r->drawing.status == CP_STATUS_OK);
    return (bool)(make_digest(r) && r->error.status == CP_STATUS_OK
                  && cp_drawings_publish(r));
}

static void start(CpDrawings *r, const CpDrawingsRequest *request,
                  CpContext *context)
{
    r->context = context;
    r->output = request->output;
    r->file_count = 0U;
    r->link_count = 0U;
    r->reference_count = 0U;
    r->instance_count = 0U;
    r->finding_count = 0U;
    r->error_total = 0U;
    r->warning_total = 0U;
    r->listed_warnings = 0U;
    r->rule_errors = 0U;
    r->rules_off = 0U;
    r->rule_warnings = 0U;
    r->rule_excluded = 0U;
    r->open_pins = 0U;
    r->unfitted = 0U;
    r->unknown_facts = 0U;
    r->disputed_facts = 0U;
    r->drawn = 0U;
    r->has_netlist = false;
    r->has_rules = false;
    r->drawn_monochrome = false;
    r->complete = false;
    r->published = false;
    r->project[0] = '\0';
    r->digest[0] = '\0';
    r->subject[0] = '\0';
    r->words[0] = '\0';
    r->word_used = 1U;
    cp_error_clear(&r->error);
    cp_error_clear(&r->electrical);
    cp_error_clear(&r->units);
    cp_error_clear(&r->drawing);
    start_check(r);
}

CpStatus cp_drawings_run(CpContext *context, const CpDrawingsRequest *request,
                         CpDrawings *drawings)
{
    if (context == NULL || request == NULL || drawings == NULL
        || request->project == NULL || request->output == NULL) {
        return CP_STATUS_INTERNAL;
    }
    cp_toolchain_reuse(true);
    start(drawings, request, context);
    if (read_source(drawings, request)
        && cp_check_temporary(drawings->root_dir, &drawings->error)
        && cp_kicad_open(&drawings->check.kicad, &drawings->error)) {
        (void)make_review(drawings);
    }
    (void)cp_kicad_close(&drawings->check.kicad, &drawings->error);
    cp_toolchain_reuse(false);
    return conclude(drawings);
}
