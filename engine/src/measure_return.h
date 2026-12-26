#ifndef COPPERLINE_MEASURE_RETURN_H
#define COPPERLINE_MEASURE_RETURN_H

#include "geom_math.h"
#include "measure_work.h"

/* The private parts of the rules for the return current, the stackup and the impedance. */

/* ---- Copper that touches (measure_join.c) ------------------------------------------- */

/* Add a node, or all nodes of an object. An object without copper adds none. Return false if
 * there are too many. */
bool cp_measure_node_add(CpMeasure *m, const CpMeasureNode *node);
bool cp_measure_node_object(CpMeasure *m, CpBoardRef ref);
/* The copper of two nodes touches on one layer. */
bool cp_measure_nodes_touch(CpMeasure *m, const CpMeasureNode *one, const CpMeasureNode *two);
/* The layers on which the copper of two nodes touches. */
uint32_t cp_measure_nodes_layers(CpMeasure *m, const CpMeasureNode *one, const CpMeasureNode *two);
/* The copper of the node on this layer touches the shape. */
bool cp_measure_node_touches(CpMeasure *m, const CpMeasureNode *node, const CpGeomShape *shape,
                             CpBoardLayer layer);
/* Make a node of each object of a net. */
bool cp_measure_nodes_read(CpMeasure *m, uint32_t net);
/* Connect the nodes that touch, tell each node if its group has a pad, and count. */
void cp_measure_join_pairs(CpMeasure *m);
void cp_measure_join_pads(CpMeasureJoin *join);
void cp_measure_join_count(CpMeasure *m, CpMeasureJoined *joined);
/* The node is an object that CpMeasureJoined.examined counts: no pad, and not the second
 * polygon of one area. */
bool cp_measure_node_counts(const CpMeasure *m, uint32_t node);

/* Connect all copper of one net. The nodes stay until the next call. */
bool cp_measure_join_net(CpMeasure *m, uint32_t net, CpMeasureJoined *joined);
/* The same result from the store, if the net did not change. The nodes are then old. */
bool cp_measure_joined(CpMeasure *m, uint32_t net, CpMeasureJoined *joined);
void cp_measure_join_forget(CpMeasureJoin *join);
/* All pads of the net connect. Otherwise the answer is incomplete. */
bool cp_measure_net_routed(CpMeasure *m, uint32_t net);

/* ---- Traces and their reference (measure_refs.c) ------------------------------------- */

/* Add a net that is not in the list. Return false if it does not fit. */
bool cp_measure_list_net(CpMeasureNetList *list, uint32_t net);
/* The nets of the subjects. A subject that is a part makes the answer incomplete. Return
 * false without a net. */
bool cp_measure_traces(CpMeasure *m, CpMeasureTraces *traces);
/* The nets with the role REFERENCE. */
void cp_measure_grounds(const CpMeasure *m, CpMeasureNetList *grounds);

/* Return false if the planes are not known. The answer is then incomplete. */
bool cp_measure_reference(CpMeasure *m, CpMeasureReference *reference);
/* Ask before a use of near for a trace on one of these layers. */
bool cp_measure_reference_known(CpMeasure *m, const CpMeasureReference *reference,
                                uint32_t layers);
/* The plane layers that are the nearest ones of some layers, with one bit for each. */
uint32_t cp_measure_near_layers(const CpMeasureReference *reference, uint32_t layers);
/* The nets with filled copper on a plane layer. Teardrops do not count. */
bool cp_measure_plane_nets(CpMeasure *m, CpBoardLayer layer, CpMeasureNetList *list);
/* The name of the first net is before that of the second one in the order of the letters. */
bool cp_measure_name_before(const CpBoardIndex *index, const uint32_t nets[2]);

/* ---- Lines above a plane (measure_opens.c) -------------------------------------------- */

double cp_measure_span(CpBoardPoint one, CpBoardPoint two);
/* Add a part to CpMeasure.opens. Return false if there are too many. */
bool cp_measure_open_add(CpMeasure *m, const CpMeasureOpen *open);
/* Keep from the parts with a number of first or more only what the copper of all nets on this
 * layer leaves open. The copper of the net of the part itself does not count. */
bool cp_measure_opens_cut(CpMeasure *m, const CpMeasureTraces *traces, uint32_t layer,
                          uint32_t first);

/* ---- Layer changes (measure_hop.c) --------------------------------------------------- */

/* Find the layer changes of the traces, and the reference on each side of them, for
 * CpMeasure.hops. A net that is not completely routed makes the answer incomplete. */
bool cp_measure_read_hops(CpMeasure *m, const CpMeasureTraces *traces);
/* Add the points of the trace beside a layer change to CpMeasure.hops (measure_hop_way.c). via is its
 * node, and the nodes are those of the net. Return false if there are too many. */
bool cp_measure_hop_way(CpMeasure *m, CpMeasureHop *hop, const CpMeasureNode *via);
/* The new vias of a fix. */
typedef struct {
    const CpMeasureEdit *list;
    uint32_t count;
} CpMeasureNewVias;
/* The nearest free place for a through via that connects the areas from and to of a layer
 * change, beside the others (measure_viaplace.c). */
bool cp_measure_free_via(CpMeasure *m, const CpMeasureHop *hop, const CpMeasureNewVias *others,
                         CpMeasureEdit *via);

/* ---- Cross-sections for the impedance ---------------------------------------------------- */
/* measure_walls.c, _sections.c, _window.c, _levels.c and _lines.c. */

/* Read the pads, tracks and vias of the traces into CpMeasure.field, and then the other copper
 * at this distance from their tracks on some layers. It uses CpMeasure.others until the last
 * call of cp_measure_rays. */
bool cp_measure_walls_own(CpMeasure *m, const CpMeasureTraces *traces);
bool cp_measure_walls_near(CpMeasure *m, uint32_t layers, const CpMeasureTraces *traces,
                           int64_t margin);
/* The pad or via of one of the traces at a point, as a number in walls, or CP_BOARD_NONE. */
uint32_t cp_measure_own_end(const CpMeasure *m, uint32_t net, uint32_t layer, CpBoardPoint at);
/* Find the first copper of other nets on this layer for each ray of the field. */
bool cp_measure_rays(CpMeasure *m, const CpMeasureTraces *traces, const CpMeasureLevel *level);
/* Set the number of each section to 1 if a via near it connects the planes of one net on these two
 * layers above and beneath it. Set all numbers to 0 before. */
bool cp_measure_planes_joined(CpMeasure *m, const uint32_t planes[2], double *joined);
/* Make the cross-sections of all traces, or of the parallel parts of the pairs. */
bool cp_measure_sections(CpMeasure *m, const CpMeasureTraces *traces, bool pair);
/* Find the sections that follow each other over the joints of the tracks. */
bool cp_measure_join_sections(CpMeasure *m);
/* The two lists have a value for each side of each section. Drop the values below most that are
 * there for less than about 1 mm of the trace: use the larger ones around them. All of them stay if
 * they are there for more than 1 mm of the trace together. */
void cp_measure_drop_short(CpMeasureField *field, double *const lists[2], double most);
/* Find the copper beneath, above and beside each cross-section. */
bool cp_measure_levels(CpMeasure *m, const CpMeasureTraces *traces,
                       const CpMeasureReference *reference);
/* Calculate the smallest and the largest impedance of a group. A group without a result makes
 * its sections invalid. */
bool cp_measure_group_solve(CpMeasure *m, CpMeasureGroup *group);

/* ---- Rules ---------------------------------------------------------------------------- */

/* CP_OBL_RETURN_UNCONNECTED_COPPER (measure_loose.c). */
void cp_measure_unconnected(CpMeasure *m);
/* CP_OBL_RETURN_GROUND_SPLITS (measure_splits.c). */
void cp_measure_splits(CpMeasure *m);
/* CP_OBL_RETURN_PLANE_CROSSINGS (measure_crossing.c). */
void cp_measure_crossings(CpMeasure *m);
/* Copper of the traces without a middle line cannot be compared. */
void cp_measure_skip_areas(CpMeasure *m, const CpMeasureTraces *traces);
/* CP_OBL_RETURN_MISSING_GROUND_VIA and _GROUND_VIA_DISTANCE (measure_groundvia.c). */
void cp_measure_missing_vias(CpMeasure *m);
void cp_measure_via_distance(CpMeasure *m);
void cp_measure_fix_missing_vias(CpMeasure *m);
void cp_measure_fix_via_distance(CpMeasure *m, const CpOblLimit *limit);
/* CP_OBL_IMPEDANCE_SINGLE and _DIFFERENTIAL (measure_groups.c). */
void cp_measure_impedances(CpMeasure *m, bool pair);
/* A point in this piece of copper: the middle of its largest triangle. */
CpBoardPoint cp_measure_piece_point(const CpGeomMesh *mesh, uint32_t piece);

#endif
