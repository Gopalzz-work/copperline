#ifndef COPPERLINE_MEASURE_H
#define COPPERLINE_MEASURE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "board_index.h"
#include "geom_board.h"
#include "layout_obligation.h"
#include "measure_beside.h"
#include "measure_box.h"
#include "measure_change.h"
#include "measure_loop.h"
#include "measure_field.h"
#include "measure_join.h"
#include "measure_kept.h"
#include "measure_outline.h"
#include "measure_route.h"
#include "measure_passage.h"
#include "measure_sense.h"
#include "measure_stack.h"
#include "measure_text.h"
#include "measure_trace.h"
#include "status.h"

/* Measure the layout obligations on the copper of an open board.
 *
 *     cp_measure_init(&measure)
 *     cp_measure_board(&measure, &index, &revision)    after each change
 *     for each active obligation:
 *         cp_measure_judge(&measure, &set, item, profile, &result)
 *
 * cp_measure_board finds what changed since the last call by itself. A measurement
 * that read none of it stays valid and gives its old answer. Both ways give the same
 * answer: docs/layout-measurements.md says how each rule measures, and what makes a
 * check incomplete.
 *
 * The copper is that in the board file, also the filled copper of the zones. Fill
 * the zones in KiCad before a measurement can pass. */

enum {
    CP_MEASURE_ANSWERS = CP_OBL_MAX_OBLIGATIONS,
    CP_MEASURE_OBJECTS = CP_OBL_OBJECTS_EACH,
    CP_MEASURE_PLACES = 8,
    CP_MEASURE_NOTE_CAP = 512,
    CP_MEASURE_NET_CAP = 256, /* A fix never cuts a name: it is left out. */
    CP_MEASURE_FIX_CAP = 3072,
    CP_MEASURE_EDITS = 8,
    CP_MEASURE_LAYER_CAP = 32,
    CP_MEASURE_PART_SLOTS = 32768, /* A power of two, above CP_MEASURE_PARTS. */
    CP_MEASURE_COPPERS = 8192,
    CP_MEASURE_MESHES = 32768,
    CP_MEASURE_VERTICES = 1048576,
    /* For the meshes with only the filled zones. Each of them is a part of a mesh with all copper of the same net and layer. So the
     * meshes that one answer needs have room here if those with all copper have room in the memory of CP_MEASURE_VERTICES. */
    CP_MEASURE_FILL_VERTICES = CP_MEASURE_VERTICES,
    CP_MEASURE_FILLS = 256,
    CP_MEASURE_LINKS = 262144,
    CP_MEASURE_STATES = 524288,
    CP_MEASURE_AREAS = 65536,
    CP_MEASURE_HEAT_VIAS = 256, /* In one thermal pad. */
    CP_MEASURE_SHAPES = 65536,
    CP_MEASURE_POINTS = 1048576,
    CP_MEASURE_STOPS = 65536,
    CP_MEASURE_ROOM = 16384,
    CP_MEASURE_MOVED = 256,
    CP_MEASURE_MOVED_POINTS = 8192,
    CP_MEASURE_HOLES = 65536,
    CP_MEASURE_SOLIDS = 32,
    CP_MEASURE_BARES = 16,
    CP_MEASURE_OPEN_PADS = 256,
    CP_MEASURE_COUNTED = 16384,
    CP_MEASURE_OWN_PADS = 65536,
    CP_MEASURE_OWN_STARTS = 131072,
    CP_MEASURE_OWN_TURNS = 262144,
    CP_MEASURE_OWN_CELLS = 16384, /* A square number. */
    CP_MEASURE_COUNTED_POINTS = 131072,
    CP_MEASURE_BLOCK = 64, /* Lines, or boxes, that have one box together. */
    CP_MEASURE_BLOCK_BOXES = 65536,
    CP_MEASURE_YARDS = 2 * CP_MEASURE_PARTS, /* The two sides of each part. */
    CP_MEASURE_CHAIN_STEPS = 256, /* The nets of one search for a route. */
    CP_MEASURE_FAN_PARTS = 64,
    CP_MEASURE_RING_TRIANGLES = 262144,
    CP_MEASURE_PIECE_NETS = 4096,
    CP_MEASURE_PIECES = 32768,
    CP_MEASURE_PIECE_ITEMS = 262144,
    CP_MEASURE_PIECE_HEADS = 16384,
    CP_MEASURE_WALL_CORNERS = 16384,
    CP_MEASURE_WALL_LOOPS = 4096,
};

/* The height of the vias counts in the length of a trace. This is a setting of the KiCad
 * project: "Include stackup height in track length calculations", or
 * board.design_settings.rules.use_height_for_length_calcs in the .kicad_pro file. */
typedef enum {
    CP_MEASURE_HEIGHTS_UNKNOWN = 0,
    CP_MEASURE_HEIGHTS_COUNT = 1, /* KiCad uses this for a project without the setting. */
    CP_MEASURE_HEIGHTS_IGNORE = 2
} CpMeasureHeights;

/* The board that a call measures. hash is cp_obl_board_hash for these bytes and the
 * settings.
 *
 * filled is the statement that KiCad filled all zones of exactly this board: the hash
 * of the board after that fill. Keep it, and give it again with each later hash. An
 * edit of the board or of the settings changes hash, so it removes the statement. 0 is
 * no statement, because the engine cannot find an old or a missing fill itself. With
 * the statement, a zone without a fill has no copper. Without it, each rule that
 * depends on fills is NOT CHECKED, and gives only an estimate: see CpOblEstimate. A
 * board without zones and without rule areas for copper needs no statement.
 *
 * groove is
 * rules.min_groove_width of the .kicad_pro file, in nanometres: a creepage path crosses
 * a slot that is narrower. 0 is the value of a new project, and means that it is not
 * known. If heights is not known, a length is incomplete where the two settings give
 * different results. */
typedef struct {
    uint64_t hash;
    uint64_t filled;
    int32_t groove;
    CpMeasureHeights heights;
} CpMeasureRevision;

/* One edit of a fix. cp_board_batch_plan in board_batch.h can make each of them. The points are
 * in nanometres on the board. */
typedef enum {
    CP_MEASURE_EDIT_MOVE = 1,  /* Move the part or the via uuid to at. */
    CP_MEASURE_EDIT_VIA = 2,   /* Add a through via with width and drill at at. */
    CP_MEASURE_EDIT_TRACK = 3, /* Add a track with width from at to end on the layer. */
    CP_MEASURE_EDIT_WIDTH = 4, /* Give the track uuid this width. */
    CP_MEASURE_EDIT_DELETE = 5 /* Remove the track or the via uuid. */
} CpMeasureEditKind;

typedef struct {
    CpMeasureEditKind kind;
    char uuid[CP_OBL_UUID_CAP];
    char net[CP_MEASURE_NET_CAP];
    char layer[CP_MEASURE_LAYER_CAP];
    CpBoardPoint at;
    CpBoardPoint end;
    int32_t width;
    int32_t drill;
} CpMeasureEdit;

/* The edits that make the measurement better. Send them together, in this order.
 * predicted is the value that the rule has after them. */
typedef struct {
    CpMeasureEdit edits[CP_MEASURE_EDITS];
    uint32_t count;
    int64_t predicted;
} CpMeasureFix;

/* The text of the places of an answer. */
typedef struct {
    char one[CP_OBL_UUID_CAP];
    char two[CP_OBL_UUID_CAP];
} CpMeasurePlaceText;

/* The answer for one obligation. The pointers in value go to the other fields and
 * to the layer names of the CpMeasure, so do not copy an answer. It is valid until the
 * next cp_measure_board. */
typedef struct {
    uint32_t number;
    uint64_t basis;
    bool fills_known; /* cp_measure_fills_known at that time. */
    bool vias;      /* The answer depends on the height of vias. */
    CpMeasureHeights heights; /* CpMeasureRevision.heights at that time. */
    CpMeasureNeeds needs;
    CpOblMeasurement value;
    CpOblBoardFacts facts;
    bool fix_searched; /* The other fields of the fix are valid for this limit. */
    bool fix_found;
    int64_t fix_predicted;
    CpOblLimit fix_limit;
    CpMeasureNeeds fix_needs;
    CpOblPlace places[CP_MEASURE_PLACES];
    CpMeasurePlaceText texts[CP_MEASURE_PLACES];
    char note[CP_MEASURE_NOTE_CAP];
    char fix_text[CP_MEASURE_FIX_CAP];
} CpMeasureAnswer;

/* An object of the current obligation. ref is the part, the first pad of a pin, the
 * track, the via or the zone. It has no kind for a net. net is CP_BOARD_NONE for a
 * part. part is the footprint of a part or pin. found is false if it is not there, and also with left_out: the
 * part is not fitted, and the rule goes on without it. compared is true after the rule compared it: see
 * measure_account.c. */
typedef struct {
    const CpOblObject *object;
    CpBoardRef ref;
    uint32_t net;
    uint32_t part;
    bool found;
    bool compared;
    bool left_out;
} CpMeasureObject;

/* The copper of one net. mesh i from first_mesh is copper layer i, with the objects of the text
 * i. built, broken and bored have one bit for each layer: the mesh is there, and the copper has a part
 * that the index cannot measure. linked is true if geom has the vias. */
typedef struct {
    uint64_t name;
    uint64_t text;
    uint64_t texts[CP_GEOM_MAX_LAYERS];
    uint32_t net;
    uint32_t first_mesh;
    uint32_t built;
    uint32_t broken;
    uint32_t bored; /* The broken layers with a counterbore. */
    uint32_t first_link;
    uint32_t link_count;
    uint32_t first_state;
    uint64_t links_text;
    bool has_links;
    bool linked;
    CpGeomNet geom;
    CpGeomNet single; /* One layer of geom. */
    CpGeomNet planes; /* The meshes and the links, without a search: see measure_plane.c. */
} CpMeasureCopper;

/* The mesh with only the filled zones of one net on one layer. The names are those of the history. */
typedef struct {
    uint64_t name;
    uint64_t text;
    CpGeomMesh mesh;
} CpMeasureFill;

/* The objects of one net on one layer, in groups whose boxes touch: see measure_local.c. They
 * are at first in CpMeasure.piece_items. next is the next entry of a list + 1, or 0. */
typedef struct {
    uint32_t net;
    CpBoardLayer layer;
    uint32_t first;
    uint32_t count;
    uint32_t next;
} CpMeasureGroups;

/* item is the place in the list of the net. group is the first object of the group, and next the
 * next one, or CP_BOARD_NONE: both count from CpMeasureGroups.first. special in the first object
 * is true if the group needs the mesh of the complete layer. */
typedef struct {
    CpBoardBox box;
    uint32_t item;
    uint32_t group;
    uint32_t next;
    bool special;
} CpMeasurePieceItem;

/* The copper of one group. */
typedef struct {
    const CpMeasureGroups *groups;
    uint32_t group;
    uint32_t next;
    CpGeomMesh mesh;
    CpGeomNet geom;
} CpMeasurePiece;

/* The areas of the planes of one net. Areas that vias connect to one area of another
 * plane count together: group gives the same number to them. Area i of layer k is at
 * first[k] + i - 1. Only a piece with filled copper of a zone is an area of a plane: the ring
 * of a via or a trace alone is not. */
typedef struct {
    uint64_t text; /* Of the net, or 0. */
    uint64_t name;
    uint32_t layers; /* All plane layers of the board. */
    uint32_t planes; /* Those with a plane of this net. */
    uint32_t first[CP_GEOM_MAX_LAYERS + 1];
    uint32_t group[CP_MEASURE_AREAS];
    uint32_t main[CP_MEASURE_AREAS]; /* The layers on which this group has a largest area. */
    bool filled[CP_MEASURE_AREAS];
    int64_t sizes[CP_MEASURE_AREAS]; /* Two times the area. */
    uint32_t reach[CP_MEASURE_LINKS]; /* For each link of the net. */
    CpBoardRef refs[CP_MEASURE_LINKS]; /* The via or pad of each link. */
} CpMeasurePlanes;

/* The own ground via of each pad of one net: see measure_own.c. The number of a pad is its place
 * in the list of the net, and that of a via its place in the links of the net, so they stay when
 * another net changes. A start is a pad on one of its layers. */
typedef struct {
    uint32_t pad;
    CpBoardLayer layer;
    int32_t part; /* The piece of copper. */
} CpMeasureOwnStart;

/* A pair of a pad and a via. distance is a lower limit until known is true. */
typedef struct {
    int64_t distance;
    int64_t error;
    uint32_t start;
    uint32_t link;
    bool known;
} CpMeasureOwnTurn;

/* The vias in square cells, for the search of the next one near a pad. The middle of each box is in
 * its cell, and half is the largest half of a side of a box. */
typedef struct {
    CpBoardBox box; /* Of all these middles. */
    int64_t size;   /* Of one cell. */
    int64_t half;
    int32_t across;
    int32_t down;
    uint32_t first[CP_MEASURE_OWN_CELLS + 1];
    uint32_t links[CP_MEASURE_LINKS]; /* From first[i] to first[i + 1] - 1 those of cell i. */
} CpMeasureOwnGrid;

typedef struct {
    uint64_t name;
    uint64_t text; /* Of the net, or 0. */
    uint32_t layers;
    uint32_t pad_count;
    uint32_t start_count;
    uint32_t turn_count;
    uint8_t active[CP_MEASURE_OWN_PADS];   /* 1 for a pad that the search uses. */
    uint32_t waiting[CP_MEASURE_OWN_PADS]; /* The number of its turns. */
    CpBoardBox areas[CP_MEASURE_OWN_PADS]; /* The answer for the pad depends on this area. */
    uint32_t links[CP_MEASURE_OWN_PADS]; /* The via + 1, or 0 for none yet. */
    int64_t distance[CP_MEASURE_OWN_PADS]; /* Below 0 for a via in the pad. */
    int64_t error[CP_MEASURE_OWN_PADS];
    CpBoardLayer layer[CP_MEASURE_OWN_PADS];
    CpMeasureOwnStart starts[CP_MEASURE_OWN_STARTS];
    uint32_t owners[CP_MEASURE_LINKS]; /* The pad that has the via in it: see owner_of. */
    uint32_t takers[CP_MEASURE_LINKS]; /* The pad + 1 that has this own via, or 0. */
    CpMeasureOwnTurn turns[CP_MEASURE_OWN_TURNS]; /* A heap: the smallest one is first. */
    CpMeasureOwnGrid grid;
} CpMeasureOwn;

/* What a net is for the current obligation. */
typedef enum {
    CP_MEASURE_NET_UNKNOWN = 0,
    CP_MEASURE_NET_OWN = 1,    /* A net of the obligation. */
    CP_MEASURE_NET_SUPPLY = 2,
    CP_MEASURE_NET_SIGNAL = 3
} CpMeasureNetKind;

/* The holes in the plane of one net on one layer. first and next give the triangles of
 * each hole. known is not 0 after a look at what is in the hole: see measure_cover.c. closed is
 * not 0 for the clearance hole or the thermal relief of one via or pin. The look is valid for one
 * round of the history and for one pair of nets. */
typedef struct {
    uint64_t name;
    uint64_t text;
    uint32_t round;
    CpBoardLayer layer;
    uint32_t pair[2];
    const CpGeomMesh *mesh;
    CpBoardBox boxes[CP_MEASURE_HOLES];
    int32_t first[CP_MEASURE_HOLES];
    int32_t next[2 * CP_MEASURE_VERTICES];
    uint8_t known[CP_MEASURE_HOLES];
    uint8_t closed[CP_MEASURE_HOLES];
    uint8_t large[CP_MEASURE_HOLES]; /* Not 0 for a clearance hole of one via or pin that is too large. */
    CpBoardBox wide[CP_MEASURE_HOLES]; /* The complete hole in the filled zones, if copper of the plane divides it. */
    uint32_t owner[CP_MEASURE_HOLES]; /* The net of the via or pin in a closed hole. */
    /* For each piece of copper: 1 with a filled zone. Another piece, such as the ring of a via in a slot, is no
     * plane, and this is the opening around it. left is the smallest x of such a piece. */
    int32_t around[CP_MEASURE_AREAS];
    int32_t left[CP_MEASURE_AREAS];
} CpMeasureHoles;

/* The copper of one net on one layer without traces: see measure_bare.c. It is valid for one round of the history. open has
 * the pads with a thermal relief that joins another opening. large is true if a clearance hole is larger than the limit. */
typedef struct {
    uint64_t name;
    uint64_t text;
    uint32_t round;
    uint32_t net;
    CpBoardLayer layer;
    bool hatched; /* The shape of a pad in one of the holes is not known. */
    bool large;
    bool many;    /* There are more open pads than the list has. */
    uint32_t open_count;
    uint32_t open[CP_MEASURE_OPEN_PADS];
    CpGeomMesh mesh;
} CpMeasureBare;

/* The solid copper of "Neck" in docs/measurements/heat.md, for one piece of the bare copper: see measure_solid.c. pin is the
 * first pad of the pin whose rings are filled, or CP_BOARD_NONE. With all, those of each pad and the large holes are filled. */
typedef struct {
    const CpMeasureBare *bare;
    int32_t part;
    uint32_t pin;
    bool all;
    CpGeomMesh mesh;
} CpMeasureSolid;

/* The copper of one net, for its distance to one other net. from and to are the part of a
 * trace that counts, along its middle line: see "the fan-out" in layout_obligation.h. */
typedef struct {
    uint32_t net;
    CpGeomShapes list;
    CpGeomShape shapes[CP_MEASURE_COUNTED];
    CpBoardPoint points[CP_MEASURE_COUNTED_POINTS];
    CpBoardBox boxes[CP_MEASURE_COUNTED];
    CpBoardRef refs[CP_MEASURE_COUNTED];
    CpBoardLayer layers[CP_MEASURE_COUNTED];
    double from[CP_MEASURE_COUNTED];
    double to[CP_MEASURE_COUNTED];
} CpMeasureCounted;

/* Boxes for the search of the nearest copper in CpMeasure.counted: see measure_isolation_near.c.
 * boxes has those of the parts of the large outlines, and first the place of the first one for each
 * shape, or CP_BOARD_NONE. lists has the boxes of the shapes that follow each other in a list. */
typedef struct {
    uint32_t count;
    CpBoardBox boxes[CP_MEASURE_BLOCK_BOXES];
    uint32_t first[2][CP_MEASURE_COUNTED];
    CpBoardBox lists[2][CP_MEASURE_COUNTED / CP_MEASURE_BLOCK + 1];
} CpMeasureBlocks;

/* The parts whose fan-out does not count in cp_measure_subject_gap. */
typedef struct {
    bool limited; /* That function runs. */
    uint32_t count;
    uint32_t parts[CP_MEASURE_FAN_PARTS];
} CpMeasureFan;

/* The search for the gaps in a guard ring: see measure_ring.c. There is one entry for each
 * triangle of a mesh. */
typedef struct {
    int32_t queue[CP_MEASURE_RING_TRIANGLES];
    int32_t from[CP_MEASURE_RING_TRIANGLES];
    int32_t room[CP_MEASURE_RING_TRIANGLES][3]; /* Of each side. -1 if it is not known. */
    uint8_t state[CP_MEASURE_RING_TRIANGLES];
} CpMeasureRing;

/* An object that new copper must stay away from. part is true for the area of a part, and for the
 * hole of a pad, which is there two times: only other parts must stay away from these. keepout has
 * the bits of a rule area. The layers of an area of a part are those of its side.
 * net is CP_BOARD_NONE if no copper can touch the object. */
typedef struct {
    CpBoardBox box;
    CpBoardLayerSet layers;
    uint32_t net;
    uint32_t shape; /* In CpMeasure.others. */
    unsigned keepout;
    bool part;
    bool hole; /* Only a track of the same net can touch it. */
} CpMeasureObstacle;

/* The outlines of one part on one side of the board, from first in CpMeasure.counted[0]. */
typedef struct {
    CpBoardBox box;
    uint32_t part;
    uint32_t first;
    uint32_t count;
    bool bottom;
} CpMeasureYard;

/* A closed line of walls: see CpMeasureWalls. width is that of a slot or a hole, and
 * INT64_MAX for the edge around a board. */
typedef struct {
    CpBoardBox box;
    uint32_t first;
    uint32_t count;
    int64_t width;
    bool slot;
    bool narrow; /* A creepage path crosses the slot everywhere. */
    bool partly; /* Some places of the slot are narrower than the groove width. */
} CpMeasureWallLoop;

/* The walls of the board, for a way along its surface: its edge, its slots and its holes
 * without a plating. Wall i goes from corner i to the next corner of its loop, and the board
 * is on its left. The arrays with two rows belong to the search, one row for each side. */
typedef struct {
    int64_t groove;
    bool closed_partly; /* The search crosses also each slot with partly. */
    uint32_t loop_count;
    CpMeasureWallLoop loops[CP_MEASURE_WALL_LOOPS];
    uint32_t count;
    CpBoardPoint at[CP_MEASURE_WALL_CORNERS];
    uint32_t loop[CP_MEASURE_WALL_CORNERS];
    uint32_t last; /* The wall that was in the way before. */
    uint32_t near_count;
    uint32_t near[CP_MEASURE_WALL_CORNERS];
    double rest[CP_MEASURE_WALL_CORNERS];
    double cost[2][CP_MEASURE_WALL_CORNERS];
    uint32_t back[2][CP_MEASURE_WALL_CORNERS];
    uint32_t shape[2][CP_MEASURE_WALL_CORNERS];
    CpBoardPoint start[2][CP_MEASURE_WALL_CORNERS];
    bool done[CP_MEASURE_WALL_CORNERS];
} CpMeasureWalls;

/* A part at a new place. list has the copper of its pads. After it come its holes, up to hole_end,
 * and its other copper, up to all_count: they only need free space. */
typedef struct {
    CpGeomShapes list;
    uint32_t hole_end;
    uint32_t all_count;
    CpGeomShape shapes[CP_MEASURE_MOVED];
    CpBoardPoint points[CP_MEASURE_MOVED_POINTS];
    uint32_t pads[CP_MEASURE_MOVED]; /* The pad of each shape in list. */
    uint32_t nets[CP_MEASURE_MOVED];
    CpBoardLayerSet layers[CP_MEASURE_MOVED];
} CpMeasureMoved;

/* The loop of a decoupling capacitor. ways has two ways for the supply, two for the ground, and
 * the two parts that close the loop. */
typedef struct {
    CpBoardPoint origin;
    uint32_t nets[2];
    CpLoopWay ways[CP_LOOP_WAYS];
    uint32_t planes[2]; /* The plane layers of each net, with one bit for each layer. */
    CpLoopWire wires[CP_LOOP_WIRES];
    double rows[CP_LOOP_WIRES];
    CpLoopFlood flood;
    bool full; /* A way has too many corners or vias. */
    uint32_t trials[2]; /* The nets of trial_geom and trial_more, while trial_on is true. */
    bool cut; /* Both nets have only their copper in area. */
    CpBoardBox area;
    bool outside; /* A way is too near to the edge of area. */
    CpLoopRound rounds[CP_LOOP_ROUNDS]; /* The openings of two planes. */
    uint32_t round_count;
    double edge; /* From the vias to the nearest edge of the two planes in mm. */
    uint8_t closed[CP_LOOP_ROUNDS]; /* The small openings of one plane. */
} CpMeasureLoop;

/* One net of the search for the shortest route through parts in series: see
 * measure_protection_route.c. The way came through part from the net of the step before, and box
 * is around the pads of the part on this net. The way up to there is at least so long, and least
 * is a limit for the complete way. */
typedef struct {
    uint32_t net;
    uint32_t part;
    uint32_t before;
    uint32_t depth;
    CpBoardBox box;
    double length;
    double least;
    bool done;
} CpMeasureChainStep;

/* The vias and plated holes with their center in a thermal pad. A new via of a fix has no
 * object. */
typedef struct {
    CpBoardRef ref;
    CpBoardPoint at;
    uint32_t layers;
} CpMeasureHeatVia;
typedef struct {
    CpMeasureHeatVia list[CP_MEASURE_HEAT_VIAS];
    uint32_t count;
} CpMeasureHeatVias;

/* The memory for the calculation of a current: see measure_flow.h. */
struct CpMeasureFlow;

/* Copper without a known shape, of one kind: see measure_proof.c. A counterbore has a row for itself,
 * and one for each net and each part that it can cut. */
enum {
    CP_MEASURE_STRANGES = 1024,
    CP_MEASURE_STRANGE_CUT = 1,  /* The copper near a counterbore. */
    CP_MEASURE_STRANGE_OPEN = 2, /* A hatched drawing. */
    CP_MEASURE_STRANGE_TEXT = 4  /* A text, a barcode, a table, a dimension or an image. */
};
typedef struct {
    unsigned kind;
    CpBoardRef ref;
    uint32_t net;  /* Or CP_BOARD_NONE. */
    uint32_t part; /* The same. */
    CpBoardLayerSet layers;
    CpBoardBox box;
    bool read;  /* The current measurement read an area at this place. */
    bool named; /* The same, and it wanted only the copper of this net. */
} CpMeasureStrange;
typedef struct {
    CpMeasureStrange list[CP_MEASURE_STRANGES];
    uint32_t count;
    unsigned full; /* The kinds that had no space. */
    uint64_t hash;
} CpMeasureStranges;

/* The nets of a chain of parts in series, for one round of the board: see measure_series.c. */
typedef struct {
    uint32_t round;
    uint8_t nets[CP_MEASURE_NETS];
    bool unfitted; /* A part is not fitted. */
} CpMeasureChains;

/* Everything that the measurements share: about 740 MiB, so keep it in the static
 * storage that the commands share. All fields belong to the measurements. */
typedef struct {
    const CpBoardIndex *index;
    CpMeasureRevision revision;
    bool fills_known; /* All fills are those of this board, or it needs none: see CpMeasureRevision. */
    bool pads_change; /* A pad of the board has its copper on a layer only with a trace or a fill there. */
    CpMeasureHistory history;
    CpMeasureStranges stranges;
    unsigned shown;   /* CP_MEASURE_STEP_ bits of the current measurement: a step that was complete. */
    unsigned missed;  /* The same: a step that was not complete one time or more. */
    unsigned unknown; /* CP_MEASURE_STRANGE_ bits of the copper that the rule found without a shape. */
    unsigned unread;  /* The same bits: copper of these kinds has no effect on the rule, also in its nets. */
    CpMeasureStack stack;
    CpMeasureOutline outline;
    uint32_t stack_round;
    uint32_t outline_round;
    char layer_names[CP_GEOM_MAX_LAYERS][CP_MEASURE_LAYER_CAP];
    uint32_t part_table[CP_MEASURE_PART_SLOTS]; /* By UUID: the part + 1, or 0. */
    double filled[CP_GEOM_MAX_LAYERS]; /* The area of the zone fills. */
    double twice[CP_GEOM_MAX_LAYERS];  /* The largest area of it that two zones of one net can both have. */

    /* The current obligation. */
    const CpOblSet *set;
    const CpObligation *item;
    CpMeasureAnswer *answer;
    CpMeasureObject objects[CP_MEASURE_OBJECTS];
    uint32_t object_count;
    uint8_t net_kinds[CP_MEASURE_NETS];
    uint32_t net_kind_list[CP_MEASURE_NETS]; /* The nets with a kind. */
    uint32_t net_kind_count;
    uint64_t nets_compared[CP_MEASURE_NETS / 64]; /* One bit for each net that the rule compared. */
    CpText note;
    bool full; /* An array was too small. */
    bool alone; /* The functions for copper add nothing to the needs of the answer. */
    bool unchecked; /* They also do not look for copper that is not known. The caller does this
                     * with cp_measure_reads_copper. */
    bool quiet; /* cp_measure_shapes does not say that a shape is not known. The rule looks later. */
    bool no_value; /* The answer gets no value: see cp_measure_give_up. */

    /* The copper that was read before, for as long as there is memory. */
    CpGeomMemory memory;
    CpGeomMemory fill_memory; /* Of fills. It uses the lines and steps of memory. */
    CpMeasureFill fills[CP_MEASURE_FILLS]; /* They stay when memory is full and starts again. */
    uint32_t fill_count;
    bool fills_again; /* The fills of other answers went away for the current answer. */
    CpMeasureCopper coppers[CP_MEASURE_COPPERS];
    uint32_t copper_count;
    uint32_t copper_of[CP_MEASURE_NETS]; /* The place in coppers + 1, or 0. */
    CpGeomMesh meshes[CP_MEASURE_MESHES];
    uint32_t mesh_count;
    CpGeomLink links[CP_MEASURE_LINKS];
    CpBoardBox link_boxes[CP_MEASURE_LINKS];
    uint32_t link_items[CP_MEASURE_LINKS]; /* The places of the links in the list of the net. */
    uint32_t link_count;
    CpGeomLinkState states[CP_MEASURE_STATES];
    int64_t depth[CP_GEOM_MAX_LAYERS]; /* The middle of each copper layer. */
    uint32_t state_count;
    CpMeasureGroups groups[CP_MEASURE_PIECE_NETS]; /* For the board of now only. */
    uint32_t groups_count;
    uint32_t groups_heads[CP_MEASURE_PIECE_HEADS];
    CpMeasurePiece pieces[CP_MEASURE_PIECES];
    uint32_t piece_count;
    uint32_t piece_heads[CP_MEASURE_PIECE_HEADS];
    CpMeasurePieceItem piece_items[CP_MEASURE_PIECE_ITEMS];
    uint32_t piece_item_count;
    uint32_t piece_order[CP_MEASURE_PIECE_ITEMS];
    CpGeomVertex vertices[CP_MEASURE_VERTICES];
    CpGeomTriangle triangles[2 * CP_MEASURE_VERTICES];
    CpGeomLine lines[CP_MEASURE_VERTICES];
    CpGeomStep steps[2 * CP_MEASURE_VERTICES];
    CpGeomVertex fill_vertices[CP_MEASURE_FILL_VERTICES];
    CpGeomTriangle fill_triangles[2 * CP_MEASURE_FILL_VERTICES];

    CpMeasurePlanes planes; /* Of the last net that a check needed. */
    CpMeasureOwn own;       /* Of the last net with own ground vias. */
    CpMeasureHoles holes;   /* Of the last cover. */
    CpMeasureHoles fill_holes; /* Of the last cover with only the filled zones. */
    CpMeasureRing ring;
    CpMeasureJoin join;     /* Of the last net that a check needed, and a store. */
    CpMeasureHops hops;     /* The layer changes of the traces of the obligation. */
    CpMeasureOpens opens;   /* The parts of these traces without a plane. */
    CpMeasureField field;   /* Their cross-sections, and a store of impedances. */
    CpMeasureSolid solids[CP_MEASURE_SOLIDS];
    uint32_t solid_count;
    CpMeasureBare bares[CP_MEASURE_BARES];
    uint32_t bare_count;

    /* Work space of one step of a measurement. */
    CpGeomShapes shapes;
    CpGeomShape shape_store[CP_MEASURE_SHAPES];
    CpBoardPoint point_store[CP_MEASURE_POINTS];
    CpGeomShapes others;
    CpGeomShape other_store[CP_MEASURE_SHAPES];
    CpBoardPoint other_points[CP_MEASURE_POINTS];
    CpMeasureCounted counted[2];
    CpMeasureBlocks blocks;
    CpMeasureYard yards[CP_MEASURE_YARDS];
    uint32_t yard_count;
    CpMeasureWalls walls;
    CpMeasureFan fan;
    CpMeasureRoute route;
    CpMeasureBeside beside;
    CpMeasureSense sense;
    uint32_t joined[CP_MEASURE_AREAS]; /* The pieces of a net that are connected. */
    uint32_t net_marks[CP_MEASURE_NETS]; /* The nets with the number last_mark have a mark. */
    uint32_t last_mark;
    CpGeomPort ports[2][CP_GEOM_MAX_PORTS];
    CpMeasureHeatVias heat_vias[2]; /* Of a pad of the measurement, and of the search of a fix. */
    CpGeomStop stops[CP_MEASURE_STOPS];
    CpGeomStop kept[CP_MEASURE_STOPS]; /* A copy of stops, for the search of a second way. */
    CpMeasurePassages passages; /* The ways of a current. */
    CpMeasureKept once;
    CpMeasureChains chains;
    /* The caller sets this before cp_measure_init, and that function keeps it. With NULL,
     * CP_OBL_CURRENT_VOLTAGE_DROP is not checked. All other rules do not need it. */
    struct CpMeasureFlow *flow;

    CpMeasureAnswer answers[CP_MEASURE_ANSWERS]; /* By the place in the set. */

    /* The answer before its rule ran. No fill has an effect on it. */
    struct {
        CpOblMeasurement value;
        CpOblBoardFacts facts;
        size_t note; /* The length of the note. */
    } before;

    /* The search of a fix. */
    CpMeasureAnswer trial;
    CpMeasureFix fix;
    bool parts_moved; /* The straight distances use the new places of the parts. */
    bool trial_on; /* trial_geom has the copper of a net after the edits of fix. */
    bool trial_kept; /* Copper that stays uses the memory after that of the trial. */
    uint32_t trial_meshes; /* The meshes of the trial, after mesh_count. */
    CpGeomNet trial_geom;
    CpGeomNet trial_more; /* A second net with the same edits. */
    uint32_t trial_links; /* The links that trial_geom uses. */
    CpGeomNet trial_layer; /* One layer of it. */
    CpBoardRef edited[CP_MEASURE_EDITS]; /* The object of each edit, or no kind. */
    uint32_t trial_vertices; /* The memory in use before. */
    uint32_t trial_triangles;
    CpMeasureObstacle room[CP_MEASURE_ROOM];
    uint32_t room_count;
    CpMeasureMoved moved;
    CpMeasureLoop loop;
    CpMeasureChainStep chain_steps[CP_MEASURE_CHAIN_STEPS];
} CpMeasure;

void cp_measure_init(CpMeasure *measure);

/* Give the board, after the first opening and after each change. The index must stay
 * until the next call. Return false for a board that is too large: more than
 * CP_MEASURE_NETS nets, CP_MEASURE_PARTS parts or CP_GEOM_MAX_LAYERS copper
 * layers. */
bool cp_measure_board(CpMeasure *measure, const CpBoardIndex *index,
                      const CpMeasureRevision *revision, CpError *error);

/* Measure one obligation of the set, or give the old answer if it is still valid.
 * value.ran is false for a rule that has no checker yet. */
const CpMeasureAnswer *cp_measure_obligation(CpMeasure *measure, const CpOblSet *set,
                                             const CpObligation *item);

/* Measure one obligation, compare it with its limit, and search a fix if it fails. The
 * places, the note and the fix of the result are valid until the next cp_measure_board
 * or cp_measure_judge for this obligation. */
void cp_measure_judge(CpMeasure *measure, const CpOblSet *set, const CpObligation *item,
                      const struct CpLayoutProfile *profile, CpOblResult *result);

/* The answer of this obligation is still valid. After an edit, the others are those
 * that the edit can have changed. */
bool cp_measure_is_current(const CpMeasure *measure, const CpOblSet *set,
                           const CpObligation *item);

/* A rule with a checker. The others stay NOT CHECKED. */
bool cp_measure_has_checker(CpOblRuleId rule);

/* Why filled copper never has an effect on this rule, or NULL if the rule needs the statement in CpMeasureRevision. */
const char *cp_measure_no_fills(CpOblRuleId rule);
/* The fills of the board are known, or they have no effect on this rule. */
bool cp_measure_fills_known(const CpMeasure *measure, CpOblRuleId rule);

#endif
