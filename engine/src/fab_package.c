#include "fab.h"
#include "gerber_macro.h"
#include "text.h"

enum { THICKNESS_STEP_NM = 10000 };

/* Files that each package needs. docs/fabrication-check.md has the same list. */
static const CpFabRole needed[] = {
    CP_FAB_ROLE_MASK_TOP, CP_FAB_ROLE_MASK_BOTTOM, CP_FAB_ROLE_SILK_TOP,
    CP_FAB_ROLE_SILK_BOTTOM, CP_FAB_ROLE_PROFILE, CP_FAB_ROLE_DRILL,
    CP_FAB_ROLE_JOB, CP_FAB_ROLE_PLACEMENT, CP_FAB_ROLE_BOM, CP_FAB_ROLE_NETLIST,
    CP_FAB_ROLE_STEP, CP_FAB_ROLE_ASSEMBLY, CP_FAB_ROLE_PICTURE};

static void missing_role(CpFabWork *work, CpFabRole role)
{
    work->results.checks[CP_FAB_FILES].examined++;
    if (cp_fab_file_find(&work->files, role, 0U) == (size_t)CP_FAB_MAX_FILES) {
        cp_fab_file_fail(&work->results, CP_FAB_FILES, CP_FAB_MISSING_FILE,
                         cp_fab_role_name(role), "");
    }
}

/* A package can have more than one drawing, picture and drill file. */
static bool single(CpFabRole role)
{
    return (bool)(role != CP_FAB_ROLE_UNKNOWN && role != CP_FAB_ROLE_DRAWING
                  && role != CP_FAB_ROLE_ASSEMBLY && role != CP_FAB_ROLE_PICTURE
                  && role != CP_FAB_ROLE_DRILL);
}

/* A board can have a drawing and a picture for each side. Their content does not
 * say if one of them is old. Only the record lists the files of this export. */
static bool unclear(const CpFabWork *work, CpFabRole role)
{
    return (bool)((role == CP_FAB_ROLE_ASSEMBLY || role == CP_FAB_ROLE_PICTURE)
        && cp_fab_file_find(&work->files, CP_FAB_ROLE_RECORD, 0U) == (size_t)CP_FAB_MAX_FILES);
}

static void duplicates(CpFabWork *work, size_t file)
{
    const CpFabFile *left = &work->files.files[file];
    for (size_t i = file + 1U; i < work->files.count; ++i) {
        const CpFabFile *right = &work->files.files[i];
        bool same_layer = (bool)(single(left->role) && right->layer == left->layer);
        bool same_drill = (bool)(left->role == CP_FAB_ROLE_DRILL
                                 && cp_text_is(left->function, right->function));
        if (left->role == right->role && (same_layer || same_drill)) {
            cp_fab_file_fail(&work->results, CP_FAB_FILES, CP_FAB_DUPLICATE_FILE,
                             left->name, right->name);
        }
        if (left->role == right->role && unclear(work, left->role)) {
            cp_fab_block(&work->results, CP_FAB_FILES, CP_FAB_DUPLICATE_FILE, right->name);
        }
    }
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void layer_name(char *out, size_t cap, uint32_t layer)
{
    CpText text;
    cp_text_init(&text, out, cap);
    cp_text_add(&text, "copper layer ");
    cp_text_uint(&text, layer);
}

/* The copper layers must be 1 to n, with "Top" and "Bot" at the ends. */
static void layer_sequence(CpFabWork *work)
{
    CpFabResults *results = &work->results;
    uint32_t last = work->stack.layers;
    results->checks[CP_FAB_LAYERS].run = true;
    for (size_t i = 0U; i < work->files.count; ++i) {
        uint32_t layer = work->files.files[i].layer;
        last = layer > last ? layer : last;
    }
    work->layer_count = last < (uint32_t)CP_FAB_MAX_LAYERS ? last : (size_t)CP_FAB_MAX_LAYERS;
    for (uint32_t layer = 1U; layer <= (uint32_t)work->layer_count; ++layer) {
        size_t file = cp_fab_file_layer(&work->files, layer);
        const char *place = layer == 1U ? ",Top" : ",Inr";
        char name[48];
        CpText text;
        work->layers[layer - 1U].file = file;
        results->checks[CP_FAB_LAYERS].examined++;
        if (file == (size_t)CP_FAB_MAX_FILES) {
            layer_name(name, sizeof name, layer);
            cp_fab_file_fail(results, CP_FAB_FILES, CP_FAB_MISSING_FILE, name, "");
            continue;
        }
        place = layer == last && layer > 1U ? ",Bot" : place;
        cp_text_init(&text, name, sizeof name);
        cp_text_add(&text, "Copper,L");
        cp_text_uint(&text, layer);
        cp_text_add(&text, place);
        if (!cp_text_is(work->files.files[file].function, name)) {
            cp_fab_file_fail(results, CP_FAB_LAYERS, CP_FAB_LAYER_ORDER,
                             work->files.files[file].name, work->files.files[file].function);
        }
    }
}

static const char *member_text(const CpJsonTree *tree, int object, const char *key)
{
    return cp_json_tree_text(tree, cp_json_tree_member(tree, object, key));
}

/* A length of the job file in mm. It is 0 when the member is absent. */
static int32_t member_length(const CpJsonTree *tree, int object, const char *key)
{
    int node = cp_json_tree_member(tree, object, key);
    const CpJsonNode *item = cp_json_tree_node(tree, node);
    int64_t value = 0;
    if (item == NULL || item->kind != CP_JSON_TOKEN_NUMBER
        || !cp_gerber_decimal(cp_json_tree_text(tree, node), item->text_len, &value)
        || value < 0 || value > (int64_t)CP_GERBER_MAX_NM) {
        return 0;
    }
    return (int32_t)value;
}

static void job_function(CpFabWork *work, size_t index, const char *function)
{
    const CpFabFile *file = &work->files.files[index];
    /* KiCad gives a drawing another function in the job file. */
    if (file->role != CP_FAB_ROLE_DRAWING && !cp_fab_same_function(file->function, function)) {
        cp_fab_file_fail(&work->results, CP_FAB_LAYERS, CP_FAB_JOB_MISMATCH, file->name, function);
    }
}

/* Compare each file of the job with the content of the package. This finds
 * files with exchanged names. */
static void job_files(CpFabWork *work, int list)
{
    const CpJsonTree *tree = &work->tree;
    CpFabResults *results = &work->results;
    const CpJsonNode *node = cp_json_tree_node(tree, list);
    int item = node == NULL ? CP_JSON_TREE_NONE : node->first;
    bool listed[CP_FAB_MAX_FILES] = {false};
    while (item != CP_JSON_TREE_NONE) {
        const char *path = member_text(tree, item, "Path");
        const char *function = member_text(tree, item, "FileFunction");
        size_t file = cp_fab_file_named(&work->files, path);
        results->checks[CP_FAB_LAYERS].examined++;
        if (file == (size_t)CP_FAB_MAX_FILES) {
            cp_fab_file_fail(results, CP_FAB_FILES, CP_FAB_MISSING_FILE, path, function);
        } else {
            listed[file] = true;
            job_function(work, file, function);
        }
        item = cp_json_tree_node(tree, item)->next;
    }
    /* A drawing that is not in the job file can be an old one. Only the record
     * says that it is not. */
    bool recorded = (bool)(cp_fab_file_find(&work->files, CP_FAB_ROLE_RECORD, 0U)
                           != (size_t)CP_FAB_MAX_FILES);
    for (size_t i = 0U; i < work->files.count; ++i) {
        const CpFabFile *file = &work->files.files[i];
        bool gerber = (bool)(file->role >= CP_FAB_ROLE_COPPER && file->role <= CP_FAB_ROLE_PROFILE);
        if (gerber && !listed[i]) {
            cp_fab_file_fail(results, CP_FAB_LAYERS, CP_FAB_JOB_MISMATCH, file->name,
                             "The job file does not list it.");
        }
        if (file->role == CP_FAB_ROLE_DRAWING && !listed[i] && !recorded) {
            CpFabFinding finding;
            cp_fab_finding_init(&finding, CP_FAB_LAYERS, CP_FAB_JOB_MISMATCH);
            cp_fab_text(finding.object, file->name);
            cp_fab_skip(results, &finding);
        }
    }
}

static void job_differs(CpFabWork *work, const char *difference)
{
    cp_fab_file_fail(&work->results, CP_FAB_LAYERS, CP_FAB_JOB_MISMATCH, "gerber_job", difference);
}

/* The first and the last copper layer are the outer layers. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void copper_row(CpFabWork *work, uint32_t row, int32_t thickness)
{
    bool outer = (bool)(row == 1U || row == work->stack.layers);
    int32_t *known = outer ? &work->stack.outer : &work->stack.inner;
    *known = row == 1U || (!outer && row == 2U) ? thickness : *known;
    work->stack.mixed = (bool)(work->stack.mixed || *known != thickness);
}

static void job_stack(CpFabWork *work, int list)
{
    const CpJsonTree *tree = &work->tree;
    const CpJsonNode *node = cp_json_tree_node(tree, list);
    int item = node == NULL ? CP_JSON_TREE_NONE : node->first;
    uint32_t row = 0U;
    while (item != CP_JSON_TREE_NONE) {
        if (cp_text_is(member_text(tree, item, "Type"), "Copper")) {
            row++;
            copper_row(work, row, member_length(tree, item, "Thickness"));
        }
        item = cp_json_tree_node(tree, item)->next;
    }
    /* A job file without a stack-up has no row. */
    if (row > 0U && work->stack.layers > 0U && row != work->stack.layers) {
        job_differs(work, "LayerNumber and MaterialStackup have different copper layers.");
    }
}

static void job_project(CpFabWork *work, int specs)
{
    const CpJsonTree *tree = &work->tree;
    int project = cp_json_tree_member(tree, specs, "ProjectId");
    CpText text;
    cp_text_init(&text, work->job_project, sizeof work->job_project);
    cp_text_add(&text, member_text(tree, project, "Name"));
    cp_text_char(&text, ',');
    cp_text_add(&text, member_text(tree, project, "GUID"));
    cp_text_char(&text, ',');
    cp_text_add(&text, member_text(tree, project, "Revision"));
}

/* Return false when there is no job file that can be read. */
static bool read_job(CpFabWork *work)
{
    CpFabResults *results = &work->results;
    size_t file = cp_fab_file_find(&work->files, CP_FAB_ROLE_JOB, 0U);
    size_t len = 0U;
    if (file == (size_t)CP_FAB_MAX_FILES) {
        cp_fab_block(results, CP_FAB_LAYERS, CP_FAB_BLOCKED_BY_FILE, "gerber_job");
        return false;
    }
    if (!cp_fab_file_load(&work->files, file, work->text, &len)
        || cp_json_tree_parse(&work->tree, work->text, len) != CP_JSON_TREE_OK) {
        cp_fab_file_fail(results, CP_FAB_FILES, CP_FAB_UNREADABLE_FILE,
                         work->files.files[file].name, "It is not a valid Gerber job file.");
        cp_fab_block(results, CP_FAB_LAYERS, CP_FAB_BLOCKED_BY_FILE, "gerber_job");
        return false;
    }
    int specs = cp_json_tree_member(&work->tree, 0, "GeneralSpecs");
    int32_t layers = member_length(&work->tree, specs, "LayerNumber") / 1000000;
    work->stack.layers = (uint32_t)layers;
    work->thickness = member_length(&work->tree, specs, "BoardThickness");
    job_project(work, specs);
    job_stack(work, cp_json_tree_member(&work->tree, 0, "MaterialStackup"));
    job_files(work, cp_json_tree_member(&work->tree, 0, "FilesAttributes"));
    return true;
}

/* All Gerber files must come from one revision and use one origin. */
static void one_export(CpFabWork *work)
{
    CpFabResults *results = &work->results;
    const CpFabFile *first = NULL;
    results->checks[CP_FAB_EXPORT].run = true;
    for (size_t i = 0U; i < work->files.count; ++i) {
        const CpFabFile *file = &work->files.files[i];
        /* KiCad writes no project in a drill file, but other programs can. */
        if (file->role == CP_FAB_ROLE_DRILL && file->project[0] != '\0'
            && work->job_project[0] != '\0' && !cp_text_is(file->project, work->job_project)) {
            cp_fab_file_fail(results, CP_FAB_EXPORT, CP_FAB_OTHER_EXPORT, file->name, file->project);
        }
        if (file->role < CP_FAB_ROLE_COPPER || file->role > CP_FAB_ROLE_DRAWING) {
            continue;
        }
        results->checks[CP_FAB_EXPORT].examined++;
        first = first == NULL ? file : first;
        bool project = (bool)(cp_text_is(file->project, first->project)
            && (work->job_project[0] == '\0' || cp_text_is(file->project, work->job_project)));
        if (!project) {
            cp_fab_file_fail(results, CP_FAB_EXPORT, CP_FAB_OTHER_EXPORT, file->name, file->project);
        }
        if (!cp_text_is(file->coordinates, first->coordinates)) {
            cp_fab_file_fail(results, CP_FAB_EXPORT, CP_FAB_OTHER_EXPORT, file->name,
                             file->coordinates);
        }
    }
}

/* A drill file for another number of copper layers. A hole without plating
 * always goes through the complete board. */
static void drill_layers(CpFabWork *work)
{
    for (size_t i = 0U; i < work->files.count; ++i) {
        const CpFabFile *file = &work->files.files[i];
        CpDrillSpan span = {true, 0U, 0U};
        if (file->role != CP_FAB_ROLE_DRILL || !cp_drill_span(file->function, &span)) {
            continue;
        }
        bool complete = (bool)(span.from == 1U && (size_t)span.to == work->layer_count);
        if ((size_t)span.to > work->layer_count || (!span.plated && !complete)) {
            cp_fab_file_fail(&work->results, CP_FAB_LAYERS, CP_FAB_LAYER_ORDER, file->name,
                             file->function);
        }
    }
}

/* A value that is not there or cannot be read gives no result. */
static void compare_thickness(CpFabWork *work)
{
    int32_t thickness = 0;
    if (work->thickness == 0) {
        cp_fab_block(&work->results, CP_FAB_LAYERS, CP_FAB_MISSING_INPUT, "BoardThickness in gerber_job");
        return;
    }
    if (cp_fab_board_thickness(work, &thickness) != CP_FAB_READ_VALUE) {
        cp_fab_block(&work->results, CP_FAB_LAYERS, CP_FAB_MISSING_INPUT, "thickness in --board");
        return;
    }
    int64_t difference = (int64_t)thickness - work->thickness;
    if (difference > THICKNESS_STEP_NM || difference < -THICKNESS_STEP_NM) {
        job_differs(work, "The board has another thickness.");
    }
}

void cp_fab_check_files(CpFabWork *work)
{
    CpFabResults *results = &work->results;
    results->checks[CP_FAB_FILES].run = true;
    for (size_t i = 0U; i < sizeof needed / sizeof needed[0]; ++i) {
        missing_role(work, needed[i]);
    }
    for (size_t i = 0U; i < work->files.count; ++i) {
        results->checks[CP_FAB_FILES].examined++;
        duplicates(work, i);
    }
    bool job = read_job(work);
    uint32_t layers = work->stack.layers;
    layer_sequence(work);
    if (job && layers == 0U) {
        cp_fab_block(results, CP_FAB_LAYERS, CP_FAB_MISSING_INPUT, "LayerNumber in gerber_job");
    }
    if (layers > 0U && layers < (uint32_t)work->layer_count) {
        job_differs(work, "The package has more copper layers than LayerNumber.");
    }
    if (job && work->has_board) {
        compare_thickness(work);
    }
    drill_layers(work);
    one_export(work);
}

/* Compare one line of the record with the file in the directory. */
static bool record_file(CpFabWork *work, const CpFabJson *json, int item, bool *listed)
{
    char path[CP_NAME_CAP];
    char hash[CP_SHA256_CAP];
    char role[CP_FAB_ID_CAP];
    if (!cp_fab_json_known(json, item, "path role sha256")
        || !cp_fab_json_text(json, item, "path", path, sizeof path)
        || !cp_fab_json_text(json, item, "role", role, sizeof role)
        || !cp_fab_json_text(json, item, "sha256", hash, sizeof hash)) {
        return false;
    }
    size_t file = cp_fab_file_named(&work->files, path);
    work->results.checks[CP_FAB_RECORD].examined++;
    if (file == (size_t)CP_FAB_MAX_FILES) {
        cp_fab_file_fail(&work->results, CP_FAB_FILES, CP_FAB_MISSING_FILE, path, "");
        return true;
    }
    if (listed[file]) {
        return cp_fab_json_fail(json, item, "The record lists a file two times.");
    }
    listed[file] = true;
    if (!cp_text_is(work->files.files[file].sha256, hash)) {
        cp_fab_file_fail(&work->results, CP_FAB_RECORD, CP_FAB_HASH_MISMATCH, path, "");
    } else if (!cp_text_is(cp_fab_role_name(work->files.files[file].role), role)) {
        return cp_fab_json_fail(json, item, "The role of a file is not the function of its content.");
    }
    return true;
}

static bool record_files(CpFabWork *work, const CpFabJson *json, bool *listed)
{
    int list = cp_fab_json_list(json, 0, "files");
    if (list == CP_JSON_TREE_NONE) {
        return false;
    }
    int item = cp_json_tree_node(json->tree, list)->first;
    while (item != CP_JSON_TREE_NONE) {
        if (!record_file(work, json, item, listed)) {
            return false;
        }
        item = cp_json_tree_node(json->tree, item)->next;
    }
    return true;
}

static bool known_check(const char *name)
{
    bool known = false;
    for (size_t i = 0U; i < (size_t)CP_FAB_CHECK_COUNT; ++i) {
        known = (bool)(known || cp_text_is(cp_fab_check_name((CpFabCheckId)i), name));
    }
    return known;
}

/* Each exception names a check, a reason and its evidence. It changes no
 * result: the report counts it, and a person decides. */
static bool record_exceptions(CpFabWork *work, const CpFabJson *json)
{
    char value[CP_FAB_TEXT_CAP];
    int list = cp_fab_json_list(json, 0, "exceptions");
    if (list == CP_JSON_TREE_NONE) {
        return false;
    }
    int item = cp_json_tree_node(json->tree, list)->first;
    while (item != CP_JSON_TREE_NONE) {
        if (!cp_fab_json_known(json, item, "check reason evidence")
            || !cp_fab_json_text(json, item, "check", value, sizeof value)
            || !cp_fab_json_text(json, item, "reason", value, sizeof value)
            || !cp_fab_json_text(json, item, "evidence", value, sizeof value)) {
            return false;
        }
        if (!known_check(member_text(json->tree, item, "check"))) {
            return cp_fab_json_fail(json, item, "An exception names a check that does not exist.");
        }
        work->exceptions++;
        item = cp_json_tree_node(json->tree, item)->next;
    }
    return true;
}

static bool record_board(CpFabWork *work, const CpFabJson *json)
{
    char name[CP_NAME_CAP];
    char hash[CP_SHA256_CAP];
    int board = cp_json_tree_member(json->tree, 0, "board");
    if (board == CP_JSON_TREE_NONE) {
        return cp_fab_json_fail(json, 0, "The record must have the member board.");
    }
    if (!cp_fab_json_known(json, board, "file sha256")
        || !cp_fab_json_text(json, board, "file", name, sizeof name)
        || !cp_fab_json_text(json, board, "sha256", hash, sizeof hash)) {
        return false;
    }
    if (!cp_is_hex(hash, 64U, 64U)) {
        return cp_fab_json_fail(json, board, "sha256 must have 64 hexadecimal digits.");
    }
    if (!work->has_board) {
        cp_fab_block(&work->results, CP_FAB_RECORD, CP_FAB_MISSING_INPUT, "--board");
    } else if (!cp_text_is(work->board_sha256, hash)) {
        cp_fab_file_fail(&work->results, CP_FAB_RECORD, CP_FAB_BOARD_CHANGED, name, "");
    }
    return true;
}

static bool record_tools(const CpFabJson *json)
{
    char value[CP_FAB_TEXT_CAP];
    int tools = cp_json_tree_member(json->tree, 0, "tools");
    if (tools == CP_JSON_TREE_NONE) {
        return cp_fab_json_fail(json, 0, "The record must have the member tools.");
    }
    return (bool)(cp_fab_json_known(json, tools, "kicad copperline")
        && cp_fab_json_text(json, tools, "kicad", value, sizeof value)
        && cp_fab_json_text(json, tools, "copperline", value, sizeof value));
}

/* A file that the record does not list, and a file that no check knows. A record
 * does not make an unknown file acceptable. */
static void unexpected(CpFabWork *work, const bool *listed)
{
    for (size_t i = 0U; i < work->files.count; ++i) {
        const CpFabFile *file = &work->files.files[i];
        if (listed != NULL && !listed[i] && file->role != CP_FAB_ROLE_RECORD) {
            cp_fab_file_fail(&work->results, CP_FAB_RECORD, CP_FAB_NOT_IN_RECORD, file->name, "");
        }
        if (file->role == CP_FAB_ROLE_UNKNOWN && !file->unreadable) {
            cp_fab_file_fail(&work->results, CP_FAB_FILES, CP_FAB_UNEXPECTED_FILE, file->name, "");
        }
    }
}

void cp_fab_check_record(CpFabWork *work)
{
    CpError error;
    CpFabJson json = {&work->tree, "Package record", &error};
    bool listed[CP_FAB_MAX_FILES] = {false};
    size_t file = cp_fab_file_find(&work->files, CP_FAB_ROLE_RECORD, 0U);
    size_t len = 0U;
    cp_error_clear(&error);
    if (file == (size_t)CP_FAB_MAX_FILES) {
        cp_fab_block(&work->results, CP_FAB_RECORD, CP_FAB_MISSING_INPUT,
                     "copperline-package.json");
        unexpected(work, NULL);
        return;
    }
    work->results.checks[CP_FAB_RECORD].run = true;
    if (!cp_fab_file_load(&work->files, file, work->text, &len)
        || !cp_fab_json_open(&json, &work->tree, work->text, len, "copperline.fab-package.v1")
        || !cp_fab_json_known(&json, 0, "schema board tools files exceptions")
        || !record_board(work, &json) || !record_tools(&json)
        || !record_files(work, &json, listed) || !record_exceptions(work, &json)) {
        cp_fab_file_fail(&work->results, CP_FAB_RECORD, CP_FAB_UNREADABLE_FILE,
                         work->files.files[file].name, error.message);
        return;
    }
    unexpected(work, listed);
}
