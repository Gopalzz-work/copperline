#ifndef COPPERLINE_MEASURE_ALL_H
#define COPPERLINE_MEASURE_ALL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "measure_testing.h"

/* Shared parts of the tests that run over all rules: one board with a circuit for each family
 * of rules, one obligation for each rule on it, and what must be true for each result. */

/* What the board has in addition, as bits. KiCad 10 accepts the board with each of them. */
enum {
    MA_NET_TIE = 1,
    MA_UNPLATED = 2,     /* Two holes without a plating: a round one and a slot. */
    MA_TEARDROPS = 4,
    MA_CUSTOM_PADS = 8,  /* Also a trapezoid, a cut corner and a pad with a pad stack. */
    MA_ARCS = 16,        /* A track, and the corners of the board. */
    MA_BLIND_VIAS = 32,  /* Also a buried via and a microvia. */
    MA_NO_NET_PADS = 64, /* Also fiducials with the same reference. */
    MA_NO_YARDS = 128,   /* Parts without a courtyard, without shapes and without pads. */
    MA_RULE_AREAS = 256,
    MA_COPPER_TEXT = 512,
    MA_BOTTOM_PARTS = 1024,
    MA_CUTOUTS = 2048,
    MA_LARGE_ZONE = 4096, /* A zone on two layers. */
    MA_ALL_FEATURES = 8191
};

/* The next via or plated hole of the board, in micrometres. Start with place 0. */
typedef struct {
    const char *net;
    int32_t x;
    int32_t y;
    int32_t radius; /* Of the copper. */
} MaDrill;

/* A rectangular zone with its fill, in micrometres. The fill has holes for the vias of the other nets. With old_x, the
 * fill is from before an edit of the zone: it goes from the first to the second x. */
typedef struct {
    const char *net;
    const char *layer;
    int32_t min_x;
    int32_t min_y;
    int32_t max_x;
    int32_t max_y;
    int32_t old_x[2];
    bool no_fill;
} MaPour;

/* A zero for each field, but not for the layers, gives the normal board. */
typedef struct {
    unsigned layers; /* 2, 4 or 8. */
    unsigned features;
    bool no_stackup;
    bool no_edge;
    bool no_parts;
    bool no_nets;   /* The pads have no net. Set no_copper too. */
    bool no_copper; /* No tracks, vias and zones. */
    bool no_zones;
    bool no_fill;   /* The zones have no fill. */
    unsigned empty_zone; /* Only the zone with this number has no fill. 0 is none. */
    unsigned gone_zone;  /* The zone with this number is not there. 0 is none. */
    const char *gone_part; /* This part is not there. */
    const char *only_pads; /* Each pad of this part is a copper shape or a via, and nothing else is there. */
    int32_t ripple; /* Each corner of a fill is up to so many nanometres beside its place. */
    const char *moved; /* This part is not at its place, but at this distance. */
    CpBoardPoint by;
    unsigned gone_track; /* The track or via with this number is not there. 0 is none. */
    unsigned gone_via;
    CpBoardPoint opening; /* The ground plane has one hole more, if this is not 0, 0. */
    bool other_facts; /* A part has another value, height and polarity mark. */
    int32_t slot[4];  /* A rectangle without copper in the planes, in micrometres: the smallest x
                       * and y, and the largest ones. It must be free: see ma_slot_is_free. */
    const char *slot_layer; /* Only the planes on this layer have the slot. NULL is all. */
    const MaPour *pours; /* These zones are there in place of the usual ones. */
    size_t pour_count;
    const MaDrill *drills; /* The fills also have holes for these vias. */
    size_t drill_count;
} MaBoard;

enum {
    MA_TRACKS = 49, /* The numbers of the tracks and vias go up to these. */
    MA_VIAS = 26
};

/* Write the text of this board. The next step is mt_open. */
void ma_board(const MaBoard *wanted);

/* Parts of ma_board in other files: the filled zones, and the objects of each feature with the
 * edge of the board. */
void ma_zones(const MaBoard *wanted);
void ma_features(const MaBoard *wanted);

bool ma_next_drill(const MaBoard *wanted, size_t *place, MaDrill *drill);
/* The slot of this board does not touch another hole of a plane or the way to it in its outline. */
bool ma_slot_is_free(const MaBoard *wanted);

/* The obligation of one rule on this board. known has the cases in which the rule has a value,
 * because its definition gives one there. */
enum {
    MA_EMPTY = 1,    /* Nothing is on the board, and the obligation names no object. */
    MA_NO_NET = 2,   /* The pads of the objects have no net. */
    MA_NO_COPPER = 4 /* The board has only parts, and their pads have nets. */
};

typedef struct {
    CpOblRuleId rule;
    const char *objects;
    int64_t limit; /* The minimum or the maximum of the rule. A range starts at 0. */
    unsigned known;
} MaExample;

/* The example of a rule, or NULL and a failure of the test. */
const MaExample *ma_example(CpOblRuleId rule);

/* A pin with this net, such as "U1.7", or an empty text. */
void ma_pin_of(const char *net, char *out, size_t cap);

typedef enum {
    MA_LIMIT_NONE = 0,
    MA_LIMIT_NORMAL = 1, /* That of the example. */
    MA_LIMIT_WIDE = 2,   /* Each value meets it. */
    MA_LIMIT_STRICT = 3  /* No value above 0 meets it, or no value for a minimum. */
} MaLimit;

CpOblLimit ma_limit(const MaExample *example, MaLimit kind);
/* This value is the maximum, or the minimum of a rule that has only this. */
CpOblLimit ma_limit_at(const MaExample *example, int64_t value);
/* Add an obligation of this rule with its inputs, for these objects in the form of
 * MaExample.objects. */
uint32_t ma_add(const MaExample *example, const char *objects, MaLimit kind);
uint32_t ma_add_limit(const MaExample *example, const char *objects, const CpOblLimit *limit);
/* The same for other objects of the open board, or 0 if the board does not have them. Another
 * shift gives other objects. */
uint32_t ma_add_any(const MaExample *example, unsigned shift, const CpOblLimit *limit);
/* Give the inputs that the rule needs. */
void ma_inputs(uint32_t number, CpOblRuleId rule);
/* The memory for CP_OBL_CURRENT_VOLTAGE_DROP. Call it after mt_open. */
void ma_flow(uint32_t number);

/* Write the text of the board for the speed limits: see measure_all_cells.c. The nets and parts of
 * a cell have its number at the end of their names. */
enum {
    MA_CELLS = 50
};
typedef struct {
    const char *part; /* The name without the number of the cell. */
    unsigned cell;
    CpBoardPoint by;
} MaMove;
void ma_cells(const MaMove *move);

/* Compare the result with all that is true for each rule: see "Each result" in
 * measure_all.c. where is the name of the board for the message. */
bool ma_is_honest(uint32_t number, const char *where);
/* The result with its counts and its note, for a person. */
void ma_print(uint32_t number, const char *where);

#endif
