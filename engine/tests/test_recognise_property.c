/* Property test for the recognition of transistor circuits.
 *
 * Usage: copperline-recognise-property-tests [--all]
 *
 * Each board is a known circuit in a transistor package with real pin names of the KiCad
 * 10 symbol libraries. The test then changes one connection, or it changes one pin name
 * so that the name says less. The tables of this file say which pins are one transistor,
 * so the check reads no pin name of a transistor. The property: a match that is not
 * marked as possible is a real circuit, and each object of its loops is correct.
 * The boards without a change must have their complete matches, thus a rule that always
 * says "possible" also fails. --all prints each failure. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recognise_board.h"
#include "../src/layout_obligation.h"
#include "../src/recognise.h"

enum {
    PINS = 96,
    NETS = 32,
    TEXT = 16,
    BOARD_CAP = 16384,
    PRINTED = 40,
    LOOP_PINS = 16
};

/* A pin of a board. t is the transistor and role its function: G, S, D or K, the source
 * for the driver. A joined pin has two. */
typedef struct {
    char part[TEXT];
    char number[TEXT];
    char name[TEXT];
    char type[TEXT];
    char net[TEXT];
    char role[2];
    int t[2];
} Pin;

typedef struct {
    char heads[PINS][64]; /* The line of the part before each pin, or empty. */
    Pin pins[PINS];
    size_t count;
} Circuit;

/* The pins of a package: number, name, and then transistor and role for each function.
 * A line with '|' starts another part. clear: the names show the transistors, so the
 * matches of an unchanged circuit are complete. */
typedef struct {
    const char *name;
    const char *pins;
    bool clear;
} Package;

static const Package packages[] = {
    {"two single transistors", "1 S 0S,2 G 0G,3 D 0D|1 S 1S,2 G 1G,3 D 1D", true},
    {"two transistors with a driver source", "1 D 0D,2 S 0S,3 DS 0K,4 G 0G|1 G 1G,2 KS 1K,3 S 1S,4 D 1D", true},
    {"two bipolar transistors", "1 G 0G,2 C 0D,3 E 0S|1 G 1G,2 C 1D,3 E 1S", true},
    {"PGA26E07BA", "1 D 0D,4 D 0D,5 S2 0S,7 S1 0K,8 G 0G,9 S2 0S|1 D 1D,4 D 1D,5 S2 1S,7 S1 1K,8 G 1G,9 S2 1S", true},
    {"FDS6890A", "1 S1 0S,2 G1 0G,3 S2 1S,4 G2 1G,5 D2 1D,6 D2 1D,7 D1 0D,8 D1 0D", true},
    {"IF3602", "1 S1 0S,2 D1 0D,3 G1 0G,5 S2 1S,6 D2 1D,7 G2 1G,9 CASE -,8 NC -", true},
    {"BSD235C", "1 SN 0S,2 GN 0G,6 DN 0D,3 DP 1D,4 SP 1S,5 GP 1G", true},
    {"DMG9926UDM", "1 D1 0D,2 S1/D2 0S1D,3 S2 1S,4 G2 1G,5 S1/D2 0S1D,6 G1 0G", true},
    {"IRFI4019H", "1 S2 1S,2 G2 1G,3 S1/D2 0S1D,4 G1 0G,5 D1 0D", true},
    {"DMN32D2LDF", "1 G1 0G,2 S 0S1S,3 G2 1G,4 D2 1D,5 D1 0D", true},
    {"IRF6802SD", "1 D 0D1D,2 G1 0G,3 S1 0S,1 D 0D1D,4 G2 1G,5 S2 1S", true},
    {"Q_Dual_NMOS_G1S2G2D2S1D1", "1 G 0G,5 S 0S,6 D 0D,2 S 1S,3 G 1G,4 D 1D", false},
    {"Q_Dual_NMOS_S1G1S2G2D2D2D1D1", "1 S 0S,2 G 0G,3 S 1S,4 G 1G,5 D 1D,6 D 1D,7 D 0D,8 D 0D", false},
    {"module with emitters and a thermistor", "1 C1 0D,2 G1 0G,3 E1/C2 0S1D,4 G2 1G,5 E2 1S,6 T1 -,7 T2 -", true},
    {"module with a joined name", "1 C1 0D,2 G1 0G,3 C2E1 0S1D,4 G2 1G,5 E2 1S", true},
    {"module with two driver sources", "1 C1 0D,2 G1 0G,3 KE1 0K,4 E1 0S,5 C2 1D,6 G2 1G,7 KE2 1K,8 E2 1S", true},
    {"module with one driver source", "1 C1 0D,2 G1 0G,3 E1/C2 0S1D,4 G2 1G,5 E2 1S,6 KE2 1K", true},
    {"module with words", "1 Drain1 0D,2 Gate1 0G,3 Source1 0S,4 Drain2 1D,5 Gate2 1G,6 Source2 1S", true},
    {"module with power names", "1 P 0D,2 G1 0G,3 OUT 0S1D,4 G2 1G,5 N 1S", false},
    {"module with one unknown driver source", "1 D1 0D,2 G1 0G,3 S1 0S,4 KS 1K,5 D2 1D,6 G2 1G,7 S2 1S", false},
    {"dual gate transistor", "1 D 0D,2 S 0S,3 G1 0G,4 G2 0G|1 S 1S,2 G 1G,3 D 1D", true},
    {"dual bipolar transistor", "1 B1 0G,5 E1 0S,6 C1 0D,2 E2 1S,3 B2 1G,4 C2 1D", false},
    {"MAT02", "1 C 0D,2 B 0G,3 E 0S,4 E 1S,5 B 1G,6 C 1D", false},
    {"packages without pin names", "1  0S,2  0G,3  0D|1  1S,2  1G,3  1D", false}
};

/* A circuit: the nets of S, D, G and K of the two transistors, and the other parts. The
 * converters and gate drivers that a clear package must have are in expected. NULL: they
 * are different for one and two packages. */
typedef struct {
    const char *name;
    const char *nets[2][4];
    const char *others;
    const char *expected;
} Pattern;

#define DRIVER(back, com) \
    "U1|SOIC-14|IR2110\n.7|HO|output|HO\n.5|VS|passive|" back "\n.6|VB|passive|VB\n.1|LO|output|LO\n" \
    ".2|COM|power_in|" com "\n.3|VCC|power_in|+15V\n.10|HIN|input|HIN\n.12|LIN|input|LIN\n" \
    "C2|C|1u\n.1||passive|+15V\n.2||passive|GND\nC3|C|1u\n.1||passive|VB\n.2||passive|" back "\n"
#define CONTROLLER(gate, back) \
    "U1|SOIC-8|CTRL\n.1|VCC|power_in|+15V\n.2|GND|power_in|GND\n.3|FB|input|FB\n.4|" gate "\n.5|VS|passive|" back "\n" \
    ".6|VB|passive|VB\nC2|C|1u\n.1||passive|+15V\n.2||passive|GND\nR1|R|10k\n.1||passive|FB\n.2||passive|GND\n" \
    "R2|R|10k\n.1||passive|DET\n.2||passive|+3V3\nJ1|Conn|X\n.1||passive|ON\n"
#define SUPPLY "C1|C|10u\n.1||passive|HV\n.2||passive|GND\n"
#define MOTOR "J1|Conn|M\n.1|P|passive|SW\n"
#define OUTPUT "L1|L|10u\n.1||passive|SW\n.2||passive|+3V3\nC4|C|22u\n.1||passive|+3V3\n.2||passive|GND\n"
#define PROCESSOR(one, two) \
    "U1|LQFP|MCU\n.1|VDD|power_in|+3V3\n.2|VSS|power_in|GND\n.3|PA0|output|" one "\n.4|PA1|output|" two "\n"

/* The nets in the order of the functions "SDGK". */
static const Pattern patterns[] = {
    {"half bridge", {{"SW", "HV", "HO", "SW"}, {"GND", "SW", "LO", "GND"}},
     DRIVER("SW", "GND") SUPPLY MOTOR, "converter SW;gate_driver U1;gate_driver U1;"},
    {"half bridge, low transistor first", {{"GND", "SW", "LO", "GND"}, {"SW", "HV", "HO", "SW"}},
     DRIVER("SW", "GND") SUPPLY MOTOR, "converter SW;gate_driver U1;gate_driver U1;"},
    {"half bridge with a shunt", {{"SW", "HV", "HO", "SW"}, {"SHN", "SW", "LO", "KL"}},
     DRIVER("VSR", "KL") SUPPLY MOTOR "R1|R_2512|5m\n.1||passive|SHN\n.2||passive|GND\n"
     "R5|R|10\n.1||passive|VSR\n.2||passive|SW\n", "converter SW;gate_driver U1;gate_driver U1;"},
    {"step-down converter", {{"SW", "HV", "HO", "SW"}, {"GND", "SW", "LO", "GND"}},
     DRIVER("SW", "GND") SUPPLY OUTPUT, "converter L1;gate_driver U1;gate_driver U1;"},
    {"step-down converter with a detector", {{"GND", "SW", "LO", "GND"}, {"GND", "DET", "SW", "GND"}},
     "Q9|SO-8|N\n.1|S|passive|SW\n.4|G|input|HO\n.5|D|passive|HV\nR9|R|10k\n.1||passive|DET\n"
     ".2||passive|+3V3\n" DRIVER("SW", "GND") SUPPLY OUTPUT, "converter L1;gate_driver U1;gate_driver U1;"},
    {"step-down converter with a diode", {{"SW", "HV", "HO", "SW"}, {"GND", "DET", "ON", "GND"}},
     "D1|D_SMA|SS34\n.1|K|passive|SW\n.2|A|passive|GND\n" CONTROLLER("HO|output|HO", "SW") SUPPLY OUTPUT,
     "converter L1;gate_driver U1;"},
    {"step-up converter with a diode", {{"GND", "SW", "LO", "GND"}, {"GND", "DET", "ON", "GND"}},
     "D1|D_SMA|SS34\n.1|K|passive|HV\n.2|A|passive|SW\n" CONTROLLER("GATE|output|LO", "X") SUPPLY OUTPUT,
     "converter L1;gate_driver U1;"},
    {"load switch", {{"HV", "LOAD", "GP", "HV"}, {"GND", "GP", "ON", "GND"}},
     PROCESSOR("ON", "X") SUPPLY "R2|R|10k\n.1||passive|HV\n.2||passive|GP\nJ1|Conn|X\n.1||passive|LOAD\n", ""},
    {"load switch, N transistor first", {{"GND", "GP", "ON", "GND"}, {"HV", "LOAD", "GP", "HV"}},
     PROCESSOR("ON", "X") SUPPLY "R2|R|10k\n.1||passive|HV\n.2||passive|GP\nJ1|Conn|X\n.1||passive|LOAD\n", ""},
    {"two low transistors", {{"GND", "LA", "HO", "GND"}, {"GND", "LB", "LO", "GND"}},
     "U1|SOIC-8|MIC4427\n.2|INA|input|IA\n.3|GND|power_in|GND\n.4|INB|input|IB\n.5|OUTB|output|LO\n"
     ".6|V_{S}|power_in|+15V\n.7|OUTA|output|HO\nC2|C|1u\n.1||passive|+15V\n.2||passive|GND\n" SUPPLY
     "J1|Conn|M\n.1|1|passive|LA\n.2|2|passive|LB\n.3|3|passive|HV\n", "gate_driver U1;gate_driver U1;"},
    {"two transistors with one drain", {{"BM", "MID", "HO", "BM"}, {"PM", "MID", "LO", "PM"}},
     PROCESSOR("HO", "LO") SUPPLY "J1|Conn|X\n.1||passive|BM\n.2||passive|PM\n", ""},
    {"two supplies to one output", {{"HV", "LOAD", "HO", "HV"}, {"+3V3", "LOAD", "LO", "+3V3"}},
     PROCESSOR("HO", "LO") SUPPLY "C4|C|1u\n.1||passive|+3V3\n.2||passive|GND\nJ1|Conn|X\n.1||passive|LOAD\n", ""},
    {"half bridge with a P transistor", {{"HV", "SW", "HO", "HV"}, {"GND", "SW", "LO", "GND"}},
     PROCESSOR("HO", "LO") SUPPLY MOTOR, "converter SW;"},
    {"half bridge with an isolated driver", {{"SW", "HV", "HO", "SW"}, {"GND", "SW", "LO", "GND"}},
     "U1|SOIC-16W|UCC21520\n.1|INA|input|IA\n.2|INB|input|IB\n.3|VCCI|power_in|+3V3\n.4|GND|power_in|GND\n"
     ".9|VSSB|passive|GND\n.10|OUTB|output|LO\n.11|VDDB|power_in|+15V\n.14|VSSA|passive|SW\n"
     ".15|OUTA|output|HO\n.16|VDDA|power_in|VB\nC2|C|1u\n.1||passive|+15V\n.2||passive|GND\n" SUPPLY MOTOR,
     "converter SW;gate_driver U1;gate_driver U1;"},
    {"two transistors with one gate drive", {{"HV", "SW", "HO", "HV"}, {"GND", "SW", "HO", "GND"}},
     "U1|SOT-23-5|UCC27517\n.1|VDD|power_in|+15V\n.2|GND|power_in|GND\n.3|IN+|input|IA\n.5|OUT|output|HO\n"
     "C2|C|1u\n.1||passive|+15V\n.2||passive|GND\n" SUPPLY MOTOR, NULL},
    {"two level shifters", {{"SDA1", "SDA2", "+3V3", "SDA1"}, {"SCL1", "SCL2", "+3V3", "SCL1"}},
     PROCESSOR("SDA1", "SCL1") SUPPLY "C4|C|1u\n.1||passive|+3V3\n.2||passive|GND\nR1|R|10k\n.1||passive|SDA1\n"
     ".2||passive|+3V3\nR2|R|10k\n.1||passive|SDA2\n.2||passive|HV\nJ1|Conn|X\n.1||passive|SDA2\n.2||passive|SCL2\n", ""},
    {"two transistors with one source", {{"BM", "HV", "HO", "BM"}, {"BM", "LOAD", "HO", "BM"}},
     "U1|SOT-23-5|CTRL\n.1|VIN|power_in|HV\n.2|GND|power_in|GND\n.3|EN|input|EN\n.4|GATE|output|HO\n"
     ".5|OUT|passive|LOAD\n" SUPPLY "J1|Conn|X\n.1||passive|LOAD\n.2||passive|EN\n", ""}
};

static TestBoard board;
static CpRecognition result;
static CpOblSet set;
static CpError error;
static size_t failures = 0U;
static size_t boards = 0U;
static size_t certain = 0U;
static bool print_all = false;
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
    const char *head = NULL;
    for (const char *line = text; *line != '\0'; line = strchr(line, '\n') + 1) {
        if (line[0] != '.') {
            copy(part, line, strcspn(line, "|"));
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
        (void)snprintf(circuit->heads[circuit->count], sizeof circuit->heads[0], "%.*s",
                       head == NULL ? 0 : (int)strcspn(head, "\n"), head == NULL ? "" : head);
        head = NULL;
        /* The pattern names the pins of its own transistor correctly. */
        pin->role[0] = part[0] == 'Q' ? pin->name[0] : '\0';
        pin->t[0] = 9;
        circuit->count++;
    }
    return true;
}

/* Add the transistors of a pattern in a package. Return false if the package joins two
 * pins that the pattern has on two nets. */
static bool add_package(Circuit *circuit, const Package *package, const Pattern *pattern)
{
    static const char roles[] = "SDGK";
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
        (void)snprintf(pin->part, sizeof pin->part, "Q%u", part);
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
            (void)snprintf(circuit->heads[circuit->count], sizeof circuit->heads[0], "Q%u|SO-8|TRANSISTOR", part);
        }
        first = (bool)(at[len] == '|');
        part += first ? 1U : 0U;
        at += len + (at[len] == '\0' ? 0U : 1U);
        circuit->count++;
    }
    return true;
}

static bool run(const Circuit *circuit)
{
    static char text[BOARD_CAP];
    size_t used = 0U;
    for (size_t i = 0U; i < circuit->count; ++i) {
        const Pin *pin = &circuit->pins[i];
        used += (size_t)snprintf(text + used, sizeof text - used, "%s%s.%s|%s|%s|%s\n", circuit->heads[i],
                                 circuit->heads[i][0] == '\0' ? "" : "\n", pin->number, pin->name, pin->type,
                                 pin->net);
        if (used + 128U > sizeof text) {
            return false;
        }
    }
    boards++;
    cp_obl_init(&set);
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

static bool is_ground(const char *net)
{
    return (bool)(strcmp(net, "GND") == 0);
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
                  || (!driven && connects(circuit, 'C', gate, "GND")));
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

/* True for a net with a capacitor to ground. At an inductor, the name of a supply also
 * shows it: its capacitor can be on another board. */
static bool is_supply(const Circuit *circuit, const char *net, bool inductor)
{
    bool named = (bool)(strcmp(net, "HV") == 0 || net[0] == '+');
    return (bool)(!is_ground(net) && (connects(circuit, 'C', net, "GND") || (inductor && named)));
}

/* The other end of a diode with one pin on the net, or NULL. */
static const Pin *diode_end(const Circuit *circuit, const char *net)
{
    for (size_t i = 0U; i < circuit->count; ++i) {
        for (size_t k = 0U; k < circuit->count && circuit->pins[i].part[0] == 'D' && on(&circuit->pins[i], net); ++k) {
            const Pin *far = &circuit->pins[k];
            if (strcmp(far->part, circuit->pins[i].part) == 0 && far->net[0] != '\0' && !on(far, net)) {
                return far;
            }
        }
    }
    return NULL;
}

/* True if one transistor connects the net to a supply and another one to ground. Both must
 * switch. At an inductor, one of them can be a diode, or a transistor that is off. */
static bool is_bridge(const Circuit *circuit, const char *net, bool inductor)
{
    static const int numbers[] = {0, 1, 9};
    size_t high = 0U;
    size_t low = 0U;
    size_t off = 0U;
    for (size_t i = 0U; i < 4U; ++i) {
        bool switches = false;
        const Pin *far = i < 3U ? other_end(circuit, numbers[i], net, &switches) : diode_end(circuit, net);
        if (far == NULL || (!switches && !inductor)) {
            continue;
        }
        bool ground = to_ground(circuit, far->net);
        low += ground ? 1U : 0U;
        high += !ground && is_supply(circuit, far->net, inductor) ? 1U : 0U;
        off += switches ? 0U : 1U;
    }
    return (bool)(high > 0U && low > 0U && high + low > off);
}

/* The pin of an object such as "Q1.5" on the net, or any pin with this number. */
static const Pin *find_pin(const Circuit *circuit, const char *name)
{
    const char *dot = strchr(name, '.');
    for (size_t i = 0U; dot != NULL && i < circuit->count; ++i) {
        const Pin *pin = &circuit->pins[i];
        if (strlen(pin->part) == (size_t)(dot - name) && strncmp(pin->part, name, (size_t)(dot - name)) == 0
            && strcmp(pin->number, dot + 1) == 0) {
            return pin;
        }
    }
    return NULL;
}

static bool has_role(const Pin *pin, int t, char role)
{
    return (bool)((pin->role[0] == role && pin->t[0] == t) || (pin->role[1] == role && pin->t[1] == t));
}

static void fail(const Circuit *circuit, const char *what, const char *detail)
{
    failures++;
    if (failures > (size_t)PRINTED && !print_all) {
        return;
    }
    printf("FAIL %s: %s %s\n    ", label, what, detail);
    for (size_t i = 0U; i < circuit->count && (circuit->pins[i].part[0] == 'Q' || circuit->pins[i].part[0] == 'U'); ++i) {
        printf(" %s.%s=%s", circuit->pins[i].part, circuit->pins[i].name, circuit->pins[i].net);
    }
    printf("\n");
}

/* The transistors of the loop at a switch net: each one has its other end there. */
static void check_power_loop(const Circuit *circuit, const Pin *const *pins, size_t count, const char *net)
{
    static const int numbers[] = {0, 1, 9};
    for (size_t i = 0U; i < count; ++i) {
        bool good = (bool)(pins[i]->part[0] != 'Q');
        for (size_t k = 0U; k < 3U && !good; ++k) {
            bool end = (bool)(has_role(pins[i], numbers[k], 'S') || has_role(pins[i], numbers[k], 'D'));
            bool switches = false;
            good = (bool)(end && other_end(circuit, numbers[k], net, &switches) != NULL);
        }
        if (!good) {
            fail(circuit, "the power loop has a wrong pin of", pins[i]->part);
        }
    }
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
        return (bool)(back[3] == output[3]); /* "VDDB" is the supply of "OUTB". */
    }
    return (bool)(strcmp(back, "COM") == 0 || strcmp(back, "GND") == 0
                  || (supply && (strcmp(back, "VCC") == 0 || strcmp(back, "VIN") == 0 || strcmp(back, "V_{S}") == 0)));
}

/* The loop of a gate: output, gate, source and return. */
static void check_gate_loop(const Circuit *circuit, const Pin *const *pins, size_t count)
{
    /* The two pads of a gate resistor can be before the gate. */
    const size_t at = pins[1]->part[0] == 'R' ? 3U : 1U;
    if (count < at + 2U || pins[0]->part[0] != 'U' || pins[at]->role[0] != 'G') {
        fail(circuit, "a gate loop has other objects:", pins[1]->part);
        return;
    }
    const int t = pins[at]->t[0];
    const Pin *source = pins[at + 1U];
    if (!has_role(source, t, 'S') && !has_role(source, t, 'K')) {
        fail(circuit, "the gate loop has the source of another transistor:", source->name);
    }
    for (size_t i = 0U; i < circuit->count; ++i) {
        const Pin *own = &circuit->pins[i];
        for (size_t k = 0U; k < circuit->count && has_role(own, t, 'K') && !has_role(source, t, 'K'); ++k) {
            const Pin *back = &circuit->pins[k];
            if (back->part[0] == 'U' && is_return(pins[0]->name, back->name, false) && on(back, own->net)
                && !on(source, own->net)) {
                fail(circuit, "the gate loop does not have the source for the driver:", own->name);
            }
        }
    }
    const Pin *back = pins[count - 1U];
    if (back->part[0] == 'U' && (!is_return(pins[0]->name, back->name, connects(circuit, 'C', source->net, "GND"))
                                 || (!on(back, source->net) && !connects(circuit, 'R', back->net, source->net)))) {
        fail(circuit, "the gate loop has a wrong return pin:", back->name);
    }
}

static void check_loops(const Circuit *circuit, const CpRecogMatch *match, const char *net)
{
    for (size_t i = 0U; i < match->number_count; ++i) {
        const CpObligation *item = &set.items[result.numbers[match->first_number + i] - 1U];
        const Pin *pins[LOOP_PINS] = {NULL};
        size_t count = 0U;
        bool found = true;
        if (item->rule != CP_OBL_SWITCHING_LOOP_LENGTH) {
            continue;
        }
        for (size_t k = 0U; k < item->object_count && count < (size_t)LOOP_PINS; ++k) {
            const CpOblObject *object = cp_obl_object(&set, item, k);
            if (object->role == CP_OBL_ROLE_SUBJECT) {
                pins[count] = find_pin(circuit, object->name);
                found = (bool)(found && pins[count] != NULL);
                count++;
            }
        }
        if (!found || count < 3U) {
            fail(circuit, "a loop has no usable objects", match->name);
        } else if (match->kind == CP_RECOG_CONVERTER) {
            check_power_loop(circuit, pins, count, net);
        } else {
            check_gate_loop(circuit, pins, count);
        }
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

/* Look at each match that is not marked as possible. */
static void check_matches(const Circuit *circuit)
{
    char net[TEXT];
    for (size_t i = 0U; i < result.match_count; ++i) {
        const CpRecogMatch *match = &result.matches[i];
        bool gate = (bool)(match->kind == CP_RECOG_GATE_DRIVER);
        if ((match->kind != CP_RECOG_CONVERTER && !gate) || match->net == CP_BOARD_NONE) {
            continue;
        }
        (void)cp_board_text_copy(&board.index, board.index.nets[match->net].name, net, sizeof net);
        check_switches(circuit, match, net);
        if (match->possible) {
            continue;
        }
        certain++;
        if (!gate && !is_bridge(circuit, net, (bool)(match->part != CP_BOARD_NONE))) {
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

static void check_circuit(const Circuit *circuit)
{
    if (!run(circuit)) {
        fail(circuit, "the search stopped:", error.message);
        return;
    }
    check_matches(circuit);
}

/* Put each pin of a transistor on each other net. For the other parts, each package takes
 * another quarter of these changes: phase is different for each package. */
static void change_nets(const Circuit *circuit, const char *name, size_t phase)
{
    static Circuit changed;
    char nets[NETS][TEXT];
    size_t count = list_nets(circuit, nets);
    for (size_t i = 0U; i < circuit->count; ++i) {
        for (size_t k = 0U; k < count; ++k) {
            if (circuit->pins[i].part[0] != 'Q' && (i + k + phase) % 4U != 0U) {
                continue;
            }
            changed = *circuit;
            copy(changed.pins[i].net, nets[k], strlen(nets[k]));
            (void)snprintf(label, sizeof label, "%s, %s.%s on \"%s\"", name, changed.pins[i].part,
                           changed.pins[i].number, nets[k]);
            check_circuit(&changed);
        }
    }
}

/* Change the name of one pin of a transistor so that it says less, or says it with
 * another word. */
static void change_names(const Circuit *circuit, const char *name)
{
    static Circuit changed;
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
        const char *word = pin->role[0] == 'S' ? "Source" : pin->role[0] == 'D' ? "Drain"
            : pin->role[0] == 'G' ? "Gate" : "Kelvin";
        (void)snprintf(names[6], sizeof names[6], "%s%.4s", word, digit);
        copy(names[7], word, strlen(word));
        for (size_t k = 0U; k < 8U && pin->part[0] == 'Q'; ++k) {
            changed = *circuit;
            copy(changed.pins[i].name, names[k], strlen(names[k]));
            (void)snprintf(label, sizeof label, "%s, %s.%s with the name \"%s\"", name, pin->part, pin->number,
                           names[k]);
            check_circuit(&changed);
        }
    }
}

/* Exchange the nets of two pins of a transistor package. */
static void change_roles(const Circuit *circuit, const char *name)
{
    static Circuit changed;
    for (size_t i = 0U; i < circuit->count; ++i) {
        for (size_t k = i + 1U; k < circuit->count && circuit->pins[i].part[0] == 'Q'; ++k) {
            if (circuit->pins[k].part[0] != 'Q' || strcmp(circuit->pins[i].net, circuit->pins[k].net) == 0) {
                continue;
            }
            changed = *circuit;
            copy(changed.pins[i].net, circuit->pins[k].net, strlen(circuit->pins[k].net));
            copy(changed.pins[k].net, circuit->pins[i].net, strlen(circuit->pins[i].net));
            (void)snprintf(label, sizeof label, "%s, %s.%s and %s.%s exchanged", name, circuit->pins[i].part,
                           circuit->pins[i].number, circuit->pins[k].part, circuit->pins[k].number);
            check_circuit(&changed);
        }
    }
}

/* The converters and gate drivers of the board without a change. */
static void check_complete(const Circuit *circuit, const char *expected)
{
    char found[256];
    size_t used = 0U;
    found[0] = '\0';
    for (size_t i = 0U; i < result.match_count && used + 64U < sizeof found; ++i) {
        const CpRecogMatch *match = &result.matches[i];
        if (match->kind == CP_RECOG_CONVERTER || match->kind == CP_RECOG_GATE_DRIVER) {
            used += (size_t)snprintf(found + used, sizeof found - used, "%s%s %.16s;", match->possible ? "?" : "",
                                     cp_recog_kind_name(match->kind), match->name);
        }
    }
    if (strcmp(found, expected) != 0) {
        fail(circuit, "the complete circuit is not found:", found);
    }
}

static void check_pattern(const Package *package, const Pattern *pattern, size_t phase)
{
    static Circuit circuit;
    char name[160];
    memset(&circuit, 0, sizeof circuit);
    if (!add_package(&circuit, package, pattern)) {
        return;
    }
    (void)snprintf(name, sizeof name, "%s, %s", pattern->name, package->name);
    (void)snprintf(label, sizeof label, "%s", name);
    if (!add_text(&circuit, pattern->others)) {
        fail(&circuit, "the board has too many pins", "");
        return;
    }
    check_circuit(&circuit);
    if (package->clear && pattern->expected != NULL) {
        check_complete(&circuit, pattern->expected);
    }
    change_nets(&circuit, name, phase);
    change_names(&circuit, name);
    change_roles(&circuit, name);
}

int main(int argc, char **argv)
{
    print_all = (bool)(argc == 2 && strcmp(argv[1], "--all") == 0);
    if (argc > 2 || (argc == 2 && !print_all)) {
        printf("Usage: copperline-recognise-property-tests [--all]\n");
        return 2;
    }
    for (size_t i = 0U; i < sizeof packages / sizeof packages[0]; ++i) {
        for (size_t k = 0U; k < sizeof patterns / sizeof patterns[0]; ++k) {
            check_pattern(&packages[i], &patterns[k], i);
        }
    }
    printf("%zu boards, %zu complete matches, %zu failures\n", boards, certain, failures);
    return failures == 0U && boards > 10000U && certain > 10000U ? 0 : 1;
}
