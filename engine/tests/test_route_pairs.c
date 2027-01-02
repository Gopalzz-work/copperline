#include "route_board_testing.h"

/* Each pair of new copper and an object of the board, with the rule of KiCad that decides.
 *
 * KiCad 10.0.9 gave the distances: on a board with this object and new copper 3 um nearer, it reports
 * an error for the pair, and 3 um farther it reports none. The class of A needs 0.1 mm, that of B
 * 0.3 mm, and Default 0.2 mm. The other rules are 0.05 mm, and the edge is 0.5 mm. In a row, a
 * larger value makes one of these rules decide. */

/* What is near to the object. */
typedef enum {
    /* A track of A. */
    NEW_TRACK = 1,
    /* A via of A with a small hole, so its copper decides. */
    NEW_VIA = 2,
    /* A via of A with a large hole and 0.05 mm of copper around it. */
    NEW_HOLE = 4,
    /* The same hole with 0.4 mm of copper. The job for Freerouting then has more distance. */
    NEW_RING = 8,
    COPPER = 3,
    ALL_NEW = 7
} New;

/* object is the text of the board. right is the right side of its copper or hole at y. needed is the
 * distance that KiCad asks for, or NONE when the new copper can be anywhere. Where the router asks
 * for more, more is that part. */
typedef struct {
    const char *label;
    const char *object;
    uint32_t kinds;
    double right;
    double needed;
    double hole_clearance;
    double hole_to_hole;
    double edge;
    uint32_t layer;
    double y;
    double more;
} Pair;

#define NONE (-1.0)
#define LOW 0.05
#define EDGE 0.5
#define PAD(more) PART("19.5 15", "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") " more ")")
#define ROUND(kind, size, drill, more) PART("19.5 15", "(pad \"1\" " kind " (at 0 0) (size " size \
    ") (drill " drill ") (layers \"*.Cu\") " more ")")
#define PLATED "thru_hole circle"
#define BARE "np_thru_hole circle"
#define REMOVED "(remove_unused_layers yes) (keep_end_layers yes)"
#define VIA(kind, size, drill, layers, more) "(via " kind " (at 19.6 15) (size " size ") (drill " drill \
    ") (layers " layers ") " more " (net \"B\") (uuid \"" UUID("03") "\"))"
#define THROUGH "\"F.Cu\" \"B.Cu\""
#define UPPER "\"F.Cu\" \"In1.Cu\""
#define DRAWN(net) "(gr_line (start 19.9 10) (end 19.9 20) (stroke (width 0.2) (type solid))" \
    " (layer \"F.Cu\") " net " (uuid \"" UUID("04") "\"))"
#define DRAWN_ON(layer) "(gr_line (start 19.9 10) (end 19.9 20) (stroke (width 0.2) (type solid))" \
    " (layer \"" layer "\") (uuid \"" UUID("04") "\"))"
/* Copper that KiCad removes on a layer where nothing connects to it. */
#define UNUSED(ends) "(remove_unused_layers yes) (keep_end_layers " ends ")"
#define VIA_AT(x, ends) "(via (at " x " 11) (size 0.8) (drill 0.4) (layers " THROUGH ") " UNUSED(ends) \
    " (net \"B\") (uuid \"" UUID("06") "\"))"
#define PAD_AT(x, kind, more) PART(x " 11", "(pad \"1\" " kind " (at 0 0) (size 0.8 0.8) (drill 0.4)" \
    " (layers \"*.Cu\") " more ")")
#define ARC(start, mid, end, layer, more) "(gr_arc (start " start ") (mid " mid ") (end " end \
    ") (stroke (width 0.02) (type solid)) (layer \"" layer "\") " more " (uuid \"" UUID("04") "\"))"
#define ARC_PAD(net) PART("19.6 15", "(pad \"1\" smd custom (at 0 0) (size 0.02 0.02) (layers \"B.Cu\")" \
    " (clearance 0.36) (net \"" net "\") (options (clearance outline) (anchor circle)) (primitives (gr_arc" \
    " (start 0.3 -0.1732051) (mid 0 0) (end 0.3 0.1732051) (width 0.02))))")
/* The middle of this curve is at x = 19.8, and new copper is on its hollow side. So the lines that
 * KiCad draws are up to 5 um nearer than the curve. */
#define CURVE(kind, width, more) "(" kind " (pts (xy 22 5) (xy 19.0666667 11.6666667)" \
    " (xy 19.0666667 18.3333333) (xy 22 25)) (stroke (width " width ") (type solid)) " more ")"
#define FP_LINE "(fp_line (start 19.9 10) (end 19.9 20) (stroke (width 0.2) (type solid)) (layer \"F.Cu\")" \
    " (uuid \"" UUID("04") "\"))"
#define ZONE(clearance, more) "(zone (net \"B\") (layer \"F.Cu\") (uuid \"" UUID("f3") "\") (hatch edge 0.5) " \
    more "(connect_pads (clearance " clearance ")) (min_thickness 0.2) (fill yes (thermal_gap 0.5)" \
    " (thermal_bridge_width 0.5)) (polygon (pts (xy 15 10) (xy 20 10) (xy 20 20) (xy 15 20)))" \
    " (filled_polygon (layer \"F.Cu\") (pts (xy 15 10) (xy 20 10) (xy 20 20) (xy 15 20))))"
#define AREA(layer, tracks, vias) "(zone (net 0) (layers \"" layer "\") (uuid \"" UUID("f2") "\")" \
    " (hatch edge 0.5) (keepout (tracks " tracks ") (vias " vias ") (pads allowed)" \
    " (copperpour allowed) (footprints allowed)) (polygon (pts (xy 15 10) (xy 20 10) (xy 20 20)" \
    " (xy 15 20))))"
#define LINE(kind, layer, width) "(" kind " (start 20 10) (end 20 20) (stroke (width " width ")" \
    " (type solid)) (layer \"" layer "\") (uuid \"" UUID("05") "\"))"

static const Pair pairs[] = {
    /* Pads. */
    {"a pad", PAD("(net \"B\")"), COPPER, 20.0, 0.3, LOW, LOW, EDGE, 0U, 15.0, 0.0},
    {"a pad, hole rule", PAD("(net \"B\")"), NEW_HOLE, 20.0, 0.7, 0.7, LOW, EDGE, 0U, 15.0, 0.0},
    {"a pad without a net", PAD(""), COPPER, 20.0, 0.2, LOW, LOW, EDGE, 0U, 15.0, 0.0},
    {"a pad without a net, hole rule", PAD(""), NEW_HOLE, 20.0, 0.7, 0.7, LOW, EDGE, 0U, 15.0, 0.0},
    {"the clearance of a pad", PAD("(clearance 0.45) (net \"B\")"), COPPER, 20.0, 0.45, LOW, LOW,
     EDGE, 0U, 15.0, 0.0},
    /* The class of B is 0.65 mm in the job for Freerouting, because its via has a large hole. */
    {"the clearance of a pad, narrow vias", PAD("(clearance 0.45) (net \"B\")"), COPPER, 20.0, 0.45,
     0.7, LOW, EDGE, 0U, 15.0, 0.0},
    {"the clearance of a pad without a net", PAD("(clearance 0.45)"), COPPER, 20.0, 0.45, 0.7, LOW,
     EDGE, 0U, 15.0, 0.0},
    {"the clearance of a footprint", PART("19.5 15", "(clearance 0.45) (pad \"1\" smd rect (at 0 0)"
     " (size 1 1) (layers \"F.Cu\") (net \"B\"))"), COPPER, 20.0, 0.45, LOW, LOW, EDGE, 0U, 15.0, 0.0},
    {"the clearance of a footprint, narrow vias", PART("19.5 15", "(clearance 0.45) (pad \"1\" smd"
     " rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"B\"))"), COPPER, 20.0, 0.45, 0.7, LOW,
     EDGE, 0U, 15.0, 0.0},
    {"a rotated pad", PART("19.5 15", "(pad \"1\" smd rect (at 0 0 45) (size 1 1) (layers \"F.Cu\")"
     " (net \"B\"))"), COPPER, 20.2071068, 0.3, LOW, LOW, EDGE, 0U, 15.0, 0.0},
    {"a custom pad", PART("18 15", "(pad \"1\" smd custom (at 0 0) (size 0.4 0.4) (layers \"F.Cu\") (net \"B\")"
     " (options (clearance outline) (anchor circle)) (primitives (gr_poly (pts (xy 0 -1) (xy 2 -1) (xy 2 1)"
     " (xy 0 1)) (width 0) (fill yes))))"), COPPER, 20.0, 0.3, LOW, LOW, EDGE, 0U, 15.0, 0.0},
    /* The copper of a pad without plating has a net class, and its hole has none. */
    {"an NPTH with copper, front", ROUND(BARE, "1 1", "0.6", "(net \"B\")"), COPPER, 20.0, 0.3, LOW, LOW, EDGE,
     0U, 15.0, 0.0},
    {"an NPTH with copper, inside", ROUND(BARE, "1 1", "0.6", "(net \"B\")"), NEW_TRACK, 20.0, 0.3, LOW, LOW,
     EDGE, 1U, 15.0, 0.0},
    {"an NPTH with copper without a net", ROUND(BARE, "1 1", "0.6", ""), COPPER, 20.0, 0.2, LOW, LOW, EDGE, 3U,
     15.0, 0.0},
    {"the hole of an NPTH with copper", ROUND(BARE, "1 1", "0.8", "(net \"B\")"), COPPER, 19.9, 0.7, 0.7, LOW,
     EDGE, 0U, 15.0, 0.0},
    /* Zones. KiCad uses the larger one of the two clearances. */
    {"the copper of a zone", ZONE("0", ""), COPPER, 20.0, 0.3, LOW, LOW, EDGE, 0U, 15.0, 0.0},
    {"the copper of a zone with a clearance", ZONE("0.5", ""), COPPER, 20.0, 0.5, LOW, LOW, EDGE, 0U, 15.0, 0.0},
    {"a teardrop", ZONE("0", "(attr (teardrop (type padvia))) "), COPPER, 20.0, 0.3, LOW, LOW, EDGE, 0U, 15.0,
     0.0},
    /* Holes of pads. */
    {"the hole of a pad", ROUND(PLATED, "1 1", "0.8", "(net \"B\")"), COPPER, 19.9, 0.7, 0.7, LOW,
     EDGE, 0U, 15.0, 0.0},
    {"the hole of a pad with its own clearance", ROUND(PLATED, "0.8 0.8", "0.8",
     "(clearance 0.9) (net \"B\")"), COPPER, 19.9, 0.9, 0.7, LOW, EDGE, 0U, 15.0, 0.0},
    {"the hole of a pad, hole to hole", ROUND(PLATED, "1 1", "0.8", "(net \"B\")"), NEW_HOLE, 19.9,
     0.9, LOW, 0.9, EDGE, 0U, 15.0, 0.0},
    /* The check has an area around each hole for the vias of all nets. Another net has a narrower
     * via, so the area is 0.05 mm too large for this one. The check refuses copper there. */
    {"the hole of a pad, a wide via", ROUND(PLATED, "0.9 0.9", "0.8", "(net \"B\")"), NEW_RING, 19.9,
     0.9, LOW, 0.9, EDGE, 0U, 15.0, 0.0505},
    {"the hole of a via, a wide via", VIA("", "0.5", "0.4", THROUGH, ""), NEW_RING, 19.8, 0.9, LOW, 0.9,
     EDGE, 0U, 15.0, 0.0505},
    /* KiCad does not look at a back drill. The router does: here its hole is at x = 20.3. */
    {"a back drill", ROUND(PLATED, "1 1", "0.8", "(backdrill (size 1.6) (layers \"B.Cu\" \"In2.Cu\"))"
     " (net \"B\")"), NEW_HOLE, 20.3, 0.9, LOW, 0.9, EDGE, 0U, 15.0, 0.0},
    {"a back drill of a via", VIA("", "1", "0.4", THROUGH, "(backdrill (size 1.4) (layers \"B.Cu\""
     " \"In2.Cu\"))"), NEW_HOLE, 20.3, 0.9, LOW, 0.9, EDGE, 0U, 15.0, 0.0},
    {"a hole of the same net", ROUND(PLATED, "1 1", "0.8", "(net \"A\")"), NEW_HOLE, 19.9, 0.9, LOW,
     0.9, EDGE, 0U, 15.0, 0.0},
    /* The class of B has the narrower via. */
    {"a hole of the same net has no copper rule", ROUND(PLATED, "0.9 0.9", "0.8", "(net \"A\")"), NEW_HOLE, 19.9,
     LOW, 0.7, LOW, EDGE, 0U, 15.0, 0.01},
    {"a hole of the same net, a wide via", ROUND(PLATED, "1 1", "0.8", "(net \"A\")"), NEW_RING, 19.9, 0.9,
     LOW, 0.9, EDGE, 0U, 15.0, 0.0505},
    {"a slot, hole to hole", ROUND("thru_hole oval", "1 2", "oval 0.8 1.6", "(net \"B\")"), NEW_HOLE,
     20.0, 0.35, LOW, 0.9, EDGE, 0U, 15.0, 0.0},
    {"a slot of the same net", ROUND("thru_hole oval", "1 2", "oval 0.8 1.6", "(net \"A\")"),
     COPPER, 19.9, NONE, LOW, 0.9, EDGE, 0U, 15.0, 0.0},
    /* KiCad has no rule for a hole in a slot, but no via must be there. */
    {"a hole in a slot of the same net", ROUND("thru_hole oval", "1 2", "oval 0.8 1.6",
     "(net \"A\")"), NEW_HOLE, 19.9, 0.0, LOW, 0.9, EDGE, 0U, 15.0, 0.0},
    {"a hole without copper, hole rule", ROUND(PLATED, "1 1", "0.8", REMOVED " (net \"B\")"),
     NEW_TRACK, 19.9, 0.7, 0.7, LOW, EDGE, 1U, 15.0, 0.0},
    {"a hole without copper, own clearance", ROUND(PLATED, "1 1", "0.8", REMOVED
     " (clearance 0.9) (net \"B\")"), NEW_TRACK, 19.9, 0.9, 0.7, LOW, EDGE, 1U, 15.0, 0.1},
    /* This hole is wider than its copper. KiCad has no copper there, and gives the hole the net class. */
    {"a hole beyond unused copper", ROUND(PLATED, "0.6 0.6", "oval 1 0.5", "(remove_unused_layers yes)"
     " (keep_end_layers no) (net \"B\")"), COPPER, 20.0, 0.3, LOW, LOW, EDGE, 0U, 15.0, 0.0},
    {"a hole beyond unused copper without a net", ROUND(PLATED, "0.6 0.6", "oval 1 0.5",
     "(remove_unused_layers yes) (keep_end_layers yes)"), COPPER, 20.0, 0.2, LOW, LOW, EDGE, 1U, 15.0, 0.0},
    {"a hole beyond copper that stays", ROUND(PLATED, "0.6 0.6", "oval 1 0.5", "(net \"B\")"), COPPER, 20.0, 0.1,
     LOW, LOW, EDGE, 0U, 15.0, 0.0},
    /* Holes without plating. */
    {"an NPTH", ROUND(BARE, "0.8 0.8", "0.8", ""), COPPER, 19.9, 0.7, 0.7, LOW, EDGE, 0U, 15.0, 0.0},
    {"an NPTH has no net class", ROUND(BARE, "0.8 0.8", "0.8", ""), COPPER, 19.9, LOW, LOW, LOW, EDGE,
     3U, 15.0, 0.0},
    {"an NPTH that has no unused copper", ROUND(BARE, "0.8 0.8", "0.8", "(remove_unused_layers yes)"
     " (keep_end_layers no)"), COPPER, 19.9, LOW, LOW, LOW, EDGE, 3U, 15.0, 0.0},
    /* With the distance 0, KiCad still has an error when the copper touches the hole. */
    {"an NPTH without a hole clearance", ROUND(BARE, "0.8 0.8", "0.8", ""), COPPER, 19.9, 0.0001, 0.0, LOW, EDGE, 3U,
     15.0, 0.0},
    {"an NPTH with a clearance", ROUND(BARE, "0.8 0.8", "0.8", "(clearance 0.9)"), COPPER, 19.9, 0.9,
     0.7, LOW, EDGE, 0U, 15.0, 0.0},
    {"an NPTH, hole to hole", ROUND(BARE, "0.8 0.8", "0.8", ""), NEW_HOLE, 19.9, 0.9, LOW, 0.9, EDGE,
     0U, 15.0, 0.0},
    {"a slot without plating is an edge", ROUND("np_thru_hole oval", "0.8 1.6", "oval 0.8 1.6", ""),
     COPPER, 19.9, 0.9, LOW, LOW, 0.9, 0U, 15.0, 0.0},
    /* Tracks and vias. */
    {"a track", TRACK("19.9 10", "19.9 20", "0.2", "F.Cu", "B", UUID("01")), COPPER, 20.0, 0.3, LOW,
     LOW, EDGE, 0U, 15.0, 0.0},
    {"a track, hole rule", TRACK("19.9 10", "19.9 20", "0.2", "In1.Cu", "B", UUID("01")), NEW_HOLE,
     20.0, 0.7, 0.7, LOW, EDGE, 0U, 15.0, 0.0},
    {"an arc", "(arc (start 19.4 14.5) (mid 19.9 15) (end 19.4 15.5) (width 0.2) (layer \"F.Cu\")"
     " (net \"B\") (uuid \"" UUID("02") "\"))", COPPER, 20.0, 0.3, LOW, LOW, EDGE, 0U, 15.0, 0.001},
    {"an arc, hole rule", "(arc (start 19.4 14.5) (mid 19.9 15) (end 19.4 15.5) (width 0.2)"
     " (layer \"F.Cu\") (net \"B\") (uuid \"" UUID("02") "\"))", NEW_HOLE, 20.0, 0.7, 0.7, LOW, EDGE,
     0U, 15.0, 0.001},
    {"a via", VIA("", "0.8", "0.4", THROUGH, ""), COPPER, 20.0, 0.3, LOW, LOW, EDGE, 0U, 15.0, 0.0},
    {"a via, hole rule", VIA("", "0.8", "0.2", THROUGH, ""), NEW_HOLE, 20.0, 0.7, 0.7, LOW, EDGE, 0U,
     15.0, 0.0},
    {"the hole of a via", VIA("", "0.8", "0.7", THROUGH, ""), COPPER, 19.95, 0.7, 0.7, LOW, EDGE, 0U,
     15.0, 0.0},
    /* A hole that is wider than the copper that KiCad removes. The hole goes to x = 20. */
    {"a hole beyond the unused copper of a via", VIA("", "0.6", "0.8", THROUGH, "(remove_unused_layers yes)"
     " (keep_end_layers no)"), COPPER, 20.0, 0.3, LOW, LOW, EDGE, 0U, 15.0, 0.0},
    {"the hole of a via, hole to hole", VIA("", "0.8", "0.4", THROUGH, ""), NEW_HOLE, 19.8, 0.9, LOW,
     0.9, EDGE, 0U, 15.0, 0.0},
    {"the hole of a blind via on its layer", VIA("blind", "0.8", "0.7", UPPER, ""), NEW_TRACK, 19.95,
     0.7, 0.7, LOW, EDGE, 1U, 15.0, 0.0},
    {"the hole of a blind via on another layer", VIA("blind", "0.8", "0.7", UPPER, ""), NEW_TRACK,
     19.95, NONE, 0.7, LOW, EDGE, 3U, 15.0, 0.0},
    {"the hole of a buried via on another layer", VIA("buried", "0.8", "0.7", "\"In1.Cu\" \"In2.Cu\"",
     ""), NEW_TRACK, 19.95, NONE, 0.7, LOW, EDGE, 0U, 15.0, 0.0},
    {"the hole of a micro via on another layer", VIA("micro", "0.8", "0.7", UPPER, ""), NEW_TRACK,
     19.95, NONE, 0.7, LOW, EDGE, 3U, 15.0, 0.0},
    {"the hole of a blind via and a new via", VIA("blind", "0.8", "0.7", UPPER, ""), NEW_VIA, 19.95,
     0.7, 0.7, LOW, EDGE, 0U, 15.0, 0.0},
    {"the hole of a blind via, hole to hole", VIA("blind", "0.8", "0.4", UPPER, ""), NEW_HOLE, 19.8,
     0.9, LOW, 0.9, EDGE, 0U, 15.0, 0.0},
    {"the hole of a buried via, hole to hole", VIA("buried", "0.8", "0.4", "\"In1.Cu\" \"In2.Cu\"", ""),
     NEW_HOLE, 19.8, 0.9, LOW, 0.9, EDGE, 0U, 15.0, 0.0},
    {"the hole of a micro via, hole to hole", VIA("micro", "0.8", "0.4", UPPER, ""), NEW_HOLE, 19.8,
     0.9, LOW, 0.9, EDGE, 0U, 15.0, 0.0},
    /* Drawings and texts. */
    {"a drawing without a net", DRAWN(""), COPPER, 20.0, 0.2, LOW, LOW, EDGE, 0U, 15.0, 0.0},
    {"a drawing without a net, hole rule", DRAWN(""), NEW_HOLE, 20.0, 0.7, 0.7, LOW, EDGE, 0U, 15.0,
     0.0},
    {"a drawing of a net", DRAWN("(net \"B\")"), COPPER, 20.0, 0.3, LOW, LOW, EDGE, 0U, 15.0, 0.0},
    {"a drawing of a net, narrow vias", DRAWN("(net \"B\")"), NEW_TRACK, 20.0, 0.3, 0.7, LOW, EDGE, 0U,
     15.0, 0.0},
    {"a drawing of a net, hole rule", DRAWN("(net \"B\")"), NEW_HOLE, 20.0, 0.7, 0.7, LOW, EDGE, 0U,
     15.0, 0.0},
    {"a drawing on a pad", DRAWN("") PART("19.6 11", SMD("1", "0 0", "0.6 0.6", "B")), COPPER, 20.0,
     0.3, LOW, LOW, EDGE, 0U, 16.0, 0.0},
    {"a drawing on a pad, hole rule", DRAWN("") PART("19.6 11", SMD("1", "0 0", "0.6 0.6", "B")),
     NEW_HOLE, 20.0, 0.7, 0.7, LOW, EDGE, 0U, 16.0, 0.0},
    /* KiCad gives a drawing without a net the net of the hole that it touches. */
    {"a drawing on the hole of a via, front", DRAWN_ON("F.Cu") VIA_AT("19.7", "no"), COPPER, 20.0, 0.3,
     LOW, LOW, EDGE, 0U, 16.0, 0.0},
    {"a drawing on the hole of a via, inside", DRAWN_ON("In1.Cu") VIA_AT("19.7", "yes"), COPPER, 20.0,
     0.3, LOW, LOW, EDGE, 1U, 16.0, 0.0},
    {"a drawing on the hole of a via, back", DRAWN_ON("B.Cu") VIA_AT("19.7", "no"), COPPER, 20.0, 0.3,
     LOW, LOW, EDGE, 3U, 16.0, 0.0},
    {"a drawing on the hole of a pad, front", DRAWN_ON("F.Cu") PAD_AT("19.7", PLATED, UNUSED("no")
     " (net \"B\")"), COPPER, 20.0, 0.3, LOW, LOW, EDGE, 0U, 16.0, 0.0},
    {"a drawing on the hole of a pad, inside", DRAWN_ON("In1.Cu") PAD_AT("19.7", PLATED, UNUSED("yes")
     " (net \"B\")"), COPPER, 20.0, 0.3, LOW, LOW, EDGE, 1U, 16.0, 0.0},
    {"a drawing on unused copper only", DRAWN_ON("In1.Cu") VIA_AT("19.45", "yes"), COPPER, 20.0, 0.2,
     LOW, LOW, EDGE, 1U, 16.0, 0.0},
    {"a drawing on a hole without plating", DRAWN_ON("In1.Cu") PART("19.7 11", "(pad \"\" " BARE
     " (at 0 0) (size 0.4 0.4) (drill 0.4) (layers \"*.Cu\"))"), COPPER, 20.0, 0.2, LOW, LOW, EDGE, 1U,
     16.0, 0.0},
    {"a drawing on the hole of a blind via, below it", DRAWN_ON("B.Cu") "(via blind (at 19.7 11)"
     " (size 0.8) (drill 0.4) (layers " UPPER ") (net \"B\") (uuid \"" UUID("06") "\"))", NEW_TRACK,
     20.0, 0.2, LOW, LOW, EDGE, 3U, 16.0, 0.0},
    {"a floating track on the hole of a via", TRACK("19.9 10", "19.9 20", "0.2", "In1.Cu", "", UUID("01"))
     VIA_AT("19.7", "yes"), COPPER, 20.0, 0.3, LOW, LOW, EDGE, 1U, 16.0, 0.0},
    /* For KiCad, a drawing of a footprint has only the class of the new copper. It never gets a net. */
    {"a drawing of a footprint", PART("0 0", FP_LINE), COPPER, 20.0, 0.1, LOW, LOW, EDGE, 0U, 15.0, 0.1},
    {"a drawing of a footprint on a pad", PART("0 0", FP_LINE) PART("19.6 11", SMD("1", "0 0", "0.6 0.6", "B")),
     COPPER, 20.0, 0.1, LOW, LOW, EDGE, 0U, 16.0, 0.2},
    {"a net tie of other nets", PART("19.5 12", "(net_tie_pad_groups \"1,2\") (fp_poly (pts (xy -0.5 0)"
     " (xy 0.5 0) (xy 0.5 6) (xy -0.5 6)) (stroke (width 0) (type solid)) (fill yes) (layer \"F.Cu\")"
     " (uuid \"" UUID("04") "\"))" SMD("1", "0 0", "1 1", "B") SMD("2", "0 6", "1 1", "C")), COPPER, 20.0, 0.1,
     LOW, LOW, EDGE, 0U, 15.0, 0.2},
    {"a filled drawing", "(gr_poly (pts (xy 18 10) (xy 20 10) (xy 20 20) (xy 18 20)) (stroke (width 0)"
     " (type solid)) (fill yes) (layer \"F.Cu\") (uuid \"" UUID("04") "\"))", NEW_HOLE, 20.0, 0.7, 0.7,
     LOW, EDGE, 0U, 15.0, 0.0},
    /* The job closes a box that is larger than the text. Its side is at x = 24.4. */
    {"a text, hole rule", "(gr_text \"I\" (at 20 15) (layer \"F.Cu\") (uuid \"" UUID("04") "\")"
     " (effects (font (size 4 4) (thickness 0.4))))", NEW_HOLE, 24.4, 0.7, 0.7, LOW, EDGE, 0U, 15.0,
     0.0},
    /* Curves. The needed distance has a part of the 5 um. */
    {"a curve", CURVE("gr_curve", "0.2", "(layer \"F.Cu\") (net \"B\") (uuid \"" UUID("04") "\")"), NEW_VIA,
     19.9, 0.3045, LOW, LOW, EDGE, 0U, 15.0, 0.002},
    {"a curve, hole rule", CURVE("gr_curve", "0.2", "(layer \"F.Cu\") (net \"B\") (uuid \"" UUID("04")
     "\")"), NEW_HOLE, 19.9, 0.7045, 0.7, LOW, EDGE, 0U, 15.0, 0.002},
    {"a curve of a footprint", PART("0 0", CURVE("fp_curve", "0.2", "(layer \"F.Cu\") (uuid \"" UUID("04")
     "\")")), NEW_VIA, 19.9, 0.1045, LOW, LOW, EDGE, 0U, 15.0, 0.102},
    {"a curve in a pad", PART("20 15", "(pad \"1\" smd custom (at 2 -10) (size 0.2 0.2) (layers \"F.Cu\")"
     " (net \"B\") (options (clearance outline) (anchor circle)) (primitives (gr_curve (pts (xy 0 0)"
     " (xy -2.9333333 6.6666667) (xy -2.9333333 13.3333333) (xy 0 20)) (width 0.2))))"), NEW_VIA, 19.9,
     0.3045, LOW, LOW, EDGE, 0U, 15.0, 0.002},
    {"a curve of the edge", CURVE("gr_curve", "0.05", "(layer \"Edge.Cuts\")")
     "(gr_line (start 22 5) (end 18 5) (layer \"Edge.Cuts\")) (gr_line (start 18 5) (end 18 25)"
     " (layer \"Edge.Cuts\")) (gr_line (start 18 25) (end 22 25) (layer \"Edge.Cuts\"))", NEW_VIA, 19.8,
     0.5045, LOW, LOW, EDGE, 0U, 15.0, 0.002},
    {"a curve on Margin", CURVE("gr_curve", "0.2", "(layer \"Margin\") (uuid \"" UUID("05") "\")"),
     NEW_VIA, 19.9, 0.5045, LOW, LOW, EDGE, 0U, 15.0, 0.003},
    /* An arc with equal ends is a circle. */
    {"an arc with equal ends", "(gr_arc (start 18 13) (mid 18 17) (end 18 13) (stroke (width 0.2)"
     " (type solid)) (layer \"F.Cu\") (net \"B\") (uuid \"" UUID("04") "\"))", COPPER, 20.1, 0.3, LOW, LOW,
     EDGE, 0U, 15.0, 0.002},
    /* The opening of this arc is 0.346 mm wide, and a track needs 0.4 mm from its middle line. So KiCad
     * measures to the complete circle, with its right side at x = 20. */
    {"an arc that is a circle for a track", ARC("19.9 14.8267949", "19.6 15", "19.9 15.1732051", "F.Cu", "(net \"B\")"),
     NEW_TRACK, 20.0, 0.3, LOW, LOW, EDGE, 0U, 15.0, 0.004},
    /* This opening is 0.398 mm wide: 2 um too small. */
    {"an arc with an opening that is a little too small", ARC("19.819975 14.801", "19.6 15", "19.819975 15.199",
     "F.Cu", "(net \"B\")"), NEW_TRACK, 20.0, 0.3, LOW, LOW, EDGE, 0U, 15.0, 0.004},
    {"a track that is a circle for a track", "(arc (start 19.9 14.8267949) (mid 19.6 15) (end 19.9 15.1732051)"
     " (width 0.02) (layer \"In1.Cu\") (net \"B\") (uuid \"" UUID("02") "\"))", NEW_TRACK, 20.0, 0.3, LOW, LOW,
     EDGE, 1U, 15.0, 0.004},
    {"an arc with equal ends, the other side", "(gr_arc (start 18 17) (mid 18 13) (end 18 17) (stroke (width 0.2)"
     " (type solid)) (layer \"F.Cu\") (net \"B\") (uuid \"" UUID("04") "\"))", COPPER, 20.1, 0.3, LOW, LOW,
     EDGE, 0U, 15.0, 0.002},
    {"an arc in a pad that is a circle", PART("19.6 15", "(pad \"1\" smd custom (at 0 0) (size 0.02 0.02)"
     " (layers \"B.Cu\") (clearance 0.36) (net \"B\") (options (clearance outline) (anchor circle)) (primitives"
     " (gr_arc (start 0.3 -0.1732051) (mid 0 0) (end 0.3 0.1732051) (width 0.02))))"), NEW_TRACK, 20.0, 0.36,
     LOW, LOW, EDGE, 3U, 15.0, 0.004},
    {"an arc of the edge that is a circle", ARC("19.9 14.8267949", "19.6 15", "19.9 15.1732051", "Edge.Cuts", "")
     "(gr_line (start 19.9 14.8267949) (end 19.8 15) (layer \"Edge.Cuts\")) (gr_line (start 19.8 15)"
     " (end 19.9 15.1732051) (layer \"Edge.Cuts\"))", NEW_TRACK, 20.0, 0.5, LOW, LOW, EDGE, 3U, 15.0, 0.004},
    /* A hole has no distance to an edge, and the copper of this new via is 0.05 mm around its hole. */
    {"an arc of the edge that is a circle, hole rule", ARC("19.9 14.8267949", "19.6 15", "19.9 15.1732051",
     "Edge.Cuts", "") "(gr_line (start 19.9 14.8267949) (end 19.8 15) (layer \"Edge.Cuts\")) (gr_line (start"
     " 19.8 15) (end 19.9 15.1732051) (layer \"Edge.Cuts\"))", NEW_HOLE, 20.0, 0.55, 0.7, LOW, EDGE, 0U, 15.0,
     0.004},
    {"an arc on Margin that is a circle", ARC("19.9 14.8267949", "19.6 15", "19.9 15.1732051", "Margin", ""),
     NEW_TRACK, 20.0, 0.5, LOW, LOW, EDGE, 1U, 15.0, 0.004},
    {"an arc with a net from a pad that is a circle", ARC("19.9 14.8267949", "19.6 15", "19.9 15.1732051", "F.Cu",
     "") PART("19.3 15", SMD("1", "0 0", "0.65 0.2", "B")), NEW_TRACK, 20.0, 0.3, LOW, LOW, EDGE, 0U, 15.0, 0.004},
    {"such an arc on a board with more objects", ARC("19.9 14.8267949", "19.6 15", "19.9 15.1732051", "F.Cu", "")
     "(gr_line (start 30 5) (end 31 5) (stroke (width 0.1) (type solid)) (layer \"F.Cu\"))(gr_line (start 30 7)"
     " (end 31 7) (stroke (width 0.1) (type solid)) (layer \"F.Cu\"))" PART("19.3 15", SMD("1", "0 0", "0.65 0.2", "B")
     SMD("2", "10 -5", "0.5 0.5", "C") SMD("3", "10 -7", "0.5 0.5", "C")) TRACK("30 20", "31 20", "0.2", "F.Cu", "C",
     UUID("01")), NEW_TRACK, 20.0, 0.3, LOW, LOW, EDGE, 0U, 15.0, 0.004},
    {"an arc on an inner layer that is a circle", ARC("19.9 14.8267949", "19.6 15", "19.9 15.1732051", "In1.Cu",
     "(net \"B\")"), NEW_TRACK, 20.0, 0.3, LOW, LOW, EDGE, 1U, 15.0, 0.004},
    {"an arc on another layer", ARC("19.9 14.8267949", "19.6 15", "19.9 15.1732051", "In1.Cu", "(net \"B\")"),
     NEW_TRACK, 20.0, NONE, LOW, LOW, EDGE, 0U, 15.0, 0.0},
    {"an arc that is no copper", ARC("19.9 14.8267949", "19.6 15", "19.9 15.1732051", "F.SilkS", ""), NEW_TRACK,
     20.0, NONE, LOW, LOW, EDGE, 0U, 15.0, 0.0},
    {"an arc in a pad on another layer", ARC_PAD("B"), NEW_TRACK, 20.0, NONE, LOW, LOW, EDGE, 0U, 15.0, 0.0},
    {"an arc in a pad of the same net", ARC_PAD("A"), NEW_TRACK, 20.0, NONE, LOW, LOW, EDGE, 3U, 15.0, 0.0},
    /* A flat opening: the missing part of the circle is only 0.011 mm high. */
    {"a large arc that is a circle", ARC("19.98868600 14.85", "18 15", "19.98868600 15.15", "F.Cu", "(net \"B\")"),
     NEW_TRACK, 20.0, 0.3, LOW, LOW, EDGE, 0U, 15.0, 0.004},
    /* This opening is 0.52 mm wide. The ends have their right side at x = 19.76. */
    {"an arc with a wide opening", ARC("19.75 14.7401924", "19.3 15", "19.75 15.2598076", "F.Cu", "(net \"B\")"),
     NEW_TRACK, 19.76, 0.3, LOW, LOW, EDGE, 0U, 15.0, 0.002},
    /* This opening is 0.45 mm wide. A track needs 0.4 mm from its middle line, and 0.5 mm from its far side. */
    {"an arc with an opening that is sufficient", ARC("19.6984313 14.775", "19.2 15", "19.6984313 15.225", "F.Cu",
     "(net \"B\")"), NEW_TRACK, 19.7084, 0.3, LOW, LOW, EDGE, 0U, 15.0, 0.002},
    {"an arc of half a circle", ARC("19.8 14.8", "19.6 15", "19.8 15.2", "F.Cu", "(net \"B\")"), NEW_TRACK, 19.81,
     0.3, LOW, LOW, EDGE, 0U, 15.0, 0.002},
    /* A filled polygon has no lines that are wider. KiCad draws the arc up to 0.8 um outside it. */
    {"an arc of a filled polygon", "(gr_poly (pts (arc (start 19 14) (mid 20 15) (end 19 16)) (xy 18 15))"
     " (stroke (width 0) (type solid)) (fill yes) (layer \"F.Cu\") (uuid \"" UUID("04") "\"))", COPPER,
     20.0, 0.2023, LOW, LOW, EDGE, 0U, 15.0, 0.001},
    /* The edge and the layer Margin. A line on Margin has its own width. */
    {"the edge of the board", LINE("gr_line", "Edge.Cuts", "0.05") "(gr_line (start 18 10) (end 20 10)"
     " (layer \"Edge.Cuts\")) (gr_line (start 18 20) (end 20 20) (layer \"Edge.Cuts\"))"
     " (gr_line (start 18 10) (end 18 20) (layer \"Edge.Cuts\"))", COPPER, 20.0, 0.5, LOW, LOW, EDGE,
     3U, 15.0, 0.0},
    {"a line on Margin", LINE("gr_line", "Margin", "0.05"), COPPER, 20.025, 0.5, LOW, LOW, EDGE, 0U,
     15.0, 0.005},
    {"a wide line on Margin", LINE("gr_line", "Margin", "1"), COPPER, 20.5, 0.5, LOW, LOW, EDGE, 3U,
     15.0, 0.005},
    {"a line of a footprint on Margin", PART("0 0", LINE("fp_line", "Margin", "0.05")), COPPER, 20.025,
     0.5, LOW, LOW, EDGE, 1U, 15.0, 0.005},
    {"an area on Margin", "(gr_poly (pts (xy 18 10) (xy 20 10) (xy 20 20) (xy 18 20)) (stroke (width 0)"
     " (type solid)) (fill yes) (layer \"Margin\") (uuid \"" UUID("05") "\"))", COPPER, 20.0, 0.5, LOW,
     LOW, EDGE, 0U, 15.0, 0.005},
    {"a pad on Margin", PART("19.5 15", "(pad \"\" smd rect (at 0 0) (size 1 1) (layers \"Margin\"))"),
     COPPER, 20.0, NONE, LOW, LOW, EDGE, 0U, 15.0, 0.0},
    /* Areas with a rule. */
    {"an area without tracks", AREA("F.Cu", "not_allowed", "allowed"), NEW_TRACK, 20.0, 0.0, LOW, LOW,
     EDGE, 0U, 15.0, 0.1},
    {"an area without tracks, and a via", AREA("F.Cu", "not_allowed", "allowed"), NEW_VIA, 20.0, NONE,
     0.7, LOW, EDGE, 0U, 15.0, 0.0},
    {"an area without vias", AREA("In1.Cu", "allowed", "not_allowed"), NEW_VIA, 20.0, 0.0, 0.7, LOW,
     EDGE, 0U, 15.0, 0.1},
    {"an area without vias, and a track", AREA("F.Cu", "allowed", "not_allowed"), NEW_TRACK, 20.0,
     NONE, LOW, LOW, EDGE, 0U, 15.0, 0.0}};

/* The largest error of the lines of KiCad in the project, in millimetres. */
static double max_error = 0.005;
/* The same in the setup of the board, or nothing. */
static const char *board_setup = "";

static void read_rules(const Pair *pair, New kind)
{
    static char project[4096];
    const int length = snprintf(project, sizeof project,
        "{\"board\":{\"design_settings\":{\"rules\":{\"min_clearance\":0,\"min_track_width\":0.1,"
        "\"min_via_diameter\":0.4,\"min_through_hole_diameter\":0.1,\"min_via_annular_width\":0.05,"
        "\"min_copper_edge_clearance\":%.2f,\"min_hole_clearance\":%.2f,\"min_hole_to_hole\":%.2f,"
        "\"max_error\":%.4f}}},"
        "\"net_settings\":{\"meta\":{\"version\":5},\"classes\":["
        "{\"name\":\"Default\",\"clearance\":0.2,\"track_width\":0.2,\"via_diameter\":0.6,"
        "\"via_drill\":0.3,\"priority\":2147483647},"
        "{\"name\":\"CA\",\"clearance\":0.1,\"track_width\":0.2,\"via_diameter\":%.1f,"
        "\"via_drill\":%.1f,\"priority\":0},"
        "{\"name\":\"CB\",\"clearance\":0.3,\"track_width\":0.2,\"via_diameter\":0.6,"
        "\"via_drill\":0.5,\"priority\":1}],\"netclass_patterns\":["
        "{\"netclass\":\"CA\",\"pattern\":\"A\"},{\"netclass\":\"CB\",\"pattern\":\"B\"}]}}",
        pair->edge, pair->hole_clearance, pair->hole_to_hole, max_error, kind == NEW_RING ? 1.3 : 0.6,
        kind == NEW_TRACK || kind == NEW_VIA ? 0.1 : 0.5);
    check(length > 0 && (size_t)length < sizeof project
          && cp_dsn_rules_read(&rules, project, (size_t)length, &error), "pairs: the project");
    cp_dsn_rules_custom(&rules, NULL, 0U);
}

/* Can the new copper be here? Ask the second calculation, and also the distances of the search. */
static bool is_free(const Pair *pair, New kind, double distance, bool *same)
{
    const double half = kind == NEW_TRACK ? 0.1 : kind == NEW_VIA ? 0.3 : 0.25;
    const CpBoardPoint low = at(pair->right + distance + half, pair->y - 0.5);
    const CpBoardPoint high = at(pair->right + distance + half, pair->y + 0.5);
    const CpBoardPoint middle = at(pair->right + distance + half, pair->y);
    const CpRouteTrack track = {low, high, MM(0.2), pair->layer};
    const CpRouteVia via = {middle};
    const CpRouteCopper copper = {&track, kind == NEW_TRACK ? 1U : 0U, &via, kind == NEW_TRACK ? 0U : 1U};
    const CpGeomSide line = kind == NEW_TRACK ? (CpGeomSide){low, high} : (CpGeomSide){middle, middle};
    const CpRouteUse use = kind == NEW_TRACK ? CP_ROUTE_USE_WIDE : CP_ROUTE_USE_VIA;
    CpRouteCheck answer = {0};
    const bool measured = cp_route_check(&work.scene, &work.rule, &copper, &answer);
    bool clear = true;
    for (uint32_t i = 0U; i < work.scene.item_count; ++i) {
        const CpRouteItem *item = &work.scene.items[i];
        const double reach = cp_route_reach(&work.rule, item, use);
        const bool on_layer = kind != NEW_TRACK || (item->layers >> pair->layer & 1U) != 0U;
        clear = clear && (!on_layer || reach < 0.0
            || !cp_route_is_beside(line, &item->shape, reach + (double)item->shape.radius));
    }
    *same = measured == clear
        && (measured || answer.fault == CP_ROUTE_FAULT_CLEARANCE);
    return measured;
}

/* A project can have a larger error for the lines of KiCad. The names are those of the pairs. */
static const struct {
    const char *label;
    const char *object;
    double right;
    double needed;
    double more;
} large_errors[] = {
    {"error: a curve", CURVE("gr_curve", "0.2", "(layer \"F.Cu\") (net \"B\") (uuid \"" UUID("04") "\")"), 19.9,
     0.398, 0.004},
    {"error: a curve in a pad", PART("20 15", "(pad \"1\" smd custom (at 2 -10) (size 0.2 0.2)"
     " (layers \"F.Cu\") (net \"B\") (options (clearance outline) (anchor circle)) (primitives (gr_curve"
     " (pts (xy 0 0) (xy -2.9333333 6.6666667) (xy -2.9333333 13.3333333) (xy 0 20)) (width 0.2))))"), 19.9,
     0.398, 0.004},
    {"error: a curve of the edge", CURVE("gr_curve", "0.05", "(layer \"Edge.Cuts\")")
     "(gr_line (start 22 5) (end 18 5) (layer \"Edge.Cuts\")) (gr_line (start 18 5) (end 18 25)"
     " (layer \"Edge.Cuts\")) (gr_line (start 18 25) (end 22 25) (layer \"Edge.Cuts\"))", 19.8, 0.598, 0.004},
    {"error: a curve on Margin", CURVE("gr_curve", "0.2", "(layer \"Margin\") (uuid \"" UUID("05") "\")"), 19.9,
     0.598, 0.005},
    /* KiCad draws the corner up to 14 um outside it. */
    {"error: a round corner of a filled rectangle", "(gr_rect (start 16 14) (end 20 16) (radius 1)"
     " (stroke (width 0) (type solid)) (fill yes) (layer \"F.Cu\") (net \"B\") (uuid \"" UUID("04") "\"))", 20.0,
     0.314, 0.09},
    /* An arc has no such error. */
    {"error: an arc", "(gr_arc (start 19 14) (mid 20 15) (end 19 16) (stroke (width 0.2) (type solid))"
     " (layer \"F.Cu\") (net \"B\") (uuid \"" UUID("04") "\"))", 20.1, 0.3, 0.002}};

/* Put the new copper at the smallest distance that the router permits. The check must accept it: a
 * refusal would take the result of all nets. */
static bool is_accepted(const Pair *pair, New kind, double distance)
{
    const double half = kind == NEW_TRACK ? 0.1 : kind == NEW_VIA ? 0.3 : 0.25;
    double low = distance - 0.6;
    double high = distance;
    bool same = false;
    for (uint32_t i = 0U; i < 20U; ++i) {
        const double middle = (low + high) / 2.0;
        const bool free = is_free(pair, kind, middle, &same);
        low = free ? low : middle;
        high = free ? middle : high;
    }
    CpRouteTrack track = {at(pair->right + high + half, pair->y - 0.5),
                          at(pair->right + high + half, pair->y + 0.5), MM(0.2), pair->layer};
    CpRouteVia via = {at(pair->right + high + half, pair->y)};
    CpRouteResult made = {0};
    made.tracks = &track;
    made.vias = &via;
    made.partial_track = kind == NEW_TRACK ? 1U : 0U;
    made.partial_via = kind == NEW_TRACK ? 0U : 1U;
    const bool good = is_free(pair, kind, high, &same) && cp_route_board_keep(&work, &made, &error)
        && cp_route_board_check(&work, &scratch, &error) && work.facts.near_vias == 0U;
    if (!good) {
        (void)printf("%s, new %d at %.4f: %s\n", pair->label, (int)kind, high, error.reason);
    }
    return good;
}

static void check_pair(const Pair *pair, New kind)
{
    /* KiCad accepts 0.5 um less than the rule, and the areas of the job are 1 um larger. */
    const double step = 0.0015;
    char body[4096];
    bool near_same = false;
    bool far_same = false;
    read_rules(pair, kind);
    (void)snprintf(body, sizeof body, "%s%s%s", board_setup,
                   PART("3 15", SMD("1", "0 -12", "0.5 0.5", "A") SMD("2", "0 12", "0.5 0.5", "A")
                        SMD("3", "2 -12", "0.5 0.5", "B")), pair->object);
    const bool opened = open_board(body);
    const CpRouteBoardNet net = net_named("A");
    if (!opened || !cp_route_board_net(&work, &net, &error)) {
        check(false, pair->label);
        return;
    }
    const double needed = pair->needed < 0.0 ? 0.02 : pair->needed;
    const bool near_free = is_free(pair, kind, needed - step, &near_same);
    const bool far_free = is_free(pair, kind, needed + (pair->more > 0.0 ? pair->more : 0.0) + step,
                                  &far_same);
    const bool good = near_free == (pair->needed < 0.0) && far_free;
    check(near_same && far_same, "pairs: the search and the check agree");
    check(good, pair->label);
    if (!good || !near_same || !far_same) {
        (void)printf("pair %s, new %d: free %d %d, same %d %d\n", pair->label, (int)kind, near_free,
                     far_free, near_same, far_same);
    }
    check(is_accepted(pair, kind, needed + (pair->more > 0.0 ? pair->more : 0.0) + step),
          "pairs: the check accepts the new copper");
}

/* The margin of a curve follows from the project, or from the setup of an old board. */
static void test_large_errors(void)
{
    for (size_t i = 0U; i < 2U * (sizeof large_errors / sizeof large_errors[0]); ++i) {
        const size_t row = i / 2U;
        const Pair pair = {large_errors[row].label, large_errors[row].object, NEW_VIA,
                           large_errors[row].right, large_errors[row].needed, LOW, LOW, EDGE, 0U, 15.0,
                           large_errors[row].more};
        max_error = i % 2U == 0U ? 0.1 : 0.005;
        board_setup = i % 2U == 0U ? "" : "(setup (max_error 0.1))";
        check_pair(&pair, NEW_VIA);
    }
    max_error = 0.005;
    board_setup = "";
}

void test_pairs(void)
{
    test_large_errors();
    for (size_t i = 0U; i < sizeof pairs / sizeof pairs[0]; ++i) {
        for (uint32_t kind = (uint32_t)NEW_TRACK; kind <= (uint32_t)NEW_RING; kind *= 2U) {
            if ((pairs[i].kinds & kind) != 0U) {
                check_pair(&pairs[i], (New)kind);
            }
        }
    }
    read_project();
}
