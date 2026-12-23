#ifndef COPPERLINE_SCHEM_ARRANGE_H
#define COPPERLINE_SCHEM_ARRANGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "schem.h"

/* Put finished blocks into a region of a page. A block is a part of the
 * drawing that moves as one piece. A section is a functional group: its blocks
 * stay together below its heading. A new drawing and a layout change of an
 * existing sheet use the same rules. */
enum {
    CP_ARRANGE_MAX_SECTIONS = 1024,
    CP_ARRANGE_STEP = 2540000
};

/* box is the area of the block now, with its texts. Equal blocks of one kind,
 * such as repeated channels, have the same signature. They come next to each
 * other, and reference_y, a line of the block such as its first pin, is at the
 * same height in one row. dx and dy are the result: multiples of the step. */
typedef struct {
    CpSchemBox box;
    uint64_t signature;
    int64_t reference_y;
    int64_t dx;
    int64_t dy;
} CpArrangeBlock;

/* The blocks from first are in reading order. title_width and title_height are
 * zero without a heading. box is the result, and the heading starts at its
 * left upper corner. */
typedef struct {
    size_t first;
    size_t count;
    int64_t title_width;
    int64_t title_height;
    CpSchemBox box;
} CpArrangeSection;

typedef struct {
    CpSchemBox region;
    /* The space between two sections and between two blocks. */
    int64_t gap;
    /* Areas that do not move and that no block can cover. */
    const CpSchemBox *obstacles;
    size_t obstacle_count;
} CpArrangePage;

/* Place the sections in their order from the left to the right and then down.
 * False when they do not fit. The result depends only on the input. */
bool cp_arrange(const CpArrangePage *page, CpArrangeSection *sections,
                size_t section_count, CpArrangeBlock *blocks);

/* The same, but the sections are in rows. The upper edges of a row are at one
 * height, and the next row is below all sections of the row. So the heading of a
 * section is the nearest one above and to the left of its blocks. */
bool cp_arrange_rows(const CpArrangePage *page, CpArrangeSection *sections,
                     size_t section_count, CpArrangeBlock *blocks);

#endif
