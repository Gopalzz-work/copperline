#include "schem.h"
#include "text.h"

/* Join the layouts of the plan to the sheets. A name that the design does not
 * have is a refusal, because a group that silently lost a component would look
 * complete. */

static size_t find_sheet(const CpSchematic *d, const char *stem)
{
    char file[CP_SCHEM_FILE_CAP];
    CpText text;
    cp_text_init(&text, file, sizeof file);
    cp_text_add(&text, stem);
    cp_text_add(&text, ".kicad_sch");
    size_t i = 0U;
    while (i < d->sheet_count && !cp_text_is(d->sheets[i].file, file)) {
        i++;
    }
    return i;
}

static bool join_member(CpSchematic *d, const CpSchemSheet *sheet,
                        const char *name, CpSchemError *error)
{
    int at = cp_schem_counterpart(d, d->instances[sheet->first].path, name);
    if (at < 0) {
        return cp_schem_refuse(error, "unknown_component", name,
            "A group of a layout names a component that is not in the first instance of the sheet.");
    }
    if (d->components[at].group != CP_SCHEM_NONE) {
        return cp_schem_refuse(error, "duplicate_component", name,
            "Two entries of the groups of a layout name this component.");
    }
    d->components[at].group = (int)d->group_count;
    return true;
}

static bool join_group(CpSchematic *d, const CpSchemPlan *plan,
                       const CpSchemSheet *sheet, const CpPlanGroup *group,
                       CpSchemError *error)
{
    for (size_t i = 0U; i < group->member_count; ++i) {
        if (!join_member(d, sheet, plan->members[group->member_start + i],
                         error)) {
            return false;
        }
    }
    CpSchemGroup *out = &d->groups[d->group_count];
    (void)cp_copy(out->heading, sizeof out->heading, group->heading);
    out->first = (size_t)cp_schem_counterpart(d,
        d->instances[sheet->first].path, plan->members[group->member_start]);
    d->group_count++;
    return true;
}

/* Only the detail style draws notes. A note that is not on the sheet could be a
 * limit that nobody sees. */
static bool join_notes(CpSchematic *d, const CpSchemPlan *plan,
                       CpSchemSheet *sheet, const CpPlanLayout *layout,
                       CpSchemError *error)
{
    if (layout->note_count > 0U && layout->style != CP_STYLE_DETAIL) {
        return cp_schem_refuse(error, "notes_not_supported", layout->sheet,
            "Only the style detail draws the notes of a layout. Select this style or remove the notes.");
    }
    sheet->note_start = d->note_count;
    sheet->note_count = layout->note_count;
    for (size_t i = 0U; i < layout->note_count; ++i) {
        d->notes[d->note_count] = plan->notes[layout->note_start + i];
        d->note_count++;
    }
    return true;
}

static bool join_layout(CpSchematic *d, const CpSchemPlan *plan,
                        const CpPlanLayout *layout, CpSchemError *error)
{
    size_t at = find_sheet(d, layout->sheet);
    if (at >= d->sheet_count) {
        return cp_schem_refuse(error, "unknown_sheet", layout->sheet,
            "A layout names a sheet file that the design does not have.");
    }
    CpSchemSheet *sheet = &d->sheets[at];
    sheet->style = layout->style;
    (void)cp_copy(sheet->paper, sizeof sheet->paper, layout->paper);
    sheet->group_start = d->group_count;
    for (size_t g = 0U; g < layout->group_count; ++g) {
        if (!join_group(d, plan, sheet, &plan->groups[layout->group_start + g],
                        error)) {
            return false;
        }
    }
    sheet->group_count = d->group_count - sheet->group_start;
    return join_notes(d, plan, sheet, layout, error);
}

/* The style of each sheet without a layout. A person follows a wire from an
 * overview into its child sheets, so these sheets have wires too. */
static CpLayoutStyle default_style(const CpSchemPlan *plan)
{
    for (size_t i = 0U; i < plan->layout_count; ++i) {
        if (plan->layouts[i].style == CP_STYLE_OVERVIEW) {
            return CP_STYLE_DETAIL;
        }
    }
    return CP_STYLE_SIMPLE;
}

bool cp_schem_join_layouts(CpSchematic *design, const CpSchemPlan *plan,
                           CpSchemError *error)
{
    if (design == NULL || plan == NULL || error == NULL) {
        return false;
    }
    design->group_count = 0U;
    design->note_count = 0U;
    for (size_t i = 0U; i < design->graph.component_count; ++i) {
        design->components[i].group = CP_SCHEM_NONE;
    }
    const CpLayoutStyle style = default_style(plan);
    for (size_t i = 0U; i < design->sheet_count; ++i) {
        design->sheets[i].style = style;
    }
    for (size_t i = 0U; i < plan->layout_count; ++i) {
        if (!join_layout(design, plan, &plan->layouts[i], error)) {
            return false;
        }
    }
    return true;
}
