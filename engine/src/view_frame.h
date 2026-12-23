#ifndef COPPERLINE_VIEW_FRAME_H
#define COPPERLINE_VIEW_FRAME_H

#include <stdbool.h>
#include <stdint.h>
#include "board_types.h"
#include "view_canvas.h"

/* The part of a board that a picture shows, and its place on the picture. The
 * top left of the board stays the top left of the picture: nothing is mirrored,
 * also for objects on the bottom side. */

enum {
    CP_VIEW_MIN_SIZE = 400,
    CP_VIEW_DEFAULT_SIZE = 1024,
    CP_VIEW_MAX_SIZE = CP_CANVAS_MAX_SIDE,
    /* The smallest side of the area in nanometres. */
    CP_VIEW_MIN_AREA = 500000,
    /* The rulers and the legend, in pixels. */
    CP_VIEW_RULER_WIDTH = 52,
    CP_VIEW_RULER_HEIGHT = 20,
    CP_VIEW_LEGEND_HEIGHT = 22
};

/* An area of the board in nanometres. It can be larger than a board. */
typedef struct {
    int64_t left;
    int64_t top;
    int64_t right;
    int64_t bottom;
} CpViewArea;

/* map is the place of the area on the picture in pixels. The scale is
 * units / span, in units of the canvas for each nanometre. */
typedef struct {
    CpViewArea area;
    int32_t width;
    int32_t height;
    CpCanvasRect map;
    int64_t units;
    int64_t span;
} CpViewFrame;

/* Choose a picture whose longer side has size pixels. The area grows on both
 * sides when it is smaller than CP_VIEW_MIN_AREA or very long. Return false
 * when the size or the area is outside its limits. */
bool cp_view_frame_fit(CpViewFrame *frame, const CpViewArea *wanted, int32_t size);

/* The position of a board point in units of the canvas. */
CpCanvasPoint cp_view_point(const CpViewFrame *frame, CpBoardPoint point);

/* A board length in units of the canvas, rounded. */
int32_t cp_view_length(const CpViewFrame *frame, int64_t nm);

/* True when a box of the board touches the area. */
bool cp_view_touches(const CpViewFrame *frame, CpBoardBox box);

/* The pixels of a box that are on the map. The result is empty, with
 * left >= right, for a box outside the area. */
CpCanvasRect cp_view_pixels(const CpViewFrame *frame, CpBoardBox box);

/* The size of one pixel in nanometres, multiplied by 1000. */
int64_t cp_view_pixel_pm(const CpViewFrame *frame);

#endif
