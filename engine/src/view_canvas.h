#ifndef COPPERLINE_VIEW_CANVAS_H
#define COPPERLINE_VIEW_CANVAS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* A drawing area for board pictures. Shapes first go to a mask with 16 samples
 * for each pixel. cp_canvas_paint then adds the mask to the picture in one
 * colour, so shapes of one layer can overlap or touch without a visible seam.
 * Only arcs use floating-point numbers, with operations that IEEE 754 defines
 * exactly, so a picture is the same on every system. */

enum {
    /* The largest width and height in pixels. */
    CP_CANVAS_MAX_SIDE = 1280,
    CP_CANVAS_MAX_PIXELS = CP_CANVAS_MAX_SIDE * CP_CANVAS_MAX_SIDE,
    CP_CANVAS_ROW_BYTES = CP_CANVAS_MAX_SIDE * ((3 * CP_CANVAS_MAX_SIDE) + 1),
    /* Shapes use units of 1/64 pixel. */
    CP_CANVAS_UNIT = 64,
    /* The largest distance of a point from the origin, in units. */
    CP_CANVAS_MAX_COORD = 1000000000
};

/* The largest amount of work for one picture, in pixels and sample lines. The
 * KiCad 10 demonstration boards need less than a hundredth of it. */
#define CP_CANVAS_MAX_WORK 4000000000ULL

/* A point in units, from the top left corner of the picture. y goes down. */
typedef struct {
    int32_t x;
    int32_t y;
} CpCanvasPoint;

typedef struct {
    uint8_t red;
    uint8_t green;
    uint8_t blue;
    uint8_t opacity;
} CpCanvasColour;

/* Whole pixels from left to right - 1 and from top to bottom - 1. */
typedef struct {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
} CpCanvasRect;

/* mask has one bit for each sample of a pixel: bit 4 * row + column. crossings
 * is empty except while a polygon is open. The rectangles say which pixels can
 * have bits, so that small shapes are fast. */
typedef struct {
    int32_t width;
    int32_t height;
    uint64_t work;
    CpCanvasRect used;
    CpCanvasRect polygon;
    uint16_t mask[CP_CANVAS_MAX_PIXELS];
    uint16_t crossings[CP_CANVAS_MAX_PIXELS];
    /* The rows in the form that the PNG writer uses. */
    uint8_t rows[CP_CANVAS_ROW_BYTES];
} CpCanvas;

/* Start a picture in one colour. Return false when the size is not between 1
 * and CP_CANVAS_MAX_SIDE. */
bool cp_canvas_start(CpCanvas *canvas, int32_t width, int32_t height,
                     CpCanvasColour background);

/* Count work of the caller. After CP_CANVAS_MAX_WORK nothing more is drawn, so
 * that a board with too many large objects cannot stop the program. The caller
 * must then refuse the picture. */
void cp_canvas_add_work(CpCanvas *canvas, uint64_t work);
bool cp_canvas_too_much_work(const CpCanvas *canvas);

/* Shapes. Each function returns false and draws nothing when a value is
 * negative or outside CP_CANVAS_MAX_COORD, or after too much work. Parts
 * outside the picture are not drawn. */
bool cp_canvas_circle(CpCanvas *canvas, CpCanvasPoint centre, int32_t radius);
/* A ring between two radii. inner must not be larger than outer. */
bool cp_canvas_ring(CpCanvas *canvas, CpCanvasPoint centre, int32_t inner,
                    int32_t outer);
/* A line with round ends. radius is half of its width. */
bool cp_canvas_line(CpCanvas *canvas, CpCanvasPoint from, CpCanvasPoint to,
                    int32_t radius);
/* An arc from start through middle to end, with round ends. */
bool cp_canvas_arc(CpCanvas *canvas, const CpCanvasPoint points[3], int32_t radius);
/* A rectangle parallel to the picture, from the first to the second corner. */
bool cp_canvas_box(CpCanvas *canvas, CpCanvasPoint top_left, CpCanvasPoint bottom_right);

/* A filled polygon. Add each edge one time, in any order and direction, then
 * close the polygon. More than one outline makes holes. An area is filled when
 * a line from it to the outside crosses an odd number of edges. */
bool cp_canvas_edge(CpCanvas *canvas, CpCanvasPoint from, CpCanvasPoint to);
/* An edge that is an arc from start through middle to end. */
bool cp_canvas_edge_arc(CpCanvas *canvas, const CpCanvasPoint points[3]);
void cp_canvas_polygon_close(CpCanvas *canvas);

/* Add the mask to the picture and clear the mask. */
void cp_canvas_paint(CpCanvas *canvas, CpCanvasColour colour);

/* Read one pixel, for tests and for choosing a readable colour. */
CpCanvasColour cp_canvas_pixel(const CpCanvas *canvas, int32_t x, int32_t y);

#endif
