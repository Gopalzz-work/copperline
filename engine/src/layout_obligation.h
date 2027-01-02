#ifndef COPPERLINE_LAYOUT_OBLIGATION_H
#define COPPERLINE_LAYOUT_OBLIGATION_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "cp_limits.h"
#include "status.h"

/* A layout obligation is one measurable statement about the finished board.
 *
 * The circuit recognition adds obligations. The checkers measure them. This
 * module selects the limit, gives the state and says what blocks an approval.
 * The file holds statements, limits and decisions. It never holds a state or
 * a measured value, so an old PASS cannot come from a file.
 * layout_obligation_file.h reads and writes the file and the reports.
 * Keep docs/layout-obligations.md in step. */

/* The hash of a board and of all else that its checks read. Each board_hash in
 * this header is this value. board is a hash of the current bytes of the board
 * in memory, after the last edit. CpBoardWorkspace.hash is that of the file, so
 * it is correct only before the first edit. settings is one hash of the project
 * settings of KiCad (.kicad_pro), its custom rules (.kicad_dru), the KiCad
 * build, the version of Copperline and each other file that a checker reads.
 * One option there changes how KiCad measures a length. Thus a change of these
 * also ends old values, verdicts and waivers. The result is never 0. All hashes
 * here find mistakes, not attacks, so a signed approval needs its own
 * cryptographic hash. */
uint64_t cp_obl_board_hash(uint64_t board, uint64_t settings);

enum {
    CP_OBL_MAX_OBLIGATIONS = 16384, /* For about 9000 parts. */
    CP_OBL_MAX_OBJECTS = 49152,
    CP_OBL_MAX_LIMITS = 16384,
    CP_OBL_MAX_DECISIONS = 20480,
    CP_OBL_SLOTS = 32768, /* A power of two, above MAX_OBLIGATIONS. */
    CP_OBL_OBJECTS_EACH = 64,
    CP_OBL_LIMITS_EACH = 8,
    CP_OBL_MAX_INPUTS = 4096,
    CP_OBL_INPUTS_EACH = 6, /* Two kinds from each of three origins. No
                             * rule needs three kinds. */
    CP_OBL_TEXT_CAP = 256,
    CP_OBL_UUID_CAP = 38,
    CP_OBL_PIN_CAP = 24,
    CP_OBL_NET_CAP = 1024,
    CP_OBL_NAMES_CAP = 4194304,
    CP_OBL_NAMES_EACH = 65536, /* The names and paths of one obligation. */
    CP_OBL_ID_CAP = 48,
    CP_OBL_PERSON_CAP = 128,
    CP_OBL_REASON_CAP = 512,
    CP_OBL_NUMBER_MAX = 999999, /* The last ID of a project. */
    CP_OBL_FILE_MAX_BYTES = 50331648,
    CP_OBL_CONTENT_CAP = 262144,
    CP_OBL_SCALE = 1000000
};

/* ---- Values ------------------------------------------------------------ */

/* Each value is an integer in millionths of the base unit of its quantity.
 * Thus a length is in nanometres, and one via is CP_OBL_SCALE. That constant is
 * an int, so convert a factor to int64_t before the multiplication. */
typedef enum {
    CP_OBL_COUNT = 0,       /* count */
    CP_OBL_LENGTH = 1,      /* mm, so the value is in nm */
    CP_OBL_AREA = 2,        /* mm2 */
    CP_OBL_RATIO = 3,       /* ratio */
    CP_OBL_INDUCTANCE = 4,  /* nH */
    CP_OBL_RESISTANCE = 5,  /* ohm, also for an impedance */
    CP_OBL_VOLTAGE = 6,     /* V */
    CP_OBL_DENSITY = 7,     /* A/mm2 */
    CP_OBL_TEMPERATURE = 8, /* degC */
    CP_OBL_CURRENT = 9,     /* A */
    CP_OBL_POWER = 10,      /* W */
    CP_OBL_QUANTITY_COUNT = 11
} CpOblQuantity;

/* A limit in plane heights is a multiple of the distance from the trace to its
 * reference plane. It is for the minimum of a length only. The multiple also
 * has the scale, so 20 heights are 20 * CP_OBL_SCALE. A multiple below 0.1 is
 * refused, because it is a mistake in the scale. */
typedef enum {
    CP_OBL_ABSOLUTE = 0,
    CP_OBL_PLANE_HEIGHTS = 1
} CpOblScale;

typedef struct {
    CpOblScale scale;
    bool has_min;
    bool has_max;
    int64_t min;
    int64_t max;
} CpOblLimit;

/* ---- Rules ------------------------------------------------------------- */

typedef enum {
    CP_OBL_FAMILY_DECOUPLING = 0,
    CP_OBL_FAMILY_SWITCHING = 1,
    CP_OBL_FAMILY_OSCILLATOR = 2,
    CP_OBL_FAMILY_MATCHING = 3,
    CP_OBL_FAMILY_PAIR = 4,
    CP_OBL_FAMILY_IMPEDANCE = 5,
    CP_OBL_FAMILY_RETURN = 6,
    CP_OBL_FAMILY_STACKUP = 7,
    CP_OBL_FAMILY_CRITICAL = 8,
    CP_OBL_FAMILY_CURRENT = 9,
    CP_OBL_FAMILY_HEAT = 10,
    CP_OBL_FAMILY_PROTECTION = 11,
    CP_OBL_FAMILY_ISOLATION = 12,
    CP_OBL_FAMILY_SENSE = 13,
    CP_OBL_FAMILY_MECHANICS = 14,
    CP_OBL_FAMILY_GENERAL = 15,
    CP_OBL_FAMILY_COUNT = 16
} CpOblFamily;

/* What a checker measures: the unit, the bound and the definition. It is also
 * in the table of cp_obl_rule. A rule that permits nothing counts the
 * violations, and its limit is 0.
 *
 * Words in the definitions:
 * - A straight distance, or a distance without "along", is the smallest one
 *   from copper to copper in the plane of the board, also between the top and
 *   the bottom of the board. The text says if a rule measures something else.
 *   Creepage is along the surface, also around the board edge and around a
 *   slot. The path crosses a slot that is narrower than the smallest groove
 *   width, which is min_groove_width of the KiCad project.
 * - The edge of a plane is its outer edge and the edge of a split, a slot or
 *   each other opening. The clearance hole or the thermal relief of one via or
 *   pin is no edge and no gap, and the via or pin in it is above the plane.
 *   Those that overlap are a slot. The exact definition of these holes is in
 *   docs/layout-measurements.md, "Clearance hole". Exception: the overlapping holes of the two
 *   vias, or of two adjacent pins, of one pair are no slot and no edge for this
 *   pair.
 * - A plane layer has filled copper of all nets together on at least a quarter
 *   of the board. The copper of each net on it is a plane. The reference plane
 *   at a point of a trace is the copper there on the nearest plane layer other
 *   than its own. If two are equally near, both count. The trace leaves it
 *   where this area ends, also if the area of another net starts there.
 * - The ground net is the net with CP_OBL_ROLE_REFERENCE. A ground plane is a
 *   plane of this net, so a board can have more than one. The ground plane of
 *   an oscillator is the nearest one on another layer.
 *   CP_OBL_CRITICAL_GUARD_RING_GAPS is different: the net with this role is the
 *   net of the ring.
 * - A net of the obligation is a net object, the net of a pin object, or a net
 *   of a part object with CP_OBL_ROLE_SUBJECT, but never one with
 *   CP_OBL_ROLE_AWAY_FROM. The nets of a part with another role, such as the
 *   chip of an oscillator, are not nets of the obligation.
 * - A pair has two lines, and their nets have CP_OBL_ROLE_SUBJECT. With two
 *   such nets, each is one line. With more, because parts such as resistors are
 *   in series, the rank of each net gives its line. A net with another role is
 *   no line. A rule about widths, gaps, distances and impedances is for each
 *   section between two such parts, and a length or a number of vias is the sum
 *   of the line.
 * - A signal is each net that is not a net of the obligation and not a supply
 *   net. A net object with CP_OBL_ROLE_AWAY_FROM is always a signal, also if it
 *   is a supply net.
 * - A supply net has a pad with the KiCad pin type power_in, and a capacitor to
 *   the ground net, and no capacitor to a different net. The pin type alone is
 *   not sufficient, because a switch node or a motor output can also have a
 *   power pin type. Such a net is a signal. A capacitor is a part with two pads
 *   and a reference such as "C12". Without a ground net, no net is a supply
 *   net. An obligation can name a supply that this text does not include, such
 *   as one with a feed-forward capacitor, with CP_OBL_ROLE_SERVES.
 * - The oscillator copper is all pads of the parts with CP_OBL_ROLE_SUBJECT,
 *   and the traces, vias and filled copper of the net objects with this role.
 *   The obligation names each net of a crystal, but not the output of an
 *   oscillator module: that trace belongs to the CP_OBL_CRITICAL rules. The
 *   obligation gives this output CP_OBL_ROLE_SERVES. If it does not name a net
 *   of these parts that is not the ground net or a supply net, the check is
 *   incomplete. A net without another pad needs no name. "Beneath the
 *   oscillator" is beneath this copper or between the pads of one of these
 *   parts.
 * - A ground via is a via or a plated hole that connects to a ground plane on
 *   another layer: to the largest connected area of this plane, or to an area
 *   that counts together with it for CP_OBL_RETURN_GROUND_SPLITS. A small
 *   island is not sufficient. A distance from a pad to it is along the copper
 *   of the layer of the pad, and never through another via. If a ground pad has
 *   such a hole itself, or is on such an area of the only ground plane, the
 *   distance is 0.
 * - In a thermal pad and at a layer change, a plated hole of a pad counts as a
 *   via, because a footprint can have its thermal vias as pads.
 * - A connector is a part with the letters J, P, CN, CON, CONN, USB or JST
 *   before the number of its reference, or a part with CP_OBL_ROLE_AWAY_FROM.
 *   The obligation lists each other connector, such as X1, because X1 can also
 *   be a crystal. A part with another role is no connector. The note of the
 *   check names each part with the letter X that is not in the obligation.
 * - An isolation has two nets with CP_OBL_ROLE_REFERENCE, one for each side:
 *   its ground or supply net, or without one the net with the most pads. Its
 *   subjects are all parts that go across this barrier. Each other part with a
 *   net on a side adds all its nets to this side, until nothing changes. A
 *   subject adds none, because an output of side 1 can drive one of its pins. A
 *   net that then has no side, and has pads of subjects only, has the side of
 *   the nearest pad of the same part with a side. If a net of a part with a
 *   side is on both sides, or a net of a subject on none, the check is
 *   incomplete: a part across the barrier is possibly not a subject.
 * - The area of a part is the smallest rectangle, turned with the part, around
 *   its pads and its courtyard, or without a courtyard around its pads and all
 *   its shapes. A part with neither a courtyard nor shapes counts as skipped.
 * - The fan-out of a part does not count for a distance between two nets that
 *   both connect to the part: its pads, and a trace from such a pad as long as
 *   its distance to the other net grows.
 * - "If there is none, set none_found" is for a board on which nothing can
 *   violate the rule. See CpOblMeasurement. */
typedef enum {
    /* mm, max: Straight distance from the copper of the capacitor pad to the
     * copper of the supply pin that it serves. Always use it with
     * CP_OBL_DECOUPLING_LOOP_INDUCTANCE, which finds a long connection. */
    CP_OBL_DECOUPLING_PIN_DISTANCE = 0,
    /* nH, max: Inductance of the closed loop from the pin with
     * CP_OBL_ROLE_SERVES to the capacitor, through it, and back to the ground
     * pin of the same part that is nearest to the capacitor. If this part has
     * no ground pin, the check is incomplete. It includes all pads, traces,
     * vias, filled copper and planes in this loop. A limit for the connection
     * of the capacitor alone is not a limit for this rule. */
    CP_OBL_DECOUPLING_LOOP_INDUCTANCE,
    /* mm, max: Distance along the copper from the ground pad of the capacitor
     * to its own ground via. A via belongs to one part only: take all pairs of
     * a ground pad and a via on the board in the order of their distance, the
     * shortest first, and give each via one time and each pad one via. If two
     * distances are equal, the smaller UUID of the pad, and then of the via,
     * is first. A via in a pad belongs to the part of this pad. If the
     * capacitor gets no via, and the distance is not 0 by the definition of a
     * ground via, set absent. */
    CP_OBL_DECOUPLING_OWN_GROUND_VIA,
    /* count, max: Capacitor pads with a trace or a spoke of a zone between the
     * pad and its nearest via that is narrower than the smaller side of the
     * pad. For spokes, use the sum of their widths. A pad without a via does
     * not count: CP_OBL_DECOUPLING_OWN_GROUND_VIA finds a missing ground
     * via. */
    CP_OBL_DECOUPLING_THIN_CONNECTION,
    /* ratio, max: Largest divided by smallest capacitance of the capacitors in
     * parallel at one supply pin. */
    CP_OBL_DECOUPLING_VALUE_RATIO,
    /* count, max: Capacitors that are nearer to the supply pin than another one
     * with a smaller rank, or as near. The rank of each capacitor gives the
     * order of the data sheet. */
    CP_OBL_DECOUPLING_VALUE_ORDER,
    /* mm, max: Length of the loop with the fast switched current, along the
     * copper. It includes the vias and the straight distance between the pads
     * of each part. With capacitors in parallel, use the one with the shortest
     * loop. */
    CP_OBL_SWITCHING_LOOP_LENGTH,
    /* count, max: Copper layers that the loop with the fast switched current
     * uses. */
    CP_OBL_SWITCHING_LOOP_LAYERS,
    /* mm2, max: Copper area of the switch node on all layers. */
    CP_OBL_SWITCHING_NODE_AREA,
    /* mm, min: Smallest distance from the feedback trace to the switch node and
     * the inductor, without the fan-out of the converter. Copper with a ground
     * plane between it and the trace does not count. It is 0 for a trace in the
     * area of the inductor without a ground plane between them. If no copper
     * counts, set none_found. The feedback trace is all copper of the subject
     * net, which is never the output net of the converter. For a converter that
     * senses on its output net, use CP_OBL_GENERAL_PERSON_CHECK. */
    CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
    /* mm, max: Longest straight distance from the copper of an oscillator pad
     * to the copper of the nearest pin of the chip on the same net. Always use
     * it with CP_OBL_GENERAL_TRACE_LENGTH for the same nets, and for the net
     * from a resistor in series to the chip. That rule finds a detour. The chip
     * is the part of the objects with CP_OBL_ROLE_SERVES. If the net has no pin
     * of the chip, because a resistor is in series, use the pin of the chip at
     * the other end of this resistor. Pads of the ground net, of a supply net,
     * and of a net without another pad do not count. */
    CP_OBL_OSCILLATOR_CHIP_DISTANCE,
    /* count, max: Oscillator parts that are not on the side of the chip. */
    CP_OBL_OSCILLATOR_OTHER_SIDE,
    /* mm, min: Smallest distance from the oscillator copper to the board
     * edge. A cutout also has a board edge, here and below. */
    CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE,
    /* mm, min: Smallest distance from the oscillator copper to the edge of its
     * ground plane. It is 0 if a part of that copper is not above the plane.
     * Without a plane, set absent. */
    CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE,
    /* mm, min: Smallest distance from the oscillator copper to the area of a
     * connector. If there is none, set none_found. */
    CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE,
    /* count, max: Gaps in the ground plane of the oscillator beneath it. No
     * plane at all is one gap. Oscillator copper past the outer edge of the
     * plane is also a gap. */
    CP_OBL_OSCILLATOR_GROUND_GAPS,
    /* count, max: Other signals beneath the oscillator, on each layer from the
     * oscillator to its ground plane, with the layer of that plane. Without a
     * plane, on all layers. */
    CP_OBL_OSCILLATOR_SIGNALS_BENEATH,
    /* mm, min: Smallest distance from the oscillator copper to another signal
     * on the same layers as for CP_OBL_OSCILLATOR_SIGNALS_BENEATH. The nets of
     * the oscillator are not other signals. It is 0 for a signal directly
     * beneath. The fan-out of the chip does not count. If there is none, set
     * none_found. */
    CP_OBL_OSCILLATOR_SIGNAL_DISTANCE,
    /* mm, max: Longest minus shortest routed length in the group. Each routed
     * length here and below is as KiCad measures it for its rule "length". Each
     * net of the obligation, but not a net with CP_OBL_ROLE_REFERENCE, is one
     * member of the group, so a length through a part in series is not
     * added. For this rule and each other one that compares nets, a checker
     * that has only one net to compare sets incomplete. */
    CP_OBL_MATCHING_GROUP_SPREAD,
    /* mm, max: Difference of the two routed lengths of the pair. */
    CP_OBL_MATCHING_PAIR_SKEW,
    /* count, max: Largest minus smallest number of vias in the group. */
    CP_OBL_MATCHING_VIA_DIFFERENCE,
    /* count, max: Copper layers that the traces of the group use, also at the
     * pads. */
    CP_OBL_MATCHING_LAYERS,
    /* mm, range: Smallest and largest trace width of the pair. */
    CP_OBL_PAIR_WIDTH,
    /* mm, range: Smallest and largest gap where the traces of the pair run
     * parallel beside each other on one layer. A parallel part from two pads
     * or two vias to its first bend has their pitch. It does not count, unless
     * it is the only one. Always use it with CP_OBL_PAIR_UNCOUPLED_LENGTH.
     * Without a parallel part, set no value. */
    CP_OBL_PAIR_GAP,
    /* mm, max: Length of the pair without a parallel trace of the other net
     * beside it on the same layer, at any gap, and of the parallel parts that
     * CP_OBL_PAIR_GAP does not count. KiCad also counts a part with a gap
     * outside its gap limit, so it is stricter. Give the larger length of the
     * two lines. */
    CP_OBL_PAIR_UNCOUPLED_LENGTH,
    /* count, max: Largest difference, for each two layers, between the number
     * of vias of the two nets that connect them. The rule does not measure how
     * far apart the vias are. */
    CP_OBL_PAIR_UNPAIRED_VIAS,
    /* mm, min: Smallest distance from the pair to another signal on the same
     * layer, without the fan-outs. If there is none, set none_found. */
    CP_OBL_PAIR_SPACING,
    /* ohm, range: Smallest and largest impedance of the trace to its reference
     * plane. */
    CP_OBL_IMPEDANCE_SINGLE,
    /* ohm, range: Smallest and largest differential impedance of the pair. */
    CP_OBL_IMPEDANCE_DIFFERENTIAL,
    /* mm, range: Smallest and largest width of the trace with a controlled
     * impedance. */
    CP_OBL_IMPEDANCE_TRACE_WIDTH,
    /* count, max: Places where the trace leaves its reference plane: a split,
     * a slot, a slot of clearance holes that overlap, or the outer edge. A part
     * of the trace that has no plane from its start is also one place. Without
     * a plane, set absent. */
    CP_OBL_RETURN_PLANE_CROSSINGS,
    /* count, max: Layer changes of the trace to another reference plane, if no
     * ground via on the board connects the two areas of the planes that are the
     * reference there. How far the nearest one is belongs to
     * CP_OBL_RETURN_GROUND_VIA_DISTANCE, so this count does not depend on a
     * limit. */
    CP_OBL_RETURN_MISSING_GROUND_VIA,
    /* mm, max: Longest distance from a layer change of the trace to another
     * reference plane to the nearest ground via that connects the two planes.
     * It must reach the area of each plane that is the reference there. Without
     * such a via, set absent. Without such a layer change, set none_found. */
    CP_OBL_RETURN_GROUND_VIA_DISTANCE,
    /* count, max: Zone areas, tracks, vias and copper shapes that connect to
     * no pad. A pad or a fiducial without a net does not count. */
    CP_OBL_RETURN_UNCONNECTED_COPPER,
    /* count, max: Areas of the ground planes on one layer that do not connect
     * to each other there, minus 1, but not less than 0. The obligation names
     * each ground net that is not isolated, such as GND and AGND. Areas of one
     * net that vias or plated holes connect to the same area of a ground plane
     * on another layer count together as one area: a trace that crosses the gap
     * then belongs to CP_OBL_RETURN_PLANE_CROSSINGS. Areas of two nets are
     * never one area, also with a net tie. If more than one layer has a ground
     * plane, give the largest count. Without one, set absent. */
    CP_OBL_RETURN_GROUND_SPLITS,
    /* mm, max: Largest distance through the board from a layer that has a
     * trace of a signal to the nearest plane layer other than itself. The note
     * gives the part of this plane layer that has copper. Without a plane
     * layer, set absent. */
    CP_OBL_STACKUP_PLANE_DISTANCE,
    /* count, max: Layers without an equal layer at the same distance from the
     * middle of the board. Two layers are equal if their copper has the same
     * thickness, and both or none of them is a plane layer. An outer layer
     * that also has a trace of a signal is no plane layer here. On a board
     * with two layers, only the thickness counts. */
    CP_OBL_STACKUP_ASYMMETRY,
    /* mm, min: Smallest distance from a clock or another fast trace to the
     * board edge. */
    CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE,
    /* mm, min: Smallest distance from a reset or another sensitive trace to
     * the board edge. */
    CP_OBL_CRITICAL_RESET_EDGE_DISTANCE,
    /* count, max: Copper layers that the trace uses. */
    CP_OBL_CRITICAL_LAYERS,
    /* mm, min: Smallest distance from the trace to another signal on the same
     * layer, without the fan-outs. If there is none, set none_found. */
    CP_OBL_CRITICAL_SPACING,
    /* count, max: Gaps in the guard ring of a high-impedance input. The ring
     * is copper of the net with CP_OBL_ROLE_REFERENCE around the copper of the
     * input, on each layer that has this copper. No ring is one gap. */
    CP_OBL_CRITICAL_GUARD_RING_GAPS,
    /* mm, min: Narrowest copper in the path of the current. With parallel
     * branches, use the widest path, and the note gives the narrowest copper
     * of the other branches. This value does not show how the current divides:
     * a short, narrow branch can have most of it. Thus always use it with
     * CP_OBL_CURRENT_DENSITY for the same current. */
    CP_OBL_CURRENT_COPPER_WIDTH,
    /* count, min: Vias in parallel at the layer change of the current with the
     * fewest vias. Without a layer change, set none_found. The vias do not
     * always share the current equally, so always use it with
     * CP_OBL_CURRENT_DENSITY for the same current. */
    CP_OBL_CURRENT_VIA_COUNT,
    /* V, max: Voltage drop along the path of the current, with the resistance
     * of the copper at its highest temperature. Calculate this temperature from
     * CP_OBL_INPUT_CURRENT and CP_OBL_INPUT_AMBIENT of this obligation. Give
     * the peak current for this rule, which makes the temperature an upper
     * bound. The note gives it. */
    CP_OBL_CURRENT_VOLTAGE_DROP,
    /* A/mm2, max: Highest current density in the path of the current, in all
     * its parallel branches and in the plating of its vias. It is the mean over
     * a full cross-section of a branch, from edge to edge, so the peak at a
     * sharp corner does not count. The resistance of each branch gives its part
     * of the current. If the check cannot calculate this, it is incomplete,
     * also if the plating thickness of the vias is not known. Use the current
     * as the source of the limit gives it, RMS or peak. */
    CP_OBL_CURRENT_DENSITY,
    /* degC, max: Highest calculated temperature of the copper in the path of
     * the current, from the inputs of this obligation only.
     * CP_OBL_INPUT_AMBIENT includes the heat of parts and of other traces. */
    CP_OBL_CURRENT_TEMPERATURE,
    /* count, min: Vias that have their center inside the thermal pad and
     * connect to the area that CP_OBL_HEAT_PLANE_CONTACT measures. If two areas
     * are equally large, use the one with more vias. It is 0 without such an
     * area. The note gives the number of vias that reach only other copper.
     * Always use it with CP_OBL_HEAT_PLANE_CONTACT, which finds an area that is
     * too small. */
    CP_OBL_HEAT_PAD_VIAS,
    /* mm2, min: Largest connected area of filled copper on one layer, other
     * than that of the thermal pad, that a via in the thermal pad reaches. It
     * is 0 without such a via. Copper behind a neck that is narrower than the
     * smaller side of the thermal pad does not count. The clearance hole of one
     * via or pin makes no neck, and a spoke at a plated hole of this pad is
     * also no neck. The note gives the number of vias that connect only through
     * spokes: then also use CP_OBL_HEAT_TEMPERATURE. */
    CP_OBL_HEAT_PLANE_CONTACT,
    /* mm2, min: Copper area on the layer of the subject pin that connects to
     * this pin on that layer. If the subject is a part, it is the area at its
     * thermal pad, or at its largest pad without one. The copper that only its
     * other pins connect to does not count. If more than one pad is the
     * largest, give the smallest area. Count the pad, and the filled copper
     * that touches it directly or through its spokes. A trace, and copper
     * behind a trace or behind a neck that is narrower than the smaller side of
     * the pad, do not count, because they do not cool the part. A spoke of this
     * pad is no neck. For a plated pin, use the layer with the largest area. */
    CP_OBL_HEAT_COPPER_AREA,
    /* mm, min: Smallest distance from the area of the hot part to the area of
     * each part with CP_OBL_ROLE_AWAY_FROM, such as an electrolytic capacitor
     * or a precision part. The obligation lists them, because a board does not
     * show what they are. */
    CP_OBL_HEAT_SENSITIVE_DISTANCE,
    /* degC, max: Highest calculated temperature of the copper at the pads of
     * the part, from the inputs of this obligation only. CP_OBL_INPUT_AMBIENT
     * includes the heat of other parts. It is not the temperature of the chip
     * or the case. A caller converts a limit for one of these to the pads
     * first, with the power and the thermal resistance from there to the pads,
     * and gives both as evidence. If it cannot, it gives no limit. */
    CP_OBL_HEAT_TEMPERATURE,
    /* mm, max: Distance along the copper from the pad of the connector pin to
     * the pad of the protection part, on the shortest path. For another part in
     * series between them, add the straight distance between its pads and the
     * way across them. If there is no complete path, the check is incomplete.
     * The value is then the straight distance, because a path is never
     * shorter. */
    CP_OBL_PROTECTION_CONNECTOR_DISTANCE,
    /* count, max: Paths from the connector to the circuit that do not go
     * through the pad of the protection part first. If a branch goes to this
     * pad before the path comes to the circuit, the path belongs to
     * CP_OBL_PROTECTION_SIDE_BRANCH and does not count here. Always use it
     * with that rule. */
    CP_OBL_PROTECTION_PATH_ORDER,
    /* mm, max: Length of the branch from the signal path to the pad of the
     * protection part. */
    CP_OBL_PROTECTION_SIDE_BRANCH,
    /* mm, min: Narrowest copper in the path from the connector through the
     * protection part to ground. */
    CP_OBL_PROTECTION_TRACE_WIDTH,
    /* mm, max: Distance along the copper from the ground pad of the protection
     * part to the nearest ground via, also if another part uses it. If there
     * is none, and the distance is not 0 by the definition of a ground via,
     * set absent. */
    CP_OBL_PROTECTION_GROUND_VIA_DISTANCE,
    /* count, max: Pieces of copper in the area of the filter or the choke. Use
     * it only for a part that must have no plane beneath it. The pins with
     * CP_OBL_ROLE_SUBJECT are one side, such as the input, and those with
     * CP_OBL_ROLE_SERVES are the other one, also if the net of such a pin is a
     * ground net. A pin with neither role, such as the ground pin of a filter,
     * has no side. The half of a side is the half of the area that is nearer to
     * its pads. On each other layer, each area of filled copper, trace and via
     * counts, but not the pads of other parts. Exception: a trace or filled
     * copper of the net of a plated pin with a side counts only in the half of
     * the other side. On its own layer, copper of a net that the part does not
     * have counts, and copper of one side counts in the half of the other side.
     * Copper of the net of a pin without a side counts in the full area, but
     * not the pads of the part and not one trace on its own layer from each
     * such pad to the nearest edge of the area. If pins of the same net are on
     * both sides, give these pins no role. If the obligation names the part and
     * not its pins, the check is incomplete. */
    CP_OBL_PROTECTION_FILTER_COUPLING,
    /* mm, min: Smallest distance in the plane of the board between copper of
     * the two sides, on the same layer or on two different layers. It is 0 if
     * they overlap. Always use it, and CP_OBL_ISOLATION_CREEPAGE, with
     * CP_OBL_ISOLATION_BRIDGES. */
    CP_OBL_ISOLATION_CLEARANCE,
    /* mm, min: Smallest distance along the surface between the two sides. If
     * the smallest groove width of the project is 0 and the path goes around a
     * slot, the check is incomplete. The note gives the groove width that was
     * used and the width of the narrowest slot. */
    CP_OBL_ISOLATION_CREEPAGE,
    /* count, max: Pieces of copper without a side, on any layer, between the
     * nearest copper of the two sides, along the full barrier. The copper of
     * the sides belongs to CP_OBL_ISOLATION_CLEARANCE. */
    CP_OBL_ISOLATION_BRIDGES,
    /* count, max: Sense lines that do not start on the pad of the sense
     * resistor. A sense line, here and below, is the copper from a pin with
     * CP_OBL_ROLE_SERVES back to the pad with CP_OBL_ROLE_SUBJECT, also through
     * resistors in series. It starts on the pad only if it touches no other
     * copper of the net of this pad before it, such as the copper of the load
     * current. Copper that connects only to pins with CP_OBL_ROLE_SERVES, also
     * through resistors in series, does not count. Thus give a test point on
     * the line this role too. */
    CP_OBL_SENSE_OFF_PAD_STARTS,
    /* mm, max: Length of a sense line that does not run side by side with the
     * other one: the larger length of the two lines. "Side by side" is as for
     * CP_OBL_PAIR_UNCOUPLED_LENGTH, but only where the gap is at most three
     * times the width of the wider line, because a wide gap receives noise.
     * Always use it with CP_OBL_SENSE_PARTS_BETWEEN. */
    CP_OBL_SENSE_UNPAIRED_LENGTH,
    /* count, max: Pads, vias, traces and areas of filled copper of other nets
     * between the two sense lines, on the same layer. */
    CP_OBL_SENSE_PARTS_BETWEEN,
    /* mm, max: Distance from the given position of a locked part or hole to its
     * position on the board. The rule does not measure the angle or the side of
     * the board: use CP_OBL_GENERAL_PERSON_CHECK for them. */
    CP_OBL_MECHANICS_LOCK_OFFSET,
    /* mm, max: Height of the highest part in the area, or 0 without a part. The
     * area is a rule area with CP_OBL_ROLE_SUBJECT. A part is in it if a part
     * of its courtyard is, or without a courtyard a part of its pads and
     * shapes. The area is for the sides of the board that its layers name. A
     * part in it without a known height counts as skipped, and also a part with
     * neither a courtyard nor pads and shapes. */
    CP_OBL_MECHANICS_HEIGHT,
    /* count, max: Pairs of parts with courtyards that overlap on the same side
     * of the board. Without a courtyard, use the pads and all shapes of the
     * part. A part without shapes too counts as skipped. */
    CP_OBL_MECHANICS_COURTYARD_OVERLAPS,
    /* count, max: Subjects without a mark for their polarity on the board. The
     * obligation lists the parts with a polarity. */
    CP_OBL_MECHANICS_POLARITY,
    /* count, max: Nodes that need a test point and that the test equipment
     * cannot reach. It can reach a pad or a via without solder mask, on one of
     * the two sides, that is not beneath a part. The note names the nodes that
     * only one side reaches and the size of the smallest target, because
     * equipment for one side needs all nodes there. */
    CP_OBL_MECHANICS_TEST_ACCESS,
    /* mm, range: Smallest and largest routed length of the net. */
    CP_OBL_GENERAL_TRACE_LENGTH,
    /* count, range: Smallest and largest number of vias of the net. */
    CP_OBL_GENERAL_VIA_COUNT,
    /* mm, range: Smallest and largest straight distance, from copper to
     * copper, between the subject and the other objects. */
    CP_OBL_GENERAL_DISTANCE,
    /* count, max: Statements that no checker can measure. It stays NOT CHECKED
     * until an engineer waives the missing check. The waiver accepts the open
     * risk. It is no evidence that a test on the bench was done. */
    CP_OBL_GENERAL_PERSON_CHECK,
    CP_OBL_RULE_COUNT
} CpOblRuleId;

typedef enum {
    CP_OBL_BOUND_MAX = 0,
    CP_OBL_BOUND_MIN = 1,
    CP_OBL_BOUND_RANGE = 2 /* A minimum, a maximum or both. */
} CpOblBound;

/* How the board can be too small for the limit. */
typedef enum {
    CP_OBL_FIT_BY_NONE = 0,
    CP_OBL_FIT_BY_EDGE = 1,  /* The distance applies to two opposite edges. */
    CP_OBL_FIT_BY_SPAN = 2,  /* The distance is between two objects. */
    CP_OBL_FIT_BY_PLANE = 3  /* The limit is the plane height itself. */
} CpOblFitBy;

/* A value that a checker needs in addition to the board. */
typedef enum {
    CP_OBL_INPUT_CURRENT = 0,    /* A, the total through the subject. With pins
                                  * as subjects, the path is between them. With
                                  * a net only, use it for each path from pad to
                                  * pad, also to a load without much current.
                                  * The evidence says if it is the RMS or the
                                  * peak value. Heat needs the RMS value, and
                                  * the voltage drop the peak value. */
    CP_OBL_INPUT_POWER = 1,      /* W, of the subject. */
    CP_OBL_INPUT_AMBIENT = 2,    /* degC, at the subject: the air, and an upper
                                  * bound for the heat of all other parts and
                                  * traces that is valid for each placement of
                                  * this design. The evidence names both. The
                                  * bound is 0 only if nothing else gives heat.
                                  * Do not give a value for one layout: an edit
                                  * does not end it. */
    CP_OBL_INPUT_POSITION_X = 3, /* mm, in the coordinates of the board. */
    CP_OBL_INPUT_POSITION_Y = 4,
    CP_OBL_INPUT_COUNT = 5
} CpOblInputKind;

/* mandatory: only an engineer can remove or relax the obligation. kicad: an
 * approval also needs a KiCad proof. board_wide: no object is necessary.
 * none_passes: none_found gives PASS. roles has one bit (1 << CpOblRole) for
 * each role that an object must have; cp_obl_add refuses a draft without it. An
 * isolation needs two references. If a checker cannot measure with the kind of
 * an object, such as a net instead of the served pin, the check is incomplete.
 * inputs has one bit (1 << CpOblInputKind) for each necessary input. */
typedef struct {
    CpOblRuleId id;
    CpOblFamily family;
    const char *name;
    CpOblQuantity quantity;
    CpOblBound bound;
    CpOblFitBy fit_by;
    bool mandatory;
    bool kicad;
    bool board_wide;
    bool none_passes;
    unsigned roles;
    unsigned inputs;
    const char *measures;
} CpOblRule;

/* Return NULL for a value outside the table. */
const CpOblRule *cp_obl_rule(CpOblRuleId id);
const CpOblRule *cp_obl_rule_find(const char *name);
const char *cp_obl_family_name(CpOblFamily family);
const char *cp_obl_unit(CpOblQuantity quantity);
CpOblQuantity cp_obl_input_quantity(CpOblInputKind kind);

/* ---- Obligations ------------------------------------------------------- */

/* Objects have the UUID that KiCad gives them. uuid of a pin is that of its
 * footprint. A net has no UUID in KiCad, so it has its name. The two symbol
 * kinds are for a circuit without a board. A sheet that is used two times has
 * the same symbol UUIDs, so these kinds have the complete path instead. */
typedef enum {
    CP_OBL_OBJECT_NET = 0,
    CP_OBL_OBJECT_PART = 1,
    CP_OBL_OBJECT_PIN = 2,
    CP_OBL_OBJECT_SYMBOL = 3,
    CP_OBL_OBJECT_SYMBOL_PIN = 4,
    CP_OBL_OBJECT_ZONE = 5,
    CP_OBL_OBJECT_TRACK = 6,
    CP_OBL_OBJECT_VIA = 7,
    CP_OBL_OBJECT_KIND_COUNT = 8
} CpOblObjectKind;

typedef enum {
    CP_OBL_ROLE_SUBJECT = 0,   /* What the rule measures, for example C12.1. */
    CP_OBL_ROLE_SERVES = 1,    /* What the subject is for, for example U3.7. */
    CP_OBL_ROLE_REFERENCE = 2, /* The return net or plane. */
    CP_OBL_ROLE_AWAY_FROM = 3, /* What the subject must stay away from. */
    CP_OBL_ROLE_COUNT = 4
} CpOblRole;

/* name is the net name, or a label for a person such as "U3.7". The label of an
 * object with a UUID or a path does not identify it, and it can be NULL. A net
 * name that is too long is refused. path is for the symbol kinds only: the
 * "path" of the footprint, "/<sheet>/<symbol>" with all sheet UUIDs, and at
 * most 1023 bytes. It is NULL for the other kinds. rank is the place of a
 * capacitor in the order of CP_OBL_DECOUPLING_VALUE_ORDER: 1 is the nearest to
 * the pin, and two with the same rank have no order. Each subject of that rule
 * needs it. If a pair has more than two nets as subjects, their rank is the
 * line: 1 for the line with the net name that is first in byte order, and 2 for
 * the other one. cp_obl_add refuses such a pair without these ranks. It is 0
 * for all other objects.
 *
 * identity is a hash of what the object is in the current design, so that
 * another part in the same place ends the decisions about the old one. The data
 * of a part are its value, library identifier, footprint, part number and if it
 * is fitted. For a part or a symbol, identity covers these data and the net
 * name of each pin. For a pin, it covers the data of its part and the net name
 * of this pin. For a net, it covers the name, and each pin with the data of its
 * part, but only the name if the role is CP_OBL_ROLE_REFERENCE. For a track, a
 * via or a zone with copper, it covers the net name. For a rule area, it covers
 * the name, the outline, the layers and the keepout settings, because a smaller
 * area is a weaker rule. One function of the engine must give it for all
 * callers, because two methods give two hashes. 0 is "not known" or "not in the
 * design": the result then stays advisory, also after an engineer accepts the
 * obligation. cp_obl_add copies both texts into the set, and the pointers of a
 * stored object end there. Do not copy a set by value. */
typedef struct {
    CpOblObjectKind kind;
    CpOblRole role;
    char uuid[CP_OBL_UUID_CAP];
    char pin[CP_OBL_PIN_CAP];
    uint16_t rank;
    uint64_t identity;
    const char *name;
    const char *path;
} CpOblObject;

/* Who gave an obligation, a limit or an input. */
typedef enum {
    CP_OBL_ORIGIN_ENGINE = 0,
    CP_OBL_ORIGIN_AGENT = 1,
    CP_OBL_ORIGIN_HANDOFF = 2,
    CP_OBL_ORIGIN_COUNT = 3
} CpOblOrigin;

/* In order of precedence. A limit of the profile is never in an obligation. */
typedef enum {
    CP_OBL_SOURCE_DATASHEET = 0,
    CP_OBL_SOURCE_HANDOFF = 1,
    CP_OBL_SOURCE_CALCULATION = 2,
    CP_OBL_SOURCE_PROFILE = 3,
    CP_OBL_SOURCE_COUNT = 4
} CpOblSourceKind;

/* evidence names the document and the page, or the calculation. stackup is for
 * a calculation that read the stackup: CpOblBoardFacts.stackup_hash at that
 * time. Each calculated CP_OBL_IMPEDANCE_TRACE_WIDTH needs it. After a change
 * of the stackup, or if the stackup is not known, the limit is outdated. It is
 * 0 for all other limits. A limit or an input never comes from a measurement
 * of the current layout, because an edit does not end it. The only exception
 * is the position of a part that a person locked. The set writes origin and
 * withdrawn, so a caller leaves them 0. */
typedef struct {
    CpOblSourceKind source;
    CpOblLimit limit;
    uint64_t stackup;
    CpOblOrigin origin;
    bool withdrawn; /* Taken back. It is not used, but the engineer sees it. */
    char evidence[CP_OBL_TEXT_CAP];
} CpOblStated;

/* One value that the checker needs. op_case names the operating case of the
 * design. Without a source, the obligation stays NOT CHECKED. The set writes
 * origin and keeps one value of each kind from each origin, so give that of
 * the worst case. A draft with two inputs of one kind is refused. */
typedef struct {
    CpOblInputKind kind;
    CpOblSourceKind source;
    int64_t value;
    CpOblOrigin origin;
    char op_case[CP_OBL_ID_CAP];
    char evidence[CP_OBL_TEXT_CAP];
} CpOblInput;

/* match says why the circuit needs the obligation, for a person. unconfirmed:
 * it comes from a board without an approved schematic, so an engineer must
 * accept it. An obligation is "open" without a limit: the state is then NOT
 * CHECKED and the reply asks for one. */
typedef struct {
    CpOblRuleId rule;
    CpOblOrigin origin;
    bool mandatory; /* Adds to the rule. It cannot make a rule optional. */
    bool unconfirmed;
    const char *statement;
    const char *match;
    const CpOblObject *objects;
    size_t object_count;
    const CpOblStated *limits;
    size_t limit_count;
    const CpOblInput *inputs;
    size_t input_count;
} CpOblDraft;

typedef enum {
    CP_OBL_DECISION_REMOVE = 0, /* The obligation does not apply. */
    CP_OBL_DECISION_WAIVE = 1,  /* A stated result of one board is accepted. */
    CP_OBL_DECISION_ACCEPT = 2, /* The limits and the inputs are correct. */
    CP_OBL_DECISION_ADOPT = 3,  /* The project uses the layout profile. */
    CP_OBL_DECISION_COUNT = 4
} CpOblDecisionKind;

/* decisions has the position + 1 in CpOblSet.decisions for each kind, or 0. */
typedef struct {
    uint32_t number; /* 14 is shown as "OB-014". */
    CpOblRuleId rule;
    CpOblOrigin origin;
    bool mandatory;
    bool unconfirmed;
    bool withdrawn; /* A limit was taken back, or the design does not give a
                     * limit, an input or the obligation any more. */
    bool matched;   /* The engine gives it, and match is from the engine. */
    uint8_t given;  /* What this round gave, as bits. Not in a file. */
    uint64_t key;   /* The rule and the objects. See cp_obl_add. */
    size_t first_object;
    size_t object_count;
    size_t limits[CP_OBL_LIMITS_EACH];
    size_t limit_count;
    size_t inputs[CP_OBL_INPUTS_EACH];
    size_t input_count;
    uint32_t decisions[CP_OBL_DECISION_COUNT];
    char statement[CP_OBL_TEXT_CAP];
    char match[CP_OBL_TEXT_CAP];
    char dispute[CP_OBL_REASON_CAP];
    char dispute_by[CP_OBL_PERSON_CAP];
} CpObligation;

/* ---- Decisions --------------------------------------------------------- */

/* number is 0 for a profile. record names the signed record of the engineer. A
 * decision of a file is only a claim until cp_obl_verify proves it. A waiver
 * needs a risk, and the board_hash and CpLayoutProfile.hash (or 0 without a
 * profile) that the engineer saw. It has no effect on any other board or
 * profile, thus it ends with each edit and with each new limit. expires is a
 * date, "revision" or empty; the authority refuses a date that is over. With
 * has_accepted, it covers a failure with all values from accepted_low to
 * accepted_high. With accepts_absent, it covers the failure
 * CP_OBL_REASON_ABSENT and nothing else. Without these two, it covers a missing
 * check only, and then also the KiCad proof that is missing. A waiver of a
 * failure does not cover a missing KiCad proof. It never covers a violation
 * that KiCad reports. The values must be in this range also with their stated
 * error. A waiver of a failure needs a complete measurement: it has no effect
 * with skipped, object_missing, incomplete, estimate or outside_model, or if
 * examined is 0, because a worse value is then possible. Complete the check
 * first. If this is not possible, the obligation needs another limit, or an
 * engineer removes it for this design. Both hashes are 0 for the other kinds.
 * */
typedef struct {
    CpOblDecisionKind kind;
    uint32_t number;
    bool proven;
    bool accepts_absent;
    bool has_accepted;
    int64_t accepted_low;
    int64_t accepted_high;
    uint64_t board_hash;
    uint64_t profile_hash;
    char by[CP_OBL_PERSON_CAP];
    char record[CP_NAME_CAP];
    char reason[CP_OBL_REASON_CAP];
    char risk[CP_OBL_REASON_CAP];
    char expires[16];
} CpOblDecision;

/* The exact content that an engineer decides on. content is the text of the
 * obligation without a dispute, or all bytes of the profile file. The text of
 * an obligation has all that a decision depends on: the objects with their
 * identities, mandatory, unconfirmed, withdrawn, the inputs and all limits,
 * also those that were taken back. It also has CpOblSet.derived, because a
 * value of an agent and the reason of an engineer can depend on parts that are
 * not objects. Thus each decision about an obligation is for one design. */
typedef struct {
    const CpOblDecision *decision;
    const char *target;
    const char *content;
    size_t content_len;
} CpOblAct;

/* The signed records of one project. The approvals (#25) supply it. Without an
 * authority, no decision of an engineer has an effect.
 *
 * proves: an engineer signed this act for this project. The context knows the
 * project, because a profile has the same bytes in each project. It refuses a
 * record of another project, for other content, after its date or that a later
 * record replaced. For a waiver, it also compares the cryptographic hash of the
 * board in its record with that of the current board.
 *
 * has_all: the set has the last signed decision to accept each obligation, and
 * the last one to adopt a profile, until a later record replaces it. This
 * includes a decision for an earlier design. Its proof has ended, but it must
 * stay in the set until an engineer decides again. Thus a release finds a
 * decision that somebody deleted from the file together with its obligation or
 * limit. A removal does not replace an acceptance, because it can end first. */
typedef struct CpOblSet CpOblSet;
typedef struct {
    void *context;
    bool (*proves)(void *context, const CpOblAct *act);
    bool (*has_all)(void *context, const CpOblSet *set);
} CpOblAuthority;

/* All obligations of one project: about 65 MB, so keep it in the static storage
 * that the commands share. Read the fields, but change them only with the
 * functions below. */
struct CpOblSet {
    CpObligation items[CP_OBL_MAX_OBLIGATIONS];
    size_t count;
    CpOblObject objects[CP_OBL_MAX_OBJECTS];
    size_t object_count;
    CpOblStated limits[CP_OBL_MAX_LIMITS];
    size_t limit_count;
    CpOblInput inputs[CP_OBL_MAX_INPUTS];
    size_t input_count;
    CpOblDecision decisions[CP_OBL_MAX_DECISIONS];
    size_t decision_count;
    uint32_t adoption; /* As CpObligation.decisions, for the profile. */
    uint16_t slots[CP_OBL_SLOTS]; /* A table of the keys. */
    uint32_t next;    /* The next number. A number is never used again. */
    size_t missing;   /* Numbers below next without an obligation. */
    uint64_t derived; /* See cp_obl_derived. It is not in the file. */
    bool deriving;    /* A round is open. */
    uint32_t change;  /* Changes with each change of the set. */
    uint64_t adopted_hash; /* The hash of the profile with a proof, or 0. */
    char names[CP_OBL_NAMES_CAP];
    size_t names_used;
    char content[CP_OBL_CONTENT_CAP]; /* Work space for CpOblAct.content. */
    char profile_id[CP_OBL_ID_CAP];
    char profile_revision[CP_OBL_ID_CAP];
};

struct CpLayoutProfile; /* See layout_profile.h. */

/* Make an empty set. This is necessary before each other call. A new set must
 * be zero before the first call, as static storage is: change continues, so
 * that no result from before this call counts later. */
void cp_obl_init(CpOblSet *set);

/* Add one obligation. If the set has one with the same rule and objects, give
 * its number. The order of the objects and the labels do not count, but the
 * roles and the ranks do. For CP_OBL_GENERAL_PERSON_CHECK the statement also
 * counts, because it is the check. No draft makes an obligation optional.
 *
 * A draft of an agent then only adds limits and inputs, and it can make the
 * obligation mandatory. A draft of the engine or the handoff is the current
 * design, so add it in a round (see below). It replaces all limits and inputs
 * that the same origin gave before, also those that it does not have any more.
 * The result is then advisory, as after cp_obl_withdraw_limit. Thus give all
 * limits and inputs of one origin for one obligation in one draft. statement
 * and unconfirmed come from the handoff, or else from the engine, or else from
 * an agent. match comes from the engine, or else in the same order. The labels
 * of the objects come from the same origin as statement.
 *
 * A draft that is equal to the last one of its origin does not change the
 * obligation. A limit that cp_obl_withdraw_limit took back then stays so. A
 * limit that was absent in an earlier round is in force again. Each other
 * draft, and each new identity of an object, ends the proof of all decisions
 * about the obligation, also of a removal. An obligation has at most
 * CP_OBL_LIMITS_EACH limits. If a draft is refused for this reason, take back a
 * limit of an agent first, which frees its place. A limit of the design that
 * was replaced or not given any more also frees its place. The places of
 * the project, such as CP_OBL_MAX_LIMITS, are free again after a load.
 *
 * Two obligations with an equal 64-bit key are refused with key_collision. This
 * occurs only if somebody made such names.
 *
 * Use the kinds of a board for a part that is on the board, and the symbol
 * kinds only before that. The two kinds do not merge. */
bool cp_obl_add(CpOblSet *set, const CpOblDraft *draft,
                uint32_t *number, CpError *error);
/* A round gives the complete current design to the set: begin the round, add
 * all drafts of the engine and of the handoff, also those that did not change.
 * Then call cp_obl_derive_identity for each obligation without a draft in this
 * round, such as one that only an agent gave. Then call cp_obl_derived, which
 * ends the round:
 * - It takes back each limit and input that the engine or the handoff gave
 *   before and did not give in this round, as a changed draft does.
 * - An obligation that the engine or the handoff gave before and did not give
 *   in this round is withdrawn, also without a limit. This ends the proof of
 *   all decisions about it. It stays, as one of the origin that is left or of
 *   an agent, until somebody who may do so removes it.
 * - Each identity that this round did not give is then 0.
 *
 * The set is not derived from the begin of a round to its end, and the proof of
 * each decision about an obligation ends at the begin. Call cp_obl_verify after
 * the round: the authority proves the decisions again only for the same
 * design_hash.
 *
 * design_hash is never 0. It is a hash of all that the two read: the parts,
 * values, pins and nets, the positions of locked parts, and the complete
 * content of the handoff with its limits, inputs and statements. A release
 * needs it for the current design, because the file cannot show that somebody
 * deleted its last obligations or added a part. A draft of the engine or the
 * handoff outside a round, or a call without a round, means that the set is not
 * derived, and ends the same proofs. An engineer cannot decide about an
 * obligation in such a set, also after a load. Do not end the round if an item
 * of the handoff has no rule here and was left out, or if a draft was refused.
 */
void cp_obl_derive_begin(CpOblSet *set);
/* Give the current identities of the objects of one obligation, in the order of
 * cp_obl_object. count is CpObligation.object_count. A new identity ends the
 * proof of all decisions about the obligation. Outside a round, a new identity
 * from this function or from a draft means that the set is not derived. */
bool cp_obl_derive_identity(CpOblSet *set, uint32_t number,
                            const uint64_t *identities, size_t count,
                            CpError *error);
void cp_obl_derived(CpOblSet *set, uint64_t design_hash);
/* Answer an open obligation, or add a source that disagrees, as an agent. A
 * statement with the same source and evidence as an earlier one of an agent
 * replaces it. One of the design stays, and both must then be met. The result
 * is advisory until an engineer accepts the obligation with this limit. */
bool cp_obl_state_limit(CpOblSet *set, uint32_t number,
                        const CpOblStated *stated, CpError *error);
/* Give a value that the checker needs, as an agent. It replaces an earlier one
 * of an agent. It does not replace a value of the design: cp_obl_input selects.
 * The result is advisory until an engineer accepts the obligation with it. */
bool cp_obl_state_input(CpOblSet *set, uint32_t number,
                        const CpOblInput *input, CpError *error);
/* Take back each limit with this source and evidence, because of a mistake in
 * it. The result is also advisory until an engineer accepts the obligation
 * without this limit. */
bool cp_obl_withdraw_limit(CpOblSet *set, uint32_t number,
                           CpOblSourceKind source, const char *evidence,
                           CpError *error);
/* An agent can dispute an obligation. It stays in force. A second dispute
 * replaces the first. A dispute does not end the proof of a decision, but each
 * change of the obligation, its limits or its inputs does. */
bool cp_obl_dispute(CpOblSet *set, uint32_t number, const char *by,
                    const char *reason, CpError *error);
/* Record a decision. authority can be NULL. Anyone can remove an obligation
 * that is not mandatory. Each other decision needs the proof of an engineer,
 * and is refused with CP_STATUS_GATE and engineer_required without it. If the
 * set is not derived, a decision with an authority that needs this proof is
 * refused with not_derived, but not the adoption of a profile. Nobody can
 * accept an obligation with an object whose identity is 0: object_unknown. */
bool cp_obl_decide(CpOblSet *set, const CpOblDecision *decision,
                   const struct CpLayoutProfile *profile,
                   const CpOblAuthority *authority, CpError *error);

/* Bring back a removed obligation, and end a waiver. Anyone can do this. */
bool cp_obl_restore(CpOblSet *set, uint32_t number, CpError *error);

/* Return the position, or the number of obligations if it is not there. */
size_t cp_obl_find(const CpOblSet *set, uint32_t number);
/* Return the input, or NULL if no source gave it. The better source wins, as
 * for a limit. If they are equal, the handoff wins over the engine, and the
 * engine over an agent. This pointer and that of cp_obl_object are valid until
 * the set changes. */
const CpOblInput *cp_obl_input(const CpOblSet *set, const CpObligation *item,
                               CpOblInputKind kind);
const CpOblObject *cp_obl_object(const CpOblSet *set,
                                 const CpObligation *item,
                                 size_t index);
/* False after a valid removal. Do not measure such an obligation. */
bool cp_obl_active(const CpOblSet *set, const CpObligation *item);
/* Write "OB-014". */
bool cp_obl_id(uint32_t number, char *out, size_t cap);

/* Prove each decision again, after a load and each round. A decision about an
 * obligation has no proof if the set is not derived. Return the number of
 * decisions that need the proof of an engineer and have none. The acceptance
 * and the waiver of an obligation do not count if its removal has the proof of
 * an engineer. A removal without this proof does not hide them, because
 * somebody can change "mandatory" in the file. cp_obl_restore ends an old
 * waiver. */
size_t cp_obl_verify(CpOblSet *set, const struct CpLayoutProfile *profile,
                     const CpOblAuthority *authority);

/* ---- Limits ------------------------------------------------------------ */

/* Facts of the board for one obligation, in nm. board_hash is that of the board
 * they are from; cp_obl_judge does not use the facts of another board.
 * plane_height is the distance from the measured trace to its reference plane:
 * the largest one, if the trace has more than one. stackup_hash is a hash of
 * the layers, their thickness and material, or 0 if it is not known. */
typedef struct {
    uint64_t board_hash;
    uint64_t stackup_hash;
    bool has_outline;
    int64_t width;
    int64_t height;
    bool has_plane_height;
    int64_t plane_height;
    unsigned copper_layers; /* 0 is unknown. */
} CpOblBoardFacts;

/* One source that was compared. evidence points into the set or the profile,
 * so a change of either one ends it. statement is what a source of the profile
 * says, or empty. Such a source can have no number: then has_limit is false. */
typedef struct {
    CpOblSourceKind source;
    bool has_limit;
    CpOblLimit limit;
    uint64_t stackup;
    const char *evidence;
    const char *statement;
    bool used;
} CpOblView;

typedef enum {
    CP_OBL_LIMIT_FOUND = 0,
    CP_OBL_LIMIT_ASKED = 1,        /* No source has a number. */
    CP_OBL_LIMIT_CONFLICT = 2,     /* The minimum is above the maximum. */
    CP_OBL_LIMIT_PLANE_HEIGHT = 3, /* The height of the plane is not known. */
    CP_OBL_LIMIT_OVERFLOW = 4,
    CP_OBL_LIMIT_OUTDATED = 5      /* It was calculated for another stackup. */
} CpOblLimitState;

enum {
    CP_OBL_VIEWS_MAX = 12
};

/* limit is absolute. min_source and max_source say where each bound comes from.
 * For a bound that no source has, it is CP_OBL_SOURCE_PROFILE. views has all
 * sources, also those that were not used; used means for one bound or both.
 * reason is the reason of the profile for its choice, and points into it. It
 * is empty if no bound comes from the profile. */
typedef struct {
    CpOblLimitState state;
    CpOblSourceKind min_source;
    CpOblSourceKind max_source;
    CpOblLimit limit;
    bool disagree;
    const char *reason;
    CpOblView views[CP_OBL_VIEWS_MAX];
    size_t view_count;
} CpOblChoice;

/* A data sheet has priority over the handoff, a calculation and the profile,
 * in this order, for each bound on its own. Thus a maximum of the handoff also
 * counts if the data sheet gives only a minimum. Sources of one kind must all
 * be met. If the minimum is then above the maximum, the state is a conflict and
 * the reply asks, also if the two bounds have different sources. */
void cp_obl_choose(const CpOblSet *set, const CpObligation *item,
                   const struct CpLayoutProfile *profile,
                   const CpOblBoardFacts *board, CpOblChoice *choice);

typedef enum {
    CP_OBL_FIT_UNKNOWN = 0,
    CP_OBL_FIT_POSSIBLE = 1,
    CP_OBL_FIT_IMPOSSIBLE = 2
} CpOblFitState;

/* needed and available are lengths in nm. What would fit: a plane height of at
 * most plane_height_max, or a board of at least side_min in both directions. 0
 * is no suggestion. profile_height is the plane distance of the profile when
 * it fits, and profile_needed is what the rule then needs. */
typedef struct {
    CpOblFitState state;
    int64_t needed;
    int64_t available;
    int64_t plane_height_max;
    int64_t side_min;
    int64_t profile_height;
    int64_t profile_needed;
    bool more_layers; /* A two-layer board cannot meet the limit. */
} CpOblFit;

/* Compare the limit with the board. Possible does not mean that a layout
 * exists. It means only that the outline or the stackup does not exclude it. */
void cp_obl_fit(const CpOblRule *rule, const CpOblChoice *choice,
                const struct CpLayoutProfile *profile,
                const CpOblBoardFacts *board, CpOblFit *fit);

/* ---- Results ----------------------------------------------------------- */

typedef enum {
    CP_OBL_NOT_CHECKED = 0,
    CP_OBL_PASS = 1,
    CP_OBL_FAIL = 2,
    CP_OBL_NOT_APPLICABLE = 3,
    CP_OBL_WAIVED = 4
} CpOblState;

typedef enum {
    CP_OBL_REASON_NONE = 0,
    CP_OBL_REASON_NO_MEASUREMENT,
    CP_OBL_REASON_NO_LIMIT,
    CP_OBL_REASON_NO_INPUT,
    CP_OBL_REASON_LIMIT_CONFLICT,
    CP_OBL_REASON_LIMIT_OUTDATED,
    CP_OBL_REASON_NO_PLANE_HEIGHT,
    CP_OBL_REASON_VALUE_OVERFLOW,
    CP_OBL_REASON_OTHER_BOARD,
    CP_OBL_REASON_OTHER_BASIS,
    CP_OBL_REASON_OBJECT_MISSING,
    CP_OBL_REASON_NOTHING_EXAMINED,
    CP_OBL_REASON_INCOMPLETE,
    CP_OBL_REASON_ESTIMATE_ONLY,
    CP_OBL_REASON_OUTSIDE_MODEL,
    CP_OBL_REASON_UNDECIDED,
    CP_OBL_REASON_NO_VALUE,
    CP_OBL_REASON_ABSENT,
    CP_OBL_REASON_ABOVE_MAX,
    CP_OBL_REASON_BELOW_MIN,
    CP_OBL_REASON_KICAD_VIOLATION,
    CP_OBL_REASON_NOT_APPLICABLE,
    CP_OBL_REASON_OLD_FILLS,
    CP_OBL_REASON_COUNT
} CpOblReason;

/* The verdict of KiCad about the rules of this obligation. Clean needs the
 * proof that KiCad loaded the rules and that no list was cut short. */
typedef enum {
    CP_OBL_KICAD_NOT_RUN = 0,
    CP_OBL_KICAD_CLEAN = 1,
    CP_OBL_KICAD_VIOLATED = 2,
    CP_OBL_KICAD_INCOMPLETE = 3
} CpOblKicad;

/* KiCad examines a copy, and board_hash is that of the board itself. It proves
 * exactly this revision, so never set another hash after an edit. basis is
 * cp_obl_proof_basis for the rules that KiCad got. */
typedef struct {
    CpOblKicad verdict;
    uint64_t board_hash;
    uint64_t basis;
} CpOblProof;

/* One place with a violation or the worst value. uuid is an object there, and
 * other is the second object of a pair. layer is a KiCad layer name such as
 * "F.Cu". x and y are in nm in the coordinates of the board. */
typedef struct {
    bool has_point;
    int32_t x;
    int32_t y;
    const char *layer;
    const char *uuid;
    const char *other;
} CpOblPlace;

/* What the checkers report for one obligation. A zeroed measurement is a check
 * that did not run. board_hash is that of the board and settings that the
 * native value is valid for. After an edit, set the new hash only if the edit
 * did not touch what the check read. basis is cp_obl_basis when the check ran,
 * so a value for an earlier current or object does not count.
 *
 * With a maximum, give the largest value that was found. With a minimum, give
 * the smallest one. For a range, low and high are the two ends; for the other
 * bounds, set both to the value. error is the largest error of low and high
 * that the method states, or 0 for an exact value. If the limit is inside this
 * error, the result is NOT CHECKED and undecided. Each reason not to trust the
 * value has its own field, so set each one that applies. A FAIL for something
 * absent or outside the limit comes before incomplete.
 *
 * A violation of KiCad gives FAIL, also when the native value is good, but not
 * if object_missing says that KiCad could not examine the object. A clean
 * verdict is no value, and it does not change a native FAIL.
 *
 * fix is one JSON value: the edit that would help, ready to send, with its
 * predicted value. The caller keeps the texts and the places until the result
 * was written. A NULL text is absent. */
/* The value for the copper that the file has now, when nobody knows that KiCad filled the zones of this board. It is no
 * measured value: it has no error, and no state, no waiver and no release looks at it. */
typedef struct {
    bool found;
    int64_t low;
    int64_t high;
} CpOblEstimate;

typedef struct {
    bool ran;
    uint64_t board_hash;
    uint64_t basis;
    size_t examined;       /* The number of items that were searched, such as
                            * the traces of the net. No PASS if it is 0. If
                            * absent is set, the objects that need the absent
                            * thing also count, so it is at least 1. */
    size_t skipped;        /* Items that were not compared. No PASS if > 0. */
    bool object_missing;   /* An object of the obligation is not there. */
    bool absent;           /* What the rule needs is not on the board, such as
                            * a via. It gives FAIL without a value, so give a
                            * note. Without a limit, it is NOT CHECKED. */
    bool incomplete;       /* A list was cut short, a part did not run, or a
                            * net of the rule is not completely routed. */
    bool estimate;         /* An estimate never gives PASS. */
    bool outside_model;    /* The method is not valid for this geometry. */
    bool none_found;       /* The check searched all, and this board has nothing
                            * that can violate the rule, such as no connector.
                            * It gives PASS without a value for a rule with
                            * none_passes and a known limit; give a note. */
    bool not_applicable;   /* The rule is wrong for this circuit, with each
                            * layout; give a note. An engineer then removes the
                            * obligation. If only this board has nothing to
                            * measure, use none_found. */
    bool has_value;
    int64_t low;
    int64_t high;
    int64_t error;
    bool needs_fill;       /* Nobody said that KiCad filled the zones of this
                            * board. Then no other value is there, only
                            * old_fills. */
    CpOblEstimate old_fills;
    CpOblProof kicad;
    const CpOblPlace *places;
    size_t place_count;
    bool places_cut;       /* There are more places than place_count. */
    const char *note;
    const char *fix;
    bool has_predicted;
    int64_t predicted;
} CpOblMeasurement;

/* advisory: no engineer approved the limit for the parts of this design.
 * original is the state before a waiver. measured is a copy of the
 * measurement. kicad is the verdict for this board and these limits: a verdict
 * for others is NOT_RUN. */
typedef struct {
    uint32_t number;
    uint32_t change; /* CpOblSet.change at the time of the result. */
    uint64_t board_hash;
    uint64_t profile_hash; /* CpLayoutProfile.hash, or 0 without a profile. */
    CpOblState state;
    CpOblState original;
    CpOblReason reason;
    bool advisory;
    CpOblKicad kicad;
    bool kicad_missing;
    bool has_value; /* measured.low and measured.high can be shown. */
    CpOblMeasurement measured;
    CpOblChoice choice;
    CpOblFit fit;
} CpOblResult;

/* What a native value depends on in addition to the board: the rule, the
 * objects with their roles, ranks and identities, and the inputs. No native
 * value depends on a limit. */
uint64_t cp_obl_basis(const CpOblSet *set, const CpObligation *item);
/* What a KiCad verdict depends on: this, and the limit that was chosen. */
uint64_t cp_obl_proof_basis(const CpOblSet *set, const CpObligation *item,
                            const CpOblChoice *choice);

/* Give the state of one obligation. measured and board can be NULL.
 * board_hash is the hash of the current board. */
void cp_obl_judge(const CpOblSet *set, const CpObligation *item,
                  const struct CpLayoutProfile *profile,
                  const CpOblBoardFacts *board,
                  const CpOblMeasurement *measured, uint64_t board_hash,
                  CpOblResult *result);

const char *cp_obl_state_name(CpOblState state);
const char *cp_obl_reason_name(CpOblReason reason);

/* ---- Release ----------------------------------------------------------- */

typedef enum {
    CP_OBL_BLOCK_NOTHING_CHECKED = 0,
    CP_OBL_BLOCK_FAILED,
    CP_OBL_BLOCK_NOT_CHECKED,
    CP_OBL_BLOCK_RESULT_MISSING,
    CP_OBL_BLOCK_OBLIGATION_MISSING,
    CP_OBL_BLOCK_OBLIGATION_UNCONFIRMED,
    CP_OBL_BLOCK_NOT_DERIVED,
    CP_OBL_BLOCK_NOT_APPLICABLE,
    CP_OBL_BLOCK_PROFILE_MISSING,
    CP_OBL_BLOCK_PROFILE_OTHER,
    CP_OBL_BLOCK_PROFILE_UNCONFIRMED,
    CP_OBL_BLOCK_PROFILE_NOT_ADOPTED,
    CP_OBL_BLOCK_LIMIT_NOT_ACCEPTED,
    CP_OBL_BLOCK_KICAD_PROOF_MISSING,
    CP_OBL_BLOCK_DECISION_UNPROVEN,
    CP_OBL_BLOCK_DECISION_MISSING,
    CP_OBL_BLOCK_OBJECT_UNKNOWN,
    CP_OBL_BLOCK_COUNT
} CpOblBlock;

/* blocks has the number of items for each reason, and first the number of the
 * first obligation, or 0 if the reason is not about one. For a number without
 * an obligation, it is the first of them. A mandatory obligation
 * that does not apply blocks until an engineer removes it, and one with an
 * object without an identity blocks until a round gives it. approvable means
 * that this check does not prevent an approval. It is never an approval. */
typedef struct {
    uint32_t last;    /* The number of the last result. */
    uint32_t change;  /* CpOblSet.change at the start. */
    uint64_t board_hash;
    uint64_t profile_hash;
    bool derived;     /* The set has the obligations of this design. */
    size_t passed;
    size_t failed;
    size_t not_checked;
    size_t not_applicable;
    size_t waived;
    size_t removed;
    size_t disputed;
    bool advisory;
    bool approvable;
    size_t blocks[CP_OBL_BLOCK_COUNT];
    uint32_t first[CP_OBL_BLOCK_COUNT];
} CpOblRelease;

/* Collect the results of all obligations. First call cp_obl_release_begin,
 * which proves all decisions again. Then judge each active obligation and call
 * cp_obl_release_add, in the order of the set. Then call cp_obl_release_end. A
 * result that is repeated, out of order, for another board or profile, or
 * older than a change of the set, does not count, and a missing result blocks.
 * After a change of the set before the end, no result counts.
 * design_hash is that of cp_obl_derived for the current design. */
void cp_obl_release_begin(CpOblRelease *release, CpOblSet *set,
                          const struct CpLayoutProfile *profile,
                          const CpOblAuthority *authority,
                          uint64_t design_hash, uint64_t board_hash);
void cp_obl_release_add(CpOblRelease *release, const CpOblSet *set,
                        const CpOblResult *result);
void cp_obl_release_end(CpOblRelease *release, const CpOblSet *set,
                        const struct CpLayoutProfile *profile);
const char *cp_obl_block_name(CpOblBlock block);

#endif
