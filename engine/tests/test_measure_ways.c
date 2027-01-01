#include <stdio.h>
#include <string.h>
#include "measure_testing.h"

/* More than one way from a connector to its protection part. Each row is a circuit. The expected answer comes from the circuit: if
 * another way exists, or if nobody can know it, no rule for the line has a value.
 *
 * Each pad has its own column, and each net is a horizontal trace on the back. So each circuit is a routed board without a
 * crossing. The ground is a plane. */

enum {
    NAME = 16,
    NETS = 12,
    PADS = 40,
    LONGEST = 500 /* In mm. Each route is shorter. */
};

typedef struct {
    const char *circuit; /* Parts with their nets: "J1:IN,GND F1:IN,LINE". A part with the letter N is not fitted. */
    const char *objects;
    const char *other;   /* The note names this other way. Without it, each rule has a value. */
    unsigned more;       /* More pads on the net PE. */
} Circuit;

static char net_names[NETS][NAME];
static unsigned net_count;
static unsigned pad_count;
static double first_pad[NETS];
static double last_pad[NETS];

static CpBoardPoint at(double x, double y)
{
    const CpBoardPoint point = {(int32_t)(x * 1e6 + 0.5), (int32_t)(y * 1e6 + 0.5)};
    return point;
}

static unsigned number_of(const char *net)
{
    unsigned i = 0U;
    while (i < net_count && strcmp(net_names[i], net) != 0) {
        ++i;
    }
    if (i == net_count && i < (unsigned)NETS) {
        (void)snprintf(net_names[i], NAME, "%s", net);
        net_count++;
    }
    return i < (unsigned)NETS ? i : 0U;
}

static double line_of(unsigned net)
{
    return 20.0 + 3.0 * (double)net;
}

/* The pad and its column: to the plane, or to the line of its net. */
static void column(unsigned net, double x)
{
    const bool plane = (bool)(strcmp(net_names[net], "GND") == 0 || strcmp(net_names[net], "AWAY") == 0);
    const double end = plane ? 13.0 : line_of(net);
    char name[NAME];
    (void)snprintf(name, sizeof name, "V%u", pad_count);
    mt_track("F.Cu", at(x, 10), at(x, end), 400 * UM, net_names[net]);
    mt_via(name, at(x, end), net_names[net]);
    if (!plane) {
        first_pad[net] = first_pad[net] > 0.0 ? first_pad[net] : x;
        last_pad[net] = x;
    }
}

/* One part: "F1:IN,LINE". Return the text behind it. */
static const char *part(const char *text)
{
    double places[PADS];
    unsigned nets[PADS];
    unsigned count = 0U;
    char name[NAME];
    const size_t len = strcspn(text, ":");
    (void)snprintf(name, sizeof name, "%.*s", (int)len, text);
    const bool fitted = (bool)(name[0] != 'N');
    mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid %s) (at 0 0)\n(attr smd%s)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.Fab\"))\n", name, fitted ? "" : " dnp", fitted ? name : &name[1]);
    text += len;
    while ((*text == ':' || *text == ',') && count < (unsigned)PADS) {
        char net[NAME];
        const size_t size = strcspn(text + 1, ", ");
        (void)snprintf(net, sizeof net, "%.*s", (int)size, text + 1);
        text += size + 1U;
        nets[count] = number_of(net);
        places[count] = 3.0 + 2.5 * (double)pad_count;
        mt_add("(pad \"%u\" smd rect (at %.6f 10) (size 1 1) (layers \"F.Cu\") (net \"%s\")%s (uuid %s_%u))\n", count + 1U,
               places[count], net, strcmp(net, "VDD") == 0 && name[0] == 'U' ? " (pintype \"power_in\")" : "", name, count);
        count++;
        pad_count++;
    }
    mt_add(")\n");
    for (unsigned i = 0U; i < count; ++i) {
        column(nets[i], places[i]);
    }
    return *text == ' ' ? text + 1 : text;
}

static void write_circuit(const Circuit *circuit)
{
    const CpBoardBox all = {at(1, 1), at(99, 79)};
    net_count = 0U;
    pad_count = 0U;
    memset(first_pad, 0, sizeof first_pad);
    memset(last_pad, 0, sizeof last_pad);
    for (const char *text = circuit->circuit; *text != '\0';) {
        text = part(text);
    }
    for (unsigned i = 0U; i < net_count; ++i) {
        if (last_pad[i] > first_pad[i]) {
            mt_track("B.Cu", at(first_pad[i], line_of(i)), at(last_pad[i], line_of(i)), 400 * UM, net_names[i]);
        }
    }
    for (unsigned i = 0U; i < circuit->more; ++i) {
        mt_add("(footprint \"T:TP\" (layer \"F.Cu\") (uuid TP%u) (at %u %u)\n"
               "(property \"Reference\" \"TP%u\" (at 0 0) (layer \"F.Fab\"))\n"
               "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"PE\") (uuid TP%u_1)))\n",
               i, 5U + i % 40U * 2U, 60U + i / 40U * 2U, i, i);
    }
    mt_plane("GND", "In1.Cu", all, NULL, 0U);
    if (strstr(circuit->circuit, "AWAY") != NULL) {
        mt_plane("AWAY", "In2.Cu", all, NULL, 0U);
    }
}

static void test_circuits(const Circuit *rows, size_t count)
{
    static const CpOblRuleId rules[4] = {CP_OBL_PROTECTION_CONNECTOR_DISTANCE, CP_OBL_PROTECTION_SIDE_BRANCH,
                                         CP_OBL_PROTECTION_TRACE_WIDTH, CP_OBL_PROTECTION_PATH_ORDER};
    for (size_t i = 0U; i < count; ++i) {
        mt_board();
        write_circuit(&rows[i]);
        CHECK(mt_open(), rows[i].circuit);
        for (size_t k = 0U; k < 4U; ++k) {
            const int64_t most = k == 3U ? 0 : (int64_t)LONGEST * MM;
            const uint32_t item = mt_obligation(rules[k], rows[i].objects, k == 2U ? 100 * UM : -1, k == 2U ? -1 : most);
            const CpOblResult *judged = mt_judge(item);
            char text[200];
            (void)snprintf(text, sizeof text, "%s: %s", cp_obl_rule(rules[k])->name, rows[i].circuit);
            if (rows[i].other == NULL) {
                CHECK(judged->state == CP_OBL_PASS, text);
            } else {
                CHECK(judged->state == CP_OBL_NOT_CHECKED && !judged->measured.has_value, text);
                CHECK(mt_note_has(item, rows[i].other), rows[i].other);
            }
        }
    }
}

/* ---- Other ways through a part with more than two nets --------------------------------------------------- */

/* The only chain of parts with two nets goes through two capacitors, but the line goes through a part with more nets. */
static void test_line_through_other_part(void)
{
    static const Circuit rows[] = {
        {"J1:IN,RTN F1:IN,A C1:A,PE L1:A,B,GND,RTN D2:B,LINE C2:LINE,PE D1:LINE,GND U1:LINE,GND,OUT", "S:D1.1 V:J1.1",
         "can also go through F1, L1 and D2", 0U},
        {"J1:IN,RTN C1:IN,PE L1:IN,B,GND,RTN F1:B,LINE C2:LINE,PE D1:LINE,GND U1:LINE,GND,OUT", "S:D1.1 V:J1.1",
         "can also go through L1 and F1", 0U},
        {"J1:IN,X1,GND C1:IN,PE RN1:IN,X1,X2,B R3:B,LINE C2:LINE,PE D1:LINE,GND U1:LINE,GND,OUT", "S:D1.1 V:J1.1",
         "can also go through RN1 and R3", 0U},
        {"J1:IN,GND C1:IN,PE Q1:GATE,IN,B FB1:B,LINE C2:LINE,PE D1:LINE,GND U1:LINE,GND,OUT", "S:D1.1 V:J1.1",
         "can also go through Q1 and FB1", 0U},
        {"J1:IN,GND K1:IN,LINE,COIL,VDD R1:IN,MID C1:MID,LINE D1:LINE,GND U1:LINE,GND,OUT", "S:D1.1 V:J1.1",
         "can also go through K1", 0U},
        {"J1:IN,GND SW1:IN,LINE,OFF R1:IN,MID C1:MID,LINE D1:LINE,GND U1:LINE,GND,OUT", "S:D1.1 V:J1.1",
         "can also go through SW1", 0U},
        {"J1:IN,GND U2:GATE,IN,LINE R1:IN,GATE C1:GATE,LINE D1:LINE,GND U1:LINE,GND,OUT", "S:D1.1 V:J1.1",
         "can also go through U2", 0U},
        /* The other way is a part beside one part of the route, or beside all of it. */
        {"J1:IN,GND F1:IN,A R1:A,LINE U2:A,GND,LINE D1:LINE,GND U1:LINE,GND,OUT", "S:D1.1 V:J1.1", "can also go through", 0U},
        {"J1:IN,GND F1:IN,LINE R1:IN,A R2:A,B R3:B,C R4:C,D R5:D,LINE D1:LINE,GND U1:LINE,GND,OUT", "S:D1.1 V:J1.1",
         "can also go through R1, R2, R3, R4 and other parts", 0U},
        /* A net with many pads is a part of the other way. */
        {"J1:IN,GND F1:IN,LINE R1:IN,PE R2:PE,LINE D1:LINE,GND U1:LINE,GND,OUT", "S:D1.1 V:J1.1", "can also go through R1 and R2", 300U},
        {"J1:IN,GND F1:IN,LINE R1:IN,PE R2:PE,LINE D1:LINE,GND U1:LINE,GND,OUT", "S:D1.1 V:J1.1", "can also go through R1 and R2", 10U}};
    test_circuits(rows, sizeof rows / sizeof rows[0]);
}

/* ---- Ground and supplies are the end of a way --------------------------------------------------------------- */

/* A pulse that comes to ground does not go on to the protection part. This is also true if the protection part is not on ground. */
static void test_parts_to_ground(void)
{
    static const Circuit rows[] = {
        {"J1:IN,GND C1:IN,GND F1:IN,LINE C2:LINE,GND D1:LINE,GND U1:LINE,GND,OUT", "S:D1.1 V:J1.1", NULL, 0U},
        {"J1:IN,GND R2:IN,GND R1:IN,LINE C1:LINE,GND D1:LINE,AWAY U1:LINE,GND,OUT", "S:D1.1 V:J1.1 R:=GND", NULL, 0U},
        {"J1:IN,GND C1:IN,GND FB1:IN,LINE C2:LINE,GND D1:LINE,AWAY U1:LINE,GND,OUT", "S:D1.1 V:J1.1 R:=GND", NULL, 0U},
        /* The shortest chain of parts is through the ground plane. */
        {"J1:IN,GND C1:IN,GND C2:LINE,GND D1:LINE,AWAY U1:LINE,GND,OUT X1:OTHER,OTHER FB1:IN,LINE", "S:D1.1 V:J1.1 R:=GND", NULL, 0U},
        {"J1:IN,RTN C1:IN,GND C2:LINE,GND D1:LINE,AWAY U1:LINE,GND,OUT X1:OTHER,OTHER FB1:IN,LINE", "S:D1.1 V:J1.1 R:=GND", NULL, 0U},
        /* A part that is not fitted is no way. */
        {"J1:IN,GND F1:IN,LINE NR1:IN,LINE D1:LINE,GND U1:LINE,GND,OUT", "S:D1.1 V:J1.1", NULL, 0U}};
    test_circuits(rows, sizeof rows / sizeof rows[0]);
}

/* A supply is the end of a way only for a part that holds the line, and only if the route always conducts. */
static void test_parts_to_supply(void)
{
    static const Circuit rows[] = {
        {"J1:IN,GND U9:VDD,GND C9:VDD,GND R1:IN,VDD F1:IN,LINE R2:LINE,VDD D1:LINE,GND U1:LINE,GND,OUT", "S:D1.1 V:J1.1", NULL, 0U},
        {"J1:IN,GND U9:VDD,IN,GND C9:VDD,GND F1:IN,LINE U2:LINE,VDD,GND D1:LINE,GND U1:LINE,GND,OUT", "S:D1.1 V:J1.1", NULL, 0U},
        {"J1:IN,GND U9:VDD,GND C9:VDD,GND D2:IN,VDD,GND F1:IN,LINE R2:LINE,VDD D1:LINE,GND U1:LINE,GND,OUT", "S:D1.1 V:J1.1", NULL, 0U},
        /* A diode feeds the supply from the line. */
        {"J1:IN,GND U9:VDD,GND C9:VDD,GND D2:IN,VDD F1:IN,LINE R2:LINE,VDD D1:LINE,GND U1:LINE,GND,OUT", "S:D1.1 V:J1.1",
         "can also go through D2 and R2", 0U},
        {"J1:IN,GND U9:VDD,GND C9:VDD,GND D2:IN,VDD,OTHER F1:IN,LINE R2:LINE,VDD D1:LINE,GND U1:LINE,GND,OUT", "S:D1.1 V:J1.1",
         "can also go through D2 and R2", 0U},
        {"J1:IN,GND U9:VDD,GND C9:VDD,GND D2:IN,VDD,OTHER,GND F1:IN,LINE R2:LINE,VDD D1:LINE,GND U1:LINE,GND,OUT", "S:D1.1 V:J1.1",
         "can also go through D2 and R2", 0U},
        {"J1:IN,GND U9:VDD,GND C9:VDD,GND Q1:IN,VDD,GATE F1:IN,LINE R2:LINE,VDD D1:LINE,GND U1:LINE,GND,OUT", "S:D1.1 V:J1.1",
         "can also go through Q1 and R2", 0U},
        /* The supply is the protected line itself, or a net of the route. */
        {"J1:IN,GND F1:IN,VDD U3:IN,VDD,GND C9:VDD,GND D1:VDD,GND U1:VDD,GND,OUT", "S:D1.1 V:J1.1", "can also go through U3", 0U},
        {"J1:IN,GND F1:IN,VDD U3:IN,VDD,GND C9:VDD,GND R1:VDD,LINE D1:LINE,GND U1:LINE,GND,OUT", "S:D1.1 V:J1.1",
         "can also go through U3 and R1", 0U},
        /* A route through a capacitor is no sure line. */
        {"J1:IN,GND U9:VDD,GND C9:VDD,GND R1:IN,VDD C1:IN,LINE R2:LINE,VDD D1:LINE,GND U1:LINE,GND,OUT", "S:D1.1 V:J1.1",
         "can also go through R1 and R2", 0U},
        /* A net without a capacitor to ground is no supply. */
        {"J1:IN,GND U9:VDD,GND R1:IN,VDD F1:IN,LINE R2:LINE,VDD D1:LINE,GND U1:LINE,GND,OUT", "S:D1.1 V:J1.1",
         "can also go through R1 and R2", 0U}};
    test_circuits(rows, sizeof rows / sizeof rows[0]);
}

void test_measure_ways(void)
{
    test_line_through_other_part();
    test_parts_to_ground();
    test_parts_to_supply();
}
