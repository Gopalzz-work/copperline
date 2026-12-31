#include "requirements_input.h"
#include "review_internal.h"
#include "text.h"

/* The reader of a review file. Each member that the format does not define is
 * an error, and each error names its place in the file. */

typedef struct {
    const CpJsonTree *tree;
    CpReview *review;
    CpReviewFile *file;
    CpError *error;
} Loader;

static const char *const built_in[CP_REVIEW_IN_COUNT] = {
    "requirements", "design", "toolchain"};

bool cp_review_refuse(CpError *error, const char *reason, const char *message, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *name)
{
    char text[CP_ERROR_CAP];
    CpText out;
    cp_text_init(&out, text, sizeof text);
    cp_text_add(&out, message);
    if (name != NULL) {
        cp_text_add(&out, " Name: ");
        cp_text_add(&out, name);
    }
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason,
        out.failed ? message : text,
        "Correct the review file or the file that it names, and run the command again.");
    return false;
}

static bool fail(const Loader *l, int node, const char *message)
{
    char place[CP_NAME_CAP];
    cp_json_tree_path(l->tree, node, place, sizeof place);
    return cp_review_refuse(l->error, "invalid_review", message, place);
}

/* Members */

static bool is_kind(const Loader *l, int node, CpJsonTokenKind kind) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpJsonNode *n = cp_json_tree_node(l->tree, node);
    return (bool)(n != NULL && n->kind == kind);
}

static size_t children(const Loader *l, int node, int *first)
{
    const CpJsonNode *n = cp_json_tree_node(l->tree, node);
    *first = n == NULL ? CP_JSON_TREE_NONE : n->first;
    return n == NULL ? 0U : n->count;
}

static int next_of(const Loader *l, int node)
{
    const CpJsonNode *n = cp_json_tree_node(l->tree, node);
    return n == NULL ? CP_JSON_TREE_NONE : n->next;
}

/* The node is an object with no other members. */
static bool members(const Loader *l, int object, const char *const *keys,
                    size_t key_count)
{
    int child = CP_JSON_TREE_NONE;
    if (!is_kind(l, object, CP_JSON_TOKEN_OBJECT_BEGIN)) {
        return fail(l, object, "An object is required.");
    }
    const size_t count = children(l, object, &child);
    for (size_t i = 0U; i < count; ++i) {
        size_t k = 0U;
        while (k < key_count
               && !cp_text_is(cp_json_tree_key(l->tree, child), keys[k])) {
            k++;
        }
        if (k == key_count) {
            return fail(l, child, "The review file has an unknown member.");
        }
        child = next_of(l, child);
    }
    return true;
}

/* Read a required text that is not empty. */
static bool read_text(const Loader *l, int object, const char *key, char *out, // NOLINT(bugprone-easily-swappable-parameters)
                      size_t cap)
{
    const int node = cp_json_tree_member(l->tree, object, key);
    if (node < 0) {
        return cp_review_refuse(l->error, "invalid_review",
            "The review file has no member with this name, or not at each necessary place.",
            key);
    }
    const char *text = cp_json_tree_text(l->tree, node);
    if (!is_kind(l, node, CP_JSON_TOKEN_STRING) || text[0] == '\0'
        || !cp_text_clean(text, cap, CP_TEXT_NAME)
        || !cp_copy(out, cap, text)) {
        return fail(l, node,
            "A text is required that is not empty, not too long and without control characters.");
    }
    return true;
}

static bool read_optional(const Loader *l, int object, const char *key, // NOLINT(bugprone-easily-swappable-parameters)
                          char *out, size_t cap)
{
    out[0] = '\0';
    return (bool)(cp_json_tree_member(l->tree, object, key) < 0
                  || read_text(l, object, key, out, cap));
}

static bool read_hash(const Loader *l, int object, const char *key,
                      char out[CP_SHA256_CAP])
{
    return (bool)(read_text(l, object, key, out, CP_SHA256_CAP)
                  && (cp_sha256_text_ok(out)
                      || fail(l, cp_json_tree_member(l->tree, object, key),
                              "64 lowercase hexadecimal digits are required.")));
}

/* A path below the directory of the review file. */
static bool read_path(const Loader *l, int object, const char *key,
                      char out[CP_SHEET_FILE_CAP])
{
    if (!read_text(l, object, key, out, CP_SHEET_FILE_CAP)) {
        return false;
    }
    return (bool)(cp_is_relative_name(out)
        || cp_review_refuse(l->error, "path_escape",
            "A path must be relative to the directory of the review file, stay in it, and use '/'.",
            out));
}

/* The items of a required list. */
static bool read_list(const Loader *l, int object, const char *key,
                      int *first, size_t *count)
{
    const int node = cp_json_tree_member(l->tree, object, key);
    if (!is_kind(l, node, CP_JSON_TOKEN_ARRAY_BEGIN)) {
        return cp_review_refuse(l->error, "invalid_review",
                                "This member must be a list.", key);
    }
    *count = children(l, node, first);
    return true;
}

static bool is_id(const char *id)
{
    for (size_t i = 0U; id[i] != '\0'; ++i) {
        const char c = id[i];
        const bool word = (bool)((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                                 || (c >= '0' && c <= '9'));
        if (!word && (i == 0U || (c != '.' && c != '_' && c != '-'))) {
            return false;
        }
    }
    return true;
}

/* A new name for an input or an item. */
static bool read_id(const Loader *l, int object, char out[CP_REVIEW_ID_CAP])
{
    if (!read_text(l, object, "id", out, CP_REVIEW_ID_CAP)) {
        return false;
    }
    bool reserved = (bool)(cp_text_is(out, CP_REVIEW_FINAL)
                           || cp_text_is(out, CP_REVIEW_ALL));
    for (size_t i = 0U; i < (size_t)CP_REVIEW_IN_COUNT; ++i) {
        reserved = (bool)(reserved || cp_text_is(out, built_in[i]));
    }
    if (reserved) {
        return cp_review_refuse(l->error, "reserved_id",
            "Copperline uses this name. Use another name.", out);
    }
    return (bool)(is_id(out)
        || fail(l, cp_json_tree_member(l->tree, object, "id"),
            "A name has letters, digits, '.', '_' and '-' only, and starts with a letter or a digit."));
}

/* Inputs */

static size_t find_input(const CpReview *review, const char *id)
{
    size_t i = 0U;
    while (i < review->input_count
           && !cp_text_is(review->inputs[i].id, id)) {
        i++;
    }
    return i;
}

/* A known input that is not in the list before. */
static bool take_input(const Loader *l, const char *id, const size_t *used, // NOLINT(bugprone-easily-swappable-parameters)
                       size_t used_count, size_t *out)
{
    *out = find_input(l->review, id);
    if (*out >= l->review->input_count) {
        return cp_review_refuse(l->error, "unknown_input",
            "This name is not an input of the review file. An input can be made from the inputs before it only.",
            id);
    }
    for (size_t i = 0U; i < used_count; ++i) {
        if (used[i] == *out) {
            return cp_review_refuse(l->error, "duplicate_id",
                "One list names the same input two times.", id);
        }
    }
    return true;
}

static bool uses_ok(const Loader *l, size_t count, const char *key)
{
    return (bool)((count > 0U && count <= (size_t)CP_REVIEW_MAX_USES)
        || cp_review_refuse(l->error, "invalid_review",
            "This list must have 1 to 16 inputs. Without an input, a change cannot make a result or a decision obsolete.",
            key));
}

/* The member "inputs" of a result, or "made_from" of an input. name is what the
 * list belongs to. */
static bool read_uses(const Loader *l, int object, const char *key, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *name, CpReviewUse *uses, size_t *use_count)
{
    static const char *const keys[] = {"id", "sha256"};
    size_t used[CP_REVIEW_MAX_USES] = {0};
    char id[CP_REVIEW_ID_CAP];
    int node = CP_JSON_TREE_NONE;
    size_t count = 0U;
    if (!read_list(l, object, key, &node, &count)
        || !uses_ok(l, count, name)) {
        return false;
    }
    for (size_t i = 0U; i < count && i < (size_t)CP_REVIEW_MAX_USES; ++i) {
        CpReviewUse *use = &uses[i];
        if (!members(l, node, keys, 2U)
            || !read_text(l, node, "id", id, sizeof id)
            || !take_input(l, id, used, i, &used[i])
            || !read_hash(l, node, "sha256", use->hash)) {
            return false;
        }
        use->input = used[i];
        node = next_of(l, node);
    }
    *use_count = count;
    return true;
}

static bool uses_input(const CpReviewUse *uses, size_t count, size_t input) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t i = 0U;
    while (i < count && uses[i].input != input) {
        i++;
    }
    return (bool)(i < count);
}

/* True when a file of this kind comes from the project, so an older file can
 * show another design. */
static bool is_made_kind(const char *kind)
{
    return (bool)(cp_text_is(kind, CP_REVIEW_KIND_BOM)
                  || cp_text_is(kind, CP_REVIEW_KIND_DRAWINGS)
                  || cp_text_is(kind, CP_REVIEW_KIND_SCHEMATIC)
                  || cp_text_is(kind, CP_REVIEW_KIND_TEST_POINTS));
}

static bool read_kind(const Loader *l, int node, CpReviewInput *input)
{
    static const char *const kinds[] = {"part", "profile", "model", "library",
        "file", "evidence", CP_REVIEW_KIND_BOM, CP_REVIEW_KIND_DRAWINGS,
        CP_REVIEW_KIND_ASSUMPTIONS, CP_REVIEW_KIND_SIMULATION,
        CP_REVIEW_KIND_CONSTRAINTS, CP_REVIEW_KIND_TEST_POINTS,
        CP_REVIEW_KIND_BENCH, CP_REVIEW_KIND_SCHEMATIC, CP_REVIEW_KIND_CHECK};
    const size_t count = sizeof kinds / sizeof kinds[0];
    size_t kind = 0U;
    if (!read_text(l, node, "kind", input->kind, sizeof input->kind)) {
        return false;
    }
    while (kind < count && !cp_text_is(input->kind, kinds[kind])) {
        kind++;
    }
    return (bool)(kind < count
        || fail(l, cp_json_tree_member(l->tree, node, "kind"),
            "The kind must be part, profile, model, library, file, evidence, bom, drawings, assumptions, simulation, constraints, test_points, bench_procedure, schematic_check or check."));
}

/* A file that KiCad helps to make depends on the design and on the KiCad
 * version. */
static bool read_made_from(const Loader *l, int node, CpReviewInput *input)
{
    const size_t design = (size_t)CP_REVIEW_IN_DESIGN;
    const bool made = is_made_kind(input->kind);
    if (cp_json_tree_member(l->tree, node, "made_from") < 0) {
        return (bool)(!made || fail(l, node,
            "An input of the kind bom, drawings, test_points or schematic_check needs the member 'made_from' with the inputs 'design' and 'toolchain'."));
    }
    if (!read_uses(l, node, "made_from", input->id, input->uses,
                   &input->use_count)) {
        return false;
    }
    const bool from_design = uses_input(input->uses, input->use_count, design);
    if ((made && !from_design)
        || (from_design
            && !uses_input(input->uses, input->use_count,
                           (size_t)CP_REVIEW_IN_TOOLCHAIN))) {
        return fail(l, node,
            "A file that is made from the design also depends on the KiCad version. Give the inputs 'design' and 'toolchain' with their hashes in 'made_from'.");
    }
    return true;
}

static bool read_input(const Loader *l, int node)
{
    static const char *const keys[] = {"id", "kind", "path", "made_from"};
    CpReview *review = l->review;
    if (review->input_count >= (size_t)CP_REVIEW_MAX_INPUTS) {
        return cp_review_refuse(l->error, "limit_exceeded",
                                "The review file has too many inputs.", NULL);
    }
    CpReviewInput *input = &review->inputs[review->input_count];
    if (!members(l, node, keys, 4U) || !read_id(l, node, input->id)
        || !read_kind(l, node, input)
        || !read_path(l, node, "path", input->path)
        || !read_made_from(l, node, input)) {
        return false;
    }
    if (find_input(review, input->id) < review->input_count) {
        return cp_review_refuse(l->error, "duplicate_id",
                                "Two inputs have the same name.", input->id);
    }
    review->input_count++;
    return true;
}

static bool read_inputs(const Loader *l)
{
    CpReview *review = l->review;
    int node = CP_JSON_TREE_NONE;
    size_t count = 0U;
    for (size_t i = 0U; i < (size_t)CP_REVIEW_IN_COUNT; ++i) {
        (void)cp_copy(review->inputs[i].id, sizeof review->inputs[i].id,
                      built_in[i]);
        (void)cp_copy(review->inputs[i].kind, sizeof review->inputs[i].kind,
                      built_in[i]);
    }
    review->input_count = (size_t)CP_REVIEW_IN_COUNT;
    (void)cp_copy(review->inputs[CP_REVIEW_IN_DESIGN].path,
                  sizeof review->inputs[0].path, l->file->project);
    if (!read_path(l, 0, "requirements",
                   review->inputs[CP_REVIEW_IN_REQUIREMENTS].path)
        || !read_list(l, 0, "inputs", &node, &count)) {
        return false;
    }
    for (size_t i = 0U; i < count; ++i) {
        if (!read_input(l, node)) {
            return false;
        }
        node = next_of(l, node);
    }
    return true;
}

/* Results */

static bool read_evidence(const Loader *l, int object, CpReviewRow *result)
{
    static const char *const keys[] = {"path", "sha256"};
    const int node = cp_json_tree_member(l->tree, object, "evidence");
    return (bool)(node < 0
                  || (members(l, node, keys, 2U)
                      && read_path(l, node, "path", result->evidence)
                      && read_hash(l, node, "sha256", result->evidence_hash)));
}

static bool read_outcome(const Loader *l, int object, CpReviewRow *result)
{
    static const CpEvidenceState states[3] = {CP_EVIDENCE_PASS,
        CP_EVIDENCE_FAIL, CP_EVIDENCE_NOT_APPLICABLE};
    char outcome[24];
    if (!read_text(l, object, "outcome", outcome, sizeof outcome)
        || !read_text(l, object, "reason", result->note, sizeof result->note)) {
        return false;
    }
    result->claimed = true;
    for (size_t i = 0U; i < 3U; ++i) {
        if (cp_text_is(outcome, cp_evidence_state_name(states[i]))) {
            result->original = states[i];
            return true;
        }
    }
    return fail(l, cp_json_tree_member(l->tree, object, "outcome"),
                "The outcome must be pass, fail or not_applicable.");
}

static bool read_measured(const Loader *l, int object, CpReviewRow *result)
{
    static const char *const keys[] = {"value", "unit"};
    char value[32];
    char unit[16];
    const int node = cp_json_tree_member(l->tree, object, "measured");
    if (cp_json_tree_member(l->tree, object, "reason") >= 0) {
        return fail(l, object,
            "A measured value has no reason. Copperline compares it with the limits.");
    }
    if (!members(l, node, keys, 2U)
        || !read_text(l, node, "value", value, sizeof value)
        || !read_text(l, node, "unit", unit, sizeof unit)) {
        return false;
    }
    result->has_measured = true;
    return (bool)(cp_requirements_parse_quantity(value, unit,
                                                 &result->measured)
        || fail(l, node,
            "The value must be a decimal text with 6 digits or less after the point, and the unit must be known."));
}

static bool has_slash(const char *name)
{
    size_t i = 0U;
    while (name[i] != '\0' && name[i] != '/') {
        i++;
    }
    return (bool)(name[i] == '/');
}

/* "REQUIREMENT/case/method". Only the method can have a "/". */
static bool read_key(const Loader *l, int object, char out[CP_REVIEW_KEY_CAP])
{
    static const char *const keys[3] = {"requirement", "case", "method"};
    char part[CP_REQ_METHOD_CAP];
    CpText text;
    cp_text_init(&text, out, CP_REVIEW_KEY_CAP);
    for (size_t i = 0U; i < 3U; ++i) {
        if (!read_text(l, object, keys[i], part, sizeof part)) {
            return false;
        }
        if (i < 2U && has_slash(part)) {
            return fail(l, cp_json_tree_member(l->tree, object, keys[i]),
                        "This name cannot have a '/'.");
        }
        cp_text_add(&text, i == 0U ? "" : "/");
        cp_text_add(&text, part);
    }
    return (bool)(!text.failed || fail(l, object, "The names are too long."));
}

/* ASCII only, so it does not depend on the locale. */
static int lower(char c)
{
    return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c;
}

static bool names_kicad(const char *tool)
{
    static const char word[] = "kicad";
    size_t matched = 0U;
    for (size_t i = 0U; tool[i] != '\0' && word[matched] != '\0'; ++i) {
        /* Only the first letter of the word can start it again. */
        if (lower(tool[i]) != word[matched]) {
            matched = 0U;
        }
        matched += lower(tool[i]) == word[matched] ? 1U : 0U;
    }
    return (bool)(word[matched] == '\0');
}

/* Another KiCad can give another answer for the same files. Without this input,
 * the result would stay current. */
static bool toolchain_ok(const Loader *l, int node, const CpReviewRow *result)
{
    const bool needed =
        (bool)(cp_review_row_uses(result, (size_t)CP_REVIEW_IN_DESIGN)
               || names_kicad(result->tool));
    return (bool)(!needed
        || cp_review_row_uses(result, (size_t)CP_REVIEW_IN_TOOLCHAIN)
        || fail(l, node,
            "A result that uses the input 'design', or a tool with 'KiCad' in its name, also depends on the KiCad version. Add the input 'toolchain' with its hash to the 'inputs' of this result."));
}

static bool read_result(const Loader *l, int node)
{
    static const char *const keys[] = {"requirement", "case", "method",
        "measured", "outcome", "reason", "tool", "requirement_sha256",
        "evidence", "inputs"};
    CpReviewFile *file = l->file;
    if (file->result_count >= (size_t)CP_REVIEW_MAX_ROWS) {
        return cp_review_refuse(l->error, "limit_exceeded",
                                "The review file has too many results.", NULL);
    }
    CpReviewRow *result = &file->results[file->result_count];
    cp_zero_bytes(result, sizeof *result);
    if (!members(l, node, keys, 10U) || !read_key(l, node, result->key)) {
        return false;
    }
    const bool measured =
        (bool)(cp_json_tree_member(l->tree, node, "measured") >= 0);
    if (measured == (bool)(cp_json_tree_member(l->tree, node, "outcome") >= 0)) {
        return fail(l, node, "A result has either 'measured' or 'outcome'.");
    }
    if (!(measured ? read_measured(l, node, result)
                   : read_outcome(l, node, result))
        || !(measured ? read_text(l, node, "tool", result->tool,
                                  sizeof result->tool)
                      : read_optional(l, node, "tool", result->tool,
                                      sizeof result->tool))
        || !read_hash(l, node, "requirement_sha256", result->requirement_hash)
        || !read_evidence(l, node, result)
        || !read_uses(l, node, "inputs", result->key, result->uses,
                      &result->use_count)
        || !toolchain_ok(l, node, result)) {
        return false;
    }
    file->result_count++;
    return true;
}

/* Items */

static bool read_item_inputs(const Loader *l, int object, CpReviewItem *item)
{
    int node = CP_JSON_TREE_NONE;
    size_t count = 0U;
    if (!read_list(l, object, "inputs", &node, &count)
        || !uses_ok(l, count, item->id)) {
        return false;
    }
    for (size_t i = 0U; i < count && i < (size_t)CP_REVIEW_MAX_USES; ++i) {
        if (!is_kind(l, node, CP_JSON_TOKEN_STRING)) {
            return fail(l, node, "The name of an input is required.");
        }
        if (!take_input(l, cp_json_tree_text(l->tree, node), item->inputs, i,
                        &item->inputs[i])) {
            return false;
        }
        node = next_of(l, node);
    }
    item->input_count = count;
    return true;
}

static bool take_after(const Loader *l, int node, CpReviewItem *item)
{
    const char *id = cp_json_tree_text(l->tree, node);
    const size_t found = is_kind(l, node, CP_JSON_TOKEN_STRING)
        ? cp_review_find_item(l->review, id) : l->review->item_count;
    if (found >= l->review->item_count) {
        return fail(l, node, "'after' names earlier items only.");
    }
    for (size_t i = 0U; i < item->after_count; ++i) {
        if (item->after[i] == found) {
            return cp_review_refuse(l->error, "duplicate_id",
                "An item names the same earlier item two times.", id);
        }
    }
    item->after[item->after_count] = found;
    item->after_count++;
    return true;
}

/* Only earlier items, so that there is no circle. */
static bool read_after(const Loader *l, int object, CpReviewItem *item)
{
    int node = CP_JSON_TREE_NONE;
    size_t count = 0U;
    if (!read_list(l, object, "after", &node, &count)) {
        return false;
    }
    if (count > (size_t)CP_REVIEW_MAX_USES) {
        return cp_review_refuse(l->error, "limit_exceeded",
            "An item can be after 16 other items at most.", item->id);
    }
    for (size_t i = 0U; i < count && i < (size_t)CP_REVIEW_MAX_USES; ++i) {
        if (!take_after(l, node, item)) {
            return false;
        }
        node = next_of(l, node);
    }
    return true;
}

static bool read_item(const Loader *l, int node)
{
    static const char *const keys[] = {"id", "title", "risk", "inputs",
                                       "after"};
    CpReview *review = l->review;
    /* One place is for the item that Copperline adds. */
    if (review->item_count + 1U >= (size_t)CP_REVIEW_MAX_ITEMS) {
        return cp_review_refuse(l->error, "limit_exceeded",
                                "The review file has too many items.", NULL);
    }
    CpReviewItem *item = &review->items[review->item_count];
    if (!members(l, node, keys, 5U) || !read_id(l, node, item->id)
        || !read_text(l, node, "title", item->title, sizeof item->title)
        || !read_text(l, node, "risk", item->risk, sizeof item->risk)
        || !read_item_inputs(l, node, item) || !read_after(l, node, item)) {
        return false;
    }
    if (cp_review_find_item(review, item->id) < review->item_count) {
        return cp_review_refuse(l->error, "duplicate_id",
                                "Two items have the same name.", item->id);
    }
    review->item_count++;
    return true;
}

static bool read_each(const Loader *l, const char *key,
                      bool (*read)(const Loader *, int))
{
    int node = CP_JSON_TREE_NONE;
    size_t count = 0U;
    if (!read_list(l, 0, key, &node, &count)) {
        return false;
    }
    for (size_t i = 0U; i < count; ++i) {
        if (!read(l, node)) {
            return false;
        }
        node = next_of(l, node);
    }
    return true;
}

/* Document */

/* Too large for the stack. The engine has one thread. */
static CpJsonTree tree; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static bool read_document(const Loader *l)
{
    static const char *const keys[] = {"schema", "project", "requirements",
                                       "inputs", "results", "items"};
    char schema[48];
    if (!members(l, 0, keys, 6U)
        || !read_text(l, 0, "schema", schema, sizeof schema)) {
        return false;
    }
    if (!cp_text_is(schema, CP_REVIEW_SCHEMA)) {
        return cp_review_refuse(l->error, "unsupported_schema",
            "The schema must be " CP_REVIEW_SCHEMA ".", schema);
    }
    if (!read_text(l, 0, "project", l->file->project,
                   sizeof l->file->project)) {
        return false;
    }
    /* cp_review_find looks only next to the project. A project at another
     * place would keep its approvals after a recovery. */
    if (!cp_review_project_name_ok(l->file->project)) {
        return cp_review_refuse(l->error, "path_escape",
            "The project must be a directory next to the review file.",
            l->file->project);
    }
    return (bool)(read_inputs(l) && read_each(l, "results", read_result)
                  && read_each(l, "items", read_item));
}

bool cp_review_parse(const char *text, size_t length, CpReview *review,
                     CpReviewFile *file, CpError *error)
{
    const Loader loader = {&tree, review, file, error};
    if (text == NULL || review == NULL || file == NULL || error == NULL) {
        return false;
    }
    cp_zero_bytes(review->inputs, sizeof review->inputs);
    cp_zero_bytes(review->items, sizeof review->items);
    review->input_count = 0U;
    review->item_count = 0U;
    file->result_count = 0U;
    file->project[0] = '\0';
    const CpJsonTreeStatus status = cp_json_tree_parse(&tree, text, length);
    if (status == CP_JSON_TREE_LIMIT) {
        return cp_review_refuse(error, "limit_exceeded",
            "The review file has too many bytes, values or levels.", NULL);
    }
    if (status == CP_JSON_TREE_DUPLICATE_KEY) {
        return fail(&loader, tree.error_node,
                    "The review file has a repeated member.");
    }
    if (status != CP_JSON_TREE_OK) {
        return cp_review_refuse(error, "invalid_review",
                                "The review file is not valid JSON.", NULL);
    }
    return read_document(&loader);
}

bool cp_review_project_name_ok(const char *name)
{
    return (bool)(cp_is_relative_name(name) && !has_slash(name));
}

bool cp_review_parse_project(const char *text, size_t length,
                             char out[CP_NAME_CAP])
{
    out[0] = '\0';
    if (cp_json_tree_parse(&tree, text, length) != CP_JSON_TREE_OK) {
        return false;
    }
    const int node = cp_json_tree_member(&tree, 0, "project");
    const CpJsonNode *n = cp_json_tree_node(&tree, node);
    if (n != NULL && n->kind == CP_JSON_TOKEN_STRING) {
        /* A name that is too long is not the name of a project. */
        if (!cp_copy(out, CP_NAME_CAP, cp_json_tree_text(&tree, node))) {
            out[0] = '\0';
        }
    }
    return true;
}
