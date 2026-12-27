#ifndef COPPERLINE_MEASURE_WORK_H
#define COPPERLINE_MEASURE_WORK_H

#include <stdbool.h>
#include <stdint.h>
#include "measure.h"

/* The shared parts of the measurements in measure_*.c. A function that reads the
 * board also adds to the needs of the answer, so that an edit of what was read ends
 * the answer. Read the board only with these functions, or add the need yourself.
 *
 * A function that cannot finish sets the answer to incomplete with a note. It then
 * returns false, and the rule can only stop or go on with what it has. */

/* ---- A new board ------------------------------------------------------------- */

/* Forget all copper that was read. */
void cp_measure_copper_reset(CpMeasure *m);
/* The results of measure_kept.h are old. */
void cp_measure_kept_reset(CpMeasure *m);
/* Keep the copper of the nets that did not change. */
void cp_measure_copper_round(CpMeasure *m);
/* Add the filled copper of each layer. */
void cp_measure_read_fills(CpMeasure *m);
/* Make the table of the parts by UUID. */
void cp_measure_read_parts(CpMeasure *m);

/* ---- The answer (measure_answer.c) ------------------------------------------ */

/* Make the answer empty, for the current obligation. */
void cp_measure_answer_start(CpMeasure *m);
/* The steps of a measurement, as bits. measure_proof.c has the steps that each rule needs for a value. */
enum {
    CP_MEASURE_STEP_ROUTED = 1,  /* The copper of a net connects all its pads. */
    CP_MEASURE_STEP_NEAR = 2,    /* The smallest distance between copper. */
    CP_MEASURE_STEP_EDGE = 4,    /* The edge of the board is there and closed. */
    CP_MEASURE_STEP_PLANE = 8,   /* The openings and the edge of a plane near a place. */
    CP_MEASURE_STEP_LAYERS = 16, /* It is known which layers have a plane. */
    CP_MEASURE_STEP_PAIR = 32,   /* The gap of a pair, also where its lines are not parallel. */
    CP_MEASURE_STEP_LOOP = 64,   /* Both bounds of a loop. */
    CP_MEASURE_STEP_PART = 128,  /* The area of a part. */
    CP_MEASURE_STEP_COPPER = 256 /* All copper of a net on a layer or in an area. */
};
/* A shared function says this for each object, also if the step has no result. The step is complete only
 * if each of them was good, and if there was one or more. */
void cp_measure_step(CpMeasure *m, unsigned step, bool good);
/* The rule found copper without a known shape: CP_MEASURE_STRANGE_ bits. The answer is incomplete, and the
 * reason goes to the note if it is the first one. */
void cp_measure_unknown(CpMeasure *m, unsigned kinds, const char *reason);
/* Find all copper of the board without a known shape. After a measurement, give no value if such copper
 * can have an effect on it (measure_proof.c). */
void cp_measure_read_stranges(CpMeasure *m);
/* Find out if a part is not fitted (measure_series.c). */
void cp_measure_read_unfitted(CpMeasure *m);
void cp_measure_prove_start(CpMeasure *m);
/* With a net, only such copper of this net has an effect. CP_BOARD_NONE is all copper. */
void cp_measure_reads_strange(CpMeasure *m, uint32_t net, CpBoardLayerSet layers, CpBoardBox box);
/* A zone without a fill, or a hatched shape, is on the layer and its box touches this box. */
bool cp_measure_open_near(const CpMeasure *m, uint32_t layer, CpBoardBox box);
void cp_measure_prove(CpMeasure *m, CpOblRuleId rule);
/* Why a zone without a fill can have no effect on a rule (measure_unfilled.c). 0 is for each rule without a proof. */
typedef enum {
    CP_MEASURE_ZONE_COUNTS = 0, /* It counts, if it is not far from all copper of the obligation. */
    CP_MEASURE_ZONE_NETS,       /* The rule uses only the copper of the nets and of the areas in its list. */
    CP_MEASURE_ZONE_NAMES,      /* The rule follows only the copper of its nets, and it compares nothing beside them. */
    CP_MEASURE_ZONE_DISTANCE,   /* The zone is not nearer to the copper of the rule than the value. */
    CP_MEASURE_ZONE_SIDES,      /* The zone is not near the nearest copper of the other side. */
    CP_MEASURE_ZONE_LAYERS,     /* The rule uses only the list of the plane layers, and it is known. */
    CP_MEASURE_ZONE_NOTHING     /* The rule uses no copper of a zone. */
} CpMeasureZoneProof;
bool cp_measure_is_unfilled(const CpMeasureStrange *strange);
/* A zone without a fill can have an effect on the answer. Ask after the rule. */
bool cp_measure_zones_count(CpMeasure *m, CpMeasureZoneProof proof);
/* Set CpMeasureRevision.fills_old if a zone without a fill is newer than the fills (measure_overlap.c). */
void cp_measure_find_new_zones(CpMeasure *m);
/* Before the rule starts: the area in which other copper can change its value. */
void cp_measure_prove_area(CpMeasure *m, CpOblRuleId rule);
/* Set the area to the copper that the rule measures and the distance near around it (measure_reach.c). It is the
 * copper of the named objects, with nets that of the complete nets of the subjects, and with parts that of the
 * complete parts of the pins. A distance below 0 is the
 * complete board. */
void cp_measure_reach_start(CpMeasure *m, const CpMeasureReach *start);
/* A rule found a way or a distance of this length. If it is longer than the distance around the objects,
 * the complete board has an effect. */
void cp_measure_reach_to(CpMeasure *m, int64_t distance);
bool cp_measure_in_reach(const CpMeasure *m, const CpMeasureStrange *strange);
/* The rule measures all copper of this net. */
bool cp_measure_reach_owns(const CpMeasure *m, uint32_t net);
/* The net has copper without a known shape in this area on one of the layers. */
bool cp_measure_net_in_reach(const CpMeasure *m, uint32_t net, CpBoardLayerSet layers);
/* A new fill of the zones can bring the value into the limits. */
bool cp_measure_old_fill_repairs(CpOblRuleId rule);
/* Items that were compared, and items that were not. */
void cp_measure_examined(CpMeasure *m, size_t count);
void cp_measure_skipped(CpMeasure *m, size_t count);
/* The value: low and high are the same for a rule with one bound. error is the largest
 * error of both. */
typedef struct {
    int64_t low;
    int64_t high;
    int64_t error;
} CpMeasureRange;
void cp_measure_value(CpMeasure *m, CpMeasureRange range);

/* The worst value of all objects that a rule compares (measure_spread.c). Start with
 * {.found = false}. smallest and largest have the limits of the smallest and of the largest true
 * value. An object without a clear value gives the range of all possible ones. */
typedef struct {
    bool found;
    int64_t low;
    int64_t high;
    int64_t smallest[2];
    int64_t largest[2];
} CpMeasureSpread;
void cp_measure_spread_add(CpMeasureSpread *spread, int64_t value, int64_t error);
void cp_measure_spread_range(CpMeasureSpread *spread, CpMeasureRange range);
/* The smallest value for a minimum, the largest one for a maximum, or both. */
CpMeasureRange cp_measure_spread_smallest(const CpMeasureSpread *spread);
CpMeasureRange cp_measure_spread_largest(const CpMeasureSpread *spread);
CpMeasureRange cp_measure_spread_both(const CpMeasureSpread *spread);
void cp_measure_count(CpMeasure *m, size_t count);
/* These also add the reason to the note. */
void cp_measure_incomplete(CpMeasure *m, const char *reason);
/* The check cannot prove a value, for example because a store is full. The answer then has none, so
 * it is neither a pass nor a fail, also if the rule sets a value later. */
void cp_measure_give_up(CpMeasure *m, const char *reason);
void cp_measure_absent(CpMeasure *m, const char *reason);
void cp_measure_none_found(CpMeasure *m, const char *reason);
void cp_measure_outside_model(CpMeasure *m, const char *reason);
/* The function of geom.h did not give a result. OFF_COPPER and NOT_CONNECTED are
 * results, so do not give them here. */
void cp_measure_geom_failed(CpMeasure *m, CpGeomStatus status);

/* A place for the reply. The layer is a copper layer, or CP_BOARD_NO_LAYER. An object
 * without a kind has no UUID. Only the first places fit: give the worst one first. */
typedef struct {
    CpBoardPoint at;
    CpBoardLayer layer;
    CpBoardRef one;
    CpBoardRef two;
} CpMeasurePlace;
void cp_measure_place(CpMeasure *m, const CpMeasurePlace *place);
/* A complete layer, without a point. */
void cp_measure_layer_place(CpMeasure *m, CpBoardLayer layer);

/* The note is one text with sentences. Text from the board is data: letters that
 * are not printable become "?". */
void cp_measure_say(CpMeasure *m, const char *text);
void cp_measure_say_count(CpMeasure *m, size_t count, const char *one);
void cp_measure_say_mm(CpMeasure *m, int64_t nm);
/* A value in millionths of its unit, such as 1500000 and " nH" for "1.5 nH". */
void cp_measure_say_value(CpMeasure *m, int64_t value, const char *unit);
/* A text of the board, such as the value of a part. */
void cp_measure_say_name(CpMeasure *m, const char *name); /* A text of the obligation. */
void cp_measure_say_text(CpMeasure *m, CpBoardText text);
void cp_measure_say_net(CpMeasure *m, uint32_t net);
/* "C12", "C12.1", "a track of GND" or "a via of GND". */
void cp_measure_say_object(CpMeasure *m, CpBoardRef ref);
void cp_measure_say_layer(CpMeasure *m, CpBoardLayer layer);

/* ---- The area of a part (measure_part.c) ----------------------------------------- */

/* The sum and the difference of two points, inside the range of a coordinate. */
CpBoardPoint cp_measure_moved(CpBoardPoint at, CpBoardPoint by);
CpBoardPoint cp_measure_apart(CpBoardPoint from, CpBoardPoint to);

/* See "the area of a part" in layout_obligation.h. shape is a rectangle with the points
 * in corners, so do not copy an area. */
typedef struct {
    CpBoardPoint corners[4];
    CpGeomShape shape;
    bool bottom;
} CpMeasureArea;
/* Return false for a part with neither a courtyard nor shapes. It uses the end of
 * CpMeasure.others and leaves the shapes there. */
bool cp_measure_area(CpMeasure *m, uint32_t part, CpMeasureArea *area);
/* The same for the search of a free place: only the courtyard and the pads. A drawing
 * without a courtyard, such as a frame around the board, takes no space. */
bool cp_measure_body(CpMeasure *m, uint32_t part, CpMeasureArea *area);
/* The hole of a pad, also without a plating. Return false for a pad without a hole. */
typedef struct {
    CpBoardPoint points[2];
    CpGeomShape shape;
} CpMeasureHole;
bool cp_measure_hole(const CpMeasure *m, uint32_t pad, CpMeasureHole *hole);

/* ---- Free places (measure_room.c) ------------------------------------------------ */

/* Read all copper, holes and parts in this box, for the functions below. The room has the board
 * after the edits that CpMeasure.fix has now. skip is a part that does not count, or
 * CP_BOARD_NONE. Filled copper does not count, because KiCad fills the zones again around new
 * copper. It uses CpMeasure.others until the last call. Return false if not everything fits, or
 * if an edit is not possible. */
bool cp_measure_room_read(CpMeasure *m, CpBoardBox box, uint32_t skip);
/* The same with the new copper of only some edits, with one bit for each. The objects that an edit
 * changes are never in the room. */
typedef struct {
    CpBoardBox box;
    uint32_t skip;
    uint32_t edits;
} CpMeasureRoom;
bool cp_measure_room_edits(CpMeasure *m, const CpMeasureRoom *room);
/* Add the new copper of one edit to the room. */
bool cp_measure_room_edit(CpMeasure *m, uint32_t edit);
/* The object of an edit: the part, track or via with its UUID. New copper has none, but the board
 * must have its net and its layer. Return false if there is not exactly one object. */
bool cp_measure_edit_object(const CpMeasure *m, const CpMeasureEdit *edit, CpBoardRef *ref);
/* New copper of a net on these layers. */
typedef struct {
    const CpGeomShape *shape;
    CpBoardLayerSet layers;
    uint32_t net;
    unsigned keepout; /* The CP_BOARD_KEEPOUT_ bit of such an object. */
} CpMeasureNew;
/* The copper has a clearance of at least 0.2 mm to other nets and to each hole and via,
 * and 0.5 mm to the edge. A track can touch the holes and vias of its net. */
bool cp_measure_room_copper(const CpMeasure *m, const CpMeasureNew *copper);
/* The area is on the board and touches no other part on its side, and no hole of a part. */
bool cp_measure_room_part(const CpMeasure *m, const CpMeasureArea *area);
/* The hole of a part goes through no other part, on both sides. */
bool cp_measure_room_hole(const CpMeasure *m, const CpGeomShape *shape);

/* ---- Fixes (measure_fix.c and measure_move.c) ----------------------------------- */

/* A fix is only searched for a value outside its limit. The search uses the same
 * functions as a measurement, but it does not change the answer. It writes m->fix. */

/* Move the part of the pads so that each pad comes near its targets: the largest distance of a pad
 * to its nearest target becomes small. The targets of pads[i] are the shapes from first[i] to
 * first[i + 1] - 1 in CpMeasure.shapes, and a pad can be there more than one time. The new place
 * is free, and is the best one of a grid. The angle stays. most is the largest distance that
 * helps. Return false without a place, or if the part is locked. moved is the new distance. */
enum {
    CP_MEASURE_PULLS = 8
};
typedef struct {
    int64_t most;
    uint32_t count;
    uint32_t pads[CP_MEASURE_PULLS];
    uint32_t first[CP_MEASURE_PULLS + 1];
} CpMeasurePull;
bool cp_measure_fix_pull(CpMeasure *m, const CpMeasurePull *pull, int64_t *moved);
/* Move the part to the nearest free place where its pads have at least this distance from
 * the edge of the board, or else from all shapes in CpMeasure.shapes. */
typedef struct {
    int64_t least;
    uint32_t part;
    bool edge;
} CpMeasurePush;
bool cp_measure_fix_push(CpMeasure *m, const CpMeasurePush *push, int64_t *moved);
/* Move the part to the first one of these places that is free. used is the number of this
 * place. CpMeasure.moved then has the pads there, and the functions for free places have
 * everything around it without the part. */
typedef struct {
    const CpBoardPoint *places;
    uint32_t count;
    uint32_t part;
} CpMeasurePut;
bool cp_measure_fix_put(CpMeasure *m, const CpMeasurePut *put, uint32_t *used);

/* Add a via and its track beside a pad to the fix, at most this far from the pad. by is the way
 * of the pad if the fix moves its part, and moved is then true: see cp_measure_fix_put. plane
 * means that the via must go to a plane of the net on another layer. width is that of the
 * track, or 0 for any. No other pad of the net is as near to the via. space is the distance
 * from the pad to the via. */
typedef struct {
    int64_t most;
    CpBoardPoint by;
    uint32_t pad;
    bool moved;
    bool plane;
    int32_t width;
} CpMeasureVia;
bool cp_measure_fix_via(CpMeasure *m, const CpMeasureVia *want, int64_t *space);
/* The measured way from the pad to its new via, with its error, is not longer than space and this
 * length together. So a rule with a limit for this way makes most smaller by this length. */
int64_t cp_measure_fix_way(CpMeasure *m, uint32_t pad);
/* Give the track this width. Return false if there is no space for it, or if it is locked. */
bool cp_measure_fix_width(CpMeasure *m, CpBoardRef track, int32_t width);

/* The check of a complete fix, for all rules (measure_fits.c). Return false if new copper of an
 * edit is too near to the copper of another edit, or to the board after the edits, or if an edit
 * changes an object that a person locked. */
bool cp_measure_fix_fits(CpMeasure *m);

/* ---- Copper after the edits of a fix (measure_trial.c) ----------------------------- */

/* The copper of a net with the edits of CpMeasure.fix, to measure the value that they give, or
 * NULL. An edit can give a track a new width, move a via, add a via or a track, or remove one.
 * Give the memory back with cp_measure_trial_end before you read the copper of the board
 * again. */
CpGeomNet *cp_measure_trial(CpMeasure *m, uint32_t net);
/* A second net after cp_measure_trial, with the same edits. A measurement must have read its
 * copper before. Without a result, both nets are gone. */
CpGeomNet *cp_measure_trial_more(CpMeasure *m, uint32_t net);
/* Only the copper of two nets in an area, also with the edits, as CpMeasure.trial_geom and
 * trial_more: see measure_area.c. This does not read the complete nets, so tell the needs of the
 * answer with cp_measure_reads_copper. First call cp_measure_trial_start: it does not read copper,
 * and the functions below then give the objects with their edits. Return false without a result.
 * CpMeasure.full is then true if the memory was too small. */
bool cp_measure_trial_start(CpMeasure *m);
bool cp_measure_trial_area(CpMeasure *m, const uint32_t nets[2], const CpBoardBox *area);
void cp_measure_trial_end(CpMeasure *m);
/* Something that stays starts now. It goes after the arrays of the trial, and the trial then does
 * not give its memory back. */
void cp_measure_trial_keep(CpMeasure *m);
/* An object after its edit. Without cp_measure_trial it is that of the board. */
bool cp_measure_trial_shapes(CpMeasure *m, CpBoardRef ref, CpBoardLayer layer, CpGeomShapes *list);
bool cp_measure_trial_box(const CpMeasure *m, CpBoardRef ref, CpBoardBox *box);
int32_t cp_measure_trial_width(const CpMeasure *m, uint32_t track);
/* The vias of a net: first those of the board, then the edits. Return false for a place without
 * a via. */
bool cp_measure_trial_via(const CpMeasure *m, uint32_t net, CpBoardPoint *at, uint32_t place);
/* The copper that an edit adds to a net on a layer: a track, or the round pad of a via. */
typedef struct {
    uint32_t net;
    CpBoardLayer layer;
} CpMeasureLayerOf;
typedef struct {
    bool track;
    CpBoardPoint points[2];
    CpGeomShape shape; /* Its points are the ones above. */
} CpMeasureAdded;
bool cp_measure_trial_added(const CpMeasure *m, uint32_t edit, CpMeasureLayerOf on,
                            CpMeasureAdded *added);
/* A new via has no object on the board: its kind is CP_BOARD_KIND_NONE, and index is its edit.
 * This finds the first one of a net from via->index. */
bool cp_measure_trial_new_via(const CpMeasure *m, uint32_t net, CpBoardRef *via);

/* ---- The copper in an area (measure_area.c) ------------------------------------------ */

/* Add the shapes, or only their part in the area if it is not NULL. New points go to the end of the
 * list. Lines and circles stay complete. */
CpGeomStatus cp_measure_add_in_area(CpGeomMesh *mesh, const CpBoardBox *area, CpGeomShapes *list);
/* A piece of copper goes to the edge of the area or over it, so it can go on there. */
bool cp_measure_leaves_area(const CpGeomMesh *mesh, int32_t part, const CpBoardBox *area);

/* ---- Objects of the obligation (measure_object.c) ---------------------------- */

void cp_measure_load_objects(CpMeasure *m);
/* Step through the objects with one of the roles, as bits (1 << CpOblRole). Start
 * with *i = 0 and add 1 after each step. Objects that are not there do not come. */
bool cp_measure_object_next(const CpMeasure *m, unsigned roles, uint32_t *i);
/* Step through the pads of a pin or part in the same way. */
bool cp_measure_pad_next(const CpMeasure *m, const CpMeasureObject *object, uint32_t *pad);
/* The object is the first one of its part with one of the roles. */
bool cp_measure_first_of_part(const CpMeasure *m, unsigned roles, uint32_t i);
/* The first object with this role and kind, or NULL. */
const CpMeasureObject *cp_measure_object_first(const CpMeasure *m, CpOblRole role,
                                               CpOblObjectKind kind);
/* The net with the role REFERENCE, or CP_BOARD_NONE. */
uint32_t cp_measure_ground(const CpMeasure *m);
/* See "a signal" and "a supply net" in layout_obligation.h. Reads the net. */
CpMeasureNetKind cp_measure_net_kind(CpMeasure *m, uint32_t net);

/* The net has the pads of a supply net, also if it is a net of the obligation. */
bool cp_measure_is_supply(CpMeasure *m, uint32_t net);

/* The part is not marked as "do not populate". A part that is not fitted has pads, and nothing else: no
 * signal goes through it, it has no body and no height, and it is no connector and no circuit. */
bool cp_measure_is_fitted(const CpMeasure *m, uint32_t part);

/* The pad is a pin of a part that is there. A pad of a part that is not fitted is only copper of its net: no
 * load, no user of a via and no end of a way. */
bool cp_measure_is_pin(const CpMeasure *m, uint32_t pad);

/* The first letters of a reference are one of the words, such as "C" for "C12". words
 * is a list with a comma behind each word. */
bool cp_measure_reference_is(const CpMeasure *m, uint32_t part, const char *words);

/* ---- The account of the objects (measure_account.c) ---------------------------- */

/* The rule compared this object, or the net of objects. Say it only after the comparison. */
void cp_measure_compared(CpMeasure *m, const CpMeasureObject *object);
void cp_measure_compared_net(CpMeasure *m, uint32_t net);
/* The same for each object of this part with one of the roles, as bits. */
void cp_measure_compared_part(CpMeasure *m, unsigned roles, CpBoardRef part);
void cp_measure_account_start(CpMeasure *m);
/* After the rule: each object that it did not compare counts as skipped. */
void cp_measure_account(CpMeasure *m);
/* Before the rule: leave out each part that is marked as "do not populate", because it does no work. Return false
 * if the rule has no value without it. A rule that measures only copper leaves out nothing, and the note says it. */
bool cp_measure_leave_unfitted(CpMeasure *m);
/* After the rule: name these parts. The check stays incomplete, so only a fault of another part is a result. */
void cp_measure_say_left_out(CpMeasure *m);

/* ---- The copper of the subjects (measure_subject.c) -------------------------- */

/* Step through the copper that the subjects name: all pads of the parts and of the parts of
 * the pins, and the tracks, vias, zones and shapes of the net objects. This is "the
 * oscillator copper" in layout_obligation.h. Start with {0, 0}. */
typedef struct {
    uint32_t object;
    uint32_t item;
} CpMeasureStep;
bool cp_measure_copper_next(const CpMeasure *m, CpMeasureStep *step, CpBoardRef *ref);
/* The subject with this number names at least one of them. */
bool cp_measure_has_copper_of(const CpMeasure *m, uint32_t subject);
/* The object is one of these. */
bool cp_measure_is_subject_copper(const CpMeasure *m, CpBoardRef ref);
bool cp_measure_is_subject_part(const CpMeasure *m, uint32_t part);

/* Copper connects all pads of the net. If not, the answer is incomplete. A pad of a part that is not fitted needs no
 * connection. Reads the net (measure_join.c). */
bool cp_measure_routed(CpMeasure *m, uint32_t net);

/* ---- Copper (measure_copper.c) ----------------------------------------------- */

void cp_measure_reads(CpMeasure *m, unsigned reads);
void cp_measure_reads_net(CpMeasure *m, uint32_t net);
/* Only the objects of the net on one copper layer. */
void cp_measure_reads_layer(CpMeasure *m, uint32_t net, CpBoardLayer layer);
/* Only the pins, without their positions. */
void cp_measure_reads_pins(CpMeasure *m, uint32_t net);
void cp_measure_reads_part(CpMeasure *m, uint32_t part);
void cp_measure_reads_area(CpMeasure *m, CpBoardLayerSet layers, CpBoardBox box);
/* The same for an answer that uses only the copper of one net there. */
void cp_measure_reads_area_of(CpMeasure *m, uint32_t net, CpBoardLayerSet layers, CpBoardBox box);
/* The answer needs the copper of the net on these layers as far as this box, or all of it if box
 * is NULL. It is incomplete with a zone without a fill, a hatched shape or a counterbore there. It
 * uses CpMeasure.others. With CpMeasure.unchecked, it adds only the need. */
void cp_measure_reads_copper(CpMeasure *m, uint32_t net, CpBoardLayerSet layers,
                             const CpBoardBox *box);

/* All copper of a net on one layer, or NULL. A layer with copper that cannot be
 * measured, such as a zone without a fill, makes the answer incomplete. */
const CpGeomMesh *cp_measure_mesh(CpMeasure *m, uint32_t net, CpBoardLayer layer);
/* All layers of a net with its vias, or NULL. Use it until the next call of this
 * function or of cp_measure_layer_net. */
CpGeomNet *cp_measure_net(CpMeasure *m, uint32_t net);
/* One layer of a net without vias, or NULL. The layer is number 0 of the result. */
CpGeomNet *cp_measure_layer_net(CpMeasure *m, uint32_t net, CpBoardLayer layer);
/* All layers of a net with its vias, but only the meshes of these layers are there, and a search
 * cannot use it. The others have no triangles. */
const CpGeomNet *cp_measure_plane_net(CpMeasure *m, uint32_t net, CpBoardLayerSet layers);
/* The via or the pad of a link of the net, after one of these. */
CpBoardRef cp_measure_link_ref(const CpMeasure *m, uint32_t net, uint32_t link);
/* The piece of copper of a link on a layer, or 0. geom is the result of cp_measure_net. */
int32_t cp_measure_link_part(const CpGeomNet *geom, uint32_t link, uint32_t layer);

/* ---- Pieces of copper (measure_local.c) ----------------------------------------- */

/* The copper of a net on one layer around a point, as cp_measure_layer_net. Copper that is not
 * connected with it on this layer is possibly not there. This is faster for a small piece. */
CpGeomNet *cp_measure_piece_net(CpMeasure *m, uint32_t net, CpBoardLayer layer, CpBoardPoint at);
/* All these positions are in the result for the first one. */
typedef struct {
    const CpGeomPort *ports;
    uint32_t count;
} CpMeasurePoints;
bool cp_measure_in_piece(CpMeasure *m, uint32_t net, CpBoardLayer layer,
                         const CpMeasurePoints *points);
/* An object of a net on one layer: its place in the list of the net, and a point in its copper. */
typedef struct {
    uint32_t place;
    CpBoardLayer layer;
    CpBoardPoint at;
} CpMeasureItem;
/* A number for the piece of an object of the net, or 0. Two objects with different numbers are not
 * connected on this layer. Two with the same number can be connected. */
int32_t cp_measure_item_piece(CpMeasure *m, uint32_t net, const CpMeasureItem *item);
/* The answer needs the piece of copper of the net at the point. It is incomplete with copper there
 * that is not known: see cp_measure_reads_copper. */
void cp_measure_reads_piece(CpMeasure *m, uint32_t net, CpBoardLayer layer, CpBoardPoint at);
void cp_measure_pieces_reset(CpMeasure *m);

/* Copy a shape to the end of a list. Return false if it does not fit. */
bool cp_measure_add_shape(CpGeomShapes *list, const CpGeomShape *shape);
/* The box around these shapes. Return false if there is none. */
bool cp_measure_list_box(const CpGeomShape *shapes, uint32_t count, CpBoardBox *box);

/* Add the shapes of an object on one copper layer, or on all layers together. An
 * outline that is the same on more layers is added one time. A plated hole has copper at its wall
 * on each layer from end to end, also without a ring: cp_measure_add_wall adds the shape of the
 * hole, and it returns false if the list is full. cp_measure_shapes does not add it, so for a
 * distance use cp_piece_shapes. */
bool cp_measure_add_wall(const CpMeasure *m, CpBoardRef ref, CpBoardLayer layer,
                         CpGeomShapes *list);
bool cp_measure_shapes(CpMeasure *m, CpBoardRef ref, CpBoardLayer layer, CpGeomShapes *list);
bool cp_measure_all_shapes(CpMeasure *m, CpBoardRef ref, CpGeomShapes *list);
/* A text, a table, an image or a similar object on copper is possibly in this box. The index does
 * not have their outlines. An answer that uses this must read the area: see
 * cp_measure_reads_area. */
bool cp_measure_text_near(const CpMeasure *m, CpBoardLayerSet layers, CpBoardBox box);

/* ---- Distances (measure_near.c) ----------------------------------------------- */

/* found is false without copper. from is on the first object. layer is CP_BOARD_NO_LAYER
 * if the two are not on one layer. unknown is true if a search met copper that it perhaps cannot
 * measure: see cp_measure_nearest_unknown. low is the smallest true distance that one of the compared pairs can have,
 * with its error: another pair with a curve can be nearer than this one by the error of its curves. */
typedef struct {
    bool found;
    int64_t distance;
    CpBoardPoint from;
    CpBoardPoint to;
    CpBoardLayer layer;
    CpBoardRef one;
    CpBoardRef two;
    bool unknown;
    int64_t low;
} CpMeasureGap;
/* The largest error of a straight distance: CP_GEOM_ROUND_ERROR_NM for each of the two objects with an arc in its
 * outline, or 2 nm for the rounding of the corners. It is 0 if the nearest places are on a line along an axis,
 * and if all sizes and positions there are those of the file. So a distance can be exactly equal to a limit. */
int64_t cp_measure_gap_error(const CpMeasureGap *gap);
/* A counterbore can remove the copper at one of the two ends of the gap, and then the distance is larger. For a rule that
 * looks for the nearest copper: this copper can be farther away than the area of the objects. */
void cp_measure_gap_cut(CpMeasure *m, const CpMeasureGap *gap);
/* The error for two objects: exact is true if the geometry gives their exact distance (see cp_geom_exact). The second
 * one is the error if one of them can have a curve. */
int64_t cp_measure_pair_error(const CpMeasure *m, CpBoardRef one, CpBoardRef two, bool exact);
int64_t cp_measure_curve_error(const CpMeasure *m, CpBoardRef one, CpBoardRef two);
/* Can a pair change the gap when its boxes have this distance? A curve can make the true distance
 * smaller than that of the geometry, so a pair that is a little farther away can have the smallest
 * low. Without this, the error depends on the order of the objects in the file. */
bool cp_measure_can_be_near(const CpMeasureGap *gap, double boxes);
/* One more pair has this distance and this error. Do this before the pair goes into the gap, and give the pair the new
 * low. */
void cp_measure_gap_low(CpMeasureGap *gap, int64_t distance, int64_t error);
/* The place of the distance, for the reply. */
void cp_measure_gap_place(CpMeasure *m, const CpMeasureGap *gap);

/* The smallest distance of two lists of shapes. */
bool cp_measure_list_gap(CpMeasure *m, const CpGeomShapes *one, const CpGeomShapes *two,
                         CpGeomGap *gap, bool *found);
/* The straight distance of two objects in the plane of the board, on all layers. While
 * CpMeasure.parts_moved is true, the pads of a part that CpMeasure.fix moves are at their new
 * place, so a rule can measure again with its edits. */
bool cp_measure_gap(CpMeasure *m, CpBoardRef one, CpBoardRef two, CpMeasureGap *gap);

/* How deep a point is in the copper of an object on one layer: see cp_geom_depth. Without copper
 * there, the result is INT64_MIN. It uses CpMeasure.others. */
int64_t cp_measure_depth_in(CpMeasure *m, CpBoardRef ref, CpBoardLayer layer, CpBoardPoint at);
/* Copper layers with one bit for each: as a set, and all of the board. */
CpBoardLayerSet cp_measure_layer_set(uint32_t layers);
uint32_t cp_measure_all_layers(const CpMeasure *m);

/* The nearest object of other nets. subject is on the layers on. The others are the
 * objects of nets with a kind in kinds (1 << CpMeasureNetKind) on the layers near.
 * same_layer compares only copper on the same layer. The result goes into gap if it
 * is nearer than the one there, so call it for each object of the obligation. Return
 * true if there was an object to compare with. How many there are depends on the order
 * of the objects in the file. */
typedef struct {
    CpBoardRef subject;
    CpBoardLayerSet on;
    CpBoardLayerSet near;
    bool same_layer;
    bool skip_marked; /* Not the nets that have the mark CpMeasure.last_mark. */
    unsigned kinds;
} CpMeasureSearch;
bool cp_measure_nearest(CpMeasure *m, const CpMeasureSearch *search, CpMeasureGap *gap);
/* After the searches for all objects of the obligation: the copper that has no known shape and
 * that can be as near as the result counts as skipped. Only the last distance shows this, so a
 * search does not do it. Without it, the order of the objects would decide the state. */
void cp_measure_nearest_unknown(CpMeasure *m, const CpMeasureSearch *search,
                                const CpMeasureGap *gap);
/* The nearest place of the board edge. two is the shape of the edge. The distance is 0 for
 * copper outside the board. */
bool cp_measure_edge_gap(CpMeasure *m, CpBoardRef subject, CpMeasureGap *gap);
/* Look at the edge itself before a distance to it. An edge that is not a closed line makes
 * the answer incomplete. Return false if the board has no edge. */
bool cp_measure_edge_known(CpMeasure *m);

/* ---- Distances without a fan-out (measure_fan.c) ------------------------------- */

/* The nearest signal or supply of all copper of one net. The fan-out of each part that
 * has both nets does not count. The other fields are as in CpMeasureSearch. */
typedef struct {
    uint32_t net;
    CpBoardLayerSet on;
    CpBoardLayerSet near;
    bool same_layer;
    unsigned kinds;
} CpMeasureNetSearch;
size_t cp_measure_nearest_net(CpMeasure *m, const CpMeasureNetSearch *search, CpMeasureGap *gap);
/* Call this for each net after cp_measure_nearest_net for all nets: see
 * cp_measure_nearest_unknown. */
void cp_measure_net_unknown(CpMeasure *m, const CpMeasureNetSearch *search,
                            const CpMeasureGap *gap);
/* The same for only one other net, of any kind. */
size_t cp_measure_net_gap(CpMeasure *m, const CpMeasureNetSearch *search, uint32_t other,
                          CpMeasureGap *gap);
/* The same for all copper of the subjects: see cp_measure_copper_next. Only the fan-out of
 * the parts in CpMeasure.fan does not count, so set its count and parts first. The field net
 * of the search has no effect. */
size_t cp_measure_subject_gap(CpMeasure *m, const CpMeasureNetSearch *search, CpMeasureGap *gap);

/* ---- Ways along the copper (measure_way.c) ------------------------------------ */

/* The shortest way in the copper from the edge of one object to the edge of another
 * one. Both have the same net. Without a way, found is false. layers has one bit for
 * each copper layer of the way. error is the largest error of length. */
typedef struct {
    bool found;
    int64_t length;
    int64_t vertical;
    int64_t error;
    uint32_t layers;
    uint32_t links;
    uint32_t stop_count; /* In CpMeasure.stops. */
} CpMeasureWay;
bool cp_measure_way(CpMeasure *m, CpBoardRef from, CpBoardRef to, CpMeasureWay *way);
/* The same from the middle of the first object to the middle of the other one. */
bool cp_measure_middle_way(CpMeasure *m, CpBoardRef from, CpBoardRef to, CpMeasureWay *way);
/* The same as the first one on one layer and never through a via. */
bool cp_measure_layer_way(CpMeasure *m, CpBoardRef from, CpBoardRef to, CpBoardLayer layer,
                          CpMeasureWay *way);
/* The same after cp_measure_trial for the net of the two objects. to can be a new via. */
bool cp_measure_trial_way(CpMeasure *m, CpBoardRef from, CpBoardRef to, CpBoardLayer layer,
                          CpMeasureWay *way);
/* The same as the first one from the nearest one of count positions in CpMeasure.ports[0]. They
 * are in the copper of the net of to, and the first stop of the way is this position. */
bool cp_measure_port_way(CpMeasure *m, uint32_t count, CpBoardRef to, CpMeasureWay *way);

/* ---- The narrowest copper (measure_narrow.c) -------------------------------------- */

/* The narrowest place of the widest way: see cp_geom_neck. hole is true if this place is the
 * hole of a via. object is the track if the two edges of one track are this place. width is then
 * its width in the file, without an error. */
typedef struct {
    bool found;
    bool hole;
    int64_t width;
    int64_t error;
    CpGeomStop at;
    CpBoardRef object;
} CpMeasureNarrow;
/* The ends are the first counts[i] positions in CpMeasure.ports[i], with the layers of the
 * board. For only one layer, all positions are on it and the way does not use a via.
 * CP_BOARD_NO_LAYER is all layers. found is false without a way. Return false if the
 * measurement failed. */
bool cp_measure_narrow(CpMeasure *m, uint32_t net, CpBoardLayer layer, const uint32_t counts[2],
                       CpMeasureNarrow *narrow);

/* ---- Routed lengths (measure_length.c) ------------------------------------------- */

/* The length of a net as KiCad 10.0.9 calculates it for its rule "length": all traces of the
 * net, the vias, and the lengths from the pads to the die. A project setting says if the
 * height of the vias counts: routed[0] is with it, and routed[1] is without it. */
typedef struct {
    int64_t routed[2];
    int64_t error;
} CpMeasureLength;
/* Reads the net and the stackup, and uses CpMeasure.shapes and others. */
bool cp_measure_length(CpMeasure *m, uint32_t net, CpMeasureLength *length);
/* use is the place in routed for this project. differs is true if a rule has different results
 * with the two lengths. If the setting or the stackup is then not known, the answer is incomplete
 * and the result is false: a value could be a wrong violation. */
bool cp_measure_heights(CpMeasure *m, bool differs, uint32_t *use);

/* ---- Planes (measure_plane.c) --------------------------------------------------- */

/* The plane layers, with one bit for each copper layer: the layers on which the filled
 * copper of all nets together covers at least a quarter of the board.
 *
 * Without a closed edge around the parts, or with a zone that has no fill and can be a plane, they are not
 * known. The answer is then incomplete, layers is 0, and the result is false: the rule has no value that needs
 * a plane. The functions for the planes of a net below ask the same, and fail too. So no rule can use a plane
 * without this check. */
bool cp_measure_plane_layers(CpMeasure *m, uint32_t *layers);
/* The same without the layers. Ask before a check says that there is no plane. */
bool cp_measure_planes_known(CpMeasure *m);
/* The same for only one layer. */
bool cp_measure_plane_here(CpMeasure *m, CpBoardLayer layer, bool *plane);
/* The layers are known. The answer stays as it is: a rule can ask this for a limit that is a number of
 * distances to the plane, because the value itself does not need the planes. */
bool cp_measure_planes_certain(const CpMeasure *m);
/* The plane layers with the fills of now. A rule must use cp_measure_plane_layers. This is only for the search for a zone
 * without a fill that has an effect. */
uint32_t cp_measure_plane_bits(const CpMeasure *m);
/* A counterbore can divide a largest area of CpMeasure.planes. number is the net (measure_plane_cut.c). */
bool cp_measure_plane_divided(CpMeasure *m, const CpGeomNet *net, uint32_t number);
/* The vias and the plated holes of a net, and which of them reach its planes. See "a
 * ground via" in layout_obligation.h. */
typedef struct {
    const CpGeomNet *net; /* links[i] of this net belongs to reach[i]. */
    const uint32_t *reach; /* Layers on which the hole is on the main area. */
    const CpBoardRef *refs; /* The via or pad of each link. */
    uint32_t planes; /* The layers with a plane of this net. */
} CpMeasureGround;
bool cp_measure_ground_vias(CpMeasure *m, uint32_t net, CpMeasureGround *ground);
/* The same, but the answer needs only the plane layers, and the net has only their meshes: see
 * cp_measure_plane_net. Say what you read on the others. */
bool cp_measure_ground_planes(CpMeasure *m, uint32_t net, CpMeasureGround *ground);
/* The piece of copper of the net on this plane layer is the main area, or counts together
 * with it. */
bool cp_measure_on_main_area(CpMeasure *m, uint32_t net, CpBoardPoint at, CpBoardLayer layer);
/* The number of areas of the net on this plane layer that do not count together. */
uint32_t cp_measure_area_count(CpMeasure *m, uint32_t net, CpBoardLayer layer);
/* The number of the group of a piece of copper, from 1, on a plane layer. Areas that count
 * together have the same number, also on two layers. CP_BOARD_NONE is a piece without filled
 * copper of a zone. Call it after cp_measure_ground_vias for a layer in planes. */
uint32_t cp_measure_area_group(const CpMeasure *m, CpBoardLayer layer, uint32_t piece);

/* ---- The own via of a pad (measure_own.c) ------------------------------------------ */

/* See "own ground via" at CP_OBL_DECOUPLING_OWN_GROUND_VIA. distance is along the copper. via
 * has no kind if the pad has the distance 0 without a via: it has its own hole, or it is on the
 * only plane. found is false for a pad without a via. */
typedef struct {
    bool found;
    CpBoardRef via;
    CpBoardLayer layer;
    int64_t distance;
    int64_t error;
} CpMeasureOwnVia;
bool cp_measure_own_via(CpMeasure *m, uint32_t pad, CpMeasureOwnVia *own);
/* The nearest via or plated hole of the net of a pad along the copper of its layer. Other
 * pads can also use it. */
bool cp_measure_near_via(CpMeasure *m, uint32_t pad, CpMeasureOwnVia *near);
/* The same after cp_measure_trial for the net of the pad, if the edits only add copper. The via can
 * be a new one: see cp_measure_trial_new_via. (measure_trial_near.c) */
bool cp_measure_trial_near_via(CpMeasure *m, uint32_t pad, CpMeasureOwnVia *near);

/* The vias and plated holes on the copper of a pad on one layer, in the order of their straight
 * distance: it is never more than the way along the copper. from is the box of the pad, and
 * link the place in the links of the net: see cp_measure_link_ref. With plane, only vias count
 * that reach a plane on another layer: call cp_measure_ground_planes before. */
typedef struct {
    uint32_t net;
    CpBoardLayer layer;
    bool plane;
    int32_t part; /* The piece of copper, or 0: see cp_measure_item_piece. */
    CpBoardBox from;
    int64_t distance;
    uint32_t link;
} CpMeasureNear;
/* Set layer and plane before. */
bool cp_measure_near_start(CpMeasure *m, uint32_t pad, CpMeasureNear *near);
/* Return false after the last one. geom has the links of the net. */
bool cp_measure_near_next(CpMeasure *m, const CpGeomNet *geom, CpMeasureNear *near);

/* ---- Triangles of a mesh (measure_triangle.c) ------------------------------------ */

/* The part of a triangle in a box, as a shape. The triangles around the copper are larger
 * than a shape can be. rim is taken away at each side of the triangle. Do not copy a
 * CpMeasureTriangle: the shape uses its points. Return false if nothing is left. */
enum {
    CP_MEASURE_CORNERS = 8
};
typedef struct {
    CpBoardBox box;
    int32_t rim;
} CpMeasureWindow;
typedef struct {
    CpBoardPoint points[CP_MEASURE_CORNERS];
    CpGeomShape shape;
    CpBoardBox box;
} CpMeasureTriangle;
bool cp_measure_triangle(const CpGeomMesh *mesh, uint32_t index, CpMeasureWindow window,
                         CpMeasureTriangle *part);

/* ---- Planes without their single holes (measure_cover.c) ------------------------- */

/* The plane of one net on one layer, for "the edge of a plane" in layout_obligation.h: the
 * clearance hole and the thermal relief of one via or pad are closed. A hole of another net is closed
 * only if no two points of it are more than 4 mm from each other. Holes that overlap stay open, and
 * also each other opening. pair has the two nets of a pair, or it is NULL: the
 * overlapping holes of two vias or pins of this pair are closed too. Use a cover until the next
 * call of cp_measure_cover. */
typedef struct {
    const CpGeomMesh *mesh;
    uint32_t net;
    CpBoardLayer layer;
    uint32_t pair[2];
    /* cp_measure_cover sets it to CP_BOARD_NONE. With the net of a trace, cp_measure_openings also
     * gives the closed holes, but not those of this net and of the pair. */
    uint32_t every;
} CpMeasureCover;
bool cp_measure_cover(CpMeasure *m, uint32_t net, CpBoardLayer layer, const uint32_t *pair,
                      CpMeasureCover *cover);
/* The part is a closed hole. part is that of cp_geom_part_at or of an opening. */
bool cp_measure_is_closed(CpMeasure *m, const CpMeasureCover *cover, int32_t part);
/* After cp_measure_is_closed: the hole has a pad with a hatched shape, so the look at it is not
 * certain. Each answer that uses the hole says so. cp_measure_is_closed does this. */
bool cp_measure_hole_hatched(const CpMeasure *m, uint32_t hole);
void cp_measure_say_hatched(CpMeasure *m);
/* The one definition of a plane for all rules. part is that of cp_geom_part_at, of an opening or of a triangle.
 * The result is the piece of the plane there, from 1. In a closed hole, and also on the pad or via in it, it is
 * the piece around the hole. Else it is the opening, which is 0 or less. Copper that touches no filled zone is
 * no plane, so it belongs to the opening around it. */
int32_t cp_measure_plane_at(CpMeasure *m, const CpMeasureCover *cover, int32_t part);
/* The point is on a filled zone or in a closed hole. */
bool cp_measure_is_covered(CpMeasure *m, const CpMeasureCover *cover, CpBoardPoint at);
/* The piece of the mesh at this point, from 1. In a closed hole it is the piece around the
 * hole. 0 is an opening. */
uint32_t cp_measure_cover_piece(CpMeasure *m, const CpMeasureCover *cover, CpBoardPoint at);
/* The openings along a straight line as in cp_geom_cover, without the closed holes: see every. Copper that is
 * no part of a filled zone, such as the ring of a via in a slot, is a part of the opening. */
bool cp_measure_openings(CpMeasure *m, const CpMeasureCover *cover, const CpGeomSide *line,
                         CpGeomCover *openings);
/* The nearest edge that is not the edge of a closed hole. from is on the shape and to is on
 * the edge. distance is 0 if the shape is not completely above the plane. found is false for
 * a plane without copper. */
bool cp_measure_plane_edge(CpMeasure *m, const CpMeasureCover *cover, const CpGeomShape *shape,
                           CpGeomGap *gap, bool *found);

/* The same for all shapes of a list together (measure_rim.c). It is faster than one call for
 * each shape. boxes has the box of each shape. The list must not be CpMeasure.others. shape is
 * the one with the nearest edge. found is false for a plane without copper. */
typedef struct {
    bool found;
    uint32_t shape;
    CpGeomGap gap;
} CpMeasureRim;
bool cp_measure_plane_rim(CpMeasure *m, const CpMeasureCover *cover, const CpGeomShapes *list,
                          const CpBoardBox *boxes, CpMeasureRim *rim);

/* ---- Decoupling: the values (measure_value.c) and the loop (measure_loop.c) ----------- */

void cp_measure_value_ratio(CpMeasure *m);
void cp_measure_value_order(CpMeasure *m);
void cp_measure_fix_order(CpMeasure *m, const CpOblLimit *limit);
void cp_measure_loop(CpMeasure *m);
void cp_measure_fix_loop(CpMeasure *m, const CpOblLimit *limit);

/* The way of the current of a loop (measure_loop_way.c). */
CpGeomNet *cp_measure_loop_net(CpMeasure *m, CpLoopSide side);
const CpGeomMesh *cp_measure_loop_mesh(const CpGeomNet *net, uint32_t layer);
/* The openings of a mesh along a line across a way, up to CP_LOOP_REACH_MM on each side. from
 * and to are distances from the way, and a place on the left side is larger than 0. */
typedef struct {
    double from[CP_LOOP_OPENINGS];
    double to[CP_LOOP_OPENINGS];
    int32_t parts[CP_LOOP_OPENINGS];
    uint32_t count;
} CpMeasureLoopCut;
bool cp_measure_loop_cut(CpMeasure *m, const CpGeomMesh *mesh, const CpLoopPlace *place,
                         CpMeasureLoopCut *cut);
CpBoardPoint cp_measure_loop_point(const CpMeasureLoop *loop, double x, double y);
double cp_measure_loop_radius(const CpGeomLink *link);
/* The piece of copper at this stop has not more than one via or plated hole. */
bool cp_measure_loop_one_link(const CpMeasureLoop *loop, const CpGeomNet *net,
                              const CpGeomStop *stop);
/* Add a via. Return false if the way has too many pieces. */
bool cp_measure_loop_via(const CpMeasureLoop *loop, CpLoopWay *way, const CpGeomStop *from,
                         uint32_t to, double radius);
/* Add the way in CpMeasure.stops. pads is true for an end in a pad, and widths has the width of
 * the current at each end. */
typedef struct {
    bool pads[2];
    double widths[2];
} CpMeasureLoopEnds;
bool cp_measure_loop_add(CpMeasure *m, CpLoopWay *way, const CpMeasureLoopEnds *ends,
                         uint32_t stop_count);
/* Add a straight line through a part, from one place to another one. */
bool cp_measure_loop_part(const CpMeasureLoop *loop, CpLoopWay *way, const CpGeomStop ends[2],
                          double width);

/* What the openings of a mirror add to the upper bound (measure_loop_slot.c). height is from the
 * mirror to the piece. Start a way with half = -1 and copper = 0. turn and half are those of
 * the opening at the last place, and copper is the piece of the mirror below the way. Return
 * false if the current cannot go below the piece. */
typedef struct {
    const CpGeomMesh *mesh;
    double height;
    double turn;
    double half;
    int32_t copper;
} CpMeasureLoopMirror;
bool cp_measure_loop_more(CpMeasure *m, CpMeasureLoopMirror *mirror, const CpLoopPiece *piece,
                          double *more);

/* The edges and the openings of two planes with vias between them (measure_loop_planes.c). Return false
 * if the formula for large planes is not valid for these vias. The formula is
 * high * 0.2 nH/mm * (2 log(distance / radius) + more) for each two vias with opposite currents.
 * cp_measure_loop_pair gives more. */
bool cp_measure_loop_planes(CpMeasure *m, const CpGeomMesh *const planes[2],
                            const CpLoopVias *vias);
double cp_measure_loop_pair(const CpMeasureLoop *loop, const double one[2], const double two[2]);

/* The bounds of a loop (measure_loop_most.c and measure_loop_least.c). A loop has a way for the
 * supply, one for the ground, and the parts. shares has the part of each in the upper bound. */
typedef struct {
    CpLoopWay *ways[3];
    double most;
    double least;
    double shares[3];
} CpMeasureLoopSum;
bool cp_measure_loop_most(CpMeasure *m, CpMeasureLoopSum *sum);
bool cp_measure_loop_least(CpMeasure *m, CpMeasureLoopSum *sum);
/* The pads of a loop, for the supply and for the ground. */
typedef struct {
    uint32_t capacitor[2];
    uint32_t chip[2];
} CpMeasureLoopPads;
/* The layer on the side of the part of a pad. */
uint32_t cp_measure_loop_layer(const CpMeasure *m, uint32_t pad);
/* Read the copper of the two nets of a loop, with the edits of a fix: only that near the pads,
 * and more of it after each try. The last try has all copper. Return false if this is not
 * possible, or if no try is left. Give the memory back with cp_measure_trial_end. */
enum { CP_LOOP_TRIES = 3 };
bool cp_measure_loop_read(CpMeasure *m, const CpMeasureLoopPads *pads, uint32_t attempt);
/* Both bounds for the best ways between these pads. Return false without a complete loop. */
bool cp_measure_loop_bounds(CpMeasure *m, const CpMeasureLoopPads *pads, CpMeasureLoopSum *best);
/* The loop with the largest upper bound, and the shares of its two nets and of the parts. The
 * range has the largest bounds of all loops of the obligation. */
bool cp_measure_loop_worst(CpMeasure *m, CpMeasureLoopPads *pads, double shares[3],
                           CpMeasureRange *range);

/* ---- Switching: the feedback net (measure_feedback.c) ----------------------------- */

void cp_measure_feedback(CpMeasure *m);

/* ---- The families (measure_<family>.c) -------------------------------------------- */

/* CP_OBL_DECOUPLING_THIN_CONNECTION (measure_thin.c). */
void cp_measure_thin(CpMeasure *m);
void cp_measure_fix_thin(CpMeasure *m, const CpOblLimit *limit);
void cp_measure_fix_thin(CpMeasure *m, const CpOblLimit *limit);

/* Measure one rule of the family. A rule without a checker sets value.ran to false. */
void cp_measure_decoupling(CpMeasure *m, CpOblRuleId rule);
void cp_measure_switching(CpMeasure *m, CpOblRuleId rule);
void cp_measure_oscillator(CpMeasure *m, CpOblRuleId rule);
void cp_measure_matching(CpMeasure *m, CpOblRuleId rule);
void cp_measure_pair(CpMeasure *m, CpOblRuleId rule);
void cp_measure_impedance(CpMeasure *m, CpOblRuleId rule);
void cp_measure_return(CpMeasure *m, CpOblRuleId rule);
void cp_measure_stackup(CpMeasure *m, CpOblRuleId rule);
void cp_measure_critical(CpMeasure *m, CpOblRuleId rule);
void cp_measure_current(CpMeasure *m, CpOblRuleId rule);
void cp_measure_heat(CpMeasure *m, CpOblRuleId rule);
void cp_measure_protection(CpMeasure *m, CpOblRuleId rule);
void cp_measure_isolation(CpMeasure *m, CpOblRuleId rule);
void cp_measure_sense(CpMeasure *m, CpOblRuleId rule);
void cp_measure_mechanics(CpMeasure *m, CpOblRuleId rule);
void cp_measure_general(CpMeasure *m, CpOblRuleId rule);
/* Search an edit for a value outside this limit. Without one, m->fix.count stays 0. */
void cp_measure_fix_decoupling(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit);
void cp_measure_fix_switching(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit);
void cp_measure_fix_oscillator(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit);
void cp_measure_fix_matching(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit);
void cp_measure_fix_pair(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit);
void cp_measure_fix_impedance(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit);
void cp_measure_fix_return(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit);
void cp_measure_fix_stackup(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit);
void cp_measure_fix_critical(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit);
void cp_measure_fix_current(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit);
void cp_measure_fix_heat(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit);
void cp_measure_fix_protection(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit);
void cp_measure_fix_isolation(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit);
void cp_measure_fix_sense(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit);
void cp_measure_fix_mechanics(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit);
void cp_measure_fix_general(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit);

#endif
