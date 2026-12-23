#ifndef COPPERLINE_VIEW_BOARD_H
#define COPPERLINE_VIEW_BOARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "board_index.h"
#include "png_write.h"
#include "status.h"
#include "view_canvas.h"
#include "view_frame.h"
#include "view_label.h"

/* A picture of one area of a board, with names. The same board and the same
 * request always give the same bytes. view_facts.h writes the same facts as
 * text. Keep docs/board-pictures.md in step. */

enum {
    CP_VIEW_MAX_OBJECTS = 16,
    /* The largest PNG file. Most pictures use less than 200 KiB. */
    CP_VIEW_PNG_CAP = 3145728,
    CP_VIEW_NAME_CAP = 512
};

/* What the picture shows. */
typedef enum {
    CP_VIEW_BOARD = 0,
    CP_VIEW_PART = 1,
    CP_VIEW_NET = 2,
    CP_VIEW_AREA = 3,
    CP_VIEW_OBJECTS = 4
} CpViewCrop;

/* The side that is drawn over the other layers. AUTO is the side of the part
 * or object, and otherwise the top. */
typedef enum {
    CP_VIEW_SIDE_AUTO = 0,
    CP_VIEW_SIDE_TOP = 1,
    CP_VIEW_SIDE_BOTTOM = 2
} CpViewSide;

/* name is the reference of the part or the complete name of the net. objects
 * are UUIDs. A finding of KiCad names its objects in this way, so they are the
 * crop to a finding. note is a short name for the objects, or NULL. layers is a
 * list of layer names with commas, or NULL for all copper layers. */
typedef struct {
    CpViewCrop crop;
    const char *name;
    CpViewArea area;
    const char *objects[CP_VIEW_MAX_OBJECTS];
    size_t object_count;
    const char *note;
    const char *layers;
    CpViewSide side;
    int32_t size;
} CpViewRequest;

/* The parts of the request that the board gave. part and net are
 * CP_BOARD_NONE if the picture has another subject. */
typedef struct {
    CpViewCrop crop;
    uint32_t part;
    uint32_t net;
    CpBoardRef objects[CP_VIEW_MAX_OBJECTS];
    size_t object_count;
    const char *note;
    CpBoardLayerSet copper;
    CpBoardLayer silk;
    CpBoardLayer edge;
    bool bottom_first;
    CpViewFrame frame;
} CpViewScene;

/* All storage for one picture. It is too large for the stack. */
typedef struct {
    CpViewScene scene;
    CpViewLabels labels;
    CpCanvas canvas;
    CpPngWork compressor;
    size_t file_size;
    uint8_t file[CP_VIEW_PNG_CAP];
} CpView;

/* Find the subject of the picture and the area around it. */
bool cp_view_scene_find(CpViewScene *scene, const CpBoardIndex *index,
                        const CpViewRequest *request, CpError *error);

/* Find the area, draw it and write the PNG file to view->file. */
bool cp_view_render(CpView *view, const CpBoardIndex *index,
                    const CpViewRequest *request, CpError *error);

/* True when an object is the subject of the picture. */
bool cp_view_is_subject(const CpViewScene *scene, const CpBoardIndex *index,
                        CpBoardRef ref);

/* The colour of a copper layer. */
CpCanvasColour cp_view_layer_colour(const CpBoardIndex *index, CpBoardLayer layer);

#endif
