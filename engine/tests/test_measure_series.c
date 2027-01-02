#include <stdio.h>
#include <string.h>
#include "../src/measure_current.h"
#include "measure_all.h"
#include "measure_changes.h"

/* The search for a part in series that is not fitted (measure_series.c), on circuits that are only a list.
 *
 * A circuit has one word for each part, such as "F1!:VIN,VOUT". The part has one pad for each net, and with ! it is not
 * fitted. The two ends of the current are J1 and U1. The answer is known from the circuit alone. */

typedef struct {
    const char *label;
    const char *parts;
    const char *objects;
    bool open; /* A part that is not fitted interrupts the current. */
} Circuit;

#define PINS "S:=VIN S:=VOUT V:J1.1 V:U1.1"
#define NAMED_GROUND PINS " R:=GND"
#define ENDS "J1:VIN,GND U1:VOUT,GND "

static const Circuit circuits[] = {
    {"a fuse", ENDS "F1:VIN,VOUT", PINS, false},
    {"a fuse that is not fitted", ENDS "F1!:VIN,VOUT", PINS, true},
    {"a resistor in parallel", ENDS "F1!:VIN,VOUT R1:VIN,VOUT", PINS, false},
    {"another part in parallel is not fitted", ENDS "F1!:VIN,VOUT R1!:VIN,VOUT", PINS, true},
    /* A capacitor carries no such current. */
    {"a capacitor in parallel", ENDS "F1!:VIN,VOUT C1:VIN,VOUT", PINS, true},
    {"only a capacitor is not fitted", ENDS "F1:VIN,VOUT C1!:VIN,VOUT", PINS, false},
    /* The ground is no way for this current, also if the obligation does not name it. */
    {"resistors to the ground", ENDS "F1!:VIN,VOUT R1:VIN,GND R2:VOUT,GND", PINS, true},
    {"resistors to the named ground", ENDS "F1!:VIN,VOUT R1:VIN,GND R2:VOUT,GND", NAMED_GROUND, true},
    {"resistors to another ground", ENDS "F1!:VIN,VOUT R1:VIN,AGND R2:VOUT,AGND", PINS, true},
    /* A return line has the name of a ground. Another name with these letters is a signal. */
    {"resistors to a return line", ENDS "F1!:VIN,VOUT R1:VIN,24V_RTN R2:VOUT,24V_RTN", PINS, true},
    {"resistors to a common line", ENDS "F1!:VIN,VOUT R1:VIN,COM R2:VOUT,COM", PINS, true},
    {"resistors to a signal", ENDS "F1!:VIN,VOUT R1:VIN,COMP R2:VOUT,COMP", PINS, false},
    {"a chip on the ground", ENDS "F1!:VIN,VOUT R1:VIN,GND R2:VOUT,GND U2:GND,A,B", PINS, true},
    /* Two resistors in series are a way. A divider for a chip is not one. */
    {"two resistors", ENDS "F1!:VIN,VOUT R1:VIN,A R2:A,VOUT", PINS, false},
    {"two resistors and a chip", ENDS "F1!:VIN,VOUT R1:VIN,A R2:A,VOUT U2:A,B,D", PINS, true},
    {"five resistors", ENDS "F1!:VIN,VOUT R1:VIN,A R2:A,B R3:B,D R4:D,E R5:E,VOUT", PINS, false},
    /* The part is far from the named nets. */
    {"a part between resistors", ENDS "R1:VIN,A F1!:A,B R2:B,VOUT", PINS, true},
    {"a part in a long way", ENDS "R1:VIN,A R2:A,B R3:B,D F1!:D,E R4:E,F R5:F,G R6:G,VOUT", PINS, true},
    /* With the second one fitted, the first one still interrupts the current. */
    {"two parts in series", ENDS "F1!:VIN,A F2!:A,VOUT", PINS, true},
    {"three parts in series", ENDS "F1!:VIN,A F2!:A,B F3!:B,VOUT", PINS, true},
    /* An indicator is no part of the way. */
    {"an indicator", ENDS "F1:VIN,VOUT D1!:VIN,A R1!:A,GND", PINS, false},
    {"an indicator without a ground", ENDS "F1:VIN,VOUT D1!:VIN,A R1!:A,B", PINS, false},
    /* The obligation names parts and not pins, or only one side. */
    {"the ends are parts", ENDS "F1!:VIN,VOUT", "S:=VIN S:=VOUT V:J1 V:U1", true},
    {"the ends are parts with a way", ENDS "F1:VIN,VOUT", "S:=VIN S:=VOUT V:J1 V:U1", false},
    /* The current does not go through the parts at its ends. */
    {"the ends have another common net", "J1:VIN,A U1:VOUT,A F1!:VIN,VOUT", PINS, true},
    {"a part with three nets", ENDS "Q1!:A,VIN,VOUT", PINS, true},
    {"the other way through three nets", ENDS "F1!:VIN,VOUT Q1:A,VIN,VOUT", PINS, false},
    {"no named end behind the part", ENDS "F1:VIN,VOUT F2!:VOUT,V5 U2:V5,GND,A", PINS, false}};

/* One part. Return the number of characters of its word. */
static size_t write_part(const char *word, int number)
{
    const size_t len = strcspn(word, " ");
    const size_t name = strcspn(word, "!:");
    const char *net = word + strcspn(word, ":") + 1;
    mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid %.*s) (at %d %d)\n"
           "(property \"Reference\" \"%.*s\" (at 0 0) (layer \"F.Fab\"))\n%s",
           (int)name, word, 5 + 8 * (number % 11), 5 + 5 * (number / 11), (int)name, word,
           word[name] == '!' ? "(attr smd dnp)\n" : "");
    for (int pad = 1; net < word + len; ++pad) {
        const size_t size = strcspn(net, ", ");
        mt_add("(pad \"%d\" smd rect (at %d 0) (size 0.8 0.8) (layers \"F.Cu\") (net \"%.*s\") (uuid %.*s_%d))\n", pad,
               pad, (int)size, net, (int)name, word, pad);
        net += size + 1U;
    }
    mt_add(")\n");
    return len;
}

static void write_circuit(const char *parts)
{
    int number = 0;
    mt_again();
    for (const char *at = parts; *at != '\0'; ++number) {
        at += write_part(at, number);
        at += *at == ' ' ? 1 : 0;
    }
}

static bool is_open(const char *objects)
{
    CpMeasure *m = mt_work(mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, objects, MM, -1));
    cp_measure_series(m);
    return (bool)(m->answer->value.incomplete && m->answer->value.skipped > 0U);
}

static void test_circuits(void)
{
    for (size_t i = 0U; i < sizeof circuits / sizeof circuits[0]; ++i) {
        const Circuit *circuit = &circuits[i];
        mt_board();
        write_circuit(circuit->parts);
        CHECK(mt_open(), circuit->label);
        CHECK(is_open(circuit->objects) == circuit->open, circuit->label);
    }
}

/* A chain with so many nets that the search cannot keep them. It does not say that the way is complete. The fuse is in
 * parallel to the chain, or at its end. */
static void test_long_chain(void)
{
    static const int counts[3] = {90, 120, 120};
    for (int i = 0; i < 3; ++i) {
        mt_board();
        mt_again();
        (void)write_part("J1:VIN,GND", 0);
        (void)write_part("U1:VOUT,GND", 1);
        (void)write_part(i == 2 ? "F1!:END,VOUT" : "F1!:VIN,VOUT", 2);
        for (int k = 0; k <= counts[i]; ++k) {
            char word[48];
            if (k == 0) {
                (void)snprintf(word, sizeof word, "R1:VIN,N1");
            } else if (k < counts[i]) {
                (void)snprintf(word, sizeof word, "R%d:N%d,N%d", k + 1, k, k + 1);
            } else {
                (void)snprintf(word, sizeof word, "R%d:N%d,%s", k + 1, k, i == 2 ? "END" : "VOUT");
            }
            (void)write_part(word, 3 + k);
        }
        CHECK(mt_open(), "a long chain");
        CHECK(is_open(PINS) == (i > 0), "a long chain of resistors");
    }
}

/* A part without copper of a named net changes: the one in the middle of the way, or the one of a parallel way. Then the
 * answer from before is not valid any more. */
static void test_edit_far(void)
{
    static const char *const forms[] = {ENDS "R1:VIN,A R2:A,B R3:B,VOUT", ENDS "R1:VIN,A R2!:A,B R3:B,VOUT",
                                        ENDS "F1!:VIN,VOUT R1:VIN,A R2:A,B R3:B,VOUT",
                                        ENDS "F1!:VIN,VOUT R1:VIN,A R2!:A,B R3:B,VOUT",
                                        ENDS "F1!:VIN,VOUT R1:VIN,A R2:A,B R3:B,VOUT",
                                        ENDS "R1:VIN,A R2:A,B R3:B,VOUT"};
    mt_board();
    const uint32_t item = mt_obligation(CP_OBL_CURRENT_TEMPERATURE, PINS, -1, (int64_t)90 * MM);
    mt_input(item, CP_OBL_INPUT_CURRENT, MM);
    mt_input(item, CP_OBL_INPUT_AMBIENT, (int64_t)40 * MM);
    for (size_t i = 0U; i < sizeof forms / sizeof forms[0]; ++i) {
        write_circuit(forms[i]);
        CHECK(mt_open(), forms[i]);
        const bool open = (bool)(i == 1U || i == 3U);
        const bool said = mt_judge(item)->measured.skipped > 0U && mt_note_has(item, "is marked as not fitted");
        CHECK(said == open, forms[i]);
        if (said != open) {
            ma_print(item, forms[i]);
        }
    }
}

void test_measure_series(void)
{
    test_circuits();
    test_long_chain();
    test_edit_far();
}
