#include "schem.h"
#include "text.h"

/* Join the overview of the plan to the design. The file of an overview has the
 * child sheets of its first instance only, so a statement for another instance
 * goes to the child sheet in the same place of the first instance. */

static int find_child(const CpSchematic *d, int parent, size_t sheet, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *name)
{
    for (size_t i = 0U; i < d->instance_count; ++i) {
        const CpSchemInstance *item = &d->instances[i];
        if (item->parent == parent && item->sheet == sheet
            && cp_text_is(cp_schem_instance_name(d, item), name)) {
            return (int)i;
        }
    }
    return CP_SCHEM_NONE;
}

/* The instance that the file of the overview shows, or NONE. */
static int find_block(const CpSchematic *d, const char *path)
{
    size_t at = 0U;
    while (at < d->instance_count
           && !cp_text_is(d->instances[at].path, path)) {
        at++;
    }
    if (at >= d->instance_count || d->instances[at].parent < 0) {
        return CP_SCHEM_NONE;
    }
    const CpSchemInstance *own = &d->instances[at];
    size_t first = d->sheets[d->instances[own->parent].sheet].first;
    return find_child(d, (int)first, own->sheet,
                      cp_schem_instance_name(d, own));
}

/* A statement without an effect is a refusal, because it would look used. */
static bool not_selected(CpSchemError *error, const char *subject)
{
    return cp_schem_refuse(error, "overview_not_selected", subject,
        "The plan describes an overview, but the layout of that sheet does not have the overview style.");
}

static bool join_block(CpSchematic *d, const CpPlanBlock *block,
                       CpSchemError *error)
{
    int at = find_block(d, block->instance);
    if (at < 0) {
        return cp_schem_refuse(error, "unknown_instance", block->instance,
            "A block of the overview is not a child sheet of the design.");
    }
    const CpSchemInstance *parent = &d->instances[d->instances[at].parent];
    if (d->sheets[parent->sheet].style != CP_STYLE_OVERVIEW) {
        return not_selected(error, block->instance);
    }
    CpSchemBlock *out = &d->overview.blocks[at];
    if (out->role[0] != '\0' || out->order > 0U) {
        return cp_schem_refuse(error, "duplicate_instance", block->instance,
            "Two blocks of the overview are the same block of one sheet file.");
    }
    (void)cp_copy(out->role, sizeof out->role, block->role);
    out->order = block->order;
    return true;
}

static bool join_controller(CpSchematic *d, const char *id,
                            CpSchemError *error)
{
    if (id[0] == '\0') {
        return true;
    }
    if (d->sheets[d->instances[0].sheet].style != CP_STYLE_OVERVIEW) {
        return not_selected(error, id);
    }
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        if (cp_text_is(d->graph.components[i].source_component_id, id)) {
            d->overview.controller = (int)i;
            return true;
        }
    }
    return cp_schem_refuse(error, "unknown_component", id,
        "The controller of the overview is not a component of the circuit.");
}

bool cp_schem_join_overview(CpSchematic *design, const CpSchemPlan *plan,
                            CpSchemError *error)
{
    if (design == NULL || plan == NULL || error == NULL) {
        return false;
    }
    cp_zero_bytes(&design->overview, sizeof design->overview);
    design->overview.controller = CP_SCHEM_NONE;
    if (!join_controller(design, plan->overview.controller, error)) {
        return false;
    }
    for (size_t i = 0U; i < plan->overview.block_count; ++i) {
        if (!join_block(design, &plan->overview.blocks[i], error)) {
            return false;
        }
    }
    return true;
}
