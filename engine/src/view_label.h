#ifndef COPPERLINE_VIEW_LABEL_H
#define COPPERLINE_VIEW_LABEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "view_canvas.h"

/* Names on a board picture. Each label gets a place where it does not cover
 * another label. The first labels get the best places, so add the important
 * ones first. A label without a free place near its object is not drawn. All
 * sizes and positions here are in whole pixels. */

enum {
    CP_VIEW_MAX_LABELS = 512,
    CP_VIEW_LABEL_CAP = 72,
    /* A longer name keeps only its last letters after "...". */
    CP_VIEW_LABEL_LETTERS = 28,
    /* The labels that are not CP_VIEW_PLACE_FAR stop when all labels together
     * cover this part of the area, in percent. More names hide the board. */
    CP_VIEW_LABEL_COVER = 18,
    CP_VIEW_BUSY_SIZE = 8,
    CP_VIEW_BUSY_SIDE = CP_CANVAS_MAX_SIDE / CP_VIEW_BUSY_SIZE,
    CP_VIEW_BODY_SIZE = 5,
    CP_VIEW_BODY_SIDE = CP_CANVAS_MAX_SIDE / CP_VIEW_BODY_SIZE
};

typedef enum {
    CP_VIEW_LABEL_PART = 0,
    CP_VIEW_LABEL_PIN = 1,
    CP_VIEW_LABEL_NET = 2,
    CP_VIEW_LABEL_MARK = 3,
    CP_VIEW_LABEL_KINDS = 4
} CpViewLabelKind;

/* Where a label can be: only inside its object, also near it, or also farther
 * away. A line goes from the label to its object, except when the label is
 * inside the object, or is the name of a part with no other part near it. */
typedef enum {
    CP_VIEW_PLACE_INSIDE = 0,
    CP_VIEW_PLACE_NEAR = 1,
    CP_VIEW_PLACE_FAR = 2
} CpViewPlace;

typedef struct {
    CpViewLabelKind kind;
    CpViewPlace place;
    /* The object on the picture. */
    CpCanvasRect target;
    const char *text;
    size_t len;
    /* The number of a part from cp_view_labels_body, or 0. */
    uint32_t body;
} CpViewLabelRequest;

typedef struct {
    CpViewLabelKind kind;
    /* The label is inside its object, so it needs no box behind it. */
    bool inside;
    /* A line connects the label and the anchor, a pixel of its object. */
    bool leader;
    int32_t anchor_x;
    int32_t anchor_y;
    CpCanvasRect box;
    CpCanvasRect target;
    size_t len;
    char text[CP_VIEW_LABEL_CAP];
} CpViewLabel;

/* busy counts the objects in each square of CP_VIEW_BUSY_SIZE pixels. bodies
 * has the smallest part at each square of CP_VIEW_BODY_SIZE pixels. */
typedef struct {
    CpCanvasRect area;
    int64_t covered;
    size_t count;
    size_t drawn[CP_VIEW_LABEL_KINDS];
    size_t missing[CP_VIEW_LABEL_KINDS];
    CpViewLabel items[CP_VIEW_MAX_LABELS];
    uint8_t busy[CP_VIEW_BUSY_SIDE * CP_VIEW_BUSY_SIDE];
    uint32_t bodies[CP_VIEW_BODY_SIDE * CP_VIEW_BODY_SIDE];
    uint64_t body_work;
} CpViewLabels;

/* Start with no labels. All labels stay in the area. */
void cp_view_labels_start(CpViewLabels *labels, CpCanvasRect area);

/* Mark an object that labels do not cover if there is another place. */
void cp_view_labels_avoid(CpViewLabels *labels, CpCanvasRect object);

/* Mark the box of a part. body is its number from 1. Then the name of another
 * part never lies on it or directly beside it without a line. */
void cp_view_labels_body(CpViewLabels *labels, CpCanvasRect box, uint32_t body);

/* Find a place for a label. Return false and count it as missing when there is
 * none, or when the text has a letter without a drawing. */
bool cp_view_labels_add(CpViewLabels *labels, const CpViewLabelRequest *request);

/* Count an object that has no good place for a name. */
void cp_view_labels_miss(CpViewLabels *labels, CpViewLabelKind kind);

/* Draw all labels on the picture. */
void cp_view_labels_draw(const CpViewLabels *labels, CpCanvas *canvas);

#endif
