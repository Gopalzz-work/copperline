#ifndef COPPERLINE_VIEW_DRAW_H
#define COPPERLINE_VIEW_DRAW_H

#include <stdbool.h>
#include <stdint.h>
#include "board_index.h"
#include "view_canvas.h"
#include "view_frame.h"

/* Add the shape of one board object to the mask of a canvas. The caller paints
 * the mask, so objects of one colour can go into the mask together. */

/* A board and the part of it on the picture. */
typedef struct {
    const CpBoardIndex *index;
    const CpViewFrame *frame;
} CpViewSource;

/* The outline of a pad or via, with the primitives of a custom pad. angle is
 * the angle of the pad. */
void cp_view_draw_copper(CpCanvas *canvas, const CpViewSource *source,
                         const CpBoardCopper *copper, double angle);

void cp_view_draw_track(CpCanvas *canvas, const CpViewSource *source,
                        const CpBoardSegment *track);

/* The area inside a polygon, or the line around it. */
void cp_view_draw_area(CpCanvas *canvas, const CpViewSource *source,
                       const CpBoardPolygon *polygon);
void cp_view_draw_outline(CpCanvas *canvas, const CpViewSource *source,
                          const CpBoardPolygon *polygon);

/* A graphic shape. A shape with a hatch has only its outline here. */
void cp_view_draw_shape(CpCanvas *canvas, const CpViewSource *source,
                        const CpBoardShape *shape);

/* The hole of a pad or via. grow makes it larger by a number of canvas units. */
void cp_view_draw_pad_hole(CpCanvas *canvas, const CpViewSource *source,
                           const CpBoardPad *pad, int32_t grow);
void cp_view_draw_via_hole(CpCanvas *canvas, const CpViewSource *source,
                           const CpBoardVia *via, int32_t grow);

#endif
