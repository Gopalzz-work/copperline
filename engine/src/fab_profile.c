#include "fab_profile.h"
#include "text.h"

enum {
    /* 1 oz of copper is 35 um. KiCad and the profiles both use this value. */
    OUNCE_NM = 35000,
    MICRO = 1000000,
    MAX_LAYERS = 64,
    /* A stack-up of KiCad has the sum of its layers, for example 0.7998 mm. */
    THICKNESS_STEP_NM = 10000
};

static const char position_name[] = "hole_position_tolerance";

static bool is_tolerance(size_t id)
{
    return (bool)(id + (size_t)CP_FAB_BOARD_LENGTH == (size_t)CP_FAB_PLATED_HOLE_TOLERANCE
                  || id + (size_t)CP_FAB_BOARD_LENGTH == (size_t)CP_FAB_NPTH_HOLE_TOLERANCE);
}

/* The check looks only at objects that are near each other. */
static bool is_distance(size_t id)
{
    CpFabCheckId check = (CpFabCheckId)(id + (size_t)CP_FAB_BOARD_LENGTH);
    return (bool)(check == CP_FAB_CLEARANCE || check == CP_FAB_SILK_CLEARANCE
                  || check == CP_FAB_ANNULAR_WIDTH || check == CP_FAB_VIA_ANNULAR_WIDTH
                  || (check >= CP_FAB_HOLE_TO_HOLE && check <= CP_FAB_EDGE_CLEARANCE));
}

static size_t limit_id(const char *name)
{
    for (size_t i = 0U; i < (size_t)CP_FAB_LIMIT_COUNT; ++i) {
        if (cp_text_is(name, cp_fab_check_name((CpFabCheckId)(i + (size_t)CP_FAB_BOARD_LENGTH)))) {
            return i;
        }
    }
    return cp_text_is(name, position_name) ? (size_t)CP_FAB_HOLE_POSITION
        : (size_t)CP_FAB_LIMIT_IDS;
}

static int first_item(const CpFabJson *json, int list)
{
    return cp_json_tree_node(json->tree, list)->first;
}

static int next_item(const CpFabJson *json, int item)
{
    return cp_json_tree_node(json->tree, item)->next;
}

static bool new_source(const CpFabProfile *profile, const char *id)
{
    for (size_t i = 0U; i < profile->source_count; ++i) {
        if (cp_text_is(profile->sources[i].id, id)) {
            return false;
        }
    }
    return true;
}

static bool read_sources(const CpFabJson *json, CpFabProfile *profile)
{
    int list = cp_fab_json_list(json, 0, "sources");
    if (list == CP_JSON_TREE_NONE) {
        return false;
    }
    for (int item = first_item(json, list); item != CP_JSON_TREE_NONE; item = next_item(json, item)) {
        if (profile->source_count >= (size_t)CP_FAB_MAX_SOURCES) {
            return cp_fab_json_fail(json, item, "The profile has too many sources.");
        }
        CpFabSource *source = &profile->sources[profile->source_count];
        if (!cp_fab_json_known(json, item, "id document read")
            || !cp_fab_json_text(json, item, "id", source->id, sizeof source->id)
            || !cp_fab_json_text(json, item, "document", source->document, sizeof source->document)
            || !cp_fab_json_text(json, item, "read", source->read, sizeof source->read)) {
            return false;
        }
        if (!cp_fab_json_date(source->read)) {
            return cp_fab_json_fail(json, item, "The member read must be a date such as 2026-12-23.");
        }
        if (!new_source(profile, source->id)) {
            return cp_fab_json_fail(json, item, "Two sources have the same id.");
        }
        profile->source_count++;
    }
    return true;
}

static bool whole_layers(const CpFabNumber *number, uint32_t *layers)
{
    if (!number->given || number->value < (int32_t)MICRO
        || number->value % (int32_t)MICRO != 0
        || number->value / (int32_t)MICRO > (int32_t)MAX_LAYERS) {
        return false;
    }
    *layers = (uint32_t)(number->value / (int32_t)MICRO);
    return true;
}

static bool read_numbers(const CpFabJson *json, int list, int32_t *values, size_t *count)
{
    for (int item = first_item(json, list); item != CP_JSON_TREE_NONE; item = next_item(json, item)) {
        if (*count >= (size_t)CP_FAB_MAX_VALUES) {
            return cp_fab_json_fail(json, item, "The list has too many values.");
        }
        if (!cp_fab_json_value(json, item, &values[*count])) {
            return false;
        }
        if (values[*count] <= 0) {
            return cp_fab_json_fail(json, item, "The value must be more than 0.");
        }
        (*count)++;
    }
    return *count > 0U ? true : cp_fab_json_fail(json, list, "The list is empty.");
}

static bool read_board(const CpFabJson *json, int item, CpFabBoardClass *board)
{
    CpFabNumber low = {0, false};
    CpFabNumber high = {0, false};
    CpFabNumber outer = {0, false};
    if (!cp_fab_json_known(json, item, "id layers_min layers_max outer_copper_oz inner_copper_oz")
        || !cp_fab_json_text(json, item, "id", board->id, sizeof board->id)
        || !cp_fab_json_number(json, item, "layers_min", &low)
        || !cp_fab_json_number(json, item, "layers_max", &high)
        || !cp_fab_json_number(json, item, "outer_copper_oz", &outer)) {
        return false;
    }
    if (!whole_layers(&low, &board->layers_min) || !whole_layers(&high, &board->layers_max)
        || board->layers_min > board->layers_max) {
        return cp_fab_json_fail(json, item, "layers_min and layers_max must be whole numbers from 1 to 64, in order.");
    }
    if (!outer.given || outer.value <= 0) {
        return cp_fab_json_fail(json, item, "outer_copper_oz must be more than 0.");
    }
    board->outer = outer.value;
    board->inner_count = 0U;
    if (board->layers_max <= 2U) {
        return cp_json_tree_member(json->tree, item, "inner_copper_oz") == CP_JSON_TREE_NONE ? true
            : cp_fab_json_fail(json, item, "A board of 1 or 2 layers has no inner copper.");
    }
    int list = cp_fab_json_list(json, item, "inner_copper_oz");
    return (bool)(list != CP_JSON_TREE_NONE
                  && read_numbers(json, list, board->inner, &board->inner_count));
}

static bool new_board(const CpFabProfile *profile, const CpFabBoardClass *board)
{
    for (size_t i = 0U; i < profile->board_count; ++i) {
        const CpFabBoardClass *other = &profile->boards[i];
        bool overlap = (bool)(other->outer == board->outer
            && other->layers_min <= board->layers_max
            && board->layers_min <= other->layers_max);
        if (overlap || cp_text_is(other->id, board->id)) {
            return false;
        }
    }
    return true;
}

static bool read_boards(const CpFabJson *json, CpFabProfile *profile)
{
    int list = cp_fab_json_list(json, 0, "boards");
    if (list == CP_JSON_TREE_NONE) {
        return false;
    }
    for (int item = first_item(json, list); item != CP_JSON_TREE_NONE; item = next_item(json, item)) {
        if (profile->board_count >= (size_t)CP_FAB_MAX_BOARDS) {
            return cp_fab_json_fail(json, item, "The profile has too many kinds of boards.");
        }
        CpFabBoardClass *board = &profile->boards[profile->board_count];
        if (!read_board(json, item, board)) {
            return false;
        }
        if (!new_board(profile, board)) {
            return cp_fab_json_fail(json, item, "Two kinds of boards have the same id, or the same layers and outer copper.");
        }
        profile->board_count++;
    }
    return profile->board_count > 0U ? true : cp_fab_json_fail(json, list, "The list is empty.");
}

static bool limit_boards(const CpFabJson *json, int item, const CpFabProfile *profile,
                         uint32_t *boards)
{
    if (cp_json_tree_member(json->tree, item, "boards") == CP_JSON_TREE_NONE) {
        *boards = ((uint32_t)1U << (uint32_t)profile->board_count) - 1U;
        return true;
    }
    int list = cp_fab_json_list(json, item, "boards");
    *boards = 0U;
    if (list == CP_JSON_TREE_NONE) {
        return false;
    }
    for (int name = first_item(json, list); name != CP_JSON_TREE_NONE; name = next_item(json, name)) {
        size_t found = 0U;
        while (found < profile->board_count
               && !cp_text_is(profile->boards[found].id, cp_json_tree_text(json->tree, name))) {
            found++;
        }
        if (found == profile->board_count) {
            return cp_fab_json_fail(json, name, "The profile has no board with this id.");
        }
        *boards |= (uint32_t)1U << (uint32_t)found;
    }
    return *boards != 0U ? true : cp_fab_json_fail(json, list, "The list is empty.");
}

static bool positive(const CpFabNumber *number)
{
    return (bool)(!number->given || number->value >= 0);
}

/* Check that the numbers of a limit make sense together. */
static bool check_numbers(const CpFabJson *json, int item, const CpFabLimit *limit)
{
    bool range = (bool)(limit->min.given || limit->max.given || limit->recommended.given
                        || limit->value_count > 0U);
    bool tolerance = (bool)(limit->plus.given && limit->minus.given);
    if (!positive(&limit->min) || !positive(&limit->max) || !positive(&limit->recommended)
        || !positive(&limit->plus) || !positive(&limit->minus)) {
        return cp_fab_json_fail(json, item, "A limit cannot be negative. Write a tolerance as plus and minus without a sign.");
    }
    if (is_tolerance(limit->id) ? !tolerance || range : !range || limit->plus.given || limit->minus.given) {
        return cp_fab_json_fail(json, item, "A hole tolerance needs plus and minus. Each other limit needs min, max, recommended or values.");
    }
    if (limit->id == (size_t)CP_FAB_HOLE_POSITION && !limit->max.given) {
        return cp_fab_json_fail(json, item, "The position tolerance needs max.");
    }
    if (is_distance(limit->id) && (limit->max.given || limit->value_count > 0U)) {
        return cp_fab_json_fail(json, item, "A distance can only have min and recommended.");
    }
    if (limit->thinner_than.given && limit->thinner_than.value <= 0) {
        return cp_fab_json_fail(json, item, "thinner_than must be more than 0.");
    }
    if ((limit->min.given && limit->max.given && limit->min.value > limit->max.value)
        || (limit->min.given && limit->recommended.given
            && limit->min.value > limit->recommended.value)) {
        return cp_fab_json_fail(json, item, "min is more than max or more than recommended.");
    }
    return true;
}

static bool limit_values(const CpFabJson *json, int item, CpFabLimit *limit)
{
    limit->value_count = 0U;
    if (cp_json_tree_member(json->tree, item, "values") != CP_JSON_TREE_NONE) {
        int list = cp_fab_json_list(json, item, "values");
        if (list == CP_JSON_TREE_NONE
            || !read_numbers(json, list, limit->values, &limit->value_count)) {
            return false;
        }
    }
    return (bool)(cp_fab_json_number(json, item, "min", &limit->min)
        && cp_fab_json_number(json, item, "max", &limit->max)
        && cp_fab_json_number(json, item, "recommended", &limit->recommended)
        && cp_fab_json_number(json, item, "plus", &limit->plus)
        && cp_fab_json_number(json, item, "minus", &limit->minus)
        && cp_fab_json_number(json, item, "thinner_than", &limit->thinner_than)
        && check_numbers(json, item, limit));
}

/* Each number needs a source that says where and when a person can read it. */
static bool limit_source(const CpFabJson *json, int item, const CpFabProfile *profile,
                         CpFabLimit *limit)
{
    char source[CP_FAB_ID_CAP];
    char unit[8];
    if (!cp_fab_json_text(json, item, "source", source, sizeof source)
        || !cp_fab_json_text(json, item, "evidence", limit->evidence, sizeof limit->evidence)
        || !cp_fab_json_text(json, item, "unit", unit, sizeof unit)) {
        return false;
    }
    if (!cp_text_is(unit, "mm")) {
        return cp_fab_json_fail(json, item, "The unit must be mm.");
    }
    limit->source = 0U;
    while (limit->source < profile->source_count
           && !cp_text_is(profile->sources[limit->source].id, source)) {
        limit->source++;
    }
    return limit->source < profile->source_count ? true
        : cp_fab_json_fail(json, item, "The profile has no source with this id.");
}

static bool read_limit(const CpFabJson *json, int item, CpFabProfile *profile)
{
    char name[CP_FAB_ID_CAP];
    CpFabLimit *limit = &profile->rows[profile->row_count];
    if (!cp_fab_json_known(json, item,
            "id boards thinner_than min max recommended values plus minus unit source evidence")
        || !cp_fab_json_text(json, item, "id", name, sizeof name)) {
        return false;
    }
    limit->id = limit_id(name);
    if (limit->id >= (size_t)CP_FAB_LIMIT_IDS) {
        return cp_fab_json_fail(json, item, "Copperline does not have a check for this limit.");
    }
    if (!limit_boards(json, item, profile, &limit->boards)
        || !limit_values(json, item, limit) || !limit_source(json, item, profile, limit)) {
        return false;
    }
    for (size_t i = 0U; i < profile->row_count; ++i) {
        const CpFabLimit *other = &profile->rows[i];
        if (other->id == limit->id && (other->boards & limit->boards) != 0U
            && other->thinner_than.given == limit->thinner_than.given) {
            return cp_fab_json_fail(json, item, "The profile states this limit two times for one kind of board.");
        }
    }
    profile->row_count++;
    return true;
}

static bool read_limits(const CpFabJson *json, CpFabProfile *profile)
{
    int list = cp_fab_json_list(json, 0, "limits");
    if (list == CP_JSON_TREE_NONE) {
        return false;
    }
    for (int item = first_item(json, list); item != CP_JSON_TREE_NONE; item = next_item(json, item)) {
        if (profile->row_count >= (size_t)CP_FAB_MAX_ROWS) {
            return cp_fab_json_fail(json, item, "The profile has too many limits.");
        }
        if (!read_limit(json, item, profile)) {
            return false;
        }
    }
    return true;
}

static bool read_fields(const CpFabJson *json, CpFabProfile *profile)
{
    int list = cp_fab_json_list(json, 0, "bom_fields");
    if (list == CP_JSON_TREE_NONE) {
        return false;
    }
    for (int item = first_item(json, list); item != CP_JSON_TREE_NONE; item = next_item(json, item)) {
        const char *name = cp_json_tree_text(json->tree, item);
        if (cp_json_tree_node(json->tree, item)->kind != CP_JSON_TOKEN_STRING || name[0] == '\0'
            || !cp_printable(name) || profile->field_count >= (size_t)CP_FAB_MAX_FIELDS
            || !cp_copy(profile->fields[profile->field_count], (size_t)CP_FAB_ID_CAP, name)) {
            return cp_fab_json_fail(json, item, "A BOM field must be a short name, and the profile can have 8 of them.");
        }
        profile->field_count++;
    }
    return true;
}

bool cp_fab_profile_read(const char *text, size_t len, CpJsonTree *tree,
                         CpFabProfile *profile, CpError *error)
{
    CpFabJson json = {tree, "Fabrication profile", error};
    cp_zero_bytes(profile, sizeof *profile);
    profile->selected = (size_t)CP_FAB_MAX_BOARDS;
    profile->thickness = INT32_MAX;
    return (bool)(cp_fab_json_open(&json, tree, text, len, "copperline.fab-profile.v1")
        && cp_fab_json_known(&json, 0, "schema process revision sources boards limits bom_fields")
        && cp_fab_json_text(&json, 0, "process", profile->process, sizeof profile->process)
        && cp_fab_json_text(&json, 0, "revision", profile->revision, sizeof profile->revision)
        && read_sources(&json, profile) && read_boards(&json, profile)
        && read_limits(&json, profile) && read_fields(&json, profile));
}

/* The job file has a thickness and the profile a weight. Permit 15 percent. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool same_copper(int32_t ounces, int32_t thickness)
{
    int64_t nominal = ((int64_t)ounces * OUNCE_NM) / MICRO;
    int64_t difference = nominal - thickness;
    int64_t size = difference < 0 ? -difference : difference;
    return (bool)(size * 100 <= nominal * 15);
}

bool cp_fab_profile_select(CpFabProfile *profile, const CpFabStack *stack, int32_t thickness)
{
    profile->thickness = thickness;
    profile->selected = (size_t)CP_FAB_MAX_BOARDS;
    for (size_t i = 0U; i < profile->board_count; ++i) {
        const CpFabBoardClass *board = &profile->boards[i];
        bool inner = (bool)(stack->layers <= 2U && !stack->mixed);
        for (size_t j = 0U; j < board->inner_count; ++j) {
            inner = (bool)(inner || (!stack->mixed && same_copper(board->inner[j], stack->inner)));
        }
        if (inner && stack->layers >= board->layers_min && stack->layers <= board->layers_max
            && same_copper(board->outer, stack->outer)) {
            profile->selected = i;
            return true;
        }
    }
    return false;
}

const CpFabLimit *cp_fab_profile_limit(const CpFabProfile *profile, size_t id)
{
    if (profile->selected >= profile->board_count) {
        return NULL;
    }
    const CpFabLimit *thick = NULL;
    const CpFabLimit *thin = NULL;
    for (size_t i = 0U; i < profile->row_count; ++i) {
        const CpFabLimit *row = &profile->rows[i];
        if (row->id == id && ((row->boards >> (uint32_t)profile->selected) & 1U) != 0U) {
            thin = row->thinner_than.given ? row : thin;
            thick = row->thinner_than.given ? thick : row;
        }
    }
    if (thin == NULL) {
        return thick;
    }
    /* Without the thickness, no one knows which of the two limits applies. */
    if (profile->thickness <= 0) {
        return NULL;
    }
    return (int64_t)profile->thickness + THICKNESS_STEP_NM < thin->thinner_than.value ? thin : thick;
}

const CpFabLimit *cp_fab_check_limit(const CpFabProfile *profile, CpFabCheckId check)
{
    return check >= CP_FAB_BOARD_LENGTH && check < CP_FAB_CHECK_COUNT
        ? cp_fab_profile_limit(profile, (size_t)check - (size_t)CP_FAB_BOARD_LENGTH) : NULL;
}
