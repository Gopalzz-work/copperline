#ifndef COPPERLINE_GEOM_BOARD_TESTING_H
#define COPPERLINE_GEOM_BOARD_TESTING_H

#include <stdbool.h>
#include <stdint.h>
#include "../src/board.h"
#include "../src/geom_board.h"

/* What the tests for the copper of a board have in common: one open board, the meshes
 * and links of one net, and the arrays for them. */

enum {
    GT_MM = 1000000,
    GT_LAYERS = 4,
    GT_TEXT = 16384,
    GT_VERTICES = 20000,
    GT_SHAPES = 256,
    GT_LINKS = 16,
    GT_PORTS = 256
};

typedef struct {
    int failures;
    CpError error;
    CpBoardInfo info;
    CpBoardWorkspace board;
    CpBoardIndex index;
    CpGeomShapes list;
    CpGeomMesh meshes[GT_LAYERS];
    CpGeomLink links[GT_LINKS];
    CpGeomMemory memory;
    CpGeomNet net;
} GeomBoardTest;

extern GeomBoardTest gt;

/* The paths of a board file for the tests. */
void gt_init(const char *work_directory);
void gt_check(bool ok, const char *label);
/* Open a board file. */
bool gt_open_path(const char *path);
/* Open a board with four copper layers and this content. */
bool gt_open(const char *body);
/* Close the board. */
void gt_close(void);

CpBoardRef gt_object(const char *uuid);
uint32_t gt_net(const char *name);
/* The first mesh gets all copper of one object. */
CpGeomStatus gt_object_mesh(const char *uuid, CpBoardLayer layer);
/* The meshes and links of a net on all layers. */
CpGeomStatus gt_net_meshes(const char *name);

typedef struct {
    CpGeomStatus path_status;
    CpGeomStatus neck_status;
    CpGeomPath path;
    CpGeomNeck neck;
} GtResult;

/* Measure the way between two pads of the net A. */
GtResult gt_measure(const char *from, const char *to);

/* The exits of a pad: test_geom_exits.c. */
void test_geom_exits(void);
void test_geom_contacts(void);

#endif
