#include "fab.h"
#include "text.h"

/* A pad that a probe can use: a test pad, or a hole with plating. A probe on a
 * soldered surface pad can hide a bad joint, so such a pad does not count. */
static bool usable(const CpGerberObject *object)
{
    return (bool)(object->kind == CP_GERBER_FLASH
                  && (object->function == CP_GERBER_FUNCTION_TEST_PAD
                      || object->function == CP_GERBER_FUNCTION_COMPONENT_PAD
                      || object->function == CP_GERBER_FUNCTION_VIA_PAD));
}

/* The copper and the mask opening must both be large enough at the middle of
 * the pad. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool open_pad(CpFabWork *work, uint32_t object, int32_t diameter)
{
    CpGerberPoint at = work->store.objects[object].a;
    CpGerberProbe probe = {at, at, diameter / 2};
    if (cp_gerber_probe_ring(&work->grid, &probe, object) + (double)CP_FAB_MEASURE_NM < 0.0) {
        return false;
    }
    cp_gerber_find(&work->grid, &probe, 0, &work->hits);
    for (size_t i = 0U; i < work->hits.count; ++i) {
        if (cp_gerber_probe_ring(&work->grid, &probe, work->hits.objects[i])
            + (double)CP_FAB_MEASURE_NM >= 0.0) {
            return true;
        }
    }
    return false;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool side_has(CpFabWork *work, size_t side, uint32_t net, int32_t diameter)
{
    const CpFabLayer *layer = &work->layers[side == 0U ? 0U : work->layer_count - 1U];
    if (!cp_gerber_step(&work->grid, layer->end - layer->first)) {
        return false;
    }
    for (size_t i = layer->first; i < layer->end; ++i) {
        const CpGerberObject *object = &work->store.objects[i];
        if (object->net == net && usable(object) && open_pad(work, (uint32_t)i, diameter)) {
            return true;
        }
    }
    return false;
}

/* A net of the plan is a net of the copper. A wrong name is not a net. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool has_net(CpFabWork *work, uint32_t net)
{
    bool found = false;
    for (size_t k = 0U; k < work->layer_count && !found; ++k) {
        const CpFabLayer *layer = &work->layers[k];
        if (!cp_gerber_step(&work->grid, layer->end - layer->first)) {
            return false;
        }
        for (size_t i = layer->first; i < layer->end && !found; ++i) {
            found = (bool)(work->store.objects[i].net == net);
        }
    }
    return found;
}

static bool check_net(CpFabWork *work, const CpFabJson *json, int item, size_t side, // NOLINT(bugprone-easily-swappable-parameters)
                      int32_t diameter, bool *found)
{
    char name[CP_FAB_TEXT_CAP];
    char method[CP_FAB_ID_CAP];
    char evidence[CP_FAB_TEXT_CAP];
    if (!cp_fab_json_known(json, item, "net method evidence")
        || !cp_fab_json_text(json, item, "net", name, sizeof name)
        || !cp_fab_json_text(json, item, "method", method, sizeof method)) {
        return false;
    }
    bool other = cp_text_is(method, "other");
    if (other && !cp_fab_json_text(json, item, "evidence", evidence, sizeof evidence)) {
        return false;
    }
    if (!other && !cp_text_is(method, "probe")) {
        return cp_fab_json_fail(json, item, "The method must be probe or other.");
    }
    size_t len = 0U;
    while (name[len] != '\0') {
        len++;
    }
    uint32_t net = cp_gerber_name(&work->store, name, len);
    if (*found || net == 0U || !work->copper_ready) {
        return true;
    }
    *found = other ? has_net(work, net) : side_has(work, side, net, diameter);
    return true;
}

static void no_access(CpFabWork *work, const CpFabJson *json, int item)
{
    CpFabFinding finding;
    cp_fab_finding_init(&finding, CP_FAB_TEST_ACCESS, CP_FAB_NO_TEST_ACCESS);
    cp_fab_text(finding.object, cp_json_tree_text(json->tree,
        cp_json_tree_member(json->tree, item, "net")));
    cp_fab_fail(&work->results, &finding);
}

/* Look at all nets of the plan on one side, so that each search grid is made
 * one time. */
static bool check_side(CpFabWork *work, const CpFabJson *json, int list, size_t side, // NOLINT(bugprone-easily-swappable-parameters)
                       int32_t diameter, bool found[CP_JSON_TREE_MAX_NODES])
{
    const CpFabLayer *mask = &work->masks[side];
    if (!mask->complete) {
        cp_fab_block_layer(work, CP_FAB_TEST_ACCESS, mask, side == 0U ? "mask_top" : "mask_bottom");
    }
    if (!cp_gerber_grid_build(&work->grid, &work->store, mask->first, mask->end,
                              (int32_t)CP_GERBER_TOUCH_NM)) {
        cp_fab_block(&work->results, CP_FAB_TEST_ACCESS, CP_FAB_LIMIT_REACHED, "");
    }
    int item = cp_json_tree_node(json->tree, list)->first;
    while (item != CP_JSON_TREE_NONE) {
        if (!check_net(work, json, item, side, diameter, &found[item])) {
            return false;
        }
        item = cp_json_tree_node(json->tree, item)->next;
    }
    return true;
}

bool cp_fab_check_access(CpFabWork *work, const char *path, CpError *error)
{
    CpFabJson json = {&work->tree, "Test access plan", error};
    CpFabNumber diameter = {0, false};
    size_t len = 0U;
    if (path == NULL) {
        cp_fab_block(&work->results, CP_FAB_TEST_ACCESS, CP_FAB_MISSING_INPUT, "--access");
        return true;
    }
    if (!work->copper_ready) {
        cp_fab_block(&work->results, CP_FAB_TEST_ACCESS, CP_FAB_BLOCKED_BY_FILE, "copper");
    }
    if (!cp_fab_read_input(work, path, &len, error)
        || !cp_fab_json_open(&json, &work->tree, work->text, len, "copperline.test-access.v1")
        || !cp_fab_json_known(&json, 0, "schema probe_diameter nets")
        || !cp_fab_json_number(&json, 0, "probe_diameter", &diameter)) {
        return false;
    }
    if (!diameter.given || diameter.value <= 0) {
        return cp_fab_json_fail(&json, 0, "The plan needs probe_diameter in mm, more than 0.");
    }
    int list = cp_fab_json_list(&json, 0, "nets");
    if (list == CP_JSON_TREE_NONE) {
        return false;
    }
    bool *found = work->access;
    for (size_t i = 0U; i < (size_t)CP_JSON_TREE_MAX_NODES; ++i) {
        found[i] = false;
    }
    if (!check_side(work, &json, list, 0U, diameter.value, found)
        || !check_side(work, &json, list, 1U, diameter.value, found)) {
        return false;
    }
    cp_fab_check_search(work);
    /* Without one of the files, a net can have access that is not known. */
    bool known = (bool)(work->copper_ready
        && work->results.checks[CP_FAB_TEST_ACCESS].reason == CP_FAB_CODE_NONE);
    int item = cp_json_tree_node(&work->tree, list)->first;
    while (item != CP_JSON_TREE_NONE) {
        cp_fab_count(work, CP_FAB_TEST_ACCESS, 1U);
        if (!found[item] && known) {
            no_access(work, &json, item);
        }
        item = cp_json_tree_node(&work->tree, item)->next;
    }
    return true;
}
