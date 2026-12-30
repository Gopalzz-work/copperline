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
    /* Holes of pads. */
    {"the hole of a pad", ROUND(PLATED, "1 1", "0.8", "(net \"B\")"), COPPER, 19.9, 0.7, 0.7, LOW,
     EDGE, 0U, 15.0, 0.0},
    {"the hole of a pad with its own clearance", ROUND(PLATED, "0.8 0.8", "0.8",
     "(clearance 0.9) (net \"B\")"), COPPER, 19.9, 0.9, 0.7, LOW, EDGE, 0U, 15.0, 0.0},
    {"the hole of a pad, hole to hole", ROUND(PLATED, "1 1", "0.8", "(net \"B\")"), NEW_HOLE, 19.9,
     0.9, LOW, 0.9, EDGE, 0U, 15.0, 0.0},
    {"the hole of a pad, a wide via", ROUND(PLATED, "0.9 0.9", "0.8", "(net \"B\")"), NEW_RING, 19.9,
     0.9, LOW, 0.9, EDGE, 0U, 15.0, 0.0},
    {"the hole of a via, a wide via", VIA("", "0.5", "0.4", THROUGH, ""), NEW_RING, 19.8, 0.9, LOW, 0.9,
     EDGE, 0U, 15.0, 0.0},
    /* KiCad does not look at a back drill. The router does: here its hole is at x = 20.3. */
    {"a back drill", ROUND(PLATED, "1 1", "0.8", "(backdrill (size 1.6) (layers \"B.Cu\" \"In2.Cu\"))"
     " (net \"B\")"), NEW_HOLE, 20.3, 0.9, LOW, 0.9, EDGE, 0U, 15.0, 0.0},
    {"a back drill of a via", VIA("", "1", "0.4", THROUGH, "(backdrill (size 1.4) (layers \"B.Cu\""
     " \"In2.Cu\"))"), NEW_HOLE, 20.3, 0.9, LOW, 0.9, EDGE, 0U, 15.0, 0.0},
    {"a hole of the same net", ROUND(PLATED, "1 1", "0.8", "(net \"A\")"), NEW_HOLE, 19.9, 0.9, LOW,
     0.9, EDGE, 0U, 15.0, 0.0},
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
    /* Holes without plating. */
    {"an NPTH", ROUND(BARE, "0.8 0.8", "0.8", ""), COPPER, 19.9, 0.7, 0.7, LOW, EDGE, 0U, 15.0, 0.0},
    {"an NPTH has no net class", ROUND(BARE, "0.8 0.8", "0.8", ""), COPPER, 19.9, LOW, LOW, LOW, EDGE,
     3U, 15.0, 0.0},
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
    {"a filled drawing", "(gr_poly (pts (xy 18 10) (xy 20 10) (xy 20 20) (xy 18 20)) (stroke (width 0)"
     " (type solid)) (fill yes) (layer \"F.Cu\") (uuid \"" UUID("04") "\"))", NEW_HOLE, 20.0, 0.7, 0.7,
     LOW, EDGE, 0U, 15.0, 0.0},
    /* The job closes a box that is larger than the text. Its side is at x = 24.4. */
    {"a text, hole rule", "(gr_text \"I\" (at 20 15) (layer \"F.Cu\") (uuid \"" UUID("04") "\")"
     " (effects (font (size 4 4) (thickness 0.4))))", NEW_HOLE, 24.4, 0.7, 0.7, LOW, EDGE, 0U, 15.0,
     0.0},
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

static void read_rules(const Pair *pair, New kind)
{
    static char project[4096];
    const int length = snprintf(project, sizeof project,
        "{\"board\":{\"design_settings\":{\"rules\":{\"min_clearance\":0,\"min_track_width\":0.1,"
        "\"min_via_diameter\":0.4,\"min_through_hole_diameter\":0.1,\"min_via_annular_width\":0.05,"
        "\"min_copper_edge_clearance\":%.2f,\"min_hole_clearance\":%.2f,\"min_hole_to_hole\":%.2f}}},"
        "\"net_settings\":{\"meta\":{\"version\":5},\"classes\":["
        "{\"name\":\"Default\",\"clearance\":0.2,\"track_width\":0.2,\"via_diameter\":0.6,"
        "\"via_drill\":0.3,\"priority\":2147483647},"
        "{\"name\":\"CA\",\"clearance\":0.1,\"track_width\":0.2,\"via_diameter\":%.1f,"
        "\"via_drill\":%.1f,\"priority\":0},"
        "{\"name\":\"CB\",\"clearance\":0.3,\"track_width\":0.2,\"via_diameter\":0.6,"
        "\"via_drill\":0.5,\"priority\":1}],\"netclass_patterns\":["
        "{\"netclass\":\"CA\",\"pattern\":\"A\"},{\"netclass\":\"CB\",\"pattern\":\"B\"}]}}",
        pair->edge, pair->hole_clearance, pair->hole_to_hole, kind == NEW_RING ? 1.3 : 0.6,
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

static void check_pair(const Pair *pair, New kind)
{
    /* KiCad accepts 0.5 um less than the rule, and the areas of the job are 1 um larger. */
    const double step = 0.0015;
    char body[4096];
    bool near_same = false;
    bool far_same = false;
    read_rules(pair, kind);
    (void)snprintf(body, sizeof body, "%s%s",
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
}

void test_pairs(void)
{
    for (size_t i = 0U; i < sizeof pairs / sizeof pairs[0]; ++i) {
        for (uint32_t kind = (uint32_t)NEW_TRACK; kind <= (uint32_t)NEW_RING; kind *= 2U) {
            if ((pairs[i].kinds & kind) != 0U) {
                check_pair(&pairs[i], (New)kind);
            }
        }
    }
    read_project();
}
