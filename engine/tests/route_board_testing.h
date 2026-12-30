#ifndef COPPERLINE_ROUTE_BOARD_TESTING_H
#define COPPERLINE_ROUTE_BOARD_TESTING_H

#include <stdio.h>
#include <string.h>
#include "../src/board_batch.h"
#include "../src/board_workspace.h"
#include "../src/route_board.h"
#include "../src/route_board_inner.h"
#include "../src/text.h"

/* The local router on small KiCad boards. The board has a size of 40 mm x 30 mm and
 * four copper layers. The net class Default has a clearance of 0.2 mm, tracks of 0.25 mm
 * and vias of 0.8 mm with a hole of 0.4 mm. The net HV has a clearance of 1 mm. */

#define MM(value) ((int32_t)((value) * 1000000.0 + ((value) < 0.0 ? -0.5 : 0.5)))
#define PART(at, inside) "(footprint \"T:P\" (layer \"F.Cu\") (at " at ") " inside ")"
#define SMD(name, at, size, net) "(pad \"" name "\" smd rect (at " at ") (size " size \
    ") (layers \"F.Cu\") (net \"" net "\"))"
#define HOLE(name, at, net) "(pad \"" name "\" thru_hole circle (at " at ") (size 1.6 1.6)" \
    " (drill 0.8) (layers \"*.Cu\") (net \"" net "\"))"
#define TRACK(from, to, width, layer, net, uuid) "(segment (start " from ") (end " to \
    ") (width " width ") (layer \"" layer "\") (net \"" net "\") (uuid \"" uuid "\"))"
#define UUID(end) "00000000-0000-4000-8000-0000000000" end
/* Two pads of the net A at (10, 15) and (30, 15). */
#define PAIR PART("20 15", SMD("1", "-10 0", "1 1", "A") SMD("2", "10 0", "1 1", "A"))
#define FILLED(net, layer, extra) "(zone (net \"" net "\") (layer \"" layer "\") (uuid \"" \
    UUID("f1") "\") (hatch edge 0.5) " extra "(connect_pads (clearance 0.2))" \
    " (min_thickness 0.25) (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5))" \
    " (polygon (pts (xy 18 0.5) (xy 22 0.5) (xy 22 29.5) (xy 18 29.5)))" \
    " (filled_polygon (layer \"" layer "\") (pts (xy 18 0.5) (xy 22 0.5) (xy 22 29.5) (xy 18 29.5))))"

enum {
    TEXT_CAP = 524288,
    INDEX_BYTES = 4194304,
    WORK_BYTES = 8388608,
    TRACKS = 256,
    VIAS = 64,
    NEW_COPPER = 256,
    NAME_BYTES = 1024
};

extern CpBoardWorkspace workspace;
extern CpBoardIndex board_index;
extern CpDsnRules rules;
extern CpDsnBoard board;
extern CpRouteBoard work;
extern CpRouteTrack tracks[TRACKS];
extern CpRouteVia vias[VIAS];
extern CpRouteResult result;
extern CpError error;
extern int failures;
/* The memory of the router and of the scene. */
extern CpRouteMemory scratch;
extern CpRouteMemory work_space;

void check(bool ok, const char *label);

/* Read the project of the tests. Do this first. */
void read_project(void);
/* The corner of the board outline, or NULL for "40 30". */
extern const char *outline_corner;
/* Make the index of a board with this content. */
bool open_text(const char *body);
bool index_text(size_t len);
CpRouteBoardOptions usual_options(void);
CpRouteBoardSource board_source(void);
/* Make the job and the scene of the index. */
bool open_index(const CpRouteBoardOptions *options);
bool open_with(const char *body, const CpRouteBoardOptions *options);
bool open_board(const char *body);

CpRouteBoardNet net_named(const char *name);
/* Search for the net, but keep no copper. */
CpRouteOutcome route(const CpRouteBoardNet *net);
CpRouteOutcome route_net(const char *name);
/* On the front only. This is much faster than a search on four layers. */
bool route_in_front(const char *name);
/* The complete function: search, and keep the copper. */
CpRouteOutcome run(const CpRouteBoardNet *net);
CpRouteOutcome run_net(const char *name);

bool check_all(void);
/* Put the new copper on the board, and read the board again. */
bool save_copper(void);

CpBoardPoint at(double x, double y);

/* The tests of the check and of the answer. */
void test_answers(void);
/* The distance for each pair of new copper and an object. */
void test_pairs(void);
/* The tests with a board of 500 parts. */
void test_panel(void);

/* Route nets of a board file, and write the routed board to another file. Print what the router
 * did, and the answers. The words are "net=NAME", or a setting for the next nets: "width=NM",
 * "min=NM", "layers=BITS", "no_vias=1", "via_in_pad=1". The first words can be "through=1", which
 * is for the complete board, and "limit=STEPS". After them, "local=COUNT" SEED BEFORE chooses random
 * nets with 2 to 6 pads, removes their tracks, and writes that board to BEFORE. */
int route_file(const char *input, const char *output, const char *const *words, size_t count);

#endif
