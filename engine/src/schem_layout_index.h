#ifndef COPPERLINE_SCHEM_LAYOUT_INDEX_H
#define COPPERLINE_SCHEM_LAYOUT_INDEX_H

#include "schem_layout_parts.h"

/* The pin index of a sheet: one table for each listed component, with the
 * number, the function, the net and the other pins of each pin. All content
 * comes from the graph that KiCad must confirm before publication. The steps
 * are in this order: prepare one time, fit for each paper, and draw. */

/* parts are the components with a table, in reading order. rails is true for
 * each supply net of the graph. width is that of the usual region. */
typedef struct {
    const CpSchematic *design;
    size_t sheet;
    const size_t *parts;
    size_t part_count;
    const bool *rails;
    int64_t width;
} CpIndexRequest;

/* Find the lines and the widths of the tables. False when a cell or a heading
 * is too long for an index. That is not a refusal of the design. */
bool cp_index_prepare(const CpIndexRequest *request);
/* Give the index its space on the paper of the layout. The region for the
 * circuit becomes smaller if the tables need more than one strip or a wide
 * one. False when the page does not have the space. */
bool cp_index_fit(CpLayout *layout);
/* Append the texts of the tables. False without space in the layout, and then
 * it has no text of the index. */
bool cp_index_draw(CpLayout *layout);
/* Append the statement that the sheet does not have its index. */
bool cp_index_omit(CpLayout *layout);

#endif
