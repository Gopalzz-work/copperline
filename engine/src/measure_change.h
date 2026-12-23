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
    CP_MEASURE_NEED_AREAS = 4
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
} CpMeasureItemSlot;

/* A place where an object was added, removed or changed. */
typedef struct {
    uint32_t round;
    CpBoardLayerSet layers;
    CpBoardBox box;
} CpMeasureLogRow;

/* The memory of the rounds. The first round is 1. An older measurement than start
 * is always old, because the memory was full and started again. */
typedef struct {
    uint32_t round;
    uint32_t start;
    uint32_t reads[5]; /* The last round with a change, for each CP_MEASURE_READ_ bit. */
    uint64_t hashes[5];
    CpMeasureNetSlot nets[CP_MEASURE_NET_SLOTS];
    uint32_t net_list[CP_MEASURE_NET_USED]; /* The slots with a name. */
    uint32_t net_used;
    CpMeasureItemSlot items[CP_MEASURE_ITEM_SLOTS];
    uint32_t item_list[CP_MEASURE_ITEM_USED];
    uint32_t item_used;
    uint64_t parts[CP_MEASURE_PARTS]; /* The hash of each part in this round. */
    CpMeasureLogRow log[CP_MEASURE_LOG];
    uint32_t logged; /* All rows since the start. The log has the last ones. */
} CpMeasureHistory;

/* What one measurement read. An area includes all copper in a box on the
 * layers. */
typedef struct {
    uint32_t round;
    unsigned reads;
    uint32_t net_count;
    uint32_t area_count;
    uint64_t nets[CP_MEASURE_NEED_NETS];
    CpBoardLayerSet layers[CP_MEASURE_NEED_AREAS];
    CpBoardBox boxes[CP_MEASURE_NEED_AREAS];
} CpMeasureNeeds;

/* Set all bytes to 0. */
void cp_measure_zero(void *data, size_t size);
/* The next step of a hash. */
uint64_t cp_measure_mixed(uint64_t hash, uint64_t value);

void cp_measure_history_start(CpMeasureHistory *history);
/* Read the board as the next round. */
void cp_measure_history_read(CpMeasureHistory *history, const CpBoardIndex *index);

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

/* Start an empty list for the current round, and add to it. If the list of the nets is
 * full, it needs the complete board. If that of the areas is full, the last area gets
 * larger. */
void cp_measure_needs_start(CpMeasureNeeds *needs, const CpMeasureHistory *history);
/* A net or a part. */
void cp_measure_need_net(CpMeasureNeeds *needs, uint64_t name);
void cp_measure_need_area(CpMeasureNeeds *needs, CpBoardLayerSet layers, CpBoardBox box);

/* Nothing in the list changed since its round. */
bool cp_measure_needs_same(const CpMeasureNeeds *needs, const CpMeasureHistory *history);

#endif
