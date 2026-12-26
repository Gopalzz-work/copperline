#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "measure_all.h"

/* At least ten boards for each family, with a result from the definition of the rule. No function of the
 * engine gives the expected results. Each board is also read with its objects in another order.
 *
 * A board is a list of items with ";" between them. The numbers are millimetres.
 *   2 name value x y angle net net       a part with two pads, as in mt_two_pads
 *   P name x y width height layer net    a part with one pad
 *   U name x y net                       a chip of three pads, with this net at the first one
 *   T layer x y x y width net            a track
 *   R x y x y x y width net              an arc on the top
 *   V name x y net                       a via
 *   Z net layer x y x y                  a zone with its fill
 *   O net layer x y x y                  a zone without its fill
 *   H net layer x y x y x y x y          a zone with a rectangular hole
 *   K x y radius                         a round cutout of the board
 *   E x y x y                            a rectangular cutout of the board
 *   I                                    the part U1 between the two sides of an isolation
 *   A layer                              the rule area "area" from 30, 30 to 50, 50
 *   C name x y layer offset size height  a part with a courtyard of 4 mm x 4 mm and a height
 *   X text                               a text of the file, with ' in place of the quotation mark
 * A layer is F, 1, 2 or B. */

typedef enum {
    VALUE = 0, /* A complete result with a value from low to high. */
    IS_ABSENT, /* What the rule needs is not on the board. */
    IS_NONE,   /* Nothing to measure. */
    IS_OPEN,   /* NOT CHECKED. */
    PART,      /* Such a value, but never PASS, because the real value is worse. */
    NOT_GOOD   /* No PASS for the widest limit. */
} Want;

typedef struct {
    const char *name;
    CpOblRuleId rule;
    const char *objects;
    const char *board;
    Want want;
    double low;
    double high;
    double tolerance;
} Row;

static const Row rows[] = {
    /* decoupling */
    {"decoupling: a capacitor beside its pin", CP_OBL_DECOUPLING_PIN_DISTANCE, "S:C1.1 V:U1.1",
     "2 C1 100n 20 20 0 VDD GND;P U1 15 20 1 1 F VDD",
     VALUE, 3.3, 3.3, 0.0011},
    {"decoupling: a capacitor on the bottom beneath the pin", CP_OBL_DECOUPLING_PIN_DISTANCE, "S:C1.1 V:U1.1",
     "P C1 15.2 20 1 1 B VDD;P U1 15 20 1 1 F VDD",
     VALUE, 0.0, 0.0, 0.0011},
    {"decoupling: a capacitor that is turned", CP_OBL_DECOUPLING_PIN_DISTANCE, "S:C1.1 V:U1.1",
     "2 C1 100n 20 20 90 VDD GND;P U1 15 20 1 1 F VDD",
     VALUE, 4.05, 4.05, 0.0011},
    {"decoupling: a via beside the ground pad", CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C1 R:=GND",
     "2 C1 100n 20 20 0 VDD GND;T F 20.8 20 23 20 0.3 GND;V V1 23 20 GND;Z GND 1 1 1 99 79",
     VALUE, 1.5, 1.5, 0.03},
    {"decoupling: a via in the ground pad", CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C1 R:=GND",
     "2 C1 100n 20 20 0 VDD GND;V V1 20.8 20 GND;Z GND 1 1 1 99 79",
     VALUE, 0.0, 0.0, 0.0011},
    {"decoupling: a via without a plane", CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C1 R:=GND",
     "2 C1 100n 20 20 0 VDD GND;T F 20.8 20 23 20 0.3 GND;V V1 23 20 GND",
     IS_ABSENT, 0.0, 0.0, 0.0},
    {"decoupling: a second capacitor at one via", CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C2 R:=GND",
     "2 C1 100n 20 20 0 VDD GND;2 C2 100n 20 24 0 VDD GND;T F 20.8 20 23 20 0.3 GND;"
     "T F 20.8 24 23 24 0.3 GND;T F 23 24 23 20 0.3 GND;V V1 23 20 GND;Z GND 1 1 1 99 79",
     IS_ABSENT, 0.0, 0.0, 0.0},
    {"decoupling: a via at the end of a ground pour", CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C1 R:=GND",
     "2 C1 100n 20 20 0 VDD GND;Z GND F 20.5 18 30 22;V V1 26 20 GND;Z GND 1 1 1 99 79",
     VALUE, 4.5, 4.5, 0.03},
    {"decoupling: a value with a voltage and one with a point", CP_OBL_DECOUPLING_VALUE_RATIO, "S:C1.1 S:C2.1 V:U1.1 R:=GND",
     "2 C1 100nF/16V 20 20 0 VDD GND;2 C2 4.7uF 20 24 0 VDD GND;P U1 15 20 1 1 F VDD",
     VALUE, 47.0, 47.0, 0.0011},
    {"decoupling: two ways to write a value", CP_OBL_DECOUPLING_VALUE_RATIO, "S:C1.1 S:C2.1 V:U1.1 R:=GND",
     "2 C1 0.1uF 20 20 0 VDD GND;2 C2 100n 20 24 0 VDD GND;P U1 15 20 1 1 F VDD",
     VALUE, 1.0, 1.0, 0.0011},
    {"decoupling: the large capacitor is nearer", CP_OBL_DECOUPLING_VALUE_ORDER, "S1:C1.1 S2:C2.1 V:U1.1 R:=GND",
     "2 C1 100n 25 20 0 VDD GND;2 C2 10u 20 20 0 VDD GND;P U1 15 20 1 1 F VDD",
     VALUE, 1.0, 1.0, 0.0011},
    {"decoupling: two capacitors at the same distance", CP_OBL_DECOUPLING_VALUE_ORDER, "S1:C1.1 S2:C2.2 V:U1.1 R:=GND",
     "2 C1 100n 20 20 0 VDD GND;2 C2 10u 10 20 0 GND VDD;P U1 15 20 1 1 F VDD",
     VALUE, 1.0, 1.0, 0.0011},
    {"decoupling: a narrow trace to the via", CP_OBL_DECOUPLING_THIN_CONNECTION, "S:C1",
     "2 C1 100n 20 20 0 VDD GND;T F 20.8 20 23 20 0.3 GND;V V1 23 20 GND;Z GND 1 1 1 99 79",
     VALUE, 1.0, 1.0, 0.0011},
    {"decoupling: a trace as wide as the pad", CP_OBL_DECOUPLING_THIN_CONNECTION, "S:C1",
     "2 C1 100n 20 20 0 VDD GND;T F 20.8 20 23 20 0.9 GND;V V1 23 20 GND;Z GND 1 1 1 99 79",
     VALUE, 0.0, 0.0, 0.0011},
    {"decoupling: a near via in an opening of the plane", CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C1 R:=GND",
     "2 C1 100n 20 20 0 VDD GND;T F 20.8 20 26 20 0.3 GND;V V1 23 20 GND;V V2 26 20 GND;"
     "H GND 1 1 1 99 79 22.2 19.2 23.8 20.8",
     VALUE, 4.5, 4.5, 0.0011},
    {"decoupling: a via to a plane on the other inner layer", CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C1 R:=GND",
     "2 C1 100n 20 20 0 VDD GND;T F 20.8 20 23 20 0.3 GND;V V1 23 20 GND;Z GND 2 1 1 99 79",
     VALUE, 1.5, 1.5, 0.0011},
    {"decoupling: a narrow trace on a wide trace", CP_OBL_DECOUPLING_THIN_CONNECTION, "S:C1",
     "2 C1 100n 20 20 0 VDD GND;T F 20.8 20 23 20 0.9 GND;T F 20.8 20 23 20 0.2 GND;"
     "V V1 23 20 GND;Z GND 1 1 1 99 79",
     VALUE, 0.0, 0.0, 0.0011},
    /* switching */
    {"switching: a pad and a trace", CP_OBL_SWITCHING_NODE_AREA, "S:=SW",
     "P L1 10 10 2 2 F SW;T F 10 10 20 10 1 SW;P U1 20 10 1 1 F SW",
     VALUE, 13.5, 13.5, 0.1},
    {"switching: two equal traces", CP_OBL_SWITCHING_NODE_AREA, "S:=SW",
     "P L1 10 10 2 2 F SW;T F 10 10 20 10 1 SW;T F 10 10 20 10 1 SW;P U1 20 10 1 1 F SW",
     VALUE, 13.5, 13.5, 0.1},
    {"switching: a trace in a pour", CP_OBL_SWITCHING_NODE_AREA, "S:=SW",
     "P L1 15 15 2 2 F SW;Z SW F 10 10 20 20;T F 15 15 18 15 1 SW",
     VALUE, 100.0, 100.0, 0.05},
    {"switching: copper on two layers", CP_OBL_SWITCHING_NODE_AREA, "S:=SW",
     "P L1 15 15 2 2 F SW;Z SW F 10 10 20 20;Z SW B 10 10 20 20;V V1 15 15 SW",
     VALUE, 200.563, 200.563, 0.02},
    {"switching: the feedback beside the switch node", CP_OBL_SWITCHING_FEEDBACK_DISTANCE, "S:=FB A:=SW R:=GND",
     "P U1 10 10 1 0.2 F FB;P R1 30 10 1 0.2 F FB;T F 10 10 30 10 0.2 FB;"
     "P U2 10 15 1 0.2 F SW;P L1 30 15 1 0.2 F SW;T F 10 15 30 15 0.2 SW;"
     "P U9 90 72 1 1 F GND",
     VALUE, 4.8, 4.8, 0.0011},
    {"switching: the switch node on the bottom without a plane", CP_OBL_SWITCHING_FEEDBACK_DISTANCE, "S:=FB A:=SW R:=GND",
     "P U1 10 10 1 0.2 F FB;P R1 30 10 1 0.2 F FB;T F 10 10 30 10 0.2 FB;"
     "P U2 20 5 1 0.2 B SW;P L1 20 15 1 0.2 B SW;T B 20 5 20 15 0.2 SW;"
     "P U9 90 72 1 1 F GND",
     VALUE, 0.0, 0.0, 0.0011},
    {"switching: the switch node behind a complete plane", CP_OBL_SWITCHING_FEEDBACK_DISTANCE, "S:=FB A:=SW R:=GND",
     "P U1 10 10 1 0.2 F FB;P R1 30 10 1 0.2 F FB;T F 10 10 30 10 0.2 FB;"
     "P U2 20 5 1 0.2 B SW;P L1 20 15 1 0.2 B SW;T B 20 5 20 15 0.2 SW;Z GND 1 1 1 99 79",
     IS_NONE, 0.0, 0.0, 0.0},
    {"switching: a plane beneath only half of the feedback", CP_OBL_SWITCHING_FEEDBACK_DISTANCE, "S:=FB A:=SW R:=GND",
     "P U1 10 20 1 0.2 F FB;P R1 80 20 1 0.2 F FB;T F 10 20 80 20 0.2 FB;"
     "P U2 10 25 1 0.2 B SW;P L1 80 25 1 0.2 B SW;T B 10 25 80 25 0.2 SW;Z GND 1 1 1 50 79",
     VALUE, 4.8, 4.8, 0.02},
    {"switching: a loop with two straight ways", CP_OBL_SWITCHING_LOOP_LENGTH, "S:C1.1 S:U1.1 S:U1.2 S:C1.2",
     "2 C1 10u 10 10 90 VIN GND;2 U1 x 15 10 90 VIN GND;T F 10 10.8 15 10.8 0.2 VIN;"
     "T F 10 9.2 15 9.2 0.2 GND",
     VALUE, 13.2, 13.2, 0.05},
    {"switching: a loop with a detour", CP_OBL_SWITCHING_LOOP_LENGTH, "S:C1.1 S:U1.1 S:U1.2 S:C1.2",
     "2 C1 10u 10 10 90 VIN GND;2 U1 x 15 10 90 VIN GND;T F 10 10.8 15 10.8 0.2 VIN;"
     "T F 10 9.2 10 5 0.2 GND;T F 10 5 15 5 0.2 GND;T F 15 5 15 9.2 0.2 GND",
     VALUE, 21.6, 21.6, 0.4},
    {"switching: a loop through the bottom", CP_OBL_SWITCHING_LOOP_LAYERS, "S:C1.1 S:U1.1 S:U1.2 S:C1.2",
     "2 C1 10u 10 10 90 VIN GND;2 U1 x 15 10 90 VIN GND;T F 10 10.8 15 10.8 0.2 VIN;"
     "T F 10 9.2 10 7 0.2 GND;V V1 10 7 GND;T B 10 7 15 7 0.2 GND;V V2 15 7 GND;"
     "T F 15 7 15 9.2 0.2 GND",
     VALUE, 2.0, 2.0, 0.0011},
    {"switching: two pours that overlap", CP_OBL_SWITCHING_NODE_AREA, "S:=SW",
     "P L1 15 15 2 2 F SW;Z SW F 10 10 20 20;Z SW F 15 15 25 25",
     VALUE, 175.0, 175.0, 0.05},
    {"switching: a pour with an opening", CP_OBL_SWITCHING_NODE_AREA, "S:=SW",
     "P L1 12 12 2 2 F SW;H SW F 10 10 30 30 15 15 20 20",
     VALUE, 375.0, 375.0, 0.05},
    {"switching: a loop with tracks that cross", CP_OBL_SWITCHING_LOOP_LENGTH, "S:C1.1 S:U1.1 S:U1.2 S:C1.2",
     "2 C1 10u 10 10 90 VIN GND;2 U1 x 15 10 90 VIN GND;T F 10 10.8 10 14 0.2 VIN;"
     "T F 8 13 17 13 0.2 VIN;T F 15 10.8 15 15 0.2 VIN;T F 10 9.2 15 9.2 0.2 GND",
     VALUE, 17.2, 17.6, 0.05},
    /* oscillator */
    {"oscillator: the pins of the chip", CP_OBL_OSCILLATOR_CHIP_DISTANCE, "S:Y1.1 V:U1.1 S:Y1.2 V:U2.1",
     "2 Y1 8M 50 40 0 XI XO;P U1 45 40 1 1 F XI;P U2 45 42 1 1 F XO",
     VALUE, 5.011, 5.011, 0.01},
    {"oscillator: the chip on the other side", CP_OBL_OSCILLATOR_OTHER_SIDE, "S:Y1 V:U1",
     "2 Y1 8M 50 40 0 XI XO;P U1 45 40 1 1 B NX",
     VALUE, 1.0, 1.0, 0.0011},
    {"oscillator: the crystal near the edge", CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, "S:Y1 S:=XI S:=XO",
     "2 Y1 8M 3 40 0 XI XO;P U1 8 37 1 0.6 F XI;P U2 8 40 1 0.6 F XO;"
     "T F 2.2 40 2.2 37 0.2 XI;T F 2.2 37 8 37 0.2 XI;T F 3.8 40 8 40 0.2 XO",
     VALUE, 1.8, 1.8, 0.0011},
    {"oscillator: the crystal near a cutout", CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, "S:Y1 S:=XI S:=XO",
     "2 Y1 8M 50 40 0 XI XO;P U1 46 40 1 0.6 F XI;P U2 46 38.5 1 0.6 F XO;"
     "T F 49.2 40 46 40 0.2 XI;T F 50.8 40 50.8 38.5 0.2 XO;T F 50.8 38.5 46 38.5 0.2 XO;"
     "K 50 45 2",
     VALUE, 2.567, 2.567, 0.01},
    {"oscillator: the crystal near the end of its plane", CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, "S:Y1 S:=XI S:=XO R:=GND",
     "2 Y1 8M 50 40 0 XI XO;P U1 46 40 1 0.6 F XI;P U2 46 38.5 1 0.6 F XO;"
     "T F 49.2 40 46 40 0.2 XI;T F 50.8 40 50.8 38.5 0.2 XO;T F 50.8 38.5 46 38.5 0.2 XO;"
     "Z GND 1 1 1 60 79",
     VALUE, 8.8, 8.8, 0.01},
    {"oscillator: the crystal near a slot of its plane", CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, "S:Y1 S:=XI S:=XO R:=GND",
     "2 Y1 8M 50 40 0 XI XO;P U1 46 40 1 0.6 F XI;P U2 46 38.5 1 0.6 F XO;"
     "T F 49.2 40 46 40 0.2 XI;T F 50.8 40 50.8 38.5 0.2 XO;T F 50.8 38.5 46 38.5 0.2 XO;"
     "H GND 1 1 1 99 79 53 30 54 50",
     VALUE, 1.8, 1.8, 0.01},
    {"oscillator: a slot between the pads", CP_OBL_OSCILLATOR_GROUND_GAPS, "S:Y1 S:=XI S:=XO R:=GND",
     "2 Y1 8M 50 40 0 XI XO;P U1 46 40 1 0.6 F XI;P U2 46 38.5 1 0.6 F XO;"
     "T F 49.2 40 46 40 0.2 XI;T F 50.8 40 50.8 38.5 0.2 XO;T F 50.8 38.5 46 38.5 0.2 XO;"
     "H GND 1 1 1 99 79 49.9 30 50.1 50",
     VALUE, 1.0, 1.0, 0.0011},
    {"oscillator: a slot beside the crystal", CP_OBL_OSCILLATOR_GROUND_GAPS, "S:Y1 S:=XI S:=XO R:=GND",
     "2 Y1 8M 50 40 0 XI XO;P U1 46 40 1 0.6 F XI;P U2 46 38.5 1 0.6 F XO;"
     "T F 49.2 40 46 40 0.2 XI;T F 50.8 40 50.8 38.5 0.2 XO;T F 50.8 38.5 46 38.5 0.2 XO;"
     "H GND 1 1 1 99 79 53 30 54 50",
     VALUE, 0.0, 0.0, 0.0011},
    {"oscillator: a signal behind the plane", CP_OBL_OSCILLATOR_SIGNALS_BENEATH, "S:Y1 S:=XI S:=XO R:=GND",
     "2 Y1 8M 50 40 0 XI XO;P U1 46 40 1 0.6 F XI;P U2 46 38.5 1 0.6 F XO;"
     "T F 49.2 40 46 40 0.2 XI;T F 50.8 40 50.8 38.5 0.2 XO;T F 50.8 38.5 46 38.5 0.2 XO;"
     "Z GND 1 1 1 99 79;P U5 50 30 1 1 B SIG;P U6 50 50 1 1 B SIG;T B 50 30 50 50 0.2 SIG",
     VALUE, 0.0, 0.0, 0.0011},
    {"oscillator: a signal between the pads", CP_OBL_OSCILLATOR_SIGNALS_BENEATH, "S:Y1 S:=XI S:=XO R:=GND",
     "2 Y1 8M 50 40 0 XI XO;P U1 46 40 1 0.6 F XI;P U2 54 40 1 0.6 F XO;"
     "T F 49.2 40 46 40 0.2 XI;T F 50.8 40 54 40 0.2 XO;Z GND 1 1 1 99 79;"
     "P U5 50 30 1 1 F SIG;P U6 50 50 1 1 F SIG;T F 50 30 50 50 0.2 SIG",
     VALUE, 1.0, 1.0, 0.0011},
    {"oscillator: a signal beside the crystal", CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, "S:Y1 S:=XI S:=XO R:=GND",
     "2 Y1 8M 50 40 0 XI XO;P U1 46 40 1 0.6 F XI;P U2 46 38.5 1 0.6 F XO;"
     "T F 49.2 40 46 40 0.2 XI;T F 50.8 40 50.8 38.5 0.2 XO;T F 50.8 38.5 46 38.5 0.2 XO;"
     "Z GND 1 1 1 99 79;P U5 40 45 1 0.2 F SIG;P U3 60 45 1 0.2 F SIG;"
     "T F 40 45 60 45 0.2 SIG",
     VALUE, 4.45, 4.45, 0.01},
    {"oscillator: no connector", CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, "S:Y1 S:=XI S:=XO R:=GND",
     "2 Y1 8M 50 40 0 XI XO;P U1 46 40 1 0.6 F XI;P U2 46 38.5 1 0.6 F XO;"
     "T F 49.2 40 46 40 0.2 XI;T F 50.8 40 50.8 38.5 0.2 XO;T F 50.8 38.5 46 38.5 0.2 XO",
     IS_NONE, 0.0, 0.0, 0.0},
    {"oscillator: a connector beside the crystal", CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, "S:Y1 S:=XI S:=XO R:=GND",
     "2 Y1 8M 50 40 0 XI XO;P U1 46 40 1 0.6 F XI;P U2 46 38.5 1 0.6 F XO;"
     "T F 49.2 40 46 40 0.2 XI;T F 50.8 40 50.8 38.5 0.2 XO;T F 50.8 38.5 46 38.5 0.2 XO;"
     "2 J1 In 60 40 0 A B;P U9 90 72 1 1 F GND",
     VALUE, 7.3, 7.3, 0.0011},
    {"oscillator: a diagonal signal", CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, "S:Y1 S:=XI S:=XO R:=GND",
     "2 Y1 8M 50 40 0 XI XO;P U1 46 40 1 0.6 F XI;P U2 46 38.5 1 0.6 F XO;"
     "T F 49.2 40 46 40 0.2 XI;T F 50.8 40 50.8 38.5 0.2 XO;T F 50.8 38.5 46 38.5 0.2 XO;"
     "Z GND 1 1 1 99 79;P U5 48 46 0.2 0.2 F SIG;P U6 58 41 0.2 0.2 F SIG;"
     "T F 48 46 58 41 0.2 SIG",
     VALUE, 3.433, 3.433, 0.01},
    /* matching */
    {"matching: two straight traces", CP_OBL_MATCHING_GROUP_SPREAD, "S:=A S:=B",
     "P U1 10 10 1 1 F A;P U2 30 10 1 1 F A;T F 10 10 30 10 0.2 A;P U3 10 20 1 1 F B;"
     "P U4 35 20 1 1 F B;T F 10 20 35 20 0.2 B",
     VALUE, 5.0, 5.0, 0.01},
    {"matching: a trace with a corner", CP_OBL_MATCHING_PAIR_SKEW, "S:=A S:=B",
     "P U1 10 10 1 1 F A;P U2 30 10 1 1 F A;T F 10 10 30 10 0.2 A;P U3 10 20 1 1 F B;"
     "P U4 30 25 1 1 F B;T F 10 20 30 20 0.2 B;T F 30 20 30 25 0.2 B",
     VALUE, 5.0, 5.0, 0.01},
    {"matching: a trace with an arc", CP_OBL_MATCHING_PAIR_SKEW, "S:=A S:=B",
     "P U1 10 10 1 1 F A;P U2 30 10 1 1 F A;T F 10 10 30 10 0.2 A;P U3 10 20 1 1 F B;"
     "P U4 30 20 1 1 F B;T F 10 20 18 20 0.2 B;R 18 20 20 18 22 20 0.2 B;"
     "T F 22 20 30 20 0.2 B",
     VALUE, 2.2832, 2.2832, 0.01},
    {"matching: one line with two vias", CP_OBL_MATCHING_VIA_DIFFERENCE, "S:=A S:=B",
     "P U1 10 10 1 1 F A;P U2 30 10 1 1 F A;T F 10 10 30 10 0.2 A;P U3 10 20 1 1 F B;"
     "P U4 30 20 1 1 F B;T F 10 20 15 20 0.2 B;V V1 15 20 B;T B 15 20 25 20 0.2 B;"
     "V V2 25 20 B;T F 25 20 30 20 0.2 B",
     VALUE, 2.0, 2.0, 0.0011},
    {"matching: one line on the bottom", CP_OBL_MATCHING_LAYERS, "S:=A S:=B",
     "P U1 10 10 1 1 F A;P U2 30 10 1 1 F A;T F 10 10 30 10 0.2 A;P U3 10 20 1 1 F B;"
     "P U4 30 20 1 1 F B;T F 10 20 15 20 0.2 B;V V1 15 20 B;T B 15 20 25 20 0.2 B;"
     "V V2 25 20 B;T F 25 20 30 20 0.2 B",
     VALUE, 2.0, 2.0, 0.0011},
    {"matching: both lines on one inner layer", CP_OBL_MATCHING_LAYERS, "S:=A S:=B",
     "P U1 10 10 1 1 B A;P U2 30 10 1 1 B A;T B 10 10 30 10 0.2 A;P U3 10 20 1 1 B B;"
     "P U4 30 20 1 1 B B;T B 10 20 30 20 0.2 B",
     VALUE, 1.0, 1.0, 0.0011},
    {"matching: a trace in short parts", CP_OBL_MATCHING_PAIR_SKEW, "S:=A S:=B",
     "P U1 10 10 1 1 F A;P U2 30 10 1 1 F A;T F 10 10 30 10 0.2 A;P U3 10 20 1 1 F B;"
     "P U4 30 20 1 1 F B;T F 10 20 10.3 20 0.2 B;T F 10.3 20 10.4 20 0.2 B;"
     "T F 10.4 20 30 20 0.2 B",
     VALUE, 0.0, 0.0, 0.01},
    {"matching: a line that is not routed", CP_OBL_MATCHING_PAIR_SKEW, "S:=A S:=B",
     "P U1 10 10 1 1 F A;P U2 30 10 1 1 F A;T F 10 10 30 10 0.2 A;P U3 10 20 1 1 F B;"
     "P U4 30 20 1 1 F B;T F 10 20 25 20 0.2 B",
     IS_OPEN, 0.0, 0.0, 0.0},
    {"matching: one net only", CP_OBL_MATCHING_GROUP_SPREAD, "S:=A",
     "P U1 10 10 1 1 F A;P U2 30 10 1 1 F A;T F 10 10 30 10 0.2 A",
     IS_OPEN, 0.0, 0.0, 0.0},
    {"matching: three lines", CP_OBL_MATCHING_GROUP_SPREAD, "S:=A S:=B S:=C",
     "P U1 10 10 1 1 F A;P U2 30 10 1 1 F A;T F 10 10 30 10 0.2 A;P U3 10 20 1 1 F B;"
     "P U4 35 20 1 1 F B;T F 10 20 35 20 0.2 B;P U5 10 30 1 1 F C;P U6 28 30 1 1 F C;"
     "T F 10 30 28 30 0.2 C",
     VALUE, 7.0, 7.0, 0.01},
    {"matching: a trace that is drawn two times", CP_OBL_MATCHING_PAIR_SKEW, "S:=A S:=B",
     "P U1 10 10 1 1 F A;P U2 30 10 1 1 F A;T F 10 10 30 10 0.2 A;P U3 10 20 1 1 F B;"
     "P U4 30 20 1 1 F B;T F 10 20 30 20 0.2 B;T F 10 20 30 20 0.2 B",
     VALUE, 20.0, 20.0, 0.01},
    {"matching: a trace that goes past its pad", CP_OBL_MATCHING_PAIR_SKEW, "S:=A S:=B",
     "P U1 10 10 1 1 F A;P U2 30 10 1 1 F A;T F 10 10 30 10 0.2 A;P U3 10 20 1 1 F B;"
     "P U4 30 20 1 1 F B;T F 10 20 33 20 0.2 B",
     VALUE, 3.0, 3.0, 0.01},
    /* pair */
    {"pair: two widths", CP_OBL_PAIR_WIDTH, "S:=P S:=N",
     "P U1 10 10 0.3 0.2 F P;P U2 40 10 0.3 0.2 F P;P U3 10 10.4 0.3 0.2 F N;"
     "P U4 40 10.4 0.3 0.2 F N;T F 10 10 40 10 0.2 P;T F 10 10.4 40 10.4 0.15 N",
     VALUE, 0.15, 0.2, 0.0011},
    {"pair: a narrow part", CP_OBL_PAIR_WIDTH, "S:=P S:=N",
     "P U1 10 10 0.3 0.2 F P;P U2 40 10 0.3 0.2 F P;P U3 10 10.4 0.3 0.2 F N;"
     "P U4 40 10.4 0.3 0.2 F N;T F 10 10 20 10 0.2 P;T F 20 10 21 10 0.1 P;"
     "T F 21 10 40 10 0.2 P;T F 10 10.4 40 10.4 0.2 N",
     VALUE, 0.1, 0.2, 0.0011},
    {"pair: parallel traces", CP_OBL_PAIR_GAP, "S:=P S:=N",
     "P U1 10 10 0.3 0.2 F P;P U2 40 10 0.3 0.2 F P;P U3 10 10.4 0.3 0.2 F N;"
     "P U4 40 10.4 0.3 0.2 F N;T F 10 10 40 10 0.2 P;T F 10 10.4 40 10.4 0.2 N",
     VALUE, 0.2, 0.2, 0.001},
    {"pair: all of the pair is coupled", CP_OBL_PAIR_UNCOUPLED_LENGTH, "S:=P S:=N",
     "P U1 10 10 0.3 0.2 F P;P U2 40 10 0.3 0.2 F P;P U3 10 10.4 0.3 0.2 F N;"
     "P U4 40 10.4 0.3 0.2 F N;T F 10 10 40 10 0.2 P;T F 10 10.4 40 10.4 0.2 N",
     VALUE, 0.0, 0.0, 0.3},
    {"pair: no other signal", CP_OBL_PAIR_SPACING, "S:=P S:=N R:=GND",
     "P U1 10 10 0.3 0.2 F P;P U2 40 10 0.3 0.2 F P;P U3 10 10.4 0.3 0.2 F N;"
     "P U4 40 10.4 0.3 0.2 F N;T F 10 10 40 10 0.2 P;T F 10 10.4 40 10.4 0.2 N",
     IS_NONE, 0.0, 0.0, 0.0},
    {"pair: a signal beside the pair", CP_OBL_PAIR_SPACING, "S:=P S:=N R:=GND",
     "P U1 10 10 0.3 0.2 F P;P U2 40 10 0.3 0.2 F P;P U3 10 10.4 0.3 0.2 F N;"
     "P U4 40 10.4 0.3 0.2 F N;T F 10 10 40 10 0.2 P;T F 10 10.4 40 10.4 0.2 N;"
     "P U5 5 12 1 0.2 F SIG;P U6 45 12 1 0.2 F SIG;T F 5 12 45 12 0.2 SIG;"
     "P U9 90 72 1 1 F GND",
     VALUE, 1.4, 1.4, 0.005},
    {"pair: a signal on the bottom", CP_OBL_PAIR_SPACING, "S:=P S:=N R:=GND",
     "P U1 10 10 0.3 0.2 F P;P U2 40 10 0.3 0.2 F P;P U3 10 10.4 0.3 0.2 F N;"
     "P U4 40 10.4 0.3 0.2 F N;T F 10 10 40 10 0.2 P;T F 10 10.4 40 10.4 0.2 N;"
     "P U5 5 12 1 0.2 B SIG;P U6 45 12 1 0.2 B SIG;T B 5 12 45 12 0.2 SIG",
     IS_NONE, 0.0, 0.0, 0.0},
    {"pair: two vias in one line", CP_OBL_PAIR_UNPAIRED_VIAS, "S:=P S:=N",
     "P U1 10 10 0.3 0.2 F P;P U2 40 10 0.3 0.2 F P;P U3 10 10.4 0.3 0.2 F N;"
     "P U4 40 10.4 0.3 0.2 F N;T F 10 10 20 10 0.2 P;V V1 20 10 P;T B 20 10 30 10 0.2 P;"
     "V V2 30 10 P;T F 30 10 40 10 0.2 P;T F 10 10.4 40 10.4 0.2 N",
     VALUE, 2.0, 2.0, 0.0011},
    {"pair: a wide gap in the middle", CP_OBL_PAIR_GAP, "S:=P S:=N",
     "P U1 10 10 0.3 0.2 F P;P U2 60 10 0.3 0.2 F P;P U3 10 10.4 0.3 0.2 F N;"
     "P U4 60 10.4 0.3 0.2 F N;T F 10 10 60 10 0.2 P;T F 10 10.4 25 10.4 0.2 N;"
     "T F 25 10.4 26 11.4 0.2 N;T F 26 11.4 44 11.4 0.2 N;T F 44 11.4 45 10.4 0.2 N;"
     "T F 45 10.4 60 10.4 0.2 N",
     VALUE, 0.2, 1.2, 0.01},
    {"pair: one line on the bottom", CP_OBL_PAIR_UNCOUPLED_LENGTH, "S:=P S:=N",
     "P U1 10 10 0.3 0.2 F P;P U2 40 10 0.3 0.2 F P;P U3 10 10.4 0.3 0.2 B N;"
     "P U4 40 10.4 0.3 0.2 B N;T F 10 10 40 10 0.2 P;T B 10 10.4 40 10.4 0.2 N",
     VALUE, 30.0, 30.0, 0.4},
    {"pair: the gap in a corner", CP_OBL_PAIR_GAP, "S:=P S:=N",
     "P U1 10 10 0.3 0.2 F P;P U2 40 30 0.2 0.3 F P;P U3 10 10.4 0.3 0.2 F N;"
     "P U4 39.6 30 0.2 0.3 F N;T F 10 10 40 10 0.2 P;T F 40 10 40 30 0.2 P;"
     "T F 10 10.4 39.6 10.4 0.2 N;T F 39.6 10.4 39.6 30 0.2 N",
     VALUE, 0.2, 0.2, 0.01},
    {"pair: the coupled length with a corner", CP_OBL_PAIR_UNCOUPLED_LENGTH, "S:=P S:=N",
     "P U1 10 10 0.3 0.2 F P;P U2 40 30 0.2 0.3 F P;P U3 10 10.4 0.3 0.2 F N;"
     "P U4 39.6 30 0.2 0.3 F N;T F 10 10 40 10 0.2 P;T F 40 10 40 30 0.2 P;"
     "T F 10 10.4 39.6 10.4 0.2 N;T F 39.6 10.4 39.6 30 0.2 N",
     VALUE, 0.8, 0.8, 0.01},
    {"pair: the end of a diagonal signal", CP_OBL_PAIR_SPACING, "S:=P S:=N R:=GND",
     "P U1 10 10 0.3 0.2 F P;P U2 40 10 0.3 0.2 F P;P U3 10 10.4 0.3 0.2 F N;"
     "P U4 40 10.4 0.3 0.2 F N;T F 10 10 40 10 0.2 P;T F 10 10.4 40 10.4 0.2 N;"
     "P U5 20 12 0.2 0.2 F SIG;P U6 30 11 0.2 0.2 F SIG;T F 20 12 30 11 0.2 SIG;"
     "P U9 90 72 1 1 F GND",
     VALUE, 0.4, 0.4, 0.005},
    {"pair: a narrow trace on a wide one", CP_OBL_PAIR_WIDTH, "S:=P S:=N",
     "P U1 10 10 0.3 0.2 F P;P U2 40 10 0.3 0.2 F P;P U3 10 10.4 0.3 0.2 F N;"
     "P U4 40 10.4 0.3 0.2 F N;T F 10 10 40 10 0.2 P;T F 10 10 40 10 0.1 P;"
     "T F 10 10.4 40 10.4 0.2 N",
     VALUE, 0.2, 0.2, 0.005},
    /* impedance */
    {"impedance: one width", CP_OBL_IMPEDANCE_TRACE_WIDTH, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.35 SIG;"
     "Z GND 1 1 1 99 79",
     VALUE, 0.35, 0.35, 0.0011},
    {"impedance: two widths", CP_OBL_IMPEDANCE_TRACE_WIDTH, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 30 10 0.2 SIG;"
     "T F 30 10 60 10 0.35 SIG;Z GND 1 1 1 99 79",
     VALUE, 0.2, 0.35, 0.0011},
    {"impedance: a microstrip of 50 ohm", CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.36 SIG;"
     "Z GND 1 1 1 99 79",
     VALUE, 50.0, 50.0, 3.0},
    {"impedance: no plane", CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.36 SIG;"
     "P U9 90 72 1 1 F GND",
     NOT_GOOD, 0.0, 0.0, 0.0},
    {"impedance: the plane ends before the trace", CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.36 SIG;"
     "Z GND 1 1 1 40 79",
     NOT_GOOD, 0.0, 0.0, 0.0},
    {"impedance: a slot of 2 mm across the trace", CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.36 SIG;"
     "H GND 1 1 1 99 79 30 5 32 15",
     NOT_GOOD, 0.0, 0.0, 0.0},
    {"impedance: an opening of 0.5 mm", CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.36 SIG;"
     "H GND 1 1 1 99 79 30 9.75 30.5 10.25",
     VALUE, 50.0, 50.0, 3.0},
    {"impedance: a trace on the bottom", CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 B SIG;P U2 60 10 0.4 0.2 B SIG;T B 10 10 60 10 0.36 SIG;"
     "Z GND 2 1 1 99 79",
     VALUE, 50.0, 50.0, 3.0},
    {"impedance: the plane is far away", CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.36 SIG;"
     "Z GND 2 1 1 99 79",
     VALUE, 101.0, 101.0, 12.0},
    {"impedance: a differential pair", CP_OBL_IMPEDANCE_DIFFERENTIAL, "S:=P S:=N R:=GND",
     "P U1 10 10 0.3 0.2 F P;P U2 40 10 0.3 0.2 F P;P U3 10 10.4 0.3 0.2 F N;"
     "P U4 40 10.4 0.3 0.2 F N;T F 10 10 40 10 0.2 P;T F 10 10.4 40 10.4 0.2 N;"
     "Z GND 1 1 1 99 79",
     VALUE, 105.0, 105.0, 12.0},
    {"impedance: ground beside the trace", CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.36 SIG;"
     "Z GND 1 1 1 99 79;Z GND F 8 10.38 62 14;V V1 20 12 GND;V V2 40 12 GND",
     VALUE, 47.5, 47.5, 2.0},
    {"impedance: a narrow trace on a wide one", CP_OBL_IMPEDANCE_TRACE_WIDTH, "S:=SIG",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.35 SIG;"
     "T F 10 10 60 10 0.2 SIG",
     VALUE, 0.35, 0.35, 0.005},
    {"impedance: the impedance of a narrow trace on a wide one", CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.36 SIG;"
     "T F 10 10 60 10 0.2 SIG;Z GND 1 1 1 99 79",
     VALUE, 50.0, 50.0, 3.0},
    {"impedance: a wide slot with a ground via", CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.36 SIG;"
     "H GND 1 1 1 99 79 30 5 31.4 15;V V1 30.7 10 GND",
     NOT_GOOD, 0.0, 0.0, 0.0},
    /* return */
    {"return: a slot across the trace", CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.2 SIG;"
     "H GND 1 1 1 99 79 30 5 32 15",
     VALUE, 1.0, 1.0, 0.0011},
    {"return: the end of the plane", CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.2 SIG;"
     "Z GND 1 1 1 40 79",
     VALUE, 1.0, 1.0, 0.0011},
    {"return: two planes with a split", CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.2 SIG;"
     "Z GND 1 1 1 29.9 79;Z VCC 1 30.1 1 99 79",
     VALUE, 1.0, 1.0, 0.0011},
    {"return: a trace above a full plane", CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.2 SIG;"
     "Z GND 1 1 1 99 79",
     VALUE, 0.0, 0.0, 0.0011},
    {"return: no plane", CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.2 SIG;"
     "P U9 90 72 1 1 F GND",
     IS_ABSENT, 0.0, 0.0, 0.0},
    {"return: a layer change with a ground via", CP_OBL_RETURN_MISSING_GROUND_VIA, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 B SIG;T F 10 10 30 10 0.2 SIG;"
     "V V1 30 10 SIG;T B 30 10 60 10 0.2 SIG;H GND 1 1 1 99 79 29.4 9.4 30.6 10.6;"
     "H GND 2 1 1 99 79 29.4 9.4 30.6 10.6;V V2 40 20 GND",
     VALUE, 0.0, 0.0, 0.0011},
    {"return: a layer change without a ground via", CP_OBL_RETURN_MISSING_GROUND_VIA, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 B SIG;T F 10 10 30 10 0.2 SIG;"
     "V V1 30 10 SIG;T B 30 10 60 10 0.2 SIG;H GND 1 1 1 99 79 29.4 9.4 30.6 10.6;"
     "H GND 2 1 1 99 79 29.4 9.4 30.6 10.6",
     VALUE, 1.0, 1.0, 0.0011},
    {"return: the distance to the ground via", CP_OBL_RETURN_GROUND_VIA_DISTANCE, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 B SIG;T F 10 10 30 10 0.2 SIG;"
     "V V1 30 10 SIG;T B 30 10 60 10 0.2 SIG;H GND 1 1 1 99 79 29.4 9.4 30.6 10.6;"
     "H GND 2 1 1 99 79 29.4 9.4 30.6 10.6;V V2 40 10 GND",
     VALUE, 9.4, 9.4, 0.01},
    {"return: a loose trace", CP_OBL_RETURN_UNCONNECTED_COPPER, "",
     "P U1 10 10 1 1 F SIG;P U2 30 10 1 1 F SIG;T F 10 10 30 10 0.2 SIG;"
     "T F 50 50 60 50 0.2 SIG",
     VALUE, 1.0, 1.0, 0.0011},
    {"return: two ground areas", CP_OBL_RETURN_GROUND_SPLITS, "R:=GND",
     "P U1 10 10 1 1 F GND;Z GND 1 1 1 49 79;Z GND 1 51 1 99 79",
     VALUE, 1.0, 1.0, 0.0011},
    {"return: two ground areas with vias to one plane", CP_OBL_RETURN_GROUND_SPLITS, "R:=GND",
     "P U1 10 10 1 1 F GND;Z GND 1 1 1 49 79;Z GND 1 51 1 99 79;Z GND 2 1 1 99 79;"
     "V V1 20 20 GND;V V2 80 20 GND",
     VALUE, 0.0, 0.0, 0.0011},
    {"return: a trace that ends in a pour without a pad", CP_OBL_RETURN_UNCONNECTED_COPPER, "",
     "P U1 10 10 1 1 F SIG;P U2 30 10 1 1 F SIG;T F 10 10 30 10 0.2 SIG;"
     "Z GND B 40 40 60 60",
     VALUE, 1.0, 1.0, 0.0011},
    {"return: a slot across a diagonal trace", CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 60 0.4 0.2 F SIG;T F 10 10 60 60 0.2 SIG;"
     "H GND 1 1 1 99 79 30 5 32 75",
     VALUE, 1.0, 1.0, 0.0011},
    {"return: an island in an opening", CP_OBL_RETURN_GROUND_SPLITS, "R:=GND",
     "P U1 10 10 1 1 F GND;H GND 1 1 1 99 79 40 30 60 50;Z GND 1 45 35 55 45",
     VALUE, 1.0, 1.0, 0.0011},
    {"return: a via without a trace", CP_OBL_RETURN_UNCONNECTED_COPPER, "",
     "P U1 10 10 1 1 F SIG;P U2 30 10 1 1 F SIG;T F 10 10 30 10 0.2 SIG;V V1 50 50 SIG",
     VALUE, 1.0, 1.0, 0.0011},
    {"return: a ground via in an opening of one plane", CP_OBL_RETURN_MISSING_GROUND_VIA, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 B SIG;T F 10 10 30 10 0.2 SIG;"
     "V V1 30 10 SIG;T B 30 10 60 10 0.2 SIG;H GND 1 1 1 99 79 29.4 9.4 30.6 10.6;"
     "H GND 2 1 1 99 79 29.4 9.4 32.5 10.6;V V2 31.5 10 GND",
     VALUE, 1.0, 1.0, 0.0011},
    {"return: a ground via in a slot", CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.2 SIG;"
     "H GND 1 1 1 99 79 30 5 34 15;V V1 32 10 GND;Z GND 2 1 1 99 79",
     VALUE, 1.0, 1.0, 0.0011},
    {"return: a trace that ends above a loose ring", CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.2 SIG;"
     "Z GND 1 1 1 40 79;V V1 60 10.2 GND;Z GND 2 1 1 99 79",
     VALUE, 1.0, 1.0, 0.0011},
    {"return: two tracks that cross at a layer change", CP_OBL_RETURN_MISSING_GROUND_VIA, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 32 25 0.4 0.4 B SIG;T F 10 10 30 10 0.2 SIG;"
     "V V1 30 10 SIG;T B 30 10 33 10 0.2 SIG;T B 32 5 32 25 0.2 SIG;"
     "H GND 1 1 1 99 79 29.4 9.4 30.6 10.6;H GND 2 1 1 99 79 28 8.5 34 11.5",
     VALUE, 1.0, 1.0, 0.0011},
    {"return: two tracks that cross in a second via", CP_OBL_RETURN_MISSING_GROUND_VIA, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 32 25 0.4 0.4 B SIG;T F 10 10 30 10 0.2 SIG;"
     "V V1 30 10 SIG;T B 30 10 33 10 0.2 SIG;T B 32 5 32 25 0.2 SIG;"
     "H GND 1 1 1 99 79 29.4 9.4 30.6 10.6;H GND 2 1 1 99 79 28 8.5 34 11.5;V V3 32 10 SIG",
     VALUE, 1.0, 1.0, 0.0011},
    {"return: two tracks beside each other in one pad", CP_OBL_RETURN_MISSING_GROUND_VIA, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10.7 0.4 0.4 B SIG;T F 10 10 30 10 0.2 SIG;"
     "V V1 30 10 SIG;"
     "X (footprint 'T:J' (layer 'F.Cu') (uuid J1) (at 31.4 10) (property 'Reference' 'J1' "
     "(at 0 0) (layer 'F.SilkS')) (pad '1' smd circle (at 0 0) (size 2 2) (layers 'B.Cu') "
     "(net 'SIG') (uuid J1_1)));T B 30 10 33 10 0.2 SIG;T B 31 10.7 60 10.7 0.2 SIG;"
     "H GND 1 1 1 99 79 29.4 9.4 30.6 10.6;H GND 2 1 1 99 79 28 8.5 33.2 11.5",
     VALUE, 1.0, 1.0, 0.0011},
    {"return: two tracks that do not touch at a layer change", CP_OBL_RETURN_MISSING_GROUND_VIA, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 33 25 0.4 0.4 B SIG;T F 10 10 30 10 0.2 SIG;"
     "V V1 30 10 SIG;T B 30 10 33 13 0.2 SIG;T B 33 13 33 25 0.2 SIG;"
     "T B 31 9.5 34 12.5 0.2 SIG;T B 34 12.5 33 13 0.2 SIG;"
     "H GND 1 1 1 99 79 29.4 9.4 30.6 10.6;H GND 2 1 1 99 79 28 8.5 34 11.5",
     VALUE, 1.0, 1.0, 0.0011},
    /* stackup */
    {"stackup: signals on the top", CP_OBL_STACKUP_PLANE_DISTANCE, "R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.2 SIG;"
     "Z GND 1 1 1 99 79",
     VALUE, 0.2, 0.2, 0.0011},
    {"stackup: signals on the bottom too", CP_OBL_STACKUP_PLANE_DISTANCE, "R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.2 SIG;"
     "P U3 10 20 1 1 B S2;P U4 60 20 1 1 B S2;T B 10 20 60 20 0.2 S2;Z GND 1 1 1 99 79",
     VALUE, 1.2825, 1.2825, 0.001},
    {"stackup: signals on the bottom with two planes", CP_OBL_STACKUP_PLANE_DISTANCE, "R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.2 SIG;"
     "P U3 10 20 1 1 B S2;P U4 60 20 1 1 B S2;T B 10 20 60 20 0.2 S2;Z GND 1 1 1 99 79;"
     "Z VCC 2 1 1 99 79",
     VALUE, 0.2, 0.2, 0.0011},
    {"stackup: no plane", CP_OBL_STACKUP_PLANE_DISTANCE, "R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.2 SIG;"
     "Z GND 1 1 1 30 30",
     IS_ABSENT, 0.0, 0.0, 0.0},
    {"stackup: a plane of many nets", CP_OBL_STACKUP_PLANE_DISTANCE, "R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.2 SIG;"
     "Z GND 1 1 1 30 40;Z VCC 1 31 1 60 40",
     VALUE, 0.2, 0.2, 0.0011},
    {"stackup: one plane", CP_OBL_STACKUP_ASYMMETRY, "R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.2 SIG;"
     "Z GND 1 1 1 99 79",
     VALUE, 2.0, 2.0, 0.0011},
    {"stackup: two planes", CP_OBL_STACKUP_ASYMMETRY, "R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.2 SIG;"
     "Z GND 1 1 1 99 79;Z VCC 2 1 1 99 79",
     VALUE, 0.0, 0.0, 0.0011},
    {"stackup: a pour on the top without signals", CP_OBL_STACKUP_ASYMMETRY, "R:=GND",
     "P U1 10 10 1 1 F GND;Z GND F 1 1 99 79;Z GND 1 1 1 99 79;Z VCC 2 1 1 99 79",
     VALUE, 2.0, 2.0, 0.0011},
    {"stackup: a pour on the top with a signal", CP_OBL_STACKUP_ASYMMETRY, "R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.2 SIG;"
     "Z GND F 1 20 99 79;Z GND 1 1 1 99 79;Z VCC 2 1 1 99 79",
     VALUE, 0.0, 0.0, 0.0011},
    {"stackup: a zone without a fill", CP_OBL_STACKUP_ASYMMETRY, "R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.2 SIG;"
     "Z GND 1 1 1 99 79;O VCC 2 1 1 99 79",
     IS_OPEN, 0.0, 0.0, 0.0},
    {"stackup: a signal on an inner layer", CP_OBL_STACKUP_PLANE_DISTANCE, "R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;V V1 10 10 SIG;V V2 60 10 SIG;"
     "T 1 10 10 60 10 0.2 SIG;Z GND 2 1 20 99 79;Z GND 2 11 1 59 20",
     VALUE, 1.065, 1.065, 0.0011},
    /* critical */
    {"critical: a clock near the edge", CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, "S:=SIG",
     "P U1 10 3 1 1 F SIG;P U2 40 3 1 1 F SIG;T F 10 3 40 3 0.2 SIG",
     VALUE, 2.9, 2.9, 0.0011},
    {"critical: a clock near a cutout", CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, "S:=SIG",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.2 SIG;K 30 13 2",
     VALUE, 0.9, 0.9, 0.0011},
    {"critical: a reset with an arc at the edge", CP_OBL_CRITICAL_RESET_EDGE_DISTANCE, "S:=SIG",
     "P U1 10 10 0.4 0.2 F SIG;P U2 30 10 0.4 0.2 F SIG;T F 10 10 18 10 0.2 SIG;"
     "R 18 10 20 8 22 10 0.2 SIG;T F 22 10 30 10 0.2 SIG",
     VALUE, 7.9, 7.9, 0.01},
    {"critical: a trace on two layers", CP_OBL_CRITICAL_LAYERS, "S:=SIG",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 30 10 0.2 SIG;"
     "V V1 30 10 SIG;T 1 30 10 50 10 0.2 SIG;V V2 50 10 SIG;T F 50 10 60 10 0.2 SIG",
     VALUE, 2.0, 2.0, 0.0011},
    {"critical: a signal beside the clock", CP_OBL_CRITICAL_SPACING, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.2 SIG;"
     "P U3 5 11 1 0.2 F S2;P U4 65 11 1 0.2 F S2;T F 5 11 65 11 0.2 S2;"
     "P U9 90 72 1 1 F GND",
     VALUE, 0.8, 0.8, 0.005},
    {"critical: only ground beside the clock", CP_OBL_CRITICAL_SPACING, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.2 SIG;"
     "P U3 5 11 1 0.2 F GND;P U4 65 11 1 0.2 F GND;T F 5 11 65 11 0.2 GND",
     IS_NONE, 0.0, 0.0, 0.0},
    {"critical: a pour of another signal", CP_OBL_CRITICAL_SPACING, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.2 SIG;"
     "P U3 30 20 1 1 F S2;Z S2 F 20 10.5 40 30;P U9 90 72 1 1 F GND",
     VALUE, 0.4, 0.4, 0.005},
    {"critical: a closed guard ring", CP_OBL_CRITICAL_GUARD_RING_GAPS, "S:=SENS R:=GND",
     "P U1 20 20 1 1 F SENS;T F 18 18 22 18 0.3 GND;T F 22 18 22 22 0.3 GND;"
     "T F 22 22 18 22 0.3 GND;T F 18 22 18 18 0.3 GND;P U2 18 18 0.5 0.5 F GND",
     VALUE, 0.0, 0.0, 0.0011},
    {"critical: a guard ring with an opening", CP_OBL_CRITICAL_GUARD_RING_GAPS, "S:=SENS R:=GND",
     "P U1 20 20 1 1 F SENS;T F 18 18 22 18 0.3 GND;T F 22 18 22 22 0.3 GND;"
     "T F 22 22 18 22 0.3 GND;P U2 18 18 0.5 0.5 F GND",
     VALUE, 1.0, 1.0, 0.0011},
    {"critical: no guard ring", CP_OBL_CRITICAL_GUARD_RING_GAPS, "S:=SENS R:=GND",
     "P U1 20 20 1 1 F SENS;P U2 60 60 0.5 0.5 F GND",
     PART, 1.0, 1.0, 0.001},
    {"critical: a guard ring on the top only", CP_OBL_CRITICAL_GUARD_RING_GAPS, "S:=SENS R:=GND",
     "P U1 20 20 1 1 F SENS;V V1 20 20 SENS;P U3 30 40 1 1 B SENS;"
     "T B 20 20 30 40 0.2 SENS;T F 18 18 22 18 0.3 GND;T F 22 18 22 22 0.3 GND;"
     "T F 22 22 18 22 0.3 GND;T F 18 22 18 18 0.3 GND;P U2 18 18 0.5 0.5 F GND",
     PART, 3.0, 3.0, 0.001},
    {"critical: a diagonal clock", CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, "S:=SIG",
     "P U1 5 20 0.2 0.2 F SIG;P U2 20 5 0.2 0.2 F SIG;T F 5 20 20 5 0.2 SIG",
     VALUE, 4.9, 4.9, 0.0011},
    {"critical: a guard ring of a pour", CP_OBL_CRITICAL_GUARD_RING_GAPS, "S:=SENS R:=GND",
     "P U1 20 20 1 1 F SENS;H GND F 15 15 25 25 18 18 22 22;P U2 16 16 0.5 0.5 F GND",
     VALUE, 0.0, 0.0, 0.0011},
    {"critical: a guard ring with two openings", CP_OBL_CRITICAL_GUARD_RING_GAPS, "S:=SENS R:=GND",
     "P U1 20 20 1 1 F SENS;T F 17 18 23 18 0.3 GND;T F 17 22 23 22 0.3 GND;"
     "P U2 17 18 0.5 0.5 F GND;P U3 17 22 0.5 0.5 F GND",
     VALUE, 2.0, 2.0, 0.0011},
    {"critical: a narrow trace on a clock", CP_OBL_CRITICAL_SPACING, "S:=SIG R:=GND",
     "P U1 10 10 0.4 0.2 F SIG;P U2 60 10 0.4 0.2 F SIG;T F 10 10 60 10 0.2 SIG;"
     "P U3 5 11 1 0.2 F S2;P U4 65 11 1 0.2 F S2;T F 5 11 65 11 0.2 S2;"
     "T F 5 11 65 11 0.1 S2;P U9 90 72 1 1 F GND",
     VALUE, 0.8, 0.8, 0.005},
    {"critical: a clock on a through pad", CP_OBL_CRITICAL_LAYERS, "S:=SIG",
     "X (footprint 'T:J' (layer 'F.Cu') (uuid J1) (at 30 10) (property 'Reference' 'J1' "
     "(at 0 0) (layer 'F.SilkS')) (pad '1' thru_hole circle (at 0 0) (size 1.6 1.6) (drill "
     "1) (layers '*.Cu' '*.Mask') (net 'SIG') (uuid J1_1)));P U1 10 10 0.4 0.2 F SIG;"
     "P U2 60 10 0.4 0.2 B SIG;T F 10 10 30 10 0.2 SIG;T B 30 10 60 10 0.2 SIG",
     VALUE, 2.0, 2.0, 0.0011},
    /* current */
    {"current: a narrow part", CP_OBL_CURRENT_COPPER_WIDTH, "S:=VB V:J1.1 V:U1.1",
     "P J1 10 10 1 1 F VB;P U1 40 10 1 1 F VB;T F 10 10 20 10 0.8 VB;"
     "T F 20 10 25 10 0.3 VB;T F 25 10 40 10 0.8 VB",
     VALUE, 0.3, 0.3, 0.005},
    {"current: a pour over the narrow part", CP_OBL_CURRENT_COPPER_WIDTH, "S:=VB V:J1.1 V:U1.1",
     "P J1 10 10 1 1 F VB;P U1 40 10 1 1 F VB;T F 10 10 20 10 0.8 VB;"
     "T F 20 10 25 10 0.3 VB;T F 25 10 40 10 0.8 VB;Z VB F 19 9 26 11",
     VALUE, 0.8, 0.8, 0.01},
    {"current: two branches", CP_OBL_CURRENT_COPPER_WIDTH, "S:=VB V:J1.1 V:U1.1",
     "P J1 10 10 1 1 F VB;P U1 40 10 1 1 F VB;T F 10 10 10 20 0.5 VB;"
     "T F 10 20 40 20 0.5 VB;T F 40 20 40 10 0.5 VB;T F 10 10 40 10 0.3 VB",
     VALUE, 0.5, 0.5, 0.005},
    {"current: a branch without current", CP_OBL_CURRENT_COPPER_WIDTH, "S:=VB V:J1.1 V:U1.1",
     "P J1 10 10 1 1 F VB;P U1 40 10 1 1 F VB;T F 10 10 40 10 0.8 VB;P U2 25 30 1 1 F VB;"
     "T F 25 10 25 30 0.2 VB",
     VALUE, 0.8, 0.8, 0.005},
    {"current: two traces that overlap", CP_OBL_CURRENT_COPPER_WIDTH, "S:=VB V:J1.1 V:U1.1",
     "P J1 10 10 1 1 F VB;P U1 40 10 1 1 F VB;T F 10 10 40 10 0.4 VB;"
     "T F 10 10.2 40 10.2 0.4 VB",
     VALUE, 0.6, 0.6, 0.01},
    {"current: three vias beside each other", CP_OBL_CURRENT_VIA_COUNT, "S:=VB V:J1.1 V:U1.1",
     "P J1 10 10 1 1 F VB;P U1 40 10 1 1 B VB;Z VB F 9 5 22 15;Z VB B 18 5 41 15;"
     "V V1 20 8 VB;V V2 20 10 VB;V V3 20 12 VB",
     VALUE, 3.0, 3.0, 0.0011},
    {"current: no layer change", CP_OBL_CURRENT_VIA_COUNT, "S:=VB V:J1.1 V:U1.1",
     "P J1 10 10 1 1 F VB;P U1 40 10 1 1 F VB;T F 10 10 40 10 0.8 VB",
     IS_NONE, 0.0, 0.0, 0.0},
    {"current: two layer changes", CP_OBL_CURRENT_VIA_COUNT, "S:=VB V:J1.1 V:U1.1",
     "P J1 10 10 1 1 F VB;P U1 40 10 1 1 F VB;T F 10 10 15 10 0.8 VB;V V1 15 10 VB;"
     "V V2 15 11 VB;T F 15 10 15 11 0.8 VB;T B 15 10 15 11 0.8 VB;T B 15 10 30 10 0.8 VB;"
     "V V3 30 10 VB;T F 30 10 40 10 0.8 VB",
     VALUE, 1.0, 1.0, 0.0011},
    {"current: a density of one ampere", CP_OBL_CURRENT_DENSITY, "S:=VB V:J1.1 V:U1.1",
     "P J1 10 10 1 1 F VB;P U1 40 10 1 1 F VB;T F 10 10 40 10 0.2 VB",
     VALUE, 142.857, 142.857, 1.5},
    {"current: the density in a wide trace", CP_OBL_CURRENT_DENSITY, "S:=VB V:J1.1 V:U1.1",
     "P J1 10 10 1 1 F VB;P U1 40 10 1 1 F VB;T F 10 10 40 10 1 VB",
     VALUE, 28.571, 28.571, 0.6},
    {"current: the voltage of a long trace", CP_OBL_CURRENT_VOLTAGE_DROP, "S:=VB V:J1.1 V:U1.1",
     "P J1 10 10 1 1 F VB;P U1 40 10 1 1 F VB;T F 10 10 40 10 1 VB",
     PART, 0.0145, 0.0165, 0.0},
    {"current: a net that is not routed", CP_OBL_CURRENT_COPPER_WIDTH, "S:=VB V:J1.1 V:U1.1",
     "P J1 10 10 1 1 F VB;P U1 40 10 1 1 F VB;T F 10 10 30 10 0.8 VB",
     IS_OPEN, 0.0, 0.0, 0.0},
    {"current: the voltage with two loads", CP_OBL_CURRENT_VOLTAGE_DROP, "S:=VB V:J1.1 V:U1.1 V:U2.1",
     "P J1 10 10 1 1 F VB;P U1 40 10 1 1 F VB;P U2 10 70 1 1 F VB;T F 10 10 40 10 1 VB;"
     "T F 10 10 10 70 1 VB",
     PART, 0.0138, 0.033, 0.0},
    {"current: the voltage of a star", CP_OBL_CURRENT_VOLTAGE_DROP, "S:=VB V:J1.1 V:U1.1 V:U2.1 V:U3.1",
     "P J1 40 40 1 1 F VB;P U1 80 40 1 1 F VB;P U2 40 10 1 1 F VB;P U3 10 40 1 1 F VB;"
     "T F 40 40 80 40 1 VB;T F 40 40 40 10 1 VB;T F 40 40 10 40 1 VB",
     PART, 0.0138, 0.033, 0.0},
    {"current: an opening in a pour", CP_OBL_CURRENT_COPPER_WIDTH, "S:=VB V:J1.1 V:U1.1",
     "P J1 10 10 1 1 F VB;P U1 40 10 1 1 F VB;H VB F 9 8 41 12 24 9 26 11",
     VALUE, 1.0, 1.0, 0.005},
    {"current: two traces beside each other at a joint", CP_OBL_CURRENT_COPPER_WIDTH, "S:=VB V:J1.1 V:U1.1",
     "P J1 10 10 1 1 F VB;P U1 40 10 1 1 F VB;T F 10 10 25 10 0.5 VB;"
     "T F 25 10.3 40 10.3 0.5 VB",
     VALUE, 0.5, 0.5, 0.005},
    {"current: a via outside of the second pour", CP_OBL_CURRENT_VIA_COUNT, "S:=VB V:J1.1 V:U1.1",
     "P J1 10 10 1 1 F VB;P U1 40 10 1 1 B VB;Z VB F 9 5 22 15;Z VB B 18 5 41 15;"
     "V V1 20 8 VB;V V2 20 10 VB;V V3 12 12 VB",
     VALUE, 2.0, 2.0, 0.0011},
    {"current: a narrow trace on a wide trace", CP_OBL_CURRENT_COPPER_WIDTH, "S:=VB V:J1.1 V:U1.1",
     "P J1 10 10 1 1 F VB;P U1 40 10 1 1 F VB;T F 10 10 40 10 0.8 VB;"
     "T F 10 10 40 10 0.2 VB",
     VALUE, 0.8, 0.8, 0.005},
    /* heat */
    {"heat: four vias in the pad", CP_OBL_HEAT_PAD_VIAS, "S:U1.1",
     "P U1 30 30 3 3 F GND;V V1 29.5 29.5 GND;V V2 30.5 29.5 GND;V V3 29.5 30.5 GND;"
     "V V4 30.5 30.5 GND;Z GND 1 1 1 99 79",
     VALUE, 4.0, 4.0, 0.0011},
    {"heat: one via beside the pad", CP_OBL_HEAT_PAD_VIAS, "S:U1.1",
     "P U1 30 30 3 3 F GND;V V1 29.5 29.5 GND;V V2 30.5 29.5 GND;V V3 29.5 30.5 GND;"
     "V V4 30.5 30.5 GND;V V5 33 30 GND;T F 30 30 33 30 1 GND;Z GND 1 1 1 99 79",
     VALUE, 4.0, 4.0, 0.0011},
    {"heat: vias without a plane", CP_OBL_HEAT_PAD_VIAS, "S:U1.1",
     "P U1 30 30 3 3 F GND;V V1 29.5 29.5 GND;V V2 30.5 29.5 GND;V V3 29.5 30.5 GND;"
     "V V4 30.5 30.5 GND",
     VALUE, 0.0, 0.0, 0.0011},
    {"heat: the area of the plane", CP_OBL_HEAT_PLANE_CONTACT, "S:U1.1",
     "P U1 30 30 3 3 F GND;V V1 29.5 29.5 GND;V V2 30.5 29.5 GND;V V3 29.5 30.5 GND;"
     "V V4 30.5 30.5 GND;Z GND 1 1 1 99 79",
     VALUE, 7644.0, 7644.0, 1.0},
    {"heat: a plane behind a neck", CP_OBL_HEAT_PLANE_CONTACT, "S:U1.1",
     "P U1 30 30 3 3 F GND;V V1 29.5 29.5 GND;V V2 30.5 29.5 GND;V V3 29.5 30.5 GND;"
     "V V4 30.5 30.5 GND;"
     "X (zone (net 'GND') (layer 'In1.Cu') (uuid neck) (hatch edge 0.5) (connect_pads yes "
     "(clearance 0.2)) (min_thickness 0.2) (fill yes) (polygon (pts (xy 20 20) (xy 90 20) "
     "(xy 90 40) (xy 20 40))) (filled_polygon (layer 'In1.Cu') (pts (xy 20 20) (xy 40 20) "
     "(xy 40 29.5) (xy 50 29.5) (xy 50 20) (xy 90 20) (xy 90 40) (xy 50 40) (xy 50 30.5) "
     "(xy 40 30.5) (xy 40 40) (xy 20 40))))",
     VALUE, 400.0, 400.0, 3.0},
    {"heat: a pour around the pad", CP_OBL_HEAT_COPPER_AREA, "S:U1.1",
     "P U1 30 30 3 3 F GND;Z GND F 25 25 35 35",
     VALUE, 100.0, 100.0, 0.1},
    {"heat: a pad alone", CP_OBL_HEAT_COPPER_AREA, "S:U1.1",
     "P U1 30 30 3 3 F GND",
     VALUE, 9.0, 9.0, 0.01},
    {"heat: a trace is narrower than the pad", CP_OBL_HEAT_COPPER_AREA, "S:U1.1",
     "P U1 30 30 3 3 F GND;T F 30 30 60 30 1 GND;Z GND F 55 25 75 35",
     VALUE, 9.0, 9.0, 2.0},
    {"heat: two parts", CP_OBL_HEAT_SENSITIVE_DISTANCE, "S:U1 A:C1",
     "2 U1 x 10 10 0 A B;2 C1 100u 20 10 0 C D",
     VALUE, 7.0, 7.0, 0.01},
    {"heat: a part that is turned", CP_OBL_HEAT_SENSITIVE_DISTANCE, "S:U1 A:C1",
     "2 U1 x 10 10 0 A B;2 C1 100u 20 10 90 C D",
     VALUE, 7.75, 7.75, 0.01},
    {"heat: a plane with an opening", CP_OBL_HEAT_PLANE_CONTACT, "S:U1.1",
     "P U1 30 30 3 3 F GND;V V1 29.5 29.5 GND;V V2 30.5 29.5 GND;V V3 29.5 30.5 GND;"
     "V V4 30.5 30.5 GND;H GND 1 1 1 99 79 50 50 60 60",
     VALUE, 7544.0, 7544.0, 1.0},
    {"heat: a sensitive part on the other side", CP_OBL_HEAT_SENSITIVE_DISTANCE, "S:U1 A:C1",
     "C U1 10 10 F 0 1 2 mm;C C1 20 10 B 0 1 2 mm",
     VALUE, 6.0, 6.0, 0.01},
    {"heat: vias in an opening of the plane", CP_OBL_HEAT_PAD_VIAS, "S:U1.1",
     "P U1 30 30 3 3 F GND;V V1 29.5 29.5 GND;V V2 30.5 29.5 GND;V V3 29.5 30.5 GND;"
     "V V4 30.5 30.5 GND;H GND 1 1 1 99 79 28 28 32 32",
     VALUE, 0.0, 0.0, 0.0011},
    {"heat: the contact of vias in an opening", CP_OBL_HEAT_PLANE_CONTACT, "S:U1.1",
     "P U1 30 30 3 3 F GND;V V1 29.5 29.5 GND;V V2 30.5 29.5 GND;V V3 29.5 30.5 GND;"
     "V V4 30.5 30.5 GND;H GND 1 1 1 99 79 28 28 32 32;Z GND 2 1 1 41 41",
     VALUE, 1600.0, 1600.0, 1.0},
    /* protection */
    {"protection: the distance to the connector", CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D1.2 V:J1.2",
     "2 J1 In 10 10 0 GND A;2 D1 TVS 20 10.8 90 GND A;P U1 40 10 1 1 F A;"
     "T F 10.8 10 40 10 0.3 A",
     VALUE, 8.4, 8.4, 0.1},
    {"protection: the protection part after the chip", CP_OBL_PROTECTION_SIDE_BRANCH, "S:D1.2 V:J1.2",
     "2 J1 In 10 10 0 GND A;U U1 20 10 A;2 D1 TVS 40 10.8 90 GND A;T F 10.8 10 40 10 0.3 A",
     VALUE, 19.5, 19.5, 0.7},
    {"protection: the protection part on the line", CP_OBL_PROTECTION_SIDE_BRANCH, "S:D1.2 V:J1.2",
     "2 J1 In 10 10 0 GND A;2 D1 TVS 20 10.8 90 GND A;U U1 40 10 A;T F 10.8 10 40 10 0.3 A",
     VALUE, 0.0, 0.0, 0.05},
    {"protection: a way around the protection part", CP_OBL_PROTECTION_PATH_ORDER, "S:D1.2 V:J1.2",
     "2 J1 In 10 10 0 GND A;2 D1 TVS 20 10.8 90 GND A;U U1 40 10 A;"
     "T F 10.8 10 20 10 0.3 A;T F 10.8 10 10.8 5 0.3 A;T F 10.8 5 40 5 0.3 A;"
     "T F 40 5 40 10 0.3 A",
     VALUE, 0.0, 0.0, 0.0011},
    {"protection: the branch of the way around", CP_OBL_PROTECTION_SIDE_BRANCH, "S:D1.2 V:J1.2",
     "2 J1 In 10 10 0 GND A;2 D1 TVS 20 10.8 90 GND A;U U1 40 10 A;"
     "T F 10.8 10 20 10 0.3 A;T F 10.8 10 10.8 5 0.3 A;T F 10.8 5 40 5 0.3 A;"
     "T F 40 5 40 10 0.3 A",
     VALUE, 9.2, 9.2, 0.9},
    {"protection: the ground via of the protection part", CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, "S:D1.1 R:=GND",
     "2 J1 In 10 10 0 GND A;2 D1 TVS 20 10.8 90 GND A;P U1 40 10 1 1 F A;"
     "T F 10.8 10 40 10 0.3 A;T F 20 11.6 20 15 0.5 GND;V V1 20 15 GND;Z GND 1 1 1 99 79",
     VALUE, 2.7, 2.7, 0.05},
    {"protection: a ground via of another part", CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, "S:D1.1 R:=GND",
     "2 J1 In 10 10 0 GND A;2 D1 TVS 20 10.8 90 GND A;P U1 40 10 1 1 F A;"
     "T F 10.8 10 40 10 0.3 A;T F 20 11.6 20 15 0.5 GND;V V1 20 15 GND;"
     "P U2 21 15 1 1 F GND;T F 20 15 21 15 0.5 GND;Z GND 1 1 1 99 79",
     VALUE, 2.7, 2.7, 0.05},
    {"protection: a narrow ground trace", CP_OBL_PROTECTION_TRACE_WIDTH, "S:D1.2 V:J1.2 R:=GND",
     "2 J1 In 10 10 0 GND A;2 D1 TVS 20 10.8 90 GND A;P U1 40 10 1 1 F A;"
     "T F 10.8 10 40 10 0.3 A;T F 20 11.6 20 15 0.15 GND;V V1 20 15 GND;Z GND 1 1 1 99 79",
     VALUE, 0.15, 0.15, 0.005},
    {"protection: a narrow line", CP_OBL_PROTECTION_TRACE_WIDTH, "S:D1.2 V:J1.2 R:=GND",
     "2 J1 In 10 10 0 GND A;2 D1 TVS 20 10.8 90 GND A;P U1 40 10 1 1 F A;"
     "T F 10.8 10 40 10 0.3 A;T F 20 11.6 20 15 0.5 GND;V V1 20 15 GND;Z GND 1 1 1 99 79",
     VALUE, 0.3, 0.3, 0.005},
    {"protection: copper in the area of a filter", CP_OBL_PROTECTION_FILTER_COUPLING, "S:L1.1 V:L1.2",
     "2 L1 x 50 40 0 A B;Z GND 1 1 1 99 79",
     VALUE, 1.0, 1.0, 0.0011},
    {"protection: no copper in the area of a filter", CP_OBL_PROTECTION_FILTER_COUPLING, "S:L1.1 V:L1.2",
     "2 L1 x 50 40 0 A B;H GND 1 1 1 99 79 40 30 60 50",
     VALUE, 0.0, 0.0, 0.0011},
    {"protection: a ground via in the pad", CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, "S:D1.1 R:=GND",
     "2 J1 In 10 10 0 GND A;2 D1 TVS 20 10.8 90 GND A;P U1 40 10 1 1 F A;"
     "T F 10.8 10 40 10 0.3 A;V V1 20 11.6 GND;Z GND 1 1 1 99 79",
     VALUE, 0.0, 0.0, 0.0011},
    {"protection: a ground via in an opening of the plane", CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, "S:D1.1 R:=GND",
     "2 J1 In 10 10 0 GND A;2 D1 TVS 20 10.8 90 GND A;P U1 40 10 1 1 F A;"
     "T F 10.8 10 40 10 0.3 A;T F 20 11.6 20 20 0.5 GND;V V1 20 15 GND;V V2 20 20 GND;"
     "H GND 1 1 1 99 79 19 14 21 16",
     VALUE, 7.7, 7.7, 0.05},
    {"protection: a narrow line on a wide line", CP_OBL_PROTECTION_TRACE_WIDTH, "S:D1.2 V:J1.2 R:=GND",
     "2 J1 In 10 10 0 GND A;2 D1 TVS 20 10.8 90 GND A;P U1 40 10 1 1 F A;"
     "T F 10.8 10 40 10 0.3 A;T F 10.8 10 40 10 0.1 A;T F 20 11.6 20 15 0.5 GND;"
     "V V1 20 15 GND;Z GND 1 1 1 99 79",
     VALUE, 0.3, 0.3, 0.005},
    {"protection: a line with tracks that cross", CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D1.2 V:J1.2",
     "2 J1 In 10 10 0 GND A;2 D1 TVS 20 20.8 90 GND A;U U1 40 12 A;"
     "T F 10.8 10 10.8 14 0.3 A;T F 9 12 40 12 0.3 A;T F 20 11 20 20 0.3 A",
     VALUE, 18.0, 18.0, 1.3},
    /* isolation */
    {"isolation: two pads", CP_OBL_ISOLATION_CLEARANCE, "S:U1 R:=GND R:=GND_ISO",
     "I",
     VALUE, 7.0, 7.0, 0.005},
    {"isolation: a trace on the bottom", CP_OBL_ISOLATION_CLEARANCE, "S:U1 R:=GND R:=GND_ISO",
     "I;T B 50 30 50 50 0.2 GND_ISO",
     VALUE, 3.4, 3.4, 0.005},
    {"isolation: a plane on two inner layers", CP_OBL_ISOLATION_CLEARANCE, "S:U1 R:=GND R:=GND_ISO",
     "I;Z GND 1 1 1 48 79;Z GND_ISO 2 52 1 99 79",
     VALUE, 4.0, 4.0, 0.005},
    {"isolation: planes that overlap", CP_OBL_ISOLATION_CLEARANCE, "S:U1 R:=GND R:=GND_ISO",
     "I;Z GND 1 1 1 51 79;Z GND_ISO 2 50 1 99 79",
     VALUE, 0.0, 0.0, 0.0011},
    {"isolation: a net of a part of one side", CP_OBL_ISOLATION_CLEARANCE, "S:U1 R:=GND R:=GND_ISO",
     "I;2 R9 1k 40 60 0 GND NX;T F 40.8 60 51 60 0.2 NX;P U5 51 60 0.5 0.5 F NX;"
     "P U6 55 60 1 1 F GND_ISO",
     VALUE, 3.25, 3.25, 0.005},
    {"isolation: the surface between the pads", CP_OBL_ISOLATION_CREEPAGE, "S:U1 R:=GND R:=GND_ISO",
     "I",
     VALUE, 7.0, 7.0, 0.005},
    {"isolation: a slot without a groove width", CP_OBL_ISOLATION_CREEPAGE, "S:U1 R:=GND R:=GND_ISO",
     "I;E 49.5 35 50.5 45",
     IS_OPEN, 0.0, 0.0, 0.0},
    {"isolation: nothing between the sides", CP_OBL_ISOLATION_BRIDGES, "S:U1 R:=GND R:=GND_ISO",
     "I",
     VALUE, 0.0, 0.0, 0.0011},
    {"isolation: a loose trace between the sides", CP_OBL_ISOLATION_BRIDGES, "S:U1 R:=GND R:=GND_ISO",
     "I;T F 48 40 52 40 0.5 X1",
     VALUE, 1.0, 1.0, 0.0011},
    {"isolation: two loose traces", CP_OBL_ISOLATION_BRIDGES, "S:U1 R:=GND R:=GND_ISO",
     "I;T F 48 39.5 52 39.5 0.3 X1;T F 48 41 52 41 0.3 X2",
     VALUE, 2.0, 2.0, 0.0011},
    {"isolation: a loose pour on an inner layer", CP_OBL_ISOLATION_BRIDGES, "S:U1 R:=GND R:=GND_ISO",
     "I;Z X1 1 48 30 52 50",
     VALUE, 1.0, 1.0, 0.0011},
    {"isolation: a loose trace behind one side", CP_OBL_ISOLATION_BRIDGES, "S:U1 R:=GND R:=GND_ISO",
     "I;T F 10 40 20 40 0.5 X1",
     VALUE, 0.0, 0.0, 0.0011},
    {"isolation: a diagonal distance", CP_OBL_ISOLATION_CLEARANCE, "S:U1 R:=GND R:=GND_ISO",
     "I;P A1 48 44 1 1 F GND;P B1 51 48 1 1 F GND_ISO",
     VALUE, 3.6056, 3.6056, 0.005},
    {"isolation: the surface around a corner", CP_OBL_ISOLATION_CREEPAGE, "S:U1 R:=GND R:=GND_ISO",
     "I;P A1 48 44 1 1 F GND;P B1 51 48 1 1 F GND_ISO",
     VALUE, 3.6056, 3.6056, 0.005},
    {"isolation: a pad that is turned", CP_OBL_ISOLATION_CLEARANCE, "S:U1 R:=GND R:=GND_ISO",
     "I;P A1 48 60 1 1 F GND;"
     "X (footprint 'T:P' (layer 'F.Cu') (uuid B1) (at 51 60 45) (property 'Reference' 'B1' "
     "(at 0 0) (layer 'F.SilkS')) (pad '1' smd rect (at 0 0 45) (size 1 1) (layers 'F.Cu' "
     "'F.Mask') (net 'GND_ISO') (uuid B1_1)))",
     VALUE, 1.7929, 1.7929, 0.005},
    {"isolation: a loose round pad between the sides", CP_OBL_ISOLATION_BRIDGES, "S:U1 R:=GND R:=GND_ISO",
     "I;"
     "X (footprint 'T:P' (layer 'F.Cu') (uuid B1) (at 50 40) (property 'Reference' 'B1' "
     "(at 0 0) (layer 'F.SilkS')) (pad '1' smd circle (at 0 0) (size 3 3) (layers 'F.Cu' "
     "'F.Mask') (net 'X1') (uuid B1_1)))",
     VALUE, 1.0, 1.0, 0.0011},
    /* sense */
    {"sense: both lines start on the pads", CP_OBL_SENSE_OFF_PAD_STARTS, "S:R1.1 S:R1.2 V:U1.1 V:U2.1",
     "2 R1 10m 50 40 0 A B;T F 40 40 49.2 40 1 A;T F 50.8 40 60 40 1 B;P J1 40 40 1 1 F A;"
     "P J2 60 40 1 1 F B;P U1 49.2 30 0.5 0.5 F A;P U2 50.8 30 0.5 0.5 F B;"
     "T F 49.2 40 49.2 30 0.2 A;T F 50.8 40 50.8 30 0.2 B",
     VALUE, 0.0, 0.0, 0.0011},
    {"sense: one line starts on the load trace", CP_OBL_SENSE_OFF_PAD_STARTS, "S:R1.1 S:R1.2 V:U1.1 V:U2.1",
     "2 R1 10m 50 40 0 A B;T F 40 40 49.2 40 1 A;T F 50.8 40 60 40 1 B;P J1 40 40 1 1 F A;"
     "P J2 60 40 1 1 F B;P U1 45 30 0.5 0.5 F A;P U2 50.8 30 0.5 0.5 F B;"
     "T F 45 40 45 30 0.2 A;T F 50.8 40 50.8 30 0.2 B",
     VALUE, 1.0, 1.0, 0.0011},
    {"sense: both lines start on the load traces", CP_OBL_SENSE_OFF_PAD_STARTS, "S:R1.1 S:R1.2 V:U1.1 V:U2.1",
     "2 R1 10m 50 40 0 A B;T F 40 40 49.2 40 1 A;T F 50.8 40 60 40 1 B;P J1 40 40 1 1 F A;"
     "P J2 60 40 1 1 F B;P U1 45 30 0.5 0.5 F A;P U2 55 30 0.5 0.5 F B;"
     "T F 45 40 45 30 0.2 A;T F 55 40 55 30 0.2 B",
     VALUE, 2.0, 2.0, 0.0011},
    {"sense: the lines are far from each other", CP_OBL_SENSE_UNPAIRED_LENGTH, "S:R1.1 S:R1.2 V:U1.1 V:U2.1",
     "2 R1 10m 50 40 0 A B;T F 40 40 49.2 40 1 A;T F 50.8 40 60 40 1 B;P J1 40 40 1 1 F A;"
     "P J2 60 40 1 1 F B;P U1 49.2 30 0.5 0.5 F A;P U2 50.8 30 0.5 0.5 F B;"
     "T F 49.2 40 49.2 30 0.2 A;T F 50.8 40 50.8 30 0.2 B",
     VALUE, 9.3, 9.3, 0.01},
    {"sense: the lines are side by side", CP_OBL_SENSE_UNPAIRED_LENGTH, "S:R1.1 S:R1.2 V:U1.1 V:U2.1",
     "2 R1 10m 50 40 0 A B;T F 40 40 49.2 40 1 A;T F 50.8 40 60 40 1 B;P J1 40 40 1 1 F A;"
     "P J2 60 40 1 1 F B;P U1 49.8 20 0.25 0.5 F A;P U2 50.2 20 0.25 0.5 F B;"
     "T F 49.2 40 49.8 38 0.2 A;T F 50.8 40 50.2 38 0.2 B;T F 49.8 38 49.8 20 0.2 A;"
     "T F 50.2 38 50.2 20 0.2 B",
     VALUE, 2.1, 2.1, 0.6},
    {"sense: nothing between the lines", CP_OBL_SENSE_PARTS_BETWEEN, "S:R1.1 S:R1.2 V:U1.1 V:U2.1",
     "2 R1 10m 50 40 0 A B;T F 40 40 49.2 40 1 A;T F 50.8 40 60 40 1 B;P J1 40 40 1 1 F A;"
     "P J2 60 40 1 1 F B;P U1 49.2 30 0.5 0.5 F A;P U2 50.8 30 0.5 0.5 F B;"
     "T F 49.2 40 49.2 30 0.2 A;T F 50.8 40 50.8 30 0.2 B",
     VALUE, 0.0, 0.0, 0.0011},
    {"sense: a pad between the lines", CP_OBL_SENSE_PARTS_BETWEEN, "S:R1.1 S:R1.2 V:U1.1 V:U2.1",
     "2 R1 10m 50 40 0 A B;T F 40 40 49.2 40 1 A;T F 50.8 40 60 40 1 B;P J1 40 40 1 1 F A;"
     "P J2 60 40 1 1 F B;P U1 49.2 30 0.5 0.5 F A;P U2 50.8 30 0.5 0.5 F B;"
     "T F 49.2 40 49.2 30 0.2 A;T F 50.8 40 50.8 30 0.2 B;P U5 50 35 0.5 0.5 F C",
     VALUE, 1.0, 1.0, 0.0011},
    {"sense: a via and a trace between the lines", CP_OBL_SENSE_PARTS_BETWEEN, "S:R1.1 S:R1.2 V:U1.1 V:U2.1",
     "2 R1 10m 50 40 0 A B;T F 40 40 49.2 40 1 A;T F 50.8 40 60 40 1 B;P J1 40 40 1 1 F A;"
     "P J2 60 40 1 1 F B;P U1 48 30 0.5 0.5 F A;P U2 52 30 0.5 0.5 F B;"
     "T F 49.2 40 48 30 0.2 A;T F 50.8 40 52 30 0.2 B;V V1 50 33 C;T F 50 33 50 32 0.2 C",
     VALUE, 2.0, 2.0, 0.0011},
    {"sense: copper on another layer", CP_OBL_SENSE_PARTS_BETWEEN, "S:R1.1 S:R1.2 V:U1.1 V:U2.1",
     "2 R1 10m 50 40 0 A B;T F 40 40 49.2 40 1 A;T F 50.8 40 60 40 1 B;P J1 40 40 1 1 F A;"
     "P J2 60 40 1 1 F B;P U1 49.2 30 0.5 0.5 F A;P U2 50.8 30 0.5 0.5 F B;"
     "T F 49.2 40 49.2 30 0.2 A;T F 50.8 40 50.8 30 0.2 B;P U5 50 35 0.5 0.5 B C",
     VALUE, 0.0, 0.0, 0.0011},
    {"sense: a line that is not routed", CP_OBL_SENSE_UNPAIRED_LENGTH, "S:R1.1 S:R1.2 V:U1.1 V:U2.1",
     "2 R1 10m 50 40 0 A B;T F 40 40 49.2 40 1 A;T F 50.8 40 60 40 1 B;P J1 40 40 1 1 F A;"
     "P J2 60 40 1 1 F B;P U1 49.2 30 0.5 0.5 F A;P U2 50.8 30 0.5 0.5 F B;"
     "T F 49.2 40 49.2 33 0.2 A;T F 50.8 40 50.8 30 0.2 B",
     IS_OPEN, 0.0, 0.0, 0.0},
    {"sense: lines that start in vias of the pads", CP_OBL_SENSE_OFF_PAD_STARTS, "S:R1.1 S:R1.2 V:U1.1 V:U2.1",
     "2 R1 10m 50 40 0 A B;T F 40 40 49.2 40 1 A;T F 50.8 40 60 40 1 B;P J1 40 40 1 1 F A;"
     "P J2 60 40 1 1 F B;V V1 49.2 40 A;V V2 50.8 40 B;P U1 49.2 30 0.5 0.5 B A;"
     "P U2 50.8 30 0.5 0.5 B B;T B 49.2 40 49.2 30 0.2 A;T B 50.8 40 50.8 30 0.2 B",
     VALUE, 0.0, 0.0, 0.0011},
    {"sense: a pour between the lines", CP_OBL_SENSE_PARTS_BETWEEN, "S:R1.1 S:R1.2 V:U1.1 V:U2.1",
     "2 R1 10m 50 40 0 A B;T F 40 40 49.2 40 1 A;T F 50.8 40 60 40 1 B;P J1 40 40 1 1 F A;"
     "P J2 60 40 1 1 F B;P U1 49.2 30 0.5 0.5 F A;P U2 50.8 30 0.5 0.5 F B;"
     "T F 49.2 40 49.2 30 0.2 A;T F 50.8 40 50.8 30 0.2 B;Z C F 49.7 32 50.3 36",
     VALUE, 1.0, 1.0, 0.0011},
    {"sense: a narrow trace on one line", CP_OBL_SENSE_UNPAIRED_LENGTH, "S:R1.1 S:R1.2 V:U1.1 V:U2.1",
     "2 R1 10m 50 40 0 A B;T F 40 40 49.2 40 1 A;T F 50.8 40 60 40 1 B;P J1 40 40 1 1 F A;"
     "P J2 60 40 1 1 F B;P U1 49.8 20 0.25 0.5 F A;P U2 50.2 20 0.25 0.5 F B;"
     "T F 49.2 40 49.8 38 0.2 A;T F 50.8 40 50.2 38 0.2 B;T F 49.8 38 49.8 20 0.2 A;"
     "T F 50.2 38 50.2 20 0.2 B;T F 49.8 36 49.8 22 0.1 A",
     VALUE, 2.1, 2.1, 0.6},
    {"sense: a line with tracks that cross", CP_OBL_SENSE_UNPAIRED_LENGTH, "S:R1.1 S:R1.2 V:U1.1 V:U2.1",
     "2 R1 10m 50 40 0 A B;T F 40 40 49.2 40 1 A;T F 50.8 40 60 40 1 B;P J1 40 40 1 1 F A;"
     "P J2 60 40 1 1 F B;P U1 40 30 0.5 0.5 F A;P U2 50.8 20 0.5 0.5 F B;"
     "T F 49.2 40 49.2 28 0.2 A;T F 40 30 50 30 0.2 A;T F 50.8 40 50.8 20 0.2 B",
     VALUE, 18.3, 18.3, 1.2},
    /* mechanics */
    {"mechanics: the highest part", CP_OBL_MECHANICS_HEIGHT, "S:#area",
     "A F;C U1 40 40 F 0 1 1.2 mm;C U2 35 35 F 0 1 3.5 mm;C U3 70 40 F 0 1 9 mm",
     VALUE, 3.5, 3.5, 0.0011},
    {"mechanics: a height without a unit", CP_OBL_MECHANICS_HEIGHT, "S:#area",
     "A F;C U1 40 40 F 0 1 1.2",
     VALUE, 1.2, 1.2, 0.0011},
    {"mechanics: a part with its corner in the area", CP_OBL_MECHANICS_HEIGHT, "S:#area",
     "A F;C U1 51.5 40 F 0 1 2 mm",
     VALUE, 2.0, 2.0, 0.0011},
    {"mechanics: a part on the other side", CP_OBL_MECHANICS_HEIGHT, "S:#area",
     "A F;C U1 40 40 B 0 1 2 mm",
     VALUE, 0.0, 0.0, 0.0011},
    {"mechanics: a part without a height", CP_OBL_MECHANICS_HEIGHT, "S:#area",
     "A F;2 R1 1k 40 40 0 A B",
     IS_OPEN, 0.0, 0.0, 0.0},
    {"mechanics: two parts that overlap", CP_OBL_MECHANICS_COURTYARD_OVERLAPS, "",
     "2 R1 1k 10 10 0 A B;2 R2 1k 12 10 0 C D",
     VALUE, 1.0, 1.0, 0.0011},
    {"mechanics: parts on two sides", CP_OBL_MECHANICS_COURTYARD_OVERLAPS, "",
     "C U1 40 40 F 0 1 2 mm;C U2 40 40 B 0 1 2 mm",
     VALUE, 0.0, 0.0, 0.0011},
    {"mechanics: three parts that overlap", CP_OBL_MECHANICS_COURTYARD_OVERLAPS, "",
     "2 R1 1k 10 10 0 A B;2 R2 1k 11 10 0 C D;2 R3 1k 12 10 0 E F",
     VALUE, 3.0, 3.0, 0.0011},
    {"mechanics: a diode without a mark", CP_OBL_MECHANICS_POLARITY, "S:D1",
     "2 D1 x 10 10 0 A B",
     VALUE, 1.0, 1.0, 0.0011},
    {"mechanics: a node with a pad", CP_OBL_MECHANICS_TEST_ACCESS, "S:=NODE",
     "P TP1 10 10 1 1 F NODE",
     VALUE, 0.0, 0.0, 0.0011},
    {"mechanics: a node with a part above its pad", CP_OBL_MECHANICS_TEST_ACCESS, "S:=NODE",
     "P TP1 10 10 1 1 F NODE;C U1 10 10 F 1.5 0.5 2 mm",
     VALUE, 1.0, 1.0, 0.0011},
    {"mechanics: a part beside its place", CP_OBL_MECHANICS_LOCK_OFFSET, "S:J1",
     "P J1 16.25 24.03 1 1 F A",
     VALUE, 0.03, 0.03, 0.0011},
    {"mechanics: courtyards that touch", CP_OBL_MECHANICS_COURTYARD_OVERLAPS, "",
     "2 R1 1k 10 10 0 A B;2 R2 1k 13 10 0 C D",
     VALUE, 0.0, 0.0, 0.0011},
    {"mechanics: a part inside a large part", CP_OBL_MECHANICS_COURTYARD_OVERLAPS, "",
     "C U1 40 40 F 1.5 0.5 2 mm;2 R1 1k 40 40 0 A B",
     VALUE, 1.0, 1.0, 0.0011},
    {"mechanics: an area on the bottom", CP_OBL_MECHANICS_HEIGHT, "S:#area",
     "A B;C U1 40 40 F 0 1 5 mm;C U2 35 35 B 0 1 2 mm",
     VALUE, 2.0, 2.0, 0.0011},
    /* general */
    {"general: a trace with a corner", CP_OBL_GENERAL_TRACE_LENGTH, "S:=A",
     "P U1 10 10 1 1 F A;P U2 30 20 1 1 F A;T F 10 10 30 10 0.2 A;T F 30 10 30 20 0.2 A",
     VALUE, 30.0, 30.0, 0.02},
    {"general: a trace with a branch", CP_OBL_GENERAL_TRACE_LENGTH, "S:=A",
     "P U1 10 10 1 1 F A;P U2 30 10 1 1 F A;P U3 20 20 1 1 F A;T F 10 10 30 10 0.2 A;"
     "T F 20 10 20 20 0.2 A",
     VALUE, 30.0, 30.0, 0.02},
    {"general: a net without a trace", CP_OBL_GENERAL_TRACE_LENGTH, "S:=A",
     "P U1 10 10 1 1 F A;P U2 30 10 1 1 F A",
     IS_OPEN, 0.0, 0.0, 0.0},
    {"general: three vias", CP_OBL_GENERAL_VIA_COUNT, "S:=A",
     "P U1 10 10 1 1 F A;P U2 40 10 1 1 B A;T F 10 10 20 10 0.2 A;V V1 20 10 A;"
     "T B 20 10 25 10 0.2 A;V V2 25 10 A;T F 25 10 30 10 0.2 A;V V3 30 10 A;"
     "T B 30 10 40 10 0.2 A",
     VALUE, 3.0, 3.0, 0.0011},
    {"general: no via", CP_OBL_GENERAL_VIA_COUNT, "S:=A",
     "P U1 10 10 1 1 F A;P U2 30 10 1 1 F A;T F 10 10 30 10 0.2 A",
     VALUE, 0.0, 0.0, 0.0011},
    {"general: two parts", CP_OBL_GENERAL_DISTANCE, "S:U1 A:U2",
     "P U1 10 10 1 1 F A;P U2 30 10 1 1 F B",
     VALUE, 19.0, 19.0, 0.0011},
    {"general: a part and two others", CP_OBL_GENERAL_DISTANCE, "S:U1 A:U2 A:U3",
     "P U1 10 10 1 1 F A;P U2 30 10 1 1 F B;P U3 10 30 2 2 B C",
     VALUE, 18.5, 19.0, 0.0011},
    {"general: a part and a net", CP_OBL_GENERAL_DISTANCE, "S:U1 A:=B",
     "P U1 10 10 1 1 F A;P U2 30 10 1 1 F B;T F 15 10 30 10 0.2 B",
     VALUE, 4.4, 4.4, 0.005},
    {"general: a pin of a part", CP_OBL_GENERAL_DISTANCE, "S:R1.2 A:U2",
     "2 R1 1k 10 10 0 A B;P U2 30 10 1 1 F C",
     VALUE, 18.3, 18.3, 0.0011},
    {"general: a part on the other side", CP_OBL_GENERAL_DISTANCE, "S:U1 A:U2",
     "P U1 10 10 1 1 F A;P U2 10 10 1 1 B B",
     VALUE, 0.0, 0.0, 0.0011},
    {"general: two corners", CP_OBL_GENERAL_DISTANCE, "S:U1 A:U2",
     "P U1 10 10 1 1 F A;P U2 20 20 1 1 F B",
     VALUE, 12.728, 12.728, 0.0011},
    {"general: the length of a diagonal trace", CP_OBL_GENERAL_TRACE_LENGTH, "S:=A",
     "P U1 10 10 1 1 F A;P U2 40 50 1 1 F A;T F 10 10 40 50 0.2 A",
     VALUE, 50.0, 50.0, 0.02},
};

/* ---- The board ------------------------------------------------------------------------------------- */

enum {
    WORDS = 12,
#if defined(MT_SANITIZER)
    ORDERS = 2
#else
    ORDERS = 3
#endif
};

typedef struct {
    char text[2000];
    char *words[WORDS];
    unsigned number; /* Of the zones, arcs and cutouts. */
} Item;

static double number_of(const Item *item, size_t word)
{
    return strtod(item->words[word], NULL);
}

static CpBoardPoint point_of(const Item *item, size_t word)
{
    const CpBoardPoint point = {(int32_t)lround(number_of(item, word) * MM),
                                (int32_t)lround(number_of(item, word + 1U) * MM)};
    return point;
}

static CpBoardBox box_of(const Item *item, size_t word)
{
    const CpBoardBox box = {point_of(item, word), point_of(item, word + 2U)};
    return box;
}

static const char *layer_of(const Item *item, size_t word)
{
    static const char *const names[] = {"F.Cu", "In1.Cu", "In2.Cu", "B.Cu"};
    static const char letters[] = "F12B"; /* One array: equal texts can have two addresses. */
    const char *const at = strchr(letters, item->words[word][0]);
    return at != NULL && *at != '\0' ? names[at - letters] : names[0];
}

/* Read the next item of the list into words. Return the text after it. */
static const char *read_item(const char *list, Item *item)
{
    size_t len = strcspn(list, ";");
    const char *next = list[len] == ';' ? &list[len + 1U] : &list[len];
    len = len < sizeof item->text ? len : sizeof item->text - 1U;
    for (size_t i = 0U; i < len; ++i) {
        item->text[i] = list[i];
        if (list[i] == '\'') {
            item->text[i] = '"';
        }
    }
    item->text[len] = '\0';
    size_t count = 0U;
    char *at = item->text;
    while (item->text[0] != 'X' && count < (size_t)WORDS && *at != '\0') {
        item->words[count] = at;
        count++;
        at += strcspn(at, " ");
        if (*at == ' ') {
            *at = '\0';
            at++;
        }
    }
    for (; count < (size_t)WORDS; ++count) {
        item->words[count] = at;
    }
    item->number++;
    return next;
}

static void add_pad(const Item *item)
{
    const char *const name = item->words[1];
    mt_add("(footprint \"T:P\" (layer \"%s\") (uuid %s) (at %s %s)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size %s %s) (layers \"%s\" \"%s.Mask\") (net \"%s\")"
           " (uuid %s_1)))\n", layer_of(item, 6U), name, item->words[2], item->words[3], name,
           item->words[4], item->words[5], layer_of(item, 6U), item->words[6], item->words[7], name);
}

static void add_chip(const Item *item)
{
    const char *const name = item->words[1];
    mt_add("(footprint \"T:U\" (layer \"F.Cu\") (uuid %s) (at %s %s)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\" \"F.Mask\") (net \"%s\") (uuid %s_1))\n"
           "(pad \"2\" smd rect (at 3 0) (size 1 1) (layers \"F.Cu\" \"F.Mask\") (uuid %s_2))\n"
           "(pad \"3\" smd rect (at 3 2) (size 1 1) (layers \"F.Cu\" \"F.Mask\") (uuid %s_3)))\n", name,
           item->words[2], item->words[3], name, item->words[4], name, name, name);
}

static void add_high_part(const Item *item)
{
    const char *const name = item->words[1];
    const char *const layer = item->words[4];
    mt_add("(footprint \"T:H\" (layer \"%s.Cu\") (uuid %s) (at %s %s)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"%s.SilkS\"))\n"
           "(property \"Height\" \"%s%s%s\" (at 0 0) (layer \"%s.Fab\"))\n"
           "(fp_rect (start -2 -2) (end 2 2) (stroke (width 0.05) (type solid)) (fill no)"
           " (layer \"%s.CrtYd\") (uuid %s_y))\n", layer, name, item->words[2], item->words[3], name, layer,
           item->words[7], item->words[8][0] != '\0' ? " " : "", item->words[8], layer, layer, name);
    mt_add("(pad \"1\" smd rect (at %s %s) (size %s %s) (layers \"%s.Cu\" \"%s.Mask\") (net \"N%s\")"
           " (uuid %s_1)))\n", item->words[5], item->words[5], item->words[6], item->words[6], layer, layer,
           name, name);
}

static void add_open_zone(const Item *item)
{
    const CpBoardBox box = box_of(item, 3U);
    mt_add("(zone (net \"%s\") (layer \"%s\") (uuid open%u) (hatch edge 0.5) (connect_pads"
           " (clearance 0.2)) (min_thickness 0.2) (fill (thermal_gap 0.3) (thermal_bridge_width 0.3))"
           " (polygon (pts (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f))))\n",
           item->words[1], layer_of(item, 2U), item->number, box.min.x / 1e6, box.min.y / 1e6,
           box.max.x / 1e6, box.min.y / 1e6, box.max.x / 1e6, box.max.y / 1e6, box.min.x / 1e6,
           box.max.y / 1e6);
}

/* The items that are not a part, a track or a zone. */
static void add_shape(const Item *item)
{
    if (item->text[0] == 'K') {
        const double x = number_of(item, 1U);
        mt_add("(gr_circle (center %s %s) (end %.6f %s) (stroke (width 0.1) (type solid)) (fill no)"
               " (layer \"Edge.Cuts\") (uuid cut%u))\n", item->words[1], item->words[2],
               x + number_of(item, 3U), item->words[2], item->number);
    } else if (item->text[0] == 'E') {
        mt_add("(gr_rect (start %s %s) (end %s %s) (stroke (width 0.1) (type solid)) (fill no)"
               " (layer \"Edge.Cuts\") (uuid cut%u))\n", item->words[1], item->words[2], item->words[3],
               item->words[4], item->number);
    } else if (item->text[0] == 'R') {
        mt_add("(arc (start %s %s) (mid %s %s) (end %s %s) (width %s) (layer \"F.Cu\") (net \"%s\")"
               " (uuid arc%u))\n", item->words[1], item->words[2], item->words[3], item->words[4],
               item->words[5], item->words[6], item->words[7], item->words[8], item->number);
    } else if (item->text[0] == 'I') {
        mt_add("(footprint \"T:O\" (layer \"F.Cu\") (uuid U1) (at 50 40)\n"
               "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" smd rect (at -5 0) (size 3 3) (layers \"F.Cu\") (net \"GND\") (uuid U1_1))\n"
               "(pad \"2\" smd rect (at 5 0) (size 3 3) (layers \"F.Cu\") (net \"GND_ISO\")"
               " (uuid U1_2)))\n");
    } else if (item->text[0] == 'A') {
        mt_add("(zone (net \"\") (layer \"%s\") (uuid area) (name \"Low\") (hatch edge 0.5) (connect_pads"
               " (clearance 0)) (min_thickness 0.25) (keepout (tracks allowed) (vias allowed) (pads allowed)"
               " (copperpour allowed) (footprints allowed)) (fill (thermal_gap 0.5)"
               " (thermal_bridge_width 0.5)) (polygon (pts (xy 30 30) (xy 50 30) (xy 50 50) (xy 30 50))))\n",
               layer_of(item, 1U));
    } else {
        CHECK(item->text[0] == 'X', "a known item");
        mt_add("%s\n", &item->text[1]);
    }
}

static void add_item(const Item *item)
{
    CpBoardBox box;
    switch (item->text[0]) {
    case '2':
        mt_two_pads(item->words[1], item->words[2], point_of(item, 3U), (int)number_of(item, 5U),
                    item->words[6], item->words[7]);
        break;
    case 'P':
        add_pad(item);
        break;
    case 'U':
        add_chip(item);
        break;
    case 'T':
        mt_track(layer_of(item, 1U), point_of(item, 2U), point_of(item, 4U),
                 (int32_t)lround(number_of(item, 6U) * MM), item->words[7]);
        break;
    case 'V':
        mt_via(item->words[1], point_of(item, 2U), item->words[4]);
        break;
    case 'Z':
        mt_plane(item->words[1], layer_of(item, 2U), box_of(item, 3U), NULL, 0U);
        break;
    case 'H':
        box = box_of(item, 7U);
        mt_plane(item->words[1], layer_of(item, 2U), box_of(item, 3U), &box, 1U);
        break;
    case 'O':
        add_open_zone(item);
        break;
    case 'C':
        add_high_part(item);
        break;
    default:
        add_shape(item);
        break;
    }
}

/* ---- The result ------------------------------------------------------------------------------------ */

/* The value is in the range of the row. */
static bool is_near(const Row *row, const CpOblMeasurement *value)
{
    const double scale = 1e-6;
    const double error = (double)value->error * scale + row->tolerance;
    return (bool)(value->has_value && !value->absent && (double)value->low * scale >= row->low - error
                  && (double)value->high * scale <= row->high + error);
}

static bool is_right(const Row *row, const CpOblResult *result)
{
    const CpOblMeasurement *value = &result->measured;
    const bool open = (bool)(result->state == CP_OBL_NOT_CHECKED && result->reason != CP_OBL_REASON_UNDECIDED);
    switch (row->want) {
    case IS_ABSENT:
        return (bool)(value->absent && result->state == CP_OBL_FAIL);
    case IS_NONE:
        return (bool)(value->none_found && result->state != CP_OBL_FAIL);
    case IS_OPEN:
        return (bool)(result->state == CP_OBL_NOT_CHECKED);
    case NOT_GOOD:
        return (bool)(result->state != CP_OBL_PASS);
    case PART:
        return (bool)(is_near(row, value) && result->state != CP_OBL_PASS);
    case VALUE:
    default:
        return (bool)(is_near(row, value) && !open);
    }
}

void test_measure_search(void)
{
    static Item item;
    int64_t first = 0;
    mt_board();
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; i += (size_t)MT_EACH) {
        const Row *row = &rows[i];
        /* The two pads of a voltage have another order in only each second file. */
        const uint32_t orders = row->rule == CP_OBL_CURRENT_VOLTAGE_DROP ? 3U * (uint32_t)ORDERS : (uint32_t)ORDERS;
        for (uint32_t order = 0U; order < orders; ++order) {
            mt_again();
            for (const char *at = row->board; *at != '\0';) {
                at = read_item(at, &item);
                add_item(&item);
            }
            if (order > 0U) {
                mt_shuffle((uint32_t)i + order);
            }
            CHECK(mt_open(), row->name);
            const uint32_t number = ma_add(ma_example(row->rule), row->objects, MA_LIMIT_WIDE);
            ma_flow(number);
            const CpOblResult *result = mt_judge_only(number);
            first = order == 0U ? result->measured.high : first;
            /* The unit of a voltage is 1 uV, and that of the other values is below their rounding. */
            const int64_t most = row->rule == CP_OBL_CURRENT_VOLTAGE_DROP ? 1 : 4 + llabs(first) / 100000000;
            const bool same = (bool)(llabs(result->measured.high - first) <= most);
            if (!same || !is_right(row, result)) {
                CHECK(false, row->name);
                printf("     %s, from %g to %g\n", cp_obl_rule(row->rule)->name, row->low, row->high);
                ma_print(number, row->objects);
            }
        }
    }
}
