#ifndef COPPERLINE_MEASURE_CHANGE_H
#define COPPERLINE_MEASURE_CHANGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "board_index.h"

/* Find what changed on the board since a measurement.
 *
 * Each reading of the board is one round. A round compares the text of each object
 * with the earlier round, so nobody needs to say what an edit did. A measurement
 * keeps a list of what it read (CpMeasureNeeds). It is old if one of these changed
 * in a later round. */

enum {
    CP_MEASURE_NETS = 65536,
    CP_MEASURE_NET_SLOTS = 262144,  /* For the nets and the parts. Powers of two. */
    CP_MEASURE_ITEM_SLOTS = 1048576,
    /* The tables stay at most three quarters full. */
    CP_MEASURE_NET_USED = (CP_MEASURE_NET_SLOTS / 4) * 3,
    CP_MEASURE_ITEM_USED = (CP_MEASURE_ITEM_SLOTS / 4) * 3,
    CP_MEASURE_PARTS = 16384,
    CP_MEASURE_LOG = 1024,
    CP_MEASURE_NEED_NETS = 40,
    CP_MEASURE_NEED_AREAS = 4,
    CP_MEASURE_NEED_UUIDS = 4,
    CP_MEASURE_MACHINED_MORE = 3000000, /* A counterbore is not larger on each side. */
    CP_MEASURE_FILL_SIDES = 262144,
    CP_MEASURE_FILL_SLOTS = CP_MEASURE_FILL_SIDES * 2,
    CP_MEASURE_FILL_ZONES = 4096,
    CP_MEASURE_FILL_CHANGES = 65536,
    CP_MEASURE_FILL_BOXES = 8
};

/* Things that a measurement reads and that belong to no net or place. */
enum {
    CP_MEASURE_READ_STACK = 1, /* The setup and the layer table. */
    CP_MEASURE_READ_EDGE = 2,  /* The edge of the board. */
    CP_MEASURE_READ_ZONES = 4, /* All filled copper, for example to find the planes. */
    CP_MEASURE_READ_PARTS = 8, /* All parts. */
    CP_MEASURE_READ_ALL = 16   /* The complete board. */
};

/* A net, a part of a net or a component, by a hash of its name. text is a hash of all its
 * objects, and net is its record in the index. round is the last one with the net, and changed
 * is the last one with a change. */
typedef struct {
    uint64_t name;
    uint64_t text;
    uint32_t net;
    uint32_t round;
    uint32_t changed;
} CpMeasureNetSlot;

/* An object by the hash of its text. */
typedef struct {
    uint64_t text;
    uint32_t round;
    CpBoardLayerSet layers;
    CpBoardBox box;
    uint64_t head; /* For a zone: see cp_measure_fill_head. */
} CpMeasureItemSlot;

/* A place where an object was added, removed or changed. A row for a new or changed object has
 * its UUID, because a second object can get the UUID of the first one. The box also has all copper
 * that a counterbore can remove. */
typedef struct {
    uint64_t uuid;
    uint32_t round;
    CpBoardLayerSet layers;
    CpBoardBox box;
} CpMeasureLogRow;

/* One side of the filled copper of a zone. name is a hash of the zone, the layer and both ends. */
typedef struct {
    uint64_t name;
    CpBoardPoint from;
    CpBoardPoint to;
    uint32_t zone;
    CpBoardLayer layer;
} CpMeasureFillSide;

/* The filled copper of one round. zones has the head of each zone of the board, and 0 for one in a
 * footprint. Without space for all sides, it is not complete. */
typedef struct {
    bool complete;
    uint32_t zone_count;
    uint64_t zones[CP_MEASURE_FILL_ZONES];
    uint32_t side_count;
    CpMeasureFillSide sides[CP_MEASURE_FILL_SIDES];
    uint32_t slots[CP_MEASURE_FILL_SLOTS]; /* The number of a side + 1, or 0. */
} CpMeasureFills;

/* The sides that only one of two rounds has: first those of the round now, then the others. */
typedef struct {
    uint32_t now;
    uint32_t now_count;
    uint32_t count;
    uint32_t sides[CP_MEASURE_FILL_CHANGES]; /* The place in the list of its round. */
    bool done[CP_MEASURE_FILL_CHANGES]; /* Its zone and layer have their boxes. */
} CpMeasureFillChanges;

/* Places on one layer where the copper of a zone changed. next is the next side of the changes. For
 * copper that the last round had, now is false. */
typedef struct {
    bool now;
    uint32_t next;
    uint32_t zone;
    CpBoardLayer layer;
    uint32_t count;
    CpBoardBox boxes[CP_MEASURE_FILL_BOXES];
} CpMeasureFillBoxes;

/* The memory of the rounds. The first round is 1. An older measurement than start
 * is always old, because the memory was full and started again. */
typedef struct {
    uint32_t round;
    uint32_t start;
    uint32_t reads[5]; /* The last round with a change, for each CP_MEASURE_READ_ bit. */
    uint64_t hashes[5];
    uint32_t net_slots[CP_MEASURE_NET_SLOTS]; /* The place in nets + 1, or 0. */
    CpMeasureNetSlot nets[CP_MEASURE_NET_USED];
    uint32_t net_used;
    uint32_t item_slots[CP_MEASURE_ITEM_SLOTS]; /* The place in items + 1, or 0. */
    CpMeasureItemSlot items[CP_MEASURE_ITEM_USED];
    uint32_t item_used;
    uint64_t parts[CP_MEASURE_PARTS]; /* The hash of each part in this round. */
    uint64_t layers;                   /* The hash of the layer table. */
    CpMeasureLogRow log[CP_MEASURE_LOG];
    uint32_t logged; /* All rows since the start. The log has the last ones. */
    CpMeasureFills fills[2];
    CpMeasureFillChanges changes;
    uint32_t fill; /* The place in fills of the last board. The other is for the one before. */
    bool fills_compared; /* This round has other copper than the one before, and both are there. */
} CpMeasureHistory;

/* What one measurement read. An area includes all copper in a box on the
 * layers. A UUID is that of a track, via or zone that the obligation names. */
typedef struct {
    uint32_t round;
    unsigned reads;
    uint32_t net_count;
    uint32_t area_count;
    uint64_t nets[CP_MEASURE_NEED_NETS];
    CpBoardLayerSet layers[CP_MEASURE_NEED_AREAS];
    CpBoardBox boxes[CP_MEASURE_NEED_AREAS];
    uint64_t uuids[CP_MEASURE_NEED_UUIDS];
    uint32_t uuid_count;
} CpMeasureNeeds;

/* Set all bytes to 0. */
void cp_measure_zero(void *data, size_t size);
/* The same for numbers. In a build without optimisation it is much faster. */
void cp_measure_clear(uint32_t *list, size_t count);
/* The next step of a hash. */
uint64_t cp_measure_mixed(uint64_t hash, uint64_t value);
/* The hash of a text. It is never 0. */
uint64_t cp_measure_bytes_hash(const char *text, size_t len);

/* A pad or via with a counterbore. It removes copper, and its size is not in the index. */
bool cp_measure_is_machined(const CpBoardIndex *index, CpBoardRef ref);

void cp_measure_history_start(CpMeasureHistory *history);
/* Read the board as the next round. */
void cp_measure_history_read(CpMeasureHistory *history, const CpBoardIndex *index);

/* The difference between the filled copper of two rounds (measure_fills.c). */

/* The hash of a zone without its filled copper, and if it has any. It is never 0. */
uint64_t cp_measure_fill_head(const CpBoardIndex *index, const CpBoardZone *zone);
/* Read all sides, after zones and zone_count. */
void cp_measure_fill_sides(CpMeasureFills *fills, const CpBoardIndex *index);
bool cp_measure_fill_has(const CpMeasureFills *fills, uint64_t head);
/* Find the sides that only one of the two rounds has. now is the place of the last round. Return
 * false if there are too many. */
bool cp_measure_fill_changes(const CpMeasureFills rounds[2], uint32_t now,
                             CpMeasureFillChanges *changes);
/* The boxes around all copper that changed, for the next zone and layer. Start with next = 0.
 * Return false after the last one. */
bool cp_measure_fill_next(const CpMeasureFills rounds[2], CpMeasureFillChanges *changes,
                          CpMeasureFillBoxes *list);

/* The names of a net and of a part in the tables. */
uint64_t cp_measure_net_name(const CpBoardIndex *index, uint32_t net);
uint64_t cp_measure_part_name(const CpBoardIndex *index, uint32_t part);
/* The objects of a net on one copper layer. */
uint64_t cp_measure_layer_name(const CpBoardIndex *index, uint32_t net, CpBoardLayer layer);
/* The pins of a net without their positions: the components, and what is across a component
 * with two pins. */
uint64_t cp_measure_pins_name(const CpBoardIndex *index, uint32_t net);
/* The net or part with this name in the current round, or NULL. */
const CpMeasureNetSlot *cp_measure_net_slot(const CpMeasureHistory *history, uint64_t name);

/* Start an empty list for the current round, and add to it. If the list of the nets or of the
 * UUIDs is full, it needs the complete board. If that of the areas is full, the last area gets
 * larger. */
void cp_measure_needs_start(CpMeasureNeeds *needs, const CpMeasureHistory *history);
/* A net or a part. */
void cp_measure_need_net(CpMeasureNeeds *needs, uint64_t name);
void cp_measure_need_area(CpMeasureNeeds *needs, CpBoardLayerSet layers, CpBoardBox box);
/* The object is the only one with its UUID. */
void cp_measure_need_uuid(CpMeasureNeeds *needs, const CpBoardIndex *index, CpBoardText uuid);

/* The net or part is in the list. */
bool cp_measure_needs_net(const CpMeasureNeeds *needs, uint64_t name);

/* Nothing in the list changed since its round. */
bool cp_measure_needs_same(const CpMeasureNeeds *needs, const CpMeasureHistory *history);

#endif
