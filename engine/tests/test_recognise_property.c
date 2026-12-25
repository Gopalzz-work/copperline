/* Property test for the recognition of transistor circuits.
 *
 * Usage: copperline-recognise-property-tests [--long] [--all]
 *
 * Each board is a known circuit with a package of two transistors or two diodes. The
 * packages have real pin names of the KiCad 10 symbol libraries. The test then changes one
 * connection, or it changes one pin name so that the name says less. It also gives nets
 * automatic names, such as "Net-(Q1-3)", and removes capacitors at random. The tables of
 * this file say which pins are one transistor or diode, so the check reads no such name.
 * The property: a match that is not marked as possible is a real circuit, and its loops
 * are closed: each pin of each capacitor, transistor, diode, resistor and IC is the next
 * one on the path of the current. A board without a change must have exactly the loops of
 * its table, thus a rule that always says "possible" also fails. The power path circuits
 * must have no certain match. Some boards have more capacitors at each supply, to three
 * ground nets, and a second run with the obligations of the first one. Each obligation of a
 * capacitor must then name the capacitor between the supply pin and a ground of its IC. Each
 * object of each obligation must be a proven object of its match, and a feedback net must have a
 * resistor to the output of its converter.
 *
 * The ordinary run has each circuit in each package that can have it: complete, with two
 * random sets of capacitors and net names, with more capacitors before and after a move, and
 * with other grounds in two runs. Of the boards with one changed net, name or pair of pins, it
 * takes one of SHARE. --long takes all of them and more random boards. Use it after a change
 * of a rule. The random numbers are the same in each run. --all prints each failure. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recognise_board.h"
#include "recognise_list.h"
#include "../src/layout_obligation.h"
#include "../src/recognise.h"

enum {
    PINS = 128,
    NETS = 32,
    TEXT = 16,
    BOARD_CAP = 16384,
    PRINTED = 40,
    LOOP_PINS = 16,
    LOOPS = 16,
    OWN = 9,            /* The number of the transistor or diode of a pattern. */
    RANDOM_BOARDS = 24, /* Of each circuit in each package. */
    PACKAGE_STEP = 2,   /* Each package has one of so many nets and names at its pins. */
    CHANGE_STEP = 6,    /* The same for the pins of the other parts. */
    SUPPLY_BOARDS = 3,  /* Boards of each circuit with more capacitors at each supply. */
    GROUND_BOARDS = 4,  /* Boards of each circuit with its pins on several grounds. */
    OUTPUTS = 256,
    SENSED = 9,         /* Kinds of boards with one more feedback pin. */
    MORE = 3,           /* More capacitors at one supply, at most. */
    SHARE = 12          /* The ordinary run takes one of so many boards with a change. */
};

/* A pin of a board. t is the transistor or diode and role its function: G, S, D or K, the
 * source for the driver, A or C, the cathode. A joined pin has two. */
typedef struct {
    char part[TEXT];
    char number[TEXT];
    char name[TEXT];
    char type[TEXT];
    char net[TEXT];
    char value[TEXT]; /* Of the part. */
    char role[2];
    int t[2];
} Pin;

typedef struct {
    char heads[PINS][64]; /* The line of the part before each pin, or empty. */
    Pin pins[PINS];
    size_t count;
    char nets[NETS][TEXT];  /* The nets with another name on the board, and this name. */
    char names[NETS][TEXT];
    size_t renamed;
} Circuit;

/* The pins of a package: number, name, and then transistor and role for each function.
 * A line with '|' starts another part. clear: the names show the transistors, so the
 * matches of an unchanged circuit are complete. */
typedef struct {
    const char *name;
    const char *pins;
    bool clear;
    const char *value; /* Of a diode package, or NULL for transistors. */
} Package;

static const Package packages[] = {
    {"two single transistors", "1 S 0S,2 G 0G,3 D 0D|1 S 1S,2 G 1G,3 D 1D", true, NULL},
    {"two transistors with a driver source", "1 D 0D,2 S 0S,3 DS 0K,4 G 0G|1 G 1G,2 KS 1K,3 S 1S,4 D 1D", true, NULL},
    {"two bipolar transistors", "1 G 0G,2 C 0D,3 E 0S|1 G 1G,2 C 1D,3 E 1S", true, NULL},
    {"PGA26E07BA", "1 D 0D,4 D 0D,5 S2 0S,7 S1 0K,8 G 0G,9 S2 0S|1 D 1D,4 D 1D,5 S2 1S,7 S1 1K,8 G 1G,9 S2 1S", true, NULL},
    {"FDS6890A", "1 S1 0S,2 G1 0G,3 S2 1S,4 G2 1G,5 D2 1D,6 D2 1D,7 D1 0D,8 D1 0D", true, NULL},
    {"IF3602", "1 S1 0S,2 D1 0D,3 G1 0G,5 S2 1S,6 D2 1D,7 G2 1G,9 CASE -,8 NC -", true, NULL},
    {"BSD235C", "1 SN 0S,2 GN 0G,6 DN 0D,3 DP 1D,4 SP 1S,5 GP 1G", true, NULL},
    {"DMG9926UDM", "1 D1 0D,2 S1/D2 0S1D,3 S2 1S,4 G2 1G,5 S1/D2 0S1D,6 G1 0G", true, NULL},
    {"IRFI4019H", "1 S2 1S,2 G2 1G,3 S1/D2 0S1D,4 G1 0G,5 D1 0D", true, NULL},
    {"DMN32D2LDF", "1 G1 0G,2 S 0S1S,3 G2 1G,4 D2 1D,5 D1 0D", true, NULL},
    {"IRF6802SD", "1 D 0D1D,2 G1 0G,3 S1 0S,1 D 0D1D,4 G2 1G,5 S2 1S", true, NULL},
    {"Q_Dual_NMOS_G1S2G2D2S1D1", "1 G 0G,5 S 0S,6 D 0D,2 S 1S,3 G 1G,4 D 1D", false, NULL},
    {"Q_Dual_NMOS_S1G1S2G2D2D2D1D1", "1 S 0S,2 G 0G,3 S 1S,4 G 1G,5 D 1D,6 D 1D,7 D 0D,8 D 0D", false, NULL},
    {"module with emitters and a thermistor", "1 C1 0D,2 G1 0G,3 E1/C2 0S1D,4 G2 1G,5 E2 1S,6 T1 -,7 T2 -", true, NULL},
    {"module with a joined name", "1 C1 0D,2 G1 0G,3 C2E1 0S1D,4 G2 1G,5 E2 1S", true, NULL},
    {"module with two driver sources", "1 C1 0D,2 G1 0G,3 KE1 0K,4 E1 0S,5 C2 1D,6 G2 1G,7 KE2 1K,8 E2 1S", true, NULL},
    {"module with one driver source", "1 C1 0D,2 G1 0G,3 E1/C2 0S1D,4 G2 1G,5 E2 1S,6 KE2 1K", true, NULL},
    {"module with words", "1 Drain1 0D,2 Gate1 0G,3 Source1 0S,4 Drain2 1D,5 Gate2 1G,6 Source2 1S", true, NULL},
    {"module with power names", "1 P 0D,2 G1 0G,3 OUT 0S1D,4 G2 1G,5 N 1S", false, NULL},
    {"module with one unknown driver source", "1 D1 0D,2 G1 0G,3 S1 0S,4 KS 1K,5 D2 1D,6 G2 1G,7 S2 1S", false, NULL},
    {"dual gate transistor", "1 D 0D,2 S 0S,3 G1 0G,4 G2 0G|1 S 1S,2 G 1G,3 D 1D", true, NULL},
    {"dual bipolar transistor", "1 B1 0G,5 E1 0S,6 C1 0D,2 E2 1S,3 B2 1G,4 C2 1D", false, NULL},
    {"MAT02", "1 C 0D,2 B 0G,3 E 0S,4 E 1S,5 B 1G,6 C 1D", false, NULL},
    {"packages without pin names", "1  0S,2  0G,3  0D|1  1S,2  1G,3  1D", false, NULL},
    {"two single diodes", "1 K 0C,2 A 0A|1 K 1C,2 A 1A", true, "SS34"},
    {"common cathode", "1 A1 0A,2 A2 1A,3 K 0C1C", true, "MBR"},
    {"common cathode, cathode first", "1 K 0C1C,2 A2 1A,3 A1 0A", true, "MBR"},
    {"common cathode, AAK without numbers", "1 A 0A,2 A 1A,3 K 0C1C", false, "MBR"},
    {"common cathode, AKA without numbers", "1 A 0A,2 K 0C1C,3 A 1A", false, "MBR"},
    {"common cathode without names", "1  0A,2  1A,3  0C1C", false, "MBR"},
    {"BAT54C", "1  0A,2  1A,3  0C1C", true, "BAT54C"},
    {"common anode", "1 K1 0C,2 K2 1C,3 A 0A1A", true, "MBR"},
    {"common anode, anode first", "1 A 0A1A,2 K1 0C,3 K2 1C", true, "MBR"},
    {"common anode, KKA without numbers", "1 K 0C,2 K 1C,3 A 0A1A", false, "MBR"},
    {"BAT54A", "1  0C,2  1C,3  0A1A", true, "BAT54A"},
    {"diodes in series", "1 A1 0A,2 K2 1C,3 K1/A2 0C1A", true, "MBR"},
    {"diodes in series, middle first", "1 K1/A2 0C1A,2 K2 1C,3 A1 0A", true, "MBR"},
    {"diodes in series without names", "1  0A,2  1C,3  0C1A", false, "MBR"},
    {"BAT54S", "1  0A,2  1C,3  0C1A", true, "BAT54S"},
    {"BAV99 with the names of its symbol", "1 K 0A,2 A 1C,3 K 0C1A", true, "BAV99"},
    {"separate diodes", "1 A1 0A,2 K1 0C,3 A2 1A,4 K2 1C", true, "MBR"},
    {"separate diodes, cathodes first", "1 K1 0C,2 K2 1C,3 A2 1A,4 A1 0A", true, "MBR"},
    {"separate diodes with words", "1 Anode1 0A,2 Cathode1 0C,3 Anode2 1A,4 Cathode2 1C", true, "MBR"},
    {"separate diodes without numbers", "1 A 0A,2 K 0C,3 A 1A,4 K 1C", false, "MBR"}
};

/* What a circuit is. In a power path, a transistor connects a supply and a load. */
typedef enum {
    KIND_SWITCH = 0, /* Its complete loops are in the table. */
    KIND_PATH = 1,   /* It has no certain match. */
    KIND_NEVER = 2,  /* It has none also after each change: its controller replaces a diode. */
    KIND_OPEN = 3    /* The names do not prove all its loops. */
} Kind;

/* A circuit: the nets of S, D, G and K of the two transistors, or of A and C of the two
 * diodes, and the other parts. loops has all loops of a clear package, with '|' between
 * them. "0G" is the gate of transistor 0. "0K" is its source for the driver, or its source
 * without such a pin. A pin with '~' is not in a loop with one package for the two
 * elements, because the current changes to the second one in the package. */
typedef struct {
    const char *name;
    const char *nets[2][4];
    const char *others;
    const char *loops;
    Kind kind;
} Pattern;

#define DRIVER(back, com) \
    "U1|SOIC-14|IR2110\n.7|HO|output|HO\n.5|VS|passive|" back "\n.6|VB|passive|VB\n.1|LO|output|LO\n" \
    ".2|COM|power_in|" com "\n.3|VCC|power_in|+15V\n.10|HIN|input|HIN\n.12|LIN|input|LIN\n" \
    "C2|C|1u\n.1||passive|+15V\n.2||passive|GND\nC3|C|1u\n.1||passive|VB\n.2||passive|" back "\n" \
    "J9|Conn|IN\n.1||passive|HIN\n.2||passive|LIN\n"
#define CONTROLLER(gate, back) \
    "U1|SOIC-8|CTRL\n.1|VCC|power_in|+15V\n.2|GND|power_in|GND\n.3|FB|input|FB\n.4|" gate "\n.5|VS|passive|" back "\n" \
    ".6|VB|passive|VB\nC2|C|1u\n.1||passive|+15V\n.2||passive|GND\nR1|R|10k\n.1||passive|FB\n.2||passive|GND\n" \
    "C3|C|1u\n.1||passive|VB\n.2||passive|" back "\n" \
    "R2|R|10k\n.1||passive|DET\n.2||passive|+3V3\nJ1|Conn|X\n.1||passive|ON\n"
#define SUPPLY "C1|C|10u\n.1||passive|HV\n.2||passive|GND\n"
#define AUXILIARY "C5|C|10u\n.1||passive|AUX\n.2||passive|GND\n"
#define MOTOR "J1|Conn|M\n.1|P|passive|SW\n"
#define OUTPUT "L1|L|10u\n.1||passive|SW\n.2||passive|+3V3\nC4|C|22u\n.1||passive|+3V3\n.2||passive|GND\n"
#define PROCESSOR(one, two) \
    "U1|LQFP|MCU\n.1|VDD|power_in|+3V3\n.2|VSS|power_in|GND\n.3|PA0|output|" one "\n.4|PA1|output|" two "\n"
/* Converters with their transistors in the IC. The value says which ones. */
#define STEP_UP \
    "U1|SOT-23|STEPUP\n.1|SW|output|SW\n.2|GND|power_in|GND\n.3|FB|input|FB\n.4|EN|input|+3V3\n.5|VIN|power_in|+3V3\n" \
    "R1|R|10k\n.1||passive|FB\n.2||passive|GND\nR2|R|100k\n.1||passive|HV\n.2||passive|FB\n"
#define STEP_DOWN \
    "U1|SOT-23|STEPDOWN\n.1|SW|output|SW\n.2|GND|power_in|GND\n.3|FB|input|FB\n.4|BST|passive|BST\n.5|VIN|power_in|HV\n" \
    "R1|R|10k\n.1||passive|FB\n.2||passive|GND\nR2|R|100k\n.1||passive|+3V3\n.2||passive|FB\n" \
    "C3|C|100n\n.1||passive|BST\n.2||passive|SW\n"
#define SYNC_DOWN \
    "U1|SOT-23|SYNCDOWN\n.1|SW|output|SW\n.2|GND|power_in|GND\n.3|FB|input|FB\n.4|BST|passive|BST\n.5|VIN|power_in|HV\n" \
    "R1|R|10k\n.1||passive|FB\n.2||passive|GND\nR2|R|100k\n.1||passive|+3V3\n.2||passive|FB\n" \
    "C3|C|100n\n.1||passive|BST\n.2||passive|SW\n"
/* The same IC with an amplifier: "FB" is its output, and "INV" reads the output. */
#define COMPENSATED \
    "U1|SOT-23|SYNCDOWN\n.1|SW|output|SW\n.2|GND|power_in|GND\n.3|FB|passive|CMP\n.4|INV|input|INV\n.5|VIN|power_in|HV\n" \
    "R1|R|10k\n.1||passive|INV\n.2||passive|GND\nR2|R|100k\n.1||passive|+3V3\n.2||passive|INV\n" \
    "R4|R|10k\n.1||passive|CMP\n.2||passive|RC\nC3|C|4n7\n.1||passive|RC\n.2||passive|INV\n"
#define SYNC_UP \
    "U1|SOT-23|SYNCUP\n.1|SW|output|SW\n.2|GND|power_in|GND\n.3|FB|input|FB\n.4|VIN|power_in|+3V3\n.5|VOUT|power_out|HV\n" \
    "R1|R|10k\n.1||passive|FB\n.2||passive|GND\nR2|R|100k\n.1||passive|HV\n.2||passive|FB\n"
#define PROTECT "R3|R|1k\n.1||passive|DET\n.2||passive|EN\n" AUXILIARY
/* Controllers of a power path, with their KiCad pin names. */
#define LTC4412(part, in, gate) \
    part "|TSOT-23-6|LTC4412\n.1|VIN|power_in|" in "\n.2|GND|power_in|GND\n.3|CTL|input|GND\n.4|STAT|open_collector|ST\n" \
    ".5|GATE|output|" gate "\n.6|SENSE|input|LOAD\n"
#define LM5050(part, in, gate, out) \
    part "|TSOT-23-6|LM5050\n.1|VS|power_in|" out "\n.2|GND|power_in|GND\n.3|OFF|input|OFF\n.4|IN|input|" in "\n" \
    ".5|GATE|output|" gate "\n.6|OUT|input|" out "\n"
#define TPS2412(part, in, gate) \
    part "|SOIC-8|TPS2412D\n.1|VDD|power_in|VD\n.4|GND|power_in|GND\n.5|GATE|output|" gate "\n.7|C|input|LOAD\n" \
    ".8|A|input|" in "\n"
#define SOURCES "J1|Conn|X\n.1||passive|BA\n.2||passive|BB\n.3||passive|LOAD\n.4||passive|OFF\n"

/* The nets of a transistor in the order of the functions "SDGK", of a diode "AC". */
static const Pattern patterns[] = {
    {"half bridge", {{"SW", "HV", "HO", "SW"}, {"GND", "SW", "LO", "GND"}}, DRIVER("SW", "GND") SUPPLY MOTOR,
     "C1.1 0D ~0S ~1D 1S C1.2|U1.7 0G 0K U1.5|U1.1 1G 1K U1.2", KIND_SWITCH},
    {"half bridge, low transistor first", {{"GND", "SW", "LO", "GND"}, {"SW", "HV", "HO", "SW"}},
     DRIVER("SW", "GND") SUPPLY MOTOR, "C1.1 1D ~1S ~0D 0S C1.2|U1.7 1G 1K U1.5|U1.1 0G 0K U1.2", KIND_SWITCH},
    {"half bridge with a shunt", {{"SW", "HV", "HO", "SW"}, {"SHN", "SW", "LO", "SHN"}},
     DRIVER("SW", "GND") SUPPLY MOTOR "R1|R_2512|5m\n.1||passive|SHN\n.2||passive|GND\n",
     "C1.1 0D ~0S ~1D 1S R1.1 R1.2 C1.2|U1.7 0G 0K U1.5|U1.1 1G 1K R1.1 R1.2 U1.2", KIND_SWITCH},
    {"half bridge with a shunt and a ground for the driver", {{"SW", "HV", "HO", "SW"}, {"SHN", "SW", "LO", "KL"}},
     DRIVER("VSR", "KL") SUPPLY MOTOR "R1|R_2512|5m\n.1||passive|SHN\n.2||passive|GND\n"
     "R5|R|10\n.1||passive|VSR\n.2||passive|SW\n",
     "C1.1 0D ~0S ~1D 1S R1.1 R1.2 C1.2|U1.7 0G 0K R5.2 R5.1 U1.5|U1.1 1G 1K U1.2", KIND_OPEN},
    {"step-down converter", {{"SW", "HV", "HO", "SW"}, {"GND", "SW", "LO", "GND"}}, DRIVER("SW", "GND") SUPPLY OUTPUT,
     "C1.1 0D ~0S ~1D 1S C1.2|U1.7 0G 0K U1.5|U1.1 1G 1K U1.2", KIND_SWITCH},
    {"step-down converter with a detector", {{"GND", "SW", "LO", "GND"}, {"GND", "DET", "SW", "GND"}},
     "Q9|SO-8|N\n.1|S|passive|SW\n.4|G|input|HO\n.5|D|passive|HV\nR9|R|10k\n.1||passive|DET\n"
     ".2||passive|+3V3\n" DRIVER("SW", "GND") SUPPLY OUTPUT,
     "C1.1 Q9.5 Q9.1 0D 0S C1.2|U1.7 Q9.4 Q9.1 U1.5|U1.1 0G 0K U1.2", KIND_SWITCH},
    {"step-down converter with a diode", {{"SW", "HV", "HO", "SW"}, {"GND", "DET", "ON", "GND"}},
     "D1|D_SMA|SS34\n.1|K|passive|SW\n.2|A|passive|GND\n" CONTROLLER("HO|output|HO", "SW") SUPPLY OUTPUT,
     "C1.1 0D 0S D1.1 D1.2 C1.2|U1.4 0G 0K U1.5", KIND_SWITCH},
    {"step-up converter with a diode", {{"GND", "SW", "LO", "GND"}, {"GND", "DET", "ON", "GND"}},
     "D1|D_SMA|SS34\n.1|K|passive|HV\n.2|A|passive|SW\n" CONTROLLER("GATE|output|LO", "X") SUPPLY OUTPUT,
     "C1.1 D1.1 D1.2 0D 0S C1.2|U1.4 0G 0K U1.2", KIND_SWITCH},
    {"two high transistors in parallel", {{"SW", "HV", "HO", "SW"}, {"SW", "HV", "HO", "SW"}},
     "Q9|SO-8|N\n.1|S|passive|GND\n.4|G|input|LO\n.5|D|passive|SW\n" DRIVER("SW", "GND") SUPPLY OUTPUT,
     "C1.1 ?D ?S Q9.5 Q9.1 C1.2|U1.7 0G 0K U1.5|U1.7 1G 1K U1.5|U1.1 Q9.4 Q9.1 U1.2", KIND_SWITCH},
    {"two low transistors in parallel", {{"GND", "SW", "LO", "GND"}, {"GND", "SW", "LO", "GND"}},
     "Q9|SO-8|N\n.1|S|passive|SW\n.4|G|input|HO\n.5|D|passive|HV\n" DRIVER("SW", "GND") SUPPLY OUTPUT,
     "C1.1 Q9.5 Q9.1 ?D ?S C1.2|U1.7 Q9.4 Q9.1 U1.5|U1.1 0G 0K U1.2|U1.1 1G 1K U1.2", KIND_SWITCH},
    {"load switch", {{"HV", "LOAD", "GP", "HV"}, {"GND", "GP", "ON", "GND"}},
     PROCESSOR("ON", "X") SUPPLY "R2|R|10k\n.1||passive|HV\n.2||passive|GP\nJ1|Conn|X\n.1||passive|LOAD\n", "", KIND_PATH},
    {"load switch, N transistor first", {{"GND", "GP", "ON", "GND"}, {"HV", "LOAD", "GP", "HV"}},
     PROCESSOR("ON", "X") SUPPLY "R2|R|10k\n.1||passive|HV\n.2||passive|GP\nJ1|Conn|X\n.1||passive|LOAD\n", "", KIND_PATH},
    {"two low transistors", {{"GND", "LA", "HO", "GND"}, {"GND", "LB", "LO", "GND"}},
     "U1|SOIC-8|MIC4427\n.2|INA|input|IA\n.3|GND|power_in|GND\n.4|INB|input|IB\n.5|OUTB|output|LO\n"
     ".6|V_{S}|power_in|+15V\n.7|OUTA|output|HO\nC2|C|1u\n.1||passive|+15V\n.2||passive|GND\n" SUPPLY
     "J1|Conn|M\n.1|1|passive|LA\n.2|2|passive|LB\n.3|3|passive|HV\n.4|4|passive|IA\n.5|5|passive|IB\n",
     "U1.7 0G 0K U1.3|U1.5 1G 1K U1.3", KIND_SWITCH},
    {"two transistors with one drain", {{"BM", "MID", "HO", "BM"}, {"PM", "MID", "LO", "PM"}},
     PROCESSOR("HO", "LO") SUPPLY "J1|Conn|X\n.1||passive|BM\n.2||passive|PM\n", "", KIND_PATH},
    {"two supplies to one output", {{"HV", "LOAD", "HO", "HV"}, {"+3V3", "LOAD", "LO", "+3V3"}},
     PROCESSOR("HO", "LO") SUPPLY "C4|C|1u\n.1||passive|+3V3\n.2||passive|GND\nJ1|Conn|X\n.1||passive|LOAD\n", "", KIND_PATH},
    {"half bridge with a P transistor", {{"HV", "SW", "HO", "HV"}, {"GND", "SW", "LO", "GND"}},
     PROCESSOR("HO", "LO") SUPPLY MOTOR, "C1.1 0S ~0D ~1D 1S C1.2", KIND_OPEN},
    {"half bridge with a P transistor and a driver", {{"+15V", "SW", "HO", "+15V"}, {"GND", "SW", "LO", "GND"}},
     "U1|SOIC-8|MIC4427\n.2|INA|input|IA\n.3|GND|power_in|GND\n.4|INB|input|IB\n.5|OUTB|output|LO\n"
     ".6|VDD|power_in|+15V\n.7|OUTA|output|HO\nC2|C|1u\n.1||passive|+15V\n.2||passive|GND\n" SUPPLY MOTOR
     "J2|Conn|M\n.4|4|passive|IA\n.5|5|passive|IB\n",
     "C2.1 0S ~0D ~1D 1S C2.2|U1.7 0G 0K U1.6|U1.5 1G 1K U1.3", KIND_SWITCH},
    {"half bridge with an isolated driver", {{"SW", "HV", "HO", "SW"}, {"GND", "SW", "LO", "GND"}},
     "U1|SOIC-16W|UCC21520\n.1|INA|input|IA\n.2|INB|input|IB\n.3|VCCI|power_in|+3V3\n.4|GND|power_in|GND\n"
     ".9|VSSB|passive|GND\n.10|OUTB|output|LO\n.11|VDDB|power_in|+15V\n.14|VSSA|passive|SW\n"
     ".15|OUTA|output|HO\n.16|VDDA|power_in|VB\nC2|C|1u\n.1||passive|+15V\n.2||passive|GND\n"
     "C3|C|1u\n.1||passive|VB\n.2||passive|SW\nJ2|Conn|M\n.1||passive|IA\n.2||passive|IB\n" SUPPLY MOTOR,
     "C1.1 0D ~0S ~1D 1S C1.2|U1.15 0G 0K U1.14|U1.10 1G 1K U1.9", KIND_SWITCH},
    {"two transistors with one gate drive", {{"HV", "SW", "HO", "HV"}, {"GND", "SW", "HO", "GND"}},
     "U1|SOT-23-5|UCC27517\n.1|VDD|power_in|+15V\n.2|GND|power_in|GND\n.3|IN+|input|IA\n.5|OUT|output|HO\n"
     "C2|C|1u\n.1||passive|+15V\n.2||passive|GND\n" SUPPLY MOTOR, "C1.1 0S ~0D ~1D 1S C1.2|U1.5 1G 1K U1.2", KIND_OPEN},
    {"two level shifters", {{"SDA1", "SDA2", "+3V3", "SDA1"}, {"SCL1", "SCL2", "+3V3", "SCL1"}},
     PROCESSOR("SDA1", "SCL1") SUPPLY "C4|C|1u\n.1||passive|+3V3\n.2||passive|GND\nR1|R|10k\n.1||passive|SDA1\n"
     ".2||passive|+3V3\nR2|R|10k\n.1||passive|SDA2\n.2||passive|HV\nJ1|Conn|X\n.1||passive|SDA2\n.2||passive|SCL2\n", "", KIND_PATH},
    {"two transistors with one source", {{"BM", "HV", "HO", "BM"}, {"BM", "LOAD", "HO", "BM"}},
     "U1|SOT-23-5|CTRL\n.1|VIN|power_in|HV\n.2|GND|power_in|GND\n.3|EN|input|EN\n.4|GATE|output|HO\n"
     ".5|OUT|passive|LOAD\n" SUPPLY "J1|Conn|X\n.1||passive|LOAD\n.2||passive|EN\n", "", KIND_PATH},
    {"two ideal diodes with P transistors", {{"LOAD", "BA", "HO", "LOAD"}, {"LOAD", "BB", "LO", "LOAD"}},
     LTC4412("U1", "BA", "HO") LTC4412("U2", "BB", "LO") SOURCES, "", KIND_NEVER},
    {"two ideal diodes with N transistors", {{"BA", "LOAD", "HO", "BA"}, {"BB", "LOAD", "LO", "BB"}},
     LM5050("U1", "BA", "HO", "LOAD") LM5050("U2", "BB", "LO", "LOAD") SOURCES
     "C1|C|10u\n.1||passive|LOAD\n.2||passive|GND\n", "", KIND_NEVER},
    {"two supplies with OR-ing controllers", {{"BA", "LOAD", "HO", "BA"}, {"BB", "LOAD", "LO", "BB"}},
     TPS2412("U1", "BA", "HO") TPS2412("U2", "BB", "LO") SOURCES, "", KIND_NEVER},
    {"ideal diode before a filter, with a transistor that empties it", {{"BA", "SW", "HO", "BA"}, {"GND", "SW", "LO", "GND"}},
     LM5050("U2", "BA", "HO", "SW") PROCESSOR("LO", "OFF") OUTPUT "C1|C|10u\n.1||passive|BA\n.2||passive|GND\n",
     "", KIND_NEVER},
    {"protection against the wrong polarity", {{"BA", "HV", "HO", "BA"}, {"GND", "HV", "LO", "GND"}},
     "U2|SOT-23-6|LM74700\n.1|VCAP|passive|VC\n.2|GND|power_in|GND\n.3|EN|input|BA\n.4|CATHODE|input|HV\n"
     ".5|GATE|output|HO\n.6|ANODE|input|BA\nC3|C|1u\n.1||passive|VC\n.2||passive|BA\n"
     PROCESSOR("LO", "OFF") SUPPLY SOURCES, "", KIND_NEVER},
    {"hot-swap controller with two transistors", {{"BM", "SN", "HO", "BM"}, {"BM", "LOAD", "HO", "BM"}},
     "U1|MSOP-10|TPS2490\n.1|EN|input|OFF\n.2|VREF|passive|VR\n.3|PROG|passive|PR\n.4|TIMER|passive|TM\n.5|GND|power_in|GND\n"
     ".6|PG|open_collector|PG\n.7|OUT|input|LOAD\n.8|GATE|output|HO\n.9|SENSE|input|SN\n.10|VCC|power_in|HV\n"
     "R1|R_2512|5m\n.1||passive|HV\n.2||passive|SN\nC3|C|1u\n.1||passive|TM\n.2||passive|GND\n" SUPPLY SOURCES, "", KIND_NEVER},
    {"load switch with a driver", {{"LOAD", "HV", "HO", "LOAD"}, {"GND", "DET", "LO", "GND"}},
     "U1|SOIC-8|MIC5014\n.1|V+|power_in|HV\n.2|INPUT|input|ON\n.3|SOURCE|passive|LOAD\n.4|GND|power_in|GND\n"
     ".5|GATE|output|HO\nJ1|Conn|X\n.1||passive|LOAD\n.2||passive|ON\n.3||passive|DET\n.4||passive|LO\n" SUPPLY, "", KIND_PATH},
    {"step-up converter and a second supply", {{"SW", "HV"}, {"AUX", "HV"}}, STEP_UP SUPPLY AUXILIARY OUTPUT,
     "C1.1 0C 0A U1.1 U1.2 C1.2", KIND_SWITCH},
    {"step-up converter with two diodes", {{"SW", "HV"}, {"SW", "HV"}}, STEP_UP SUPPLY OUTPUT,
     "C1.1 ?C ?A U1.1 U1.2 C1.2", KIND_SWITCH},
    {"step-up converter with two outputs", {{"SW", "HV"}, {"SW", "AUX"}}, STEP_UP SUPPLY AUXILIARY OUTPUT,
     "C1.1 0C 0A U1.1 U1.2 C1.2|C5.1 1C 1A U1.1 U1.2 C5.2", KIND_SWITCH},
    {"step-up converter with a clamp diode", {{"SW", "HV"}, {"GND", "SW"}}, STEP_UP SUPPLY OUTPUT,
     "C1.1 0C 0A U1.1 U1.2 C1.2", KIND_SWITCH},
    {"step-down converter with a diode of two", {{"GND", "SW"}, {"GND", "DET"}},
     STEP_DOWN SUPPLY OUTPUT "J1|Conn|X\n.1||passive|DET\n", "C1.1 U1.5 U1.1 0C 0A C1.2", KIND_SWITCH},
    {"step-down converter with a clamp diode", {{"GND", "SW"}, {"SW", "HV"}}, STEP_DOWN SUPPLY OUTPUT,
     "C1.1 U1.5 U1.1 0C 0A C1.2", KIND_OPEN},
    {"step-down controller with two diodes", {{"GND", "SW"}, {"GND", "SW"}},
     "Q9|SO-8|N\n.1|S|passive|SW\n.4|G|input|HO\n.5|D|passive|HV\n" CONTROLLER("HO|output|HO", "SW") SUPPLY OUTPUT,
     "C1.1 Q9.5 Q9.1 ?C ?A C1.2|U1.4 Q9.4 Q9.1 U1.5", KIND_SWITCH},
    {"synchronous step-down converter", {{"GND", "DET"}, {"DET", "AUX"}}, SYNC_DOWN SUPPLY OUTPUT PROTECT,
     "C1.1 U1.5 U1.2 C1.2", KIND_SWITCH},
    {"synchronous step-down converter with a diode", {{"GND", "SW"}, {"DET", "AUX"}}, SYNC_DOWN SUPPLY OUTPUT PROTECT,
     "C1.1 U1.5 U1.1 0C 0A C1.2", KIND_SWITCH},
    {"synchronous step-down converter with a compensation pin", {{"GND", "DET"}, {"DET", "AUX"}},
     COMPENSATED SUPPLY OUTPUT PROTECT, "C1.1 U1.5 U1.2 C1.2", KIND_SWITCH},
    {"synchronous step-up converter", {{"GND", "DET"}, {"DET", "AUX"}}, SYNC_UP SUPPLY OUTPUT PROTECT,
     "C1.1 U1.5 U1.2 C1.2", KIND_SWITCH},
    {"synchronous step-up converter with a diode", {{"SW", "HV"}, {"DET", "AUX"}}, SYNC_UP SUPPLY OUTPUT PROTECT,
     "C1.1 0C 0A U1.1 U1.2 C1.2", KIND_SWITCH},
    {"two supplies with diodes before a filter", {{"BA", "SW"}, {"BB", "SW"}}, OUTPUT SOURCES, "", KIND_PATH}
};

static TestBoard board;
static CpRecognition result;
static CpOblSet set;
static CpError error;
static size_t failures = 0U;
static size_t boards = 0U;
static size_t certain = 0U;
static size_t supplies = 0U; /* Certain matches for decoupling. */
static bool print_all = false;
static bool long_run = false;
static size_t turn = 0U;
static bool second_run = false; /* The next run has the obligations of the last one. */
static char label[256];

/* ---- Boards ------------------------------------------------------------ */

static void copy(char out[TEXT], const char *from, size_t len)
{
    (void)snprintf(out, (size_t)TEXT, "%.*s", (int)len, from);
}

/* Add the pins of the text format of recognise_board.h. */
static bool add_text(Circuit *circuit, const char *text)
{
    char part[TEXT] = "";
    char value[TEXT] = "";
    const char *head = NULL;
    for (const char *line = text; *line != '\0'; line = strchr(line, '\n') + 1) {
        if (line[0] != '.') {
            copy(part, line, strcspn(line, "|"));
            const char *last = strchr(strchr(line, '|') + 1, '|') + 1;
            copy(value, last, strcspn(last, "|\n"));
            head = line;
            continue;
        }
        if (circuit->count >= (size_t)PINS) {
            return false;
        }
        Pin *pin = &circuit->pins[circuit->count];
        memset(pin, 0, sizeof *pin);
        char *const fields[4] = {pin->number, pin->name, pin->type, pin->net};
        const char *at = line + 1;
        for (size_t i = 0U; i < 4U; ++i) {
            size_t len = strcspn(at, "|\n");
            copy(fields[i], at, len);
            at += len + 1U;
        }
        copy(pin->part, part, strlen(part));
        copy(pin->value, value, strlen(value));
        (void)snprintf(circuit->heads[circuit->count], sizeof circuit->heads[0], "%.*s",
                       head == NULL ? 0 : (int)strcspn(head, "\n"), head == NULL ? "" : head);
        head = NULL;
        /* The pattern names the pins of its own transistor and diode correctly. */
        pin->role[0] = part[0] == 'Q' || part[0] == 'D' ? pin->name[0] : '\0';
        pin->role[0] = part[0] == 'D' && pin->name[0] == 'K' ? 'C' : pin->role[0];
        pin->t[0] = OWN;
        circuit->count++;
    }
    return true;
}

/* Add the transistors or diodes of a pattern in a package. Return false if the package joins
 * two pins that the pattern has on two nets. */
static bool add_package(Circuit *circuit, const Package *package, const Pattern *pattern)
{
    const char *const roles = package->value == NULL ? "SDGK" : "AC";
    unsigned part = 1U;
    bool first = true;
    for (const char *at = package->pins; *at != '\0';) {
        Pin *pin = &circuit->pins[circuit->count];
        size_t len = strcspn(at, ",|");
        const char *name = strchr(at, ' ') + 1;
        const char *use = strchr(name, ' ') + 1;
        memset(pin, 0, sizeof *pin);
        copy(pin->number, at, (size_t)(name - at) - 1U);
        copy(pin->name, name, (size_t)(use - name) - 1U);
        copy(pin->type, "passive", 7U);
        (void)snprintf(pin->part, sizeof pin->part, "%c%u", package->value == NULL ? 'Q' : 'D', part);
        for (size_t i = 0U; use[0] != '-' && i < 2U && use + 2U * i < at + len; ++i) {
            pin->t[i] = use[2U * i] - '0';
            pin->role[i] = use[(2U * i) + 1U];
            const char *net = pattern->nets[pin->t[i]][strchr(roles, pin->role[i]) - roles];
            if (i > 0U && strcmp(net, pin->net) != 0) {
                return false;
            }
            copy(pin->net, net, strlen(net));
        }
        circuit->heads[circuit->count][0] = '\0';
        if (first) {
            (void)snprintf(circuit->heads[circuit->count], sizeof circuit->heads[0], "%c%u|SO-8|%.40s", package->value == NULL ? 'Q' : 'D', part,
                           package->value == NULL ? "TRANSISTOR" : package->value);
        }
        first = (bool)(at[len] == '|');
        part += first ? 1U : 0U;
        at += len + (at[len] == '\0' ? 0U : 1U);
        circuit->count++;
    }
    return true;
}

/* The name of a net on the board. */
static const char *board_name(const Circuit *circuit, const char *net)
{
    for (size_t i = 0U; i < circuit->renamed; ++i) {
        if (strcmp(circuit->nets[i], net) == 0) {
            return circuit->names[i];
        }
    }
    return net;
}

/* The net with this name on the board. */
static const char *net_of(const Circuit *circuit, const char *name)
{
    for (size_t i = 0U; i < circuit->renamed; ++i) {
        if (strcmp(circuit->names[i], name) == 0) {
            return circuit->nets[i];
        }
    }
    return name;
}

static bool run(const Circuit *circuit)
{
    static char text[BOARD_CAP];
    size_t used = 0U;
    for (size_t i = 0U; i < circuit->count; ++i) {
        const Pin *pin = &circuit->pins[i];
        used += (size_t)snprintf(text + used, sizeof text - used, "%s%s.%s|%s|%s|%s\n", circuit->heads[i],
                                 circuit->heads[i][0] == '\0' ? "" : "\n", pin->number, pin->name, pin->type,
                                 board_name(circuit, pin->net));
        if (used + 128U > sizeof text) {
            return false;
        }
    }
    boards++;
    if (!second_run) {
        cp_obl_init(&set);
    }
    return (bool)(test_board_make(&board, text) && cp_recognise(&result, &board.index, &set, &error));
}

/* ---- What is true ------------------------------------------------------ */

static bool on(const Pin *pin, const char *net)
{
    return (bool)(net[0] != '\0' && strcmp(pin->net, net) == 0);
}

/* True if two pins of a part of this kind connect the two nets. */
static bool connects(const Circuit *circuit, char kind, const char *left, const char *right)
{
    for (size_t i = 0U; i < circuit->count; ++i) {
        for (size_t k = 0U; k < circuit->count; ++k) {
            if (circuit->pins[i].part[0] == kind && strcmp(circuit->pins[i].part, circuit->pins[k].part) == 0
                && on(&circuit->pins[i], left) && on(&circuit->pins[k], right)) {
                return true;
            }
        }
    }
    return false;
}

static const char *const grounds[] = {"GND", "PGND", "AGND"};
enum { GROUNDS = 3 };

static bool is_ground(const char *net)
{
    bool found = false;
    for (size_t i = 0U; i < (size_t)GROUNDS; ++i) {
        found = (bool)(found || strcmp(net, grounds[i]) == 0);
    }
    return found;
}

/* True if a capacitor connects the net to one of the grounds. */
static bool has_ground_capacitor(const Circuit *circuit, const char *net)
{
    bool found = false;
    for (size_t i = 0U; i < (size_t)GROUNDS; ++i) {
        found = (bool)(found || connects(circuit, 'C', net, grounds[i]));
    }
    return found;
}

/* True if the gate has a fixed voltage: ground, the switch net itself, or a supply. A
 * capacitor at an output of the IC does not fix the net. */
static bool is_fixed(const Circuit *circuit, const char *gate, const char *net)
{
    bool driven = false;
    for (size_t i = 0U; i < circuit->count; ++i) {
        driven = (bool)(driven || (on(&circuit->pins[i], gate) && strcmp(circuit->pins[i].type, "output") == 0));
    }
    return (bool)((net[0] != '\0' && strcmp(gate, net) == 0) || is_ground(gate)
                  || (!driven && has_ground_capacitor(circuit, gate)));
}

/* True if this part connects the two nets. */
static bool connects_part(const Circuit *circuit, const char *part, const char *left, const char *right)
{
    bool ends[2] = {false, false};
    for (size_t i = 0U; i < circuit->count; ++i) {
        if (strcmp(circuit->pins[i].part, part) == 0) {
            ends[0] = (bool)(ends[0] || on(&circuit->pins[i], left));
            ends[1] = (bool)(ends[1] || on(&circuit->pins[i], right));
        }
    }
    return (bool)(ends[0] && ends[1]);
}

/* True if a part of this kind has a pin on the net. */
static bool has_part(const Circuit *circuit, char kind, const char *net)
{
    for (size_t i = 0U; i < circuit->count; ++i) {
        if (circuit->pins[i].part[0] == kind && on(&circuit->pins[i], net)) {
            return true;
        }
    }
    return false;
}

/* The transistor with this number and one terminal on the net: its other terminal. Q9 has
 * the number 9. NULL if there is none. switches receives false if the gate is on a fixed
 * voltage or on the net itself. */
static const Pin *other_end(const Circuit *circuit, int t, const char *net, bool *switches)
{
    const Pin *far = NULL;
    bool near = false;
    size_t gates = 0U;
    size_t fixed = 0U;
    char here = '\0';
    for (size_t pass = 0U; pass < 2U; ++pass) {
        for (size_t i = 0U; i < circuit->count; ++i) {
            const Pin *pin = &circuit->pins[i];
            for (size_t r = 0U; r < 2U; ++r) {
                bool own = (bool)(pin->role[r] != '\0' && pin->t[r] == t);
                bool end = (bool)(own && (pin->role[r] == 'S' || pin->role[r] == 'D'));
                if (pass == 0U && end && on(pin, net)) {
                    near = true;
                    here = pin->role[r];
                }
                if (pass == 0U && own && pin->role[r] == 'G') {
                    gates++;
                    fixed += is_fixed(circuit, pin->net, net) ? 1U : 0U;
                }
                if (pass == 1U && end && near && pin->role[r] != here && pin->net[0] != '\0' && !on(pin, net)) {
                    far = pin;
                }
            }
        }
    }
    *switches = (bool)(fixed < gates);
    return far;
}

/* True for ground, and for a net with the shunt to ground. */
static bool to_ground(const Circuit *circuit, const char *net)
{
    bool shunt = false;
    for (size_t i = 0U; i + 1U < circuit->count; ++i) {
        shunt = (bool)(shunt || (strstr(circuit->heads[i], "|5m") != NULL
                                 && ((on(&circuit->pins[i], net) && is_ground(circuit->pins[i + 1U].net))
                                     || (on(&circuit->pins[i + 1U], net) && is_ground(circuit->pins[i].net)))));
    }
    return (bool)(is_ground(net) || shunt);
}

/* True for a net with a capacitor to ground. */
static bool is_supply(const Circuit *circuit, const char *net)
{
    return (bool)(!is_ground(net) && has_ground_capacitor(circuit, net));
}

static bool has_role(const Pin *pin, int t, char role)
{
    return (bool)((pin->role[0] == role && pin->t[0] == t) || (pin->role[1] == role && pin->t[1] == t));
}

static const int numbers[] = {0, 1, OWN};
enum { NUMBERS = 3 };

/* The pin of an object such as "Q1.5" on the net, or any pin with this number. */
static const Pin *find_pin(const Circuit *circuit, const char *name)
{
    const char *dot = strchr(name, '.');
    const Pin *found = NULL;
    for (size_t i = 0U; dot != NULL && i < circuit->count; ++i) {
        const Pin *pin = &circuit->pins[i];
        if (strlen(pin->part) == (size_t)(dot - name) && strncmp(pin->part, name, (size_t)(dot - name)) == 0
            && strcmp(pin->number, dot + 1) == 0) {
            /* A pad with a net comes before one without. */
            found = found == NULL || found->net[0] == '\0' ? pin : found;
        }
    }
    return found;
}

/* True if a transistor in this IC connects its pins "SW" and "GND". The names of a step-down
 * converter with one transistor do not say that it needs a diode. Without a diode on the
 * board, the circuit is not complete, and the IC counts as one with two transistors. */
static bool has_low_transistor(const Circuit *circuit, const Pin *ground, const char *sw)
{
    for (size_t i = 0U; i < circuit->count; ++i) {
        for (size_t k = 0U; k < circuit->count && circuit->pins[i].role[0] == 'A'; ++k) {
            const Pin *cathode = &circuit->pins[k];
            if (is_ground(circuit->pins[i].net) && on(cathode, sw) && strcmp(cathode->part, circuit->pins[i].part) == 0
                && has_role(cathode, circuit->pins[i].t[0], 'C')) {
                return false;
            }
        }
    }
    return (bool)(strncmp(ground->value, "STEP", 4U) == 0);
}

/* True if the two pins are the ends of one transistor or diode, or of a transistor in the
 * IC. near is at the switch net. far is at the supply if high, or else at ground. */
static bool is_element(const Circuit *circuit, const Pin *far, const Pin *near, bool high)
{
    bool found = false;
    if (far == near || strcmp(far->part, near->part) != 0) {
        return false;
    }
    if (far->part[0] == 'U') {
        /* An IC with the inductor at its output pin steps down: its names say no more. */
        const Pin *output = find_pin(circuit, "U1.5");
        const bool turned = (bool)(output != NULL && strcmp(output->name, "VOUT") == 0
                                   && connects(circuit, 'L', near->net, output->net));
        const bool up = (bool)(strstr(far->value, "UP") != NULL && !turned);
        const bool both = (bool)(strncmp(far->value, "SYNC", 4U) == 0);
        if (strcmp(near->name, "SW") != 0 || strcmp(far->name, high ? (up ? "VOUT" : "VIN") : "GND") != 0) {
            return false;
        }
        return (bool)(both || (high ? !up : (up || has_low_transistor(circuit, far, near->net))));
    }
    for (size_t i = 0U; i < (size_t)NUMBERS; ++i) {
        const int t = numbers[i];
        found = (bool)(found || (has_role(far, t, 'S') && has_role(near, t, 'D'))
                       || (has_role(far, t, 'D') && has_role(near, t, 'S'))
                       || (has_role(far, t, high ? 'C' : 'A') && has_role(near, t, high ? 'A' : 'C')));
    }
    return found;
}

/* True if this pin is the far end of an element with its other end on the net. */
static bool reaches(const Circuit *circuit, const Pin *far, const char *net, bool high)
{
    for (size_t i = 0U; i < circuit->count; ++i) {
        if (on(&circuit->pins[i], net) && is_element(circuit, far, &circuit->pins[i], high)) {
            return true;
        }
    }
    return false;
}

/* True if one element connects the net to a supply and another one to ground. Both must
 * switch. At an inductor, one of them can be a diode, or a transistor that is off. */
static bool is_bridge(const Circuit *circuit, const char *net)
{
    const bool inductor = has_part(circuit, 'L', net);
    size_t ends[2] = {0U, 0U};
    size_t off = 0U;
    for (size_t i = 0U; i < (size_t)NUMBERS; ++i) {
        bool switches = false;
        const Pin *far = other_end(circuit, numbers[i], net, &switches);
        if (far == NULL || (!switches && !inductor)) {
            continue;
        }
        bool high = (bool)(!to_ground(circuit, far->net));
        ends[high ? 1U : 0U] += !high || is_supply(circuit, far->net) ? 1U : 0U;
        off += switches ? 0U : 1U;
    }
    for (size_t i = 0U; i < 2U * circuit->count && inductor; ++i) {
        const Pin *far = &circuit->pins[i / 2U];
        const size_t high = i % 2U;
        bool end = high == 1U ? is_supply(circuit, far->net) : to_ground(circuit, far->net);
        if (far->part[0] != 'Q' && far->net[0] != '\0' && end && reaches(circuit, far, net, (bool)(high == 1U))) {
            ends[high]++;
            off += far->part[0] == 'D' ? 1U : 0U;
        }
    }
    return (bool)(ends[0] > 0U && ends[1] > 0U && ends[0] + ends[1] > off);
}

static void fail(const Circuit *circuit, const char *what, const char *detail)
{
    failures++;
    if (failures > (size_t)PRINTED && !print_all) {
        return;
    }
    printf("FAIL %s: %s %s\n    ", label, what, detail);
    for (size_t i = 0U; i < circuit->count && (strchr("QDU", circuit->pins[i].part[0]) != NULL); ++i) {
        printf(" %s.%s=%s", circuit->pins[i].part, circuit->pins[i].name, board_name(circuit, circuit->pins[i].net));
    }
    printf("\n");
}

/* The loops of the matches of one board that are not marked as possible. */
typedef struct {
    const Pin *pins[LOOPS][LOOP_PINS];
    size_t sizes[LOOPS];
    size_t count;
} Loops;

static Loops loops;

/* Go through a resistor of the loop, if its two pins are here. net is where the current is. */
static size_t through_resistor(const Pin *const *pins, size_t count, size_t at, const char **net)
{
    if (at + 1U < count && pins[at]->part[0] == 'R' && strcmp(pins[at]->part, pins[at + 1U]->part) == 0
        && pins[at] != pins[at + 1U] && on(pins[at], *net)) {
        *net = pins[at + 1U]->net;
        return at + 2U;
    }
    return at;
}

/* The loop at a switch net must be closed: the capacitor at its supply, the high element, the
 * switch net, the low element, the shunt if there is one, and the ground pin of the same
 * capacitor. */
static bool is_power_loop(const Circuit *circuit, const Pin *const *pins, size_t count, const char *sw)
{
    const Pin *end = pins[count - 1U];
    const char *net = pins[0]->net;
    size_t at = through_resistor(pins, count, 1U, &net);
    size_t low = count - 2U;
    low -= count > 5U && pins[low]->part[0] == 'R' ? 2U : 0U;
    if (pins[0]->part[0] != 'C' || strcmp(pins[0]->part, end->part) != 0 || !is_ground(end->net) || low <= at
        || !is_supply(circuit, pins[0]->net) || on(pins[0], sw) || !on(pins[at], net)) {
        return false;
    }
    if (low - at == 1U) {
        if (strcmp(pins[at]->part, pins[low]->part) != 0 || !reaches(circuit, pins[at], sw, true)
            || !reaches(circuit, pins[low], sw, false)) {
            return false;
        }
    } else if (low - at != 3U || !is_element(circuit, pins[at], pins[at + 1U], true) || !on(pins[at + 1U], sw)
               || !on(pins[low - 1U], sw) || !is_element(circuit, pins[low], pins[low - 1U], false)) {
        return false;
    }
    net = pins[low]->net;
    at = through_resistor(pins, count, low + 1U, &net);
    return (bool)(at == count - 1U && on(end, net));
}

/* The return pins of the outputs of the drivers. The current of a transistor at the supply
 * of the driver returns at the supply pin. */
static bool is_return(const char *output, const char *back, bool supply)
{
    if (strcmp(output, "HO") == 0) {
        return (bool)(strcmp(back, "VS") == 0);
    }
    if (strcmp(output, "OUT") == 0) {
        return (bool)(strcmp(back, "GND") == 0 || (supply && strcmp(back, "VDD") == 0));
    }
    if (strcmp(output, "GATE") == 0) {
        return (bool)(strcmp(back, "GND") == 0 || strcmp(back, "VS") == 0 || (supply && (strcmp(back, "VCC") == 0 || strcmp(back, "VIN") == 0)));
    }
    if (strncmp(back, "VSS", 3U) == 0) {
        return (bool)(back[3] == output[3]); /* "VSSA" is the return of "OUTA". */
    }
    if (supply && strncmp(back, "VDD", 3U) == 0) {
        return (bool)(back[3] == output[3] || back[3] == '\0'); /* "VDDB" is the supply of "OUTB". */
    }
    return (bool)(strcmp(back, "COM") == 0 || strcmp(back, "GND") == 0
                  || (supply && (strcmp(back, "VCC") == 0 || strcmp(back, "VIN") == 0 || strcmp(back, "V_{S}") == 0)));
}

/* True if a net without a label has the ground pin of an IC. It is then the ground of this IC, also
 * if the test put the pin there. */
static bool takes_ground(const Circuit *circuit, const char *net)
{
    static const char *const names[] = {"GND", "COM", "VSS"};
    bool found = false;
    for (size_t i = 0U; i < circuit->count * 3U && strncmp(board_name(circuit, net), "Net-(", 5U) == 0; ++i) {
        const Pin *pin = &circuit->pins[i / 3U];
        found = (bool)(found || (pin->part[0] == 'U' && on(pin, net) && strcmp(pin->name, names[i % 3U]) == 0));
    }
    return found;
}

/* True if a transistor with this number switches: it is at the switch net of a converter, or
 * it connects a signal to ground. If not, it can be in a power path. */
static bool is_switch(const Circuit *circuit, int t)
{
    bool low = false;
    bool signal = false;
    for (size_t i = 0U; i < circuit->count; ++i) {
        const Pin *pin = &circuit->pins[i];
        bool source = has_role(pin, t, 'S');
        if (pin->net[0] == '\0' || (!source && !has_role(pin, t, 'D'))) {
            continue;
        }
        if (is_bridge(circuit, pin->net)) {
            return true;
        }
        low = (bool)(low || (source && (to_ground(circuit, pin->net) || takes_ground(circuit, pin->net))));
        signal = (bool)(signal || (!source && !is_ground(pin->net) && !is_supply(circuit, pin->net)));
    }
    return (bool)(low && signal);
}

/* The source pin for the driver must be in the loop if the driver has its return there. */
static void check_source(const Circuit *circuit, const Pin *output, const Pin *source, int t)
{
    if (!has_role(source, t, 'S') && !has_role(source, t, 'K')) {
        fail(circuit, "the gate loop has the source of another transistor:", source->name);
    }
    for (size_t i = 0U; i < circuit->count; ++i) {
        const Pin *own = &circuit->pins[i];
        for (size_t k = 0U; k < circuit->count && has_role(own, t, 'K') && !has_role(source, t, 'K'); ++k) {
            const Pin *back = &circuit->pins[k];
            if (back->part[0] == 'U' && is_return(output->name, back->name, false) && on(back, own->net)
                && !on(source, own->net)) {
                fail(circuit, "the gate loop does not have the source for the driver:", own->name);
            }
        }
    }
}

/* The loop of a gate must be closed: the output, its resistor if there is one, the gate, the
 * source, the shunt if there is one, and the return pin of the same IC. */
static void check_gate_loop(const Circuit *circuit, const Pin *const *pins, size_t count)
{
    const char *net = pins[0]->net;
    size_t at = through_resistor(pins, count, 1U, &net);
    if (count < at + 3U || pins[0]->part[0] != 'U' || pins[at]->role[0] != 'G' || !on(pins[at], net)) {
        fail(circuit, "a gate loop has other objects:", pins[1]->part);
        return;
    }
    const int t = pins[at]->t[0];
    const Pin *source = pins[at + 1U];
    const Pin *back = pins[count - 1U];
    net = source->net;
    at = through_resistor(pins, count, at + 2U, &net);
    check_source(circuit, pins[0], source, t);
    if (at != count - 1U || !on(back, net) || strcmp(back->part, pins[0]->part) != 0
        || !is_return(pins[0]->name, back->name, has_ground_capacitor(circuit, source->net))) {
        fail(circuit, "the gate loop has a wrong return pin:", back->name);
    }
    if (!is_switch(circuit, t)) {
        fail(circuit, "a transistor in a power path has a gate loop:", pins[0]->name);
    }
}

/* The nets with a current: the switch net, the other end of its inductor, and the supplies
 * of its loops. */
static void check_current(const Circuit *circuit, const char *name, const char *sw, size_t first)
{
    const char *net = net_of(circuit, name);
    bool good = (bool)(strcmp(net, sw) == 0 || connects(circuit, 'L', sw, net));
    for (size_t i = first; i < loops.count; ++i) {
        good = (bool)(good || on(loops.pins[i][0], net));
    }
    /* An inverting converter has no loop here, but its supply has a current. */
    for (size_t i = 0U; i < circuit->count && connects(circuit, 'L', sw, "GND"); ++i) {
        good = (bool)(good || (on(&circuit->pins[i], net) && is_supply(circuit, net)
                               && reaches(circuit, &circuit->pins[i], sw, true)));
    }
    if (!good) {
        fail(circuit, "a net has no current of this converter:", net);
    }
}

/* Read the pins of a loop. Return their number, or 0 for another object. */
static size_t read_loop(const Circuit *circuit, const CpObligation *item, const Pin *pins[LOOP_PINS])
{
    size_t count = 0U;
    for (size_t k = 0U; k < item->object_count && count < (size_t)LOOP_PINS; ++k) {
        const CpOblObject *object = cp_obl_object(&set, item, k);
        if (object->role != CP_OBL_ROLE_SUBJECT) {
            continue;
        }
        pins[count] = find_pin(circuit, object->name);
        if (pins[count] == NULL) {
            return 0U;
        }
        count++;
    }
    return count;
}

static void check_loops(const Circuit *circuit, const CpRecogMatch *match, const char *net)
{
    const bool converter = (bool)(match->kind == CP_RECOG_CONVERTER);
    const size_t first = loops.count;
    for (size_t pass = 0U; pass < 2U; ++pass) {
        for (size_t i = 0U; i < match->number_count; ++i) {
            const CpObligation *item = &set.items[result.numbers[match->first_number + i] - 1U];
            if (pass == 1U && converter && item->rule == CP_OBL_CURRENT_COPPER_WIDTH) {
                check_current(circuit, cp_obl_object(&set, item, 0U)->name, net, first);
            }
            if (pass == 1U || item->rule != CP_OBL_SWITCHING_LOOP_LENGTH || loops.count >= (size_t)LOOPS) {
                continue;
            }
            const Pin **pins = loops.pins[loops.count];
            size_t count = read_loop(circuit, item, pins);
            if (count < 4U) {
                fail(circuit, "a loop has no usable objects", match->name);
                continue;
            }
            loops.sizes[loops.count] = count;
            loops.count++;
            if (!converter) {
                check_gate_loop(circuit, pins, count);
            } else if (!is_power_loop(circuit, pins, count, net)) {
                fail(circuit, "the power loop is not closed at", net);
            }
        }
    }
    if (loops.count == first && !(converter && connects(circuit, 'L', net, "GND"))) {
        fail(circuit, "a certain match has no loop:", match->name);
    }
}

/* Each sentence "Q1 switches SW." must be true. */
static void check_switches(const Circuit *circuit, const CpRecogMatch *match, const char *net)
{
    for (size_t i = 0U; i < match->fact_count; ++i) {
        const char *fact = match->facts[i];
        const char *verb = strstr(fact, " switches ");
        bool good = (bool)(verb == NULL || fact[0] != 'Q');
        for (size_t k = 0U; k < circuit->count && !good; ++k) {
            const Pin *pin = &circuit->pins[k];
            good = (bool)(strncmp(pin->part, fact, (size_t)(verb - fact)) == 0 && on(pin, net)
                          && (pin->role[0] == 'S' || pin->role[0] == 'D'));
        }
        if (!good) {
            fail(circuit, "a sentence is wrong:", fact);
        }
    }
}

/* The object of an obligation with this role, or NULL. at is its place among them. */
static const CpOblObject *object_at(const CpObligation *item, CpOblRole role, size_t at)
{
    for (size_t i = 0U; i < item->object_count; ++i) {
        const CpOblObject *object = cp_obl_object(&set, item, i);
        if (object->role == role && at-- == 0U) {
            return object;
        }
    }
    return NULL;
}

/* True if the IC has a ground pin on the net. */
static bool has_ground_pin(const Circuit *circuit, const char *part, const char *net)
{
    for (size_t i = 0U; i < circuit->count; ++i) {
        const Pin *pin = &circuit->pins[i];
        if (strcmp(pin->part, part) == 0 && on(pin, net)
            && (strcmp(pin->type, "power_in") == 0 || strncmp(pin->name, "VSS", 3U) == 0)) {
            return is_ground(net);
        }
    }
    return false;
}

/* The capacitor for a supply pin goes from the net of this pin to a ground of the same IC. The
 * obligations for its vias must name the same capacitor and the same ground. */
static void check_decoupling(const Circuit *circuit, const CpRecogMatch *match)
{
    char caps[LOOPS][TEXT];
    size_t count = 0U;
    for (size_t pass = 0U; pass < 2U; ++pass) {
        for (size_t i = 0U; i < match->number_count; ++i) {
            const CpObligation *item = &set.items[result.numbers[match->first_number + i] - 1U];
            const bool supply = (bool)(item->rule == CP_OBL_DECOUPLING_PIN_DISTANCE
                                       || item->rule == CP_OBL_DECOUPLING_LOOP_INDUCTANCE);
            const CpOblObject *served = object_at(item, CP_OBL_ROLE_SERVES, 0U);
            const CpOblObject *ground = object_at(item, CP_OBL_ROLE_REFERENCE, 0U);
            const Pin *cap = find_pin(circuit, object_at(item, CP_OBL_ROLE_SUBJECT, 0U)->name);
            const Pin *pin = served == NULL ? NULL : find_pin(circuit, served->name);
            const char *net = ground == NULL ? "" : net_of(circuit, ground->name);
            bool good = (bool)(cap != NULL && cap->part[0] == 'C');
            if (supply != (bool)(pass == 0U)) {
                continue;
            }
            if (supply) {
                good = (bool)(good && pin != NULL && on(cap, pin->net) && is_ground(net)
                              && connects_part(circuit, cap->part, cap->net, net)
                              && has_ground_pin(circuit, pin->part, net));
                copy(caps[count % (size_t)LOOPS], good ? cap->part : "", good ? strlen(cap->part) : 0U);
                count++;
            }
            bool same = supply;
            for (size_t k = 0U; k < count && k < (size_t)LOOPS && good; ++k) {
                same = (bool)(same || strcmp(caps[k], cap->part) == 0);
            }
            if (!good || !same || (item->rule == CP_OBL_DECOUPLING_OWN_GROUND_VIA && !on(cap, net))) {
                fail(circuit, "an obligation for decoupling has a wrong object:",
                     object_at(item, CP_OBL_ROLE_SUBJECT, 0U)->name);
            }
        }
    }
    if (count == 0U) {
        fail(circuit, "a certain match has no capacitor:", match->name);
    }
}

/* Add the output for one switch net to the list. */
static void add_output(const Circuit *circuit, char out[OUTPUTS], const char *sw, const char *net)
{
    const size_t used = strlen(out);
    if (sw[0] != '\0' && net[0] != '\0') {
        (void)snprintf(out + used, (size_t)OUTPUTS - used, " %s", board_name(circuit, net));
    }
}

/* Write the outputs of the converters of this board. The name of the pattern says if they step
 * the voltage up. Then the output is at the cathode of each diode whose anode is at the switch
 * net, or at the output pin of the IC. If not, it is behind the inductor. */
static void list_outputs(const Circuit *circuit, const Pattern *pattern, char out[OUTPUTS])
{
    const bool up = (bool)(strstr(pattern->name, "step-up") != NULL);
    const char *ends[2] = {"", ""};
    out[0] = '\0';
    for (size_t i = 0U; i < circuit->count; ++i) {
        const Pin *pin = &circuit->pins[i];
        if (strcmp(pin->part, "L1") == 0) {
            ends[pin->number[0] == '1' ? 0U : 1U] = pin->net;
        }
    }
    for (size_t side = 0U; side < 2U && ends[side][0] != '\0'; ++side) {
        const char *sw = ends[side];
        const size_t used = strlen(out);
        (void)snprintf(out + used, (size_t)OUTPUTS - used, "%s%s=", side == 0U ? "" : ";", board_name(circuit, sw));
        const size_t start = strlen(out);
        if (!up) {
            add_output(circuit, out, sw, ends[1U - side]);
        }
        for (size_t i = 0U; i < circuit->count && up; ++i) {
            const Pin *pin = &circuit->pins[i];
            if (strcmp(pin->name, "VOUT") == 0) {
                add_output(circuit, out, sw, pin->net);
            }
            for (size_t k = 0U; k < circuit->count; ++k) {
                const Pin *near = &circuit->pins[k];
                bool cathode = false;
                for (size_t r = 0U; r < 4U; ++r) {
                    cathode = (bool)(cathode || (pin->role[r / 2U] == 'C' && near->role[r % 2U] == 'A'
                                                 && pin->t[r / 2U] == near->t[r % 2U]));
                }
                if (cathode && on(near, sw) && !on(pin, sw)) {
                    add_output(circuit, out, sw, pin->net);
                }
            }
        }
        if (out[start] == ' ') {
            memmove(out + start, out + start + 1U, strlen(out + start));
        }
    }
}

/* Look at each match that is not marked as possible. path: there must be none. */
static void check_matches(const Circuit *circuit, const Pattern *pattern, bool path)
{
    char net[TEXT];
    char outputs[OUTPUTS];
    list_outputs(circuit, pattern, outputs);
    const char *unproven = test_find_unproven(&result, &board.index, &set, outputs);
    if (unproven != NULL) {
        fail(circuit, unproven, outputs);
    }
    loops.count = 0U;
    for (size_t i = 0U; i < result.match_count; ++i) {
        const CpRecogMatch *match = &result.matches[i];
        bool gate = (bool)(match->kind == CP_RECOG_GATE_DRIVER);
        if (match->kind == CP_RECOG_DECOUPLING && !match->possible) {
            supplies++;
            check_decoupling(circuit, match);
        }
        if ((match->kind != CP_RECOG_CONVERTER && !gate) || match->net == CP_BOARD_NONE) {
            continue;
        }
        (void)cp_board_text_copy(&board.index, board.index.nets[match->net].name, net, sizeof net);
        const char *own = net_of(circuit, net);
        if (own != net) {
            copy(net, own, strlen(own));
        }
        check_switches(circuit, match, net);
        if (match->possible) {
            continue;
        }
        certain++;
        if (path) {
            fail(circuit, "a power path has a certain match:", match->name);
        }
        if (!gate && !is_bridge(circuit, net)) {
            fail(circuit, "this is no half bridge:", net);
        }
        check_loops(circuit, match, net);
    }
}

/* ---- Changes ----------------------------------------------------------- */

static size_t list_nets(const Circuit *circuit, char nets[NETS][TEXT])
{
    size_t count = 1U;
    nets[0][0] = '\0'; /* The pin has no connection. */
    for (size_t i = 0U; i < circuit->count; ++i) {
        bool known = false;
        for (size_t k = 0U; k < count; ++k) {
            known = (bool)(known || strcmp(nets[k], circuit->pins[i].net) == 0);
        }
        if (!known && count < (size_t)NETS) {
            copy(nets[count], circuit->pins[i].net, strlen(circuit->pins[i].net));
            count++;
        }
    }
    return count;
}

/* True if the pin is the next one in the text of a loop. at moves behind it. */
static bool is_next(const Circuit *circuit, const Pin *pin, const char **at, bool complete)
{
    const size_t len = strcspn(*at, " |");
    char name[TEXT];
    copy(name, *at, len);
    *at += len + ((*at)[len] == ' ' ? 1U : 0U);
    if (len != 2U) {
        return (bool)(find_pin(circuit, name) == pin);
    }
    if (name[0] == '?') {
        return (bool)(has_role(pin, 0, name[1]) || has_role(pin, 1, name[1]));
    }
    const int t = name[0] - '0';
    bool driver = false;
    /* Another name can hide the source for the driver. Then the other source is correct. */
    for (size_t i = 0U; i < circuit->count; ++i) {
        driver = (bool)(driver || (has_role(&circuit->pins[i], t, 'K') && (complete || !has_role(pin, t, 'S'))));
    }
    return has_role(pin, t, name[1] == 'K' && !driver ? 'S' : name[1]);
}

/* True if the loop with this number is the one at the start of the text. */
static bool is_loop(const Circuit *circuit, size_t number, const char *text, bool complete)
{
    const char *at = text;
    bool several = false;
    for (size_t i = 0U; i < circuit->count; ++i) {
        several = (bool)(several || strcmp(circuit->pins[i].part, "Q2") == 0);
    }
    for (size_t i = 0U; i < loops.sizes[number]; ++i) {
        while (*at == '~') {
            at += several ? 1U : strcspn(at, " ") + 1U;
            if (several) {
                break;
            }
        }
        if (*at == '\0' || *at == '|' || !is_next(circuit, loops.pins[number][i], &at, complete)) {
            return false;
        }
    }
    return (bool)(*at == '\0' || *at == '|');
}

/* Each loop must be in the table of the circuit. complete: each loop of the table must also
 * be there. */
static void check_table(const Circuit *circuit, const char *texts, bool complete)
{
    bool used[LOOPS] = {false};
    for (const char *text = texts; *text != '\0';) {
        bool found = false;
        for (size_t i = 0U; i < loops.count && !found; ++i) {
            found = (bool)(!used[i] && is_loop(circuit, i, text, complete));
            used[i] = (bool)(used[i] || found);
        }
        if (!found && complete) {
            fail(circuit, "the complete circuit does not have its loop", text);
        }
        text += strcspn(text, "|");
        text += *text == '|' ? 1U : 0U;
    }
    /* A transistor can have two gate pins, so a loop can be there two times. */
    for (const char *text = texts; *text != '\0'; text += *text == '|' ? 1U : 0U) {
        for (size_t i = 0U; i < loops.count; ++i) {
            used[i] = (bool)(used[i] || is_loop(circuit, i, text, complete));
        }
        text += strcspn(text, "|");
    }
    for (size_t i = 0U; i < loops.count; ++i) {
        if (!used[i]) {
            fail(circuit, "the circuit does not have the loop with", loops.pins[i][1]->part);
        }
    }
}

/* What the board is: the circuit of the table, or one with another connection. */
typedef enum {
    STATE_SAME,     /* The names of its pins and nets and its capacitors can differ. */
    STATE_COMPLETE, /* Nothing differs. */
    STATE_CHANGED
} State;

static void check_circuit(const Circuit *circuit, const Package *package, const Pattern *pattern, State state)
{
    if (!run(circuit)) {
        fail(circuit, "the search stopped:", error.message);
        return;
    }
    check_matches(circuit, pattern, (bool)(pattern->kind == KIND_NEVER || (pattern->kind == KIND_PATH && state != STATE_CHANGED)));
    if (state != STATE_CHANGED) {
        check_table(circuit, pattern->loops,
                    (bool)(pattern->kind == KIND_SWITCH && package->clear && state == STATE_COMPLETE));
    }
}

/* The boards of one circuit in one package. */
typedef struct {
    const Package *package;
    const Pattern *pattern;
    Circuit circuit;
    char name[160];
} Family;

/* True for a pin of the package. */
static bool in_package(const Family *family, const Pin *pin)
{
    return (bool)(pin->part[0] == (family->package->value == NULL ? 'Q' : 'D') && pin->part[1] != '9');
}

/* True if this run takes the next changed board. */
static bool takes_next(void)
{
    turn++;
    return (bool)(long_run || turn % (size_t)SHARE == 0U);
}

/* Put pins on other nets. Each package takes other ones of these changes: phase is
 * different for each package. */
static void change_nets(const Family *family, size_t phase)
{
    static Circuit changed;
    const Circuit *circuit = &family->circuit;
    char nets[NETS][TEXT];
    size_t count = list_nets(circuit, nets);
    for (size_t i = 0U; i < circuit->count; ++i) {
        for (size_t k = 0U; k < count; ++k) {
            const size_t step = in_package(family, &circuit->pins[i]) ? (size_t)PACKAGE_STEP : (size_t)CHANGE_STEP;
            if ((i + k + phase) % step != 0U || strcmp(nets[k], circuit->pins[i].net) == 0 || !takes_next()) {
                continue;
            }
            changed = *circuit;
            copy(changed.pins[i].net, nets[k], strlen(nets[k]));
            (void)snprintf(label, sizeof label, "%s, %s.%s on \"%s\"", family->name, changed.pins[i].part,
                           changed.pins[i].number, nets[k]);
            check_circuit(&changed, family->package, family->pattern, STATE_CHANGED);
        }
    }
}

/* Change the name of one pin of the package so that it says less, or says it with another
 * word. */
static void change_names(const Family *family, size_t phase)
{
    static const char roles[] = "SDGKAC";
    static const char *const words[] = {"Source", "Drain", "Gate", "Kelvin", "Anode", "Cathode", "Pin"};
    static Circuit changed;
    const Circuit *circuit = &family->circuit;
    for (size_t i = 0U; i < circuit->count; ++i) {
        const Pin *pin = &circuit->pins[i];
        char stem[TEXT];
        const char *digit = pin->name + strcspn(pin->name, "0123456789");
        copy(stem, pin->name, (size_t)(digit - pin->name));
        char names[8][TEXT] = {"", "X"};
        copy(names[2], stem, strlen(stem));
        (void)snprintf(names[3], sizeof names[3], "%.4s%.4s", digit, stem);  /* "1S" */
        (void)snprintf(names[4], sizeof names[4], "%.6s_%.4s", stem, digit); /* "S_1" */
        (void)snprintf(names[5], sizeof names[5], "%.6sA", stem);
        const char *word = words[pin->role[0] == '\0' ? 6U : strcspn(roles, pin->role)];
        (void)snprintf(names[6], sizeof names[6], "%s%.4s", word, digit);
        copy(names[7], word, strlen(word));
        for (size_t k = (i + phase) % (size_t)PACKAGE_STEP; k < 8U && in_package(family, pin); k += (size_t)PACKAGE_STEP) {
            if (!takes_next()) {
                continue;
            }
            changed = *circuit;
            copy(changed.pins[i].name, names[k], strlen(names[k]));
            (void)snprintf(label, sizeof label, "%s, %s.%s with the name \"%s\"", family->name, pin->part, pin->number,
                           names[k]);
            check_circuit(&changed, family->package, family->pattern, STATE_SAME);
        }
    }
}

/* Exchange the nets of two pins of the package. */
static void change_roles(const Family *family)
{
    static Circuit changed;
    const Circuit *circuit = &family->circuit;
    for (size_t i = 0U; i < circuit->count; ++i) {
        for (size_t k = i + 1U; k < circuit->count && in_package(family, &circuit->pins[i]); ++k) {
            if (!in_package(family, &circuit->pins[k]) || strcmp(circuit->pins[i].net, circuit->pins[k].net) == 0
                || !takes_next()) {
                continue;
            }
            changed = *circuit;
            copy(changed.pins[i].net, circuit->pins[k].net, strlen(circuit->pins[k].net));
            copy(changed.pins[k].net, circuit->pins[i].net, strlen(circuit->pins[i].net));
            (void)snprintf(label, sizeof label, "%s, %s.%s and %s.%s exchanged", family->name, circuit->pins[i].part,
                           circuit->pins[i].number, circuit->pins[k].part, circuit->pins[k].number);
            check_circuit(&changed, family->package, family->pattern, STATE_CHANGED);
        }
    }
}

/* The same numbers in each run. */
static size_t next_random(size_t limit)
{
    static uint32_t state = 1U;
    state = (state * UINT32_C(1103515245)) + 12345U;
    return (size_t)(state >> 16U) % limit;
}

/* Give half of the nets the name that KiCad gives a net without a label. Ground keeps its
 * name, because no rule finds ground without it. */
static void rename_nets(Circuit *circuit)
{
    char nets[NETS][TEXT];
    size_t count = list_nets(circuit, nets);
    circuit->renamed = 0U;
    for (size_t i = 1U; i < count; ++i) {
        size_t first = 0U;
        while (!on(&circuit->pins[first], nets[i])) {
            first++;
        }
        if (is_ground(nets[i]) || next_random(2U) == 0U) {
            continue;
        }
        copy(circuit->nets[circuit->renamed], nets[i], strlen(nets[i]));
        const Pin pin = circuit->pins[first];
        (void)snprintf(circuit->names[circuit->renamed], sizeof circuit->names[0], "Net-(%.4s-%.4s)", pin.part,
                       pin.number);
        circuit->renamed++;
    }
}

/* Copy a circuit without a third of its capacitors. */
static void remove_capacitors(const Circuit *circuit, Circuit *out)
{
    bool keep = true;
    *out = *circuit;
    out->count = 0U;
    for (size_t i = 0U; i < circuit->count; ++i) {
        if (circuit->heads[i][0] != '\0') {
            keep = (bool)(circuit->pins[i].part[0] != 'C' || next_random(3U) != 0U);
        }
        if (keep) {
            out->pins[out->count] = circuit->pins[i];
            memcpy(out->heads[out->count], circuit->heads[i], sizeof out->heads[0]);
            out->count++;
        }
    }
}

/* Boards with automatic net names and without some capacitors. Half of them also have one
 * other connection. */
static void change_at_random(const Family *family)
{
    static Circuit changed;
    char nets[NETS][TEXT];
    size_t count = list_nets(&family->circuit, nets);
    for (size_t i = 0U; i < (long_run ? (size_t)RANDOM_BOARDS : 2U); ++i) {
        bool same = (bool)(i % 2U == 0U);
        remove_capacitors(&family->circuit, &changed);
        rename_nets(&changed);
        size_t pin = next_random(changed.count);
        const char *net = nets[next_random(count)];
        (void)snprintf(label, sizeof label, "%s, random %zu, %s.%s on \"%s\"", family->name, i, changed.pins[pin].part,
                       changed.pins[pin].number, same ? "the same net" : net);
        if (!same) {
            copy(changed.pins[pin].net, net, strlen(net));
        }
        check_circuit(&changed, family->package, family->pattern, same ? STATE_SAME : STATE_CHANGED);
    }
}

/* Give each capacitor another place. The other parts are near the first one. */
static void move_capacitors(Circuit *circuit)
{
    for (size_t i = 0U; i < circuit->count; ++i) {
        char *head = circuit->heads[i];
        if (head[0] == 'C') {
            (void)snprintf(head, sizeof circuit->heads[0], "%s|C|%s|s1|%zu|%zu|0", circuit->pins[i].part,
                           circuit->pins[i].value, next_random(60U) * 1000U, next_random(60U) * 1000U);
        }
    }
}

/* Add up to three capacitors to each net that has one to ground. first is the first ground
 * that they can have. */
static void add_capacitors(Circuit *circuit, size_t first)
{
    const size_t own = circuit->count;
    unsigned number = 30U;
    for (size_t i = 0U; i + 1U < own; ++i) {
        if (circuit->heads[i][0] != 'C' || !is_ground(circuit->pins[i + 1U].net)) {
            continue;
        }
        for (size_t k = 1U + next_random((size_t)MORE); k > 0U && circuit->count + 2U <= (size_t)PINS; --k) {
            for (size_t side = 0U; side < 2U; ++side) {
                Pin *pin = &circuit->pins[circuit->count];
                *pin = circuit->pins[i + side];
                (void)snprintf(pin->part, sizeof pin->part, "C%u", number);
                circuit->heads[circuit->count][0] = side == 0U ? 'C' : '\0';
                circuit->heads[circuit->count][1] = '\0';
                circuit->count++;
            }
            const char *ground = grounds[first + next_random((size_t)GROUNDS - first)];
            copy(circuit->pins[circuit->count - 1U].net, ground, strlen(ground));
            number++;
        }
    }
    move_capacitors(circuit);
}

/* Put each ground pin on one of the three grounds. */
static void change_grounds(Circuit *circuit)
{
    for (size_t i = 0U; i < circuit->count; ++i) {
        const char *ground = grounds[next_random((size_t)GROUNDS)];
        if (is_ground(circuit->pins[i].net)) {
            copy(circuit->pins[i].net, ground, strlen(ground));
        }
    }
}

/* Boards with several capacitors and several grounds for each supply. The capacitors to a
 * ground that the circuit does not use change nothing, at each place. A second run keeps the
 * obligations of the first one, also if a capacitor moves. If the ground pins of the circuit
 * change, no obligation can keep a capacitor to a wrong ground. */
static void change_supplies(const Family *family)
{
    static Circuit changed;
    for (size_t i = 0U; i < (long_run ? (size_t)SUPPLY_BOARDS : 1U); ++i) {
        changed = family->circuit;
        add_capacitors(&changed, 1U);
        (void)snprintf(label, sizeof label, "%s, more capacitors %zu", family->name, i);
        check_circuit(&changed, family->package, family->pattern, STATE_COMPLETE);
        move_capacitors(&changed);
        second_run = true;
        (void)snprintf(label, sizeof label, "%s, capacitors moved %zu", family->name, i);
        check_circuit(&changed, family->package, family->pattern, STATE_COMPLETE);
        second_run = false;
        if (result.added != 0U) {
            fail(&changed, "a second run adds an obligation", "");
        }
    }
    for (size_t i = 0U; i < (long_run ? (size_t)GROUND_BOARDS : 1U); ++i) {
        changed = family->circuit;
        add_capacitors(&changed, 0U);
        change_grounds(&changed);
        (void)snprintf(label, sizeof label, "%s, several grounds %zu", family->name, i);
        check_circuit(&changed, family->package, family->pattern, STATE_CHANGED);
        change_grounds(&changed);
        second_run = true;
        (void)snprintf(label, sizeof label, "%s, other grounds %zu", family->name, i);
        check_circuit(&changed, family->package, family->pattern, STATE_CHANGED);
        second_run = false;
    }
}

/* Add a pin at the end of the first IC. */
static bool insert_pin(Circuit *circuit, const char *name, const char *net)
{
    size_t at = 0U;
    while (at < circuit->count && strcmp(circuit->pins[at].part, "U1") != 0) {
        at++;
    }
    while (at < circuit->count && strcmp(circuit->pins[at].part, "U1") == 0) {
        at++;
    }
    if (at == 0U || circuit->count + 1U > (size_t)PINS || strcmp(circuit->pins[at - 1U].part, "U1") != 0) {
        return false;
    }
    memmove(&circuit->pins[at + 1U], &circuit->pins[at], (circuit->count - at) * sizeof circuit->pins[0]);
    memmove(circuit->heads[at + 1U], circuit->heads[at], (circuit->count - at) * sizeof circuit->heads[0]);
    Pin *pin = &circuit->pins[at];
    *pin = circuit->pins[at - 1U];
    circuit->heads[at][0] = '\0';
    copy(pin->number, "90", 2U);
    copy(pin->name, name, strlen(name));
    copy(pin->type, "input", 5U);
    copy(pin->net, net, strlen(net));
    circuit->count++;
    return true;
}

/* Give the IC of a converter one more pin with the name of a feedback pin. It measures the input,
 * another supply or a signal. The divider of the output then has one upper
 * resistor, two of them, or a ferrite bead before it. With the last two, no pin reads the output
 * directly, so no obligation can name a feedback net. */
static void change_feedback(const Family *family)
{
    static const char *const names[] = {"ADJ", "FB", "VSENSE", "INV", "VFB", "FB2"};
    static const char *const uppers[] = {
        "", "R8|R|10k\n.1||passive|MID\n.2||passive|", "FB8|L_0805|600R@100MHz\n.1||passive|MID\n.2||passive|"};
    static Circuit changed;
    const bool up = (bool)(strstr(family->pattern->name, "step-up") != NULL);
    const char *const others[] = {up ? "+3V3" : "HV", "+9V", "DET"};
    const size_t first = next_random((size_t)SENSED);
    if (!up && strstr(family->pattern->name, "step-down") == NULL) {
        return;
    }
    for (size_t i = 0U; i < (long_run ? (size_t)SENSED : 1U); ++i) {
        const size_t kind = (first + i) % (size_t)SENSED;
        const char *name = names[next_random(sizeof names / sizeof names[0])];
        const char *other = others[kind / 3U];
        char text[128];
        changed = family->circuit;
        bool made = insert_pin(&changed, name, "SNS9");
        (void)snprintf(text, sizeof text, "R7|R|24k\n.1||passive|SNS9\n.2||passive|%s\n", other);
        made = (bool)(made && add_text(&changed, text));
        for (size_t k = 0U; k < changed.count && made && kind % 3U > 0U; ++k) {
            Pin *pin = &changed.pins[k];
            const char *output = up ? "HV" : "+3V3";
            if (strcmp(pin->part, "R2") == 0 && on(pin, output)) {
                copy(pin->net, "MID", 3U);
                (void)snprintf(text, sizeof text, "%s%s\n", uppers[kind % 3U], output);
                made = add_text(&changed, text);
            }
        }
        (void)snprintf(label, sizeof label, "%s, a pin %s measures %s, divider %zu", family->name, name, other, kind % 3U);
        if (!made) {
            fail(&changed, "the board has too many pins", "");
            continue;
        }
        check_circuit(&changed, family->package, family->pattern, STATE_SAME);
    }
}

static void check_pattern(const Package *package, const Pattern *pattern, size_t phase)
{
    static Family family;
    const bool diodes = (bool)(pattern->nets[0][2] == NULL);
    memset(&family, 0, sizeof family);
    family.package = package;
    family.pattern = pattern;
    if (diodes != (bool)(package->value != NULL) || !add_package(&family.circuit, package, pattern)) {
        return;
    }
    (void)snprintf(family.name, sizeof family.name, "%s, %s", pattern->name, package->name);
    (void)snprintf(label, sizeof label, "%s", family.name);
    if (!add_text(&family.circuit, pattern->others)) {
        fail(&family.circuit, "the board has too many pins", "");
        return;
    }
    check_circuit(&family.circuit, package, pattern, STATE_COMPLETE);
    change_nets(&family, phase);
    change_names(&family, phase);
    change_roles(&family);
    change_at_random(&family);
    change_supplies(&family);
    change_feedback(&family);
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; ++i) {
        print_all = (bool)(print_all || strcmp(argv[i], "--all") == 0);
        long_run = (bool)(long_run || strcmp(argv[i], "--long") == 0);
        if (strcmp(argv[i], "--all") != 0 && strcmp(argv[i], "--long") != 0) {
            printf("Usage: copperline-recognise-property-tests [--long] [--all]\n");
            return 2;
        }
    }
    for (size_t i = 0U; i < sizeof packages / sizeof packages[0]; ++i) {
        for (size_t k = 0U; k < sizeof patterns / sizeof patterns[0]; ++k) {
            check_pattern(&packages[i], &patterns[k], i);
        }
    }
    printf("%zu boards, %zu complete matches, %zu for decoupling, %zu failures\n", boards, certain, supplies, failures);
    const size_t least = long_run ? 40000U : 3000U;
    return failures == 0U && boards > least && certain > least && supplies > least ? 0 : 1;
}
