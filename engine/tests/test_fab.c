/* Unit tests for the readers and the geometry of the fabrication check.
 * Usage: copperline-fab-tests <fixtures/fab directory> */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/drill_read.h"
#include "../src/fab_netlist.h"
#include "../src/fab_table.h"
#include "../src/gerber_grid.h"
#include "../src/gerber_macro.h"
#include "../src/gerber_read.h"

enum { TEXT_CAP = 1048576, MM = 1000000, ROUNDS = 12, RANDOM_OBJECTS = 60 };

static int failures = 0;
static CpGerberStore store;
static CpGerberTables tables;
static CpGerberGrid grid;
static CpGerberHits hits;
static CpDrillList drills;
static CpFabNetlist netlist;
static CpGerberFile file;
static CpGerberError error;
static char scratch[TEXT_CAP];
static char input[TEXT_CAP];

static void check(bool ok, const char *label)
{
    if (!ok) {
        failures++;
        printf("FAIL %s (line %u: %s)\n", label, (unsigned)error.line,
               error.message == NULL ? "" : error.message);
    }
}

static bool near(double left, double right, double step)
{
    return fabs(left - right) <= step;
}

static bool gerber(const char *text, size_t len)
{
    cp_gerber_store_init(&store);
    return cp_gerber_read(text, len, 7U, &tables, &store, &file, &error);
}

/* A complete file with 6 decimals in millimetres around body. */
static bool gerber_body(const char *body)
{
    int written = snprintf(scratch, sizeof scratch,
        "%%TF.FileFunction,Copper,L1,Top*%%\n%%FSLAX46Y46*%%\nG04 test*\n%%MOMM*%%\n"
        "%%LPD*%%\nG01*\n%sM02*\n", body);
    return written > 0 && (size_t)written < sizeof scratch && gerber(scratch, (size_t)written);
}

/* The same for a body that is longer than scratch. */
static bool gerber_long(const char *body)
{
    static char text[2097152];
    int written = snprintf(text, sizeof text,
        "%%FSLAX46Y46*%%\n%%MOMM*%%\n%%LPD*%%\nG01*\n%sM02*\n", body);
    return written > 0 && (size_t)written < sizeof text && gerber(text, (size_t)written);
}

static double gap_at(double x, double y, uint32_t object)
{
    CpGerberPoint at = {(int32_t)lround(x * MM), (int32_t)lround(y * MM)};
    CpGerberProbe probe = {at, at, 0};
    return cp_gerber_probe_gap(&grid, &probe, object) / MM;
}

/* The distance from a location to an object, in mm. */
static void distance(double x, double y, double expected, const char *label)
{
    bool ok = store.object_count > 0U && near(gap_at(x, y, 0U), expected, 0.0006);
    if (!ok) {
        printf("  distance at %g %g: %g, expected %g\n", x, y,
               store.object_count > 0U ? gap_at(x, y, 0U) : -1.0, expected);
    }
    check(ok, label);
}

static void test_apertures(void)
{
    check(gerber_body("%ADD10C,2*%\nD10*\nX1000000Y2000000D03*\n"), "circle");
    check(file.decimals == 6U && file.end_object == 1U && store.objects[0].file == 7U, "one object");
    check(store.objects[0].kind == CP_GERBER_FLASH && store.objects[0].width == 2 * MM, "flash");
    distance(5, 2, 3, "right of a circle");
    distance(1, 2, -1, "middle of a circle");
    check(gerber_body("%ADD11R,2X1*%\nD11*\nX0Y0D03*\n"), "rectangle");
    distance(2, 0, 1, "right of a rectangle");
    distance(0, 1.5, 1, "above a rectangle");
    distance(1.3, 0.9, 0.5, "corner of a rectangle");
    check(gerber_body("%ADD12O,3X1*%\nD12*\nX0Y0D03*\n"), "obround");
    distance(2, 0, 0.5, "end of an obround");
    distance(1.4, 0.8, sqrt(0.16 + 0.64) - 0.5, "corner of an obround");
    bool read = gerber_body("%ADD10C,2X1*%\nD10*\nX0Y0D03*\n");
    check(read == (error.status == CP_GERBER_OK), "a hole in an aperture is read or refused");
}

/* The bodies of the macros of KiCad 10 without their comments. */
#define OVAL "%AMHorizOval*\n20,1,$1,$2,$3,$4,$5,0*\n1,1,$1,$2,$3*\n1,1,$1,$4,$5*%\n"
#define TURNED "%AMRotRect*\n21,1,$1,$2,0,0,$3*%\n"
#define FOUR "%AMOutline4P*\n4,1,4,$1,$2,$3,$4,$5,$6,$7,$8,$1,$2,$9*%\n"
#define USED "D10*\nX0Y0D03*\n"

static void test_macros(void)
{
    check(gerber_body(OVAL "%ADD10HorizOval,2X0X0X4X0X0*%\n" USED), "oval");
    distance(6, 0, 1, "end of an oval");
    distance(2, 0.5, -0.5, "side of an oval");
    check(store.objects[0].shapes == 1U, "an oval is one shape");
    check(gerber_body("%AMRotRect*\n0 Rectangle, with rotation*\n0 $1 length*\n21,1,$1,$2,0,0,$3*%\n"
                      "%ADD10RotRect,4X2X90*%\n" USED), "turned rectangle with comments");
    distance(2, 0, 1, "side of a turned rectangle");
    distance(0, 3, 1, "top of a turned rectangle");
    check(gerber_body(FOUR "%ADD10Outline4P,0X0X2X0X2X2X0X2X0*%\n" USED), "outline with 4 corners");
    distance(3, 1, 1, "outline with 4 corners");
    check(gerber_body(FOUR "%ADD10Outline4P,0X0X2X0X2X2X0X2X90*%\n" USED), "turned outline");
    distance(-3, 1, 1, "turned outline");
    static const char *const many[] = {
        "%AMOutline5P*4,1,5,$1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$1,$2,$11*%\n"
        "%ADD10Outline5P,0X0X2X0X2X2X1X3X0X2X0*%\n" USED,
        "%AMOutline6P*4,1,6,$1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$11,$12,$1,$2,$13*%\n"
        "%ADD10Outline6P,0X0X2X0X2X2X1.5X3X0.5X3X0X2X0*%\n" USED,
        "%AMOutline7P*4,1,7,$1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$11,$12,$13,$14,$1,$2,$15*%\n"
        "%ADD10Outline7P,0X0X1X0X2X0X2X2X1.5X3X0.5X3X0X2X0*%\n" USED,
        "%AMOutline8P*4,1,8,$1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$11,$12,$13,$14,$15,$16,$1,$2,$17*%\n"
        "%ADD10Outline8P,0X0X1X0X2X0X2X1X2X2X1.5X3X0.5X3X0X2X0*%\n" USED};
    for (size_t i = 0U; i < sizeof many / sizeof many[0]; ++i) {
        check(gerber_body(many[i]), "outline with more corners");
        distance(1, 4, 1, "outline with more corners");
    }
    /* KiCad starts a new line after some corners of a free shape. */
    check(gerber_body("%AMFreePoly12*\n4,1,4,0.000000,0.000000,2.000000,0.000000,\n2.000000,2.000000,\r\n"
                      "0.000000,2.000000,0.000000,0.000000,$1*%\n%ADD10FreePoly12,90.000000*%\n" USED), "free shape");
    distance(-3, 1, 1, "free shape");
}

/* Each other text of a macro and of an aperture is refused. */
static void test_other_macros(void)
{
    static const char *const refused[] = {
        /* Another body, a missing or an added statement, and other names. */
        "%AMHorizOval*20,1,$1,$2,$3,$4,$5,0*1,1,$1,$2,$3*%\n%ADD10HorizOval,2X0X0X4X0X0*%\n",
        "%AMHorizOval*20,1,$1,$2,$3,$4,$5,0*1,1,$1,$2,$3*1,1,$1,$4,$5*1,1,$1,$4,$5*%\n%ADD10HorizOval,2X0X0X4X0X0*%\n",
        "%AMHorizOval*20,1,$1x1,$2,$3,$4,$5,0*1,1,$1,$2,$3*1,1,$1,$4,$5*%\n%ADD10HorizOval,2X0X0X4X0X0*%\n",
        "%AMRotRect*21,1,$1,$2,0,0,0*%\n%ADD10RotRect,4X2X90*%\n",
        "%AMRotRect*21,1,$1,$2,0,0,$3%\n%ADD10RotRect,4X2X90*%\n",
        "%AMRotRect*00 text*21,1,$1,$2,0,0,$3*%\n%ADD10RotRect,4X2X90*%\n",
        "%AMRotRect*%\n%ADD10RotRect,4X2X90*%\n", "%AMM1*1,1,2,1,0*%\n%ADD10M1*%\n",
        "%AMRotRect2*21,1,$1,$2,0,0,$3*%\n%ADD10RotRect2,4X2X90*%\n", "%AM*21,1,$1,$2,0,0,$3*%\n",
        TURNED TURNED "%ADD10RotRect,4X2X90*%\n", "%AMFreePoly*4,1,3,0,0,2,0,2,2,0,0,$1*%\n",
        "%AMFreePolyA*4,1,3,0,0,2,0,2,2,0,0,$1*%\n",
        /* The numbers of a free shape. */
        "%AMFreePoly0*4,1,3,0,0,2x-1.5,0,2,2,0,0,$1*%\n", "%AMFreePoly0*4,1,3,0,0,+2,0,2,2,0,0,$1*%\n",
        "%AMFreePoly0*4,1,3,0,0,(2),0,2,2,0,0,$1*%\n", "%AMFreePoly0*4,1,3,0,0,2.,0,2,2,0,0,$1*%\n",
        "%AMFreePoly0*4,1,3,0,0,2,0,2,2,0,0.1,$1*%\n", "%AMFreePoly0*4,1,3,0,0,2,0,2,2,0,0,$2*%\n",
        "%AMFreePoly0*4,1,3,0,0,2,0,2,2,0,0,$1,0*%\n", "%AMFreePoly0*4,1,3,0,0,2,0,2,2,0,0,$1*1,1,9,0,0*%\n",
        "%AMFreePoly0*4,0,3,0,0,2,0,2,2,0,0,$1*%\n", "%AMFreePoly0*5,1,3,0,0,2,0,2,2,0,0,$1*%\n",
        "%AMFreePoly0*4,1,900,0,0,$1*%\n", "%AMFreePoly0*4,1,0,0,0,$1*%\n", "%AMFreePoly0*4,1,9999,0,0,$1*%\n",
        "%AMFreePoly0*4,1,3.5,0,0,2,0,2,2,0,0,$1*%\n", "%AMFreePoly0*4,1,3,0,0*%\n",
        /* The parameters. */
        TURNED "%ADD10RotRect,4X2*%\n", TURNED "%ADD10RotRect,4X2X90X0*%\n", TURNED "%ADD10RotRect,-4X2X90*%\n",
        TURNED "%ADD10RotRect,4X+2X90*%\n", OVAL "%ADD10HorizOval,2X0X0X4X0X90*%\n",
        OVAL "%ADD10HorizOval,-2X0X0X4X0X0*%\n", TURNED "%ADD10RotRect,4X2X90,*%\n",
        TURNED "%ADD10RotRect,4x2X90*%\n", "%ADD10RotRect,4X2X90*%\n", TURNED "%ADD10RotRect,9999X2X90*%\n"};
    for (size_t i = 0U; i < sizeof refused / sizeof refused[0]; ++i) {
        int written = snprintf(input, sizeof input, "%s" USED, refused[i]);
        check(written > 0 && !gerber_body(input) && error.status != CP_GERBER_OK, refused[i]);
    }
    /* A round rectangle needs the corners of a rectangle. */
    static const char rounded[] =
        "%AMRoundRect*4,1,4,$2,$3,$4,$5,$6,$7,$8,$9,$2,$3,0*1,1,$1+$1,$2,$3*1,1,$1+$1,$4,$5*"
        "1,1,$1+$1,$6,$7*1,1,$1+$1,$8,$9*20,1,$1+$1,$2,$3,$4,$5,0*20,1,$1+$1,$4,$5,$6,$7,0*"
        "20,1,$1+$1,$6,$7,$8,$9,0*20,1,$1+$1,$8,$9,$2,$3,0*%\n%ADD10RoundRect,";
    static const struct { const char *values; bool ok; } corners[] = {
        {"0.5X-1X-1X1X-1X1X1X-1X1X0", true}, {"0.5X-1X-1X1X1X1X-1X-1X1X0", false},
        {"0.5X-1X-1X1X-1X1X1X-1X1.1X0", false}, {"0.5X-1X-1X1X-1X2X1X0X1X0", false},
        {"0.5X-1X-1X1X-1X1X1X-1X1X90", false}, {"-0.5X-1X-1X1X-1X1X1X-1X1X0", false}};
    for (size_t i = 0U; i < sizeof corners / sizeof corners[0]; ++i) {
        (void)snprintf(input, sizeof input, "%s%s*%%\n" USED, rounded, corners[i].values);
        check(gerber_body(input) == corners[i].ok, corners[i].values);
    }
}

/* A byte 0 at each place of a macro of KiCad. The end of the text of KiCad is also a byte 0,
 * so the comparison must stop there. */
static void test_macro_bytes(void)
{
    static const char *const macros[] = {
        OVAL, TURNED, FOUR,
        "%AMRoundRect*4,1,4,$2,$3,$4,$5,$6,$7,$8,$9,$2,$3,0*1,1,$1+$1,$2,$3*1,1,$1+$1,$4,$5*"
        "1,1,$1+$1,$6,$7*1,1,$1+$1,$8,$9*20,1,$1+$1,$2,$3,$4,$5,0*20,1,$1+$1,$4,$5,$6,$7,0*"
        "20,1,$1+$1,$6,$7,$8,$9,0*20,1,$1+$1,$8,$9,$2,$3,0*%\n"};
    static const char start[] = "%TF.FileFunction,Copper,L1,Top*%\n%FSLAX46Y46*%\n%MOMM*%\n%LPD*%\nG01*\n";
    static const char added[] = "\0\0\0d4*";
    for (size_t i = 0U; i < sizeof macros / sizeof macros[0]; ++i) {
        size_t head = sizeof start - 1U;
        size_t len = strlen(macros[i]);
        memcpy(input, start, head);
        memcpy(&input[head], macros[i], len);
        memcpy(&input[head + len], "M02*\n", 5U);
        check(gerber(input, head + len + 5U), "a macro without a change");
        /* The macro ends with its percent sign and a new line. */
        for (size_t at = 3U; at <= len - 2U; ++at) {
            for (size_t more = 1U; more < sizeof added; ++more) {
                size_t used = head + at;
                memcpy(&input[head], macros[i], at);
                memcpy(&input[used], added, more);
                memcpy(&input[used + more], &macros[i][at], len - at);
                memcpy(&input[used + more + len - at], "M02*\n", 5U);
                check(!gerber(input, head + more + len + 5U), "a byte 0 in a macro");
            }
        }
    }
}

/* An arc whose ends have different distances from its middle has no place. KiCad writes
 * one only as an almost straight line. */
static void uneven_arcs(void)
{
    static const struct {
        const char *text;
        bool read;
    } arcs[] = {
        /* 2 mm and 3 mm in both directions, and 30 mm and 29.897 mm. */
        {"X2000000Y0D02*\nG03*\nX0Y3000000I-2000000J0D01*\n", false},
        {"X0Y3000000D02*\nG02*\nX2000000Y0I0J-3000000D01*\n", false},
        {"X0Y0D02*\nG02*\nX20000000Y0I10155000J-28284271D01*\n", false},
        /* The middle is 1 um or 2 um from its place. */
        {"X2000000Y0D02*\nG03*\nX0Y2001000I-2000000J0D01*\n", true},
        {"X2000000Y0D02*\nG03*\nX0Y2002000I-2000000J0D01*\n", false},
        /* KiCad 10.0.9 wrote the first one. The second one goes the long way. */
        {"X40000000Y-24000000D02*\nG03*\nX48000000Y-25000000I391606000J2147483647D01*\n", true},
        {"X40000000Y-24000000D02*\nG02*\nX48000000Y-25000000I391606000J2147483647D01*\n", false}};
    for (size_t i = 0U; i < sizeof arcs / sizeof arcs[0]; ++i) {
        char text[256];
        (void)snprintf(text, sizeof text, "%%ADD10C,0.2*%%\nD10*\nG75*\n%s", arcs[i].text);
        bool read = gerber_body(text);
        check(read == arcs[i].read, arcs[i].text);
        check(read || strstr(error.message, "different distances") != NULL, "message of an uneven arc");
    }
}

static void test_draws(void)
{
    check(gerber_body("%ADD10C,0.5*%\nD10*\nX0Y0D02*\nX4000000Y0D01*\n"), "line");
    check(store.objects[0].kind == CP_GERBER_LINE && store.objects[0].width == MM / 2
          && store.objects[0].b.x == 4 * MM, "ends of a line");
    distance(2, 1, 0.75, "line");
    distance(5, 0, 0.75, "end of a line");
    /* A quarter circle around 0 0 from 2 0 to 0 2. */
    check(gerber_body("%ADD10C,0.2*%\nD10*\nG75*\nX2000000Y0D02*\nG03*\nX0Y2000000I-2000000J0D01*\n"),
          "arc");
    check(store.objects[0].kind == CP_GERBER_ARC, "kind of an arc");
    distance(0, 0, 1.9, "center of an arc");
    distance(2, 2, 2 * sqrt(2) - 2 - 0.1, "outside of an arc");
    check(gerber_body("%ADD10C,0.2*%\nD10*\nG75*\nX2000000Y0D02*\nG02*\nX0Y2000000I-2000000J0D01*\n"),
          "clockwise arc");
    distance(-2, 0, -0.1, "long way of an arc");
    distance(sqrt(2), sqrt(2), 2 * sin(3.14159265358979 / 8) * 2 - 0.1, "open part of an arc");
    check(gerber_body("%ADD10C,0.2*%\nD10*\nG75*\nX2000000Y0D02*\nG03*\nX2000000Y0I-2000000J0D01*\n"),
          "full circle");
    distance(-3, 0, 0.9, "full circle");
    distance(0, 0, 1.9, "inside of a full circle");
    /* An arc that is almost straight has a middle at 2 m. Its height is 0.00625 mm. */
    check(gerber_body("%ADD10C,0.2*%\nD10*\nG75*\nX0Y0D02*\nG03*\nX10000000Y0I5000000J2000000000D01*\n"),
          "almost straight arc");
    distance(5, -0.5, 0.39375, "almost straight arc");
    check(!gerber_body("%ADD10C,0.2*%\nD10*\nG75*\nX0Y0D02*\nG03*\nX10000000Y0I5000000J1000000000001D01*\n"),
          "arc with a middle at more than 1 km");
    uneven_arcs();
    check(gerber_body("G36*\nX0Y0D02*\nX4000000Y0D01*\nX4000000Y3000000D01*\nX0Y3000000D01*\nX0Y0D01*\nG37*\n"), "region");
    check(store.objects[0].kind == CP_GERBER_REGION, "kind of a region");
    distance(2, 1, -1, "inside of a region");
    distance(6, 1, 2, "outside of a region");
}

static void test_state(void)
{
    check(gerber_body("%TA.AperFunction,SMDPad,CuDef*%\n%ADD10C,1*%\n%TD*%\nD10*\n%TO.N,VCC*%\n%TO.P,R1,2,x*%\n"
                      "%TO.N,A\\u0042*%\n%TO.P,R1,2*%\nX0Y0D03*\n%TD*%\nX1Y0D03*\n"), "attributes");
    check(store.object_count == 2U, "two flashes");
    check(strcmp(&store.names[store.objects[0].part], "R1") == 0
          && strcmp(&store.names[store.objects[0].pin], "2") == 0, "pin");
    check(store.objects[0].function == CP_GERBER_FUNCTION_SMD_PAD, "aperture function");
    check(store.objects[1].net == 0U && store.objects[1].part == 0U, "deleted attributes");
    check(strcmp(file.function, "Copper,L1,Top") == 0, "file function");
    check(gerber_body("%ADD10C,1*%\nD10*\n%LPC*%\nX0Y0D03*\n") && file.clear_objects == 1U, "clear object");
    static const char five[] = "%FSLAX45Y45*%\n%MOMM*%\n%LPD*%\nG01*\n%ADD10C,0.1*%\nD10*\nX-1000Y0D03*\nM02*\n";
    check(gerber(five, sizeof five - 1U) && file.decimals == 5U && store.objects[0].a.x == -10000, "5 decimals");
}

static void test_bad_gerber(void)
{
    static const char *const bodies[] = {
        "D10*\nX0Y0D03*\n", "%ADD10C,1*%\nX0Y0D03*\n", "%ADD10C,1*%\nD10*\nX0Y0*\n",
        "%ADD10C,-1*%\nD10*\nX0Y0D03*\n", "%ADD10C,x*%\n", "%ADD9C,1*%\n", "%ADD10P,2X4X0*%\nD10*\nX0Y0D03*\n", "%ADD10Q*%\nD10*\nX0Y0D03*\n",
        "%MOIN*%\n", "%SRX2Y2I1J1*%\n", "%LPX*%\n", "%XX*%\n", "%AM*%\n",
        "%ADD10R,1X1*%\nD10*\nX0Y0D02*\nX1000000Y0D01*\n",
        "%ADD10C,1*%\nD10*\nG74*\nG02*\nX0Y0D02*\nX1000000Y0I1J0D01*\n",
        "%ADD10C,1*%\nD10*\nG75*\nG02*\nX0Y0D02*\nX1000000Y0I0J0D01*\n",
        "G36*\nX0Y0D02*\nX1000000Y0D01*\nX1000000Y1000000D01*\nG37*\n", "G36*\nX0Y0D03*\nG37*\n", "G36*\n",
        "G36*\nX0Y0D02*\nX1000000Y0D01*\nX1000000Y1000000D01*\nG36*\nG37*\n",
        "%ADD10C,1*%\nD10*\nX9999999999Y0D03*\n", "%ADD10C,1*%\nD10*\nX1.5Y0D03*\n",
        "%ADD10C,1*%\nD10*\nX5D03*\n", "%ADD10C,1*%\nD10*\nY5D03*\n", "%ADD10C,1*%\nD10*\nD03*\n",
        "%ADD10C,1*%\nD10*\nX+5Y0D03*\n", "%ADD10C,1*%\nD10*\nX5Y0D3*\n", "%ADD10C,1*%\nD10*\nX5Y0I0J0D03*\n",
        "%ADD10C,1*%\nD10*\nX0Y0D02*\nX5Y0I5J0D01*\n", "%ADD10C,1*%\nD10*\nX0Y0D02*\nG75*\nG02*\nX5Y0D01*\n",
        "%ADD10C,1*%\nD10*\nX0Y0D02*\nG02*\nX5Y0I5J0D01*\n", "%ADD10C,1*%\nD10*\nG01X0Y0D03*\n",
        "G36*\nX0Y0D02*\nG37*\n", "%ADD10C,1*%\nD11*\n", "%ADD10C,1*%\nD10X0Y0D03*\n",
        "%ADD10C,1**%\n", "%ADD10C,1*\n%\n", "%ADD10C,1*%ADD11C,1*%\n", "%ADD10C,1*ADD11C,1*%\n", "D10\n*\n",
        "G55*\n", "Q1*\n", "%ADD10C,1*%\n%ADD10C,1*%\nD10*\nX0Y0D05*\n", "M02*\nX0Y0D02*\n"};
    for (size_t i = 0U; i < sizeof bodies / sizeof bodies[0]; ++i) {
        check(!gerber_body(bodies[i]) && error.status != CP_GERBER_OK && error.line > 0U, bodies[i]);
    }
    static const char *const files[] = {
        "", "M02*\n", "%MOMM*%\nM02*\n", "%FSLAX46Y46*%\nM02*\n", "%FSLIX46Y46*%\n%MOMM*%\nM02*\n",
        "%FSTAX46Y46*%\n%MOMM*%\nM02*\n", "%FSLAX47Y47*%\n%MOMM*%\nM02*\n", "%FSLAX46Y45*%\n%MOMM*%\nM02*\n",
        "%FSLAX46Y46*%\n%MOMM*%\n", "%FSLAX46Y46*%\n%MOMM*%\nG04 x", "%FSLAX46Y46*\n%MOMM*%\nM02*\n",
        "X0Y0D02*\n%FSLAX46Y46*%\n%MOMM*%\nM02*\n",
        "%FSLAX46Y46*%\n%MOMM*%\n%TF.FileFunction,Copper,L1,Top*%\n%TF.FileFunction,Copper,L2,Bot*%\nM02*\n",
        "%FSLAX46Y46*%\n%MOMM*%\n%TF.SameCoordinates,A*%\n%TF.SameCoordinates,B*%\nM02*\n",
        "%FSLAX46Y46*%\n%MOMM*%\n%TF.FilePolarity,Negative*%\n%TF.FilePolarity,Positive*%\nM02*\n"};
    for (size_t i = 0U; i < sizeof files / sizeof files[0]; ++i) {
        check(!gerber(files[i], strlen(files[i])), files[i]);
    }
}

/* One place of a file. ones has a 1 for each command that KiCad writes there. */
typedef struct {
    const char *name;
    const char *start;
    const char *ones;
} Spot;

/* Try each command at each place. */
static void try_places(const Spot *spots, size_t count, const char *const *commands, size_t total,
                       bool drill)
{
    for (size_t i = 0U; i < count; ++i) {
        check(strlen(spots[i].ones) == total, spots[i].name);
        for (size_t k = 0U; k < total; ++k) {
            char label[256];
            int written = snprintf(input, sizeof input, "%s%s", spots[i].start, commands[k]);
            drills.count = 0U;
            bool read = drill ? cp_drill_read(input, (size_t)written, 0U, &drills, &error)
                : gerber(input, (size_t)written);
            bool refused = strstr(error.message, "at a place where KiCad does not write it") != NULL
                || strstr(error.message, "at another place than a KiCad file") != NULL
                || strstr(error.message, "data after its end code") != NULL;
            (void)snprintf(label, sizeof label, "%s: %s", spots[i].name, commands[k]);
            check(refused == (spots[i].ones[k] == '.') && !(refused && read), label);
        }
    }
}

/* The commands that KiCad does not write are refused at each place. */
static void try_others(const Spot *spots, size_t count, const char *const *others, size_t total,
                       bool drill)
{
    for (size_t i = 0U; i < count; ++i) {
        for (size_t k = 0U; k < total; ++k) {
            int written = snprintf(input, sizeof input, "%s%s", spots[i].start, others[k]);
            drills.count = 0U;
            bool read = drill ? cp_drill_read(input, (size_t)written, 0U, &drills, &error)
                : gerber(input, (size_t)written);
            check(!read && (strstr(error.message, "KiCad does not write") != NULL
                            || strstr(error.message, "data after its end code") != NULL), others[k]);
        }
    }
}

#define UNITS "%FSLAX46Y46*%\n%MOMM*%\n"
#define LISTS UNITS "%LPD*%\nG01*\n"
#define IMAGE LISTS "%ADD10C,1*%\nD10*\nX0Y0D03*\n"

static void test_places(void)
{
    static const char *const commands[] = {
        "%TF.GenerationSoftware,KiCad*%\n", "%FSLAX46Y46*%\n", "%MOMM*%\n", "%LPD*%\n", "%LPC*%\n", TURNED,
        "%ADD11C,1*%\n", "%TA.AperFunction,ViaPad*%\n", "%TO.N,A*%\n", "%TD*%\n", "G04 text*\n", "D10*\n",
        "G01*\n", "G02*\n", "G03*\n", "G75*\n", "G36*\n", "G37*\n", "X1000Y0D01*\n", "X1000Y0D02*\n",
        "X1000Y0D03*\n", "M02*\n"};
    static const Spot spots[] = {
        {"start", "", "11........1..........."},
        {"after the format", "%FSLAX46Y46*%\n", "..1.......1..........."},
        {"after the unit", UNITS, "...1......1..........."},
        {"after the polarity", UNITS "%LPD*%\n", "..........1.1........."},
        {"macros", LISTS, "...11111111111111..111"},
        {"apertures", LISTS "%ADD10C,1*%\n", "...11.11111111111..111"},
        {"image", IMAGE, "...11..1111111111..111"},
        {"after a move", IMAGE "X0Y0D02*\n", "...11..1111111111.1111"},
        {"after a line", IMAGE "X0Y0D02*\nX5Y0D01*\n", "...11..1111111111.1111"},
        {"after another aperture", IMAGE "X0Y0D02*\nD10*\n", "...11..1111111111..111"},
        {"start of a region", IMAGE "G36*\n", "............1......1.."},
        {"contour of a region", IMAGE "G36*\nX0Y0D02*\n", "............1111.11..."},
        {"end", IMAGE "M02*\n", "......................"}};
    static const char *const others[] = {
        "%MOIN*%\n", "%FSLAX36Y36*%\n", "%FSLAX44Y44*%\n", "%FSLAX46Y45*%\n", "%FSLIX46Y46*%\n", "%LMN*%\n",
        "%LR0.0*%\n", "%LS1.0*%\n", "%IPPOS*%\n", "%SRX1Y1I0J0*%\n", "%ABD12*%\n", "%TF.Part,Single*%\n",
        "%TA.DrillTolerance,1,1*%\n", "%TO.CRot,90*%\n", "%TD.N*%\n", "%G01*%\n", "G74*\n", "G70*\n", "G71*\n",
        "G90*\n", "G54D10*\n", "G1*\n", "M00*\n", "M2*\n", "X0Y0*\n", "X0Y0D04*\n", "LPD*\n"};
    size_t count = sizeof spots / sizeof spots[0];
    try_places(spots, count, commands, sizeof commands / sizeof commands[0], false);
    try_others(spots, count, others, sizeof others / sizeof others[0], false);
}

static size_t load(const char *directory, const char *name)
{
    char path[1024];
    int written = snprintf(path, sizeof path, "%s/mini/%s", directory, name);
    FILE *stream = written > 0 && (size_t)written < sizeof path ? fopen(path, "rb") : NULL;
    if (stream == NULL) {
        printf("FAIL cannot open %s\n", name);
        failures++;
        return 0U;
    }
    size_t len = fread(input, 1U, sizeof input, stream);
    check(fclose(stream) == 0 && len > 0U && len < sizeof input, name);
    return len;
}

typedef enum { GERBER, DRILL, NETLIST } Kind;

static bool read_kind(Kind kind, size_t len)
{
    if (kind == GERBER) {
        return gerber(input, len);
    }
    if (kind == DRILL) {
        drills.count = 0U;
        return cp_drill_read(input, len, 0U, &drills, &error);
    }
    cp_gerber_store_init(&store);
    return cp_fab_netlist_read(input, len, &store, &netlist, &error);
}

/* A file that lost its end is not a complete file. */
static void test_truncation(const char *directory)
{
    static const struct { const char *name; Kind kind; const char *end; } files[] = {
        {"fab-mini-F_Cu.gtl", GERBER, "M02*"}, {"fab-mini-Edge_Cuts.gm1", GERBER, "M02*"},
        {"fab-mini-B_Mask.gbs", GERBER, "M02*"}, {"fab-mini-PTH.drl", DRILL, "M30"},
        {"fab-mini-NPTH.drl", DRILL, "M30"}, {"fab-mini.d356", NETLIST, "999"}};
    for (size_t i = 0U; i < sizeof files / sizeof files[0]; ++i) {
        size_t len = load(directory, files[i].name);
        size_t end = 0U;
        for (size_t at = 0U; at + strlen(files[i].end) <= len; ++at) {
            end = memcmp(&input[at], files[i].end, strlen(files[i].end)) == 0 ? at + strlen(files[i].end) : end;
        }
        check(end > 0U && read_kind(files[i].kind, len), files[i].name);
        for (size_t cut = 0U; cut < end; ++cut) {
            if (read_kind(files[i].kind, cut)) {
                printf("  %s is accepted with %u bytes\n", files[i].name, (unsigned)cut);
                check(false, "truncated file");
                break;
            }
        }
    }
}

static bool drill_body(const char *header, const char *body)
{
    int written = snprintf(scratch, sizeof scratch, "M48\n; #@! TF.FileFunction,Plated,1,4,PTH\nFMAT,2\n%s%%\nG90\nG05\n%sM30\n",
                           header, body);
    drills.count = 0U;
    return written > 0 && (size_t)written < sizeof scratch
        && cp_drill_read(scratch, (size_t)written, 3U, &drills, &error);
}

/* The comment that KiCad writes before each tool. */
#define KIND "; #@! TA.AperFunction,Plated,PTH,ViaDrill\n"

static void test_drill(void)
{
    check(drill_body("METRIC\n; #@! TA.AperFunction,Plated,PTH,ViaDrill\nT1C0.300\n; #@! TA.AperFunction,Plated,PTH,ComponentDrill\nT2C1.0\n",
                     "T1\nX1.5Y-2.0\nX1.5Y3.0\nT2\nX1.0Y1.0G85X3.0Y1.0\nG05\n"), "drill file");
    check(drills.count == 3U && drills.holes[0].via && !drills.holes[2].via
          && drills.holes[0].diameter == 300000 && drills.holes[1].a.x == 1500000
          && drills.holes[1].a.y == 3 * MM && drills.holes[2].b.x == 3 * MM
          && drills.holes[0].from == 1U && drills.holes[0].to == 4U && drills.holes[0].plated,
          "holes and slot");
    check(drill_body("INCH\n" KIND "T1C0.0394\n", "T1\nX1.0Y0.0\n") && drills.holes[0].a.x == 25400000
          && drills.holes[0].diameter == 1000760, "drill file in inches");
    /* A slot as a route has the same ends as with G85. */
    check(drill_body("METRIC\n" KIND "T1C1.0\n", "T1\nG00X1.0Y1.0\nM15\nG01X3.0Y1.0\nM16\nG05\nX5.0Y1.0\n")
          && drills.count == 2U && drills.holes[0].a.x == MM && drills.holes[0].b.x == 3 * MM
          && drills.holes[0].diameter == MM && drills.holes[1].a.x == 5 * MM, "slot as a route");
    static const struct { const char *header; const char *body; } bad[] = {
        {"METRIC\n" KIND "T1C0.3\n", "T1\nG00X1.0Y1.0\n"}, {"METRIC\n" KIND "T1C0.3\n", "T1\nM15\n"},
        {"METRIC\n" KIND "T1C0.3\n", "T1\nG00X1.0Y1.0\nM15\nM16\n"},
        {"METRIC\n" KIND "T1C0.3\n", "T1\nG00X1.0Y1.0\nM15\nX3.0Y1.0\nM16\n"},
        {"METRIC\n" KIND "T1C0.3\n", "T1\nG00X1.0Y1.0\nG01X3.0Y1.0\nM16\n"},
        {"METRIC\n" KIND "T1C0.3\n", "T1\nG00X1.0Y1.0\nM15\nG01X3.0Y1.0\n"},
        {"METRIC\n" KIND "T1C0.3\n", "T1\nG00X1.0Y1.0Z3\nM15\nG01X3.0Y1.0\nM16\n"},
        {"METRIC\n" KIND "T1C0.3\n", "G00X1.0Y1.0\nM15\nG01X3.0Y1.0\nM16\n"},
        {"METRIC\n" KIND "T1C0.3\n", "X1.0Y1.0\n"}, {"METRIC\n" KIND "T1C0.3\n", "T2\nX1.0Y1.0\n"},
        {KIND "T1C0.3\n", "T1\nX1.0Y1.0\n"}, {"METRIC\n" KIND "T1C0.3\n", "T1\nX1Y1\n"},
        {"METRIC\n" KIND "T1C0.0\n", "T1\nX1.0Y1.0\n"}, {"METRIC\n" KIND "T1\n", "T1\nX1.0Y1.0\n"},
        {"METRIC\n" KIND "T1C0.3\n", "T1\nG00X1.0Y1.0\nM15\n"}, {"METRIC\n" KIND "T1C0.3\n", "T1\nX1.0Y1.0G85\n"},
        {"METRIC\n" KIND "T1C0.3\n", "T1\nX1.0Y1.0Z3\n"}, {"METRIC\n" KIND "T1C0.3\n", "T1\nR5X1.0\n"},
        {"FURLONG\n" KIND "T1C0.3\n", "T1\nX1.0Y1.0\n"}, {"METRIC\n" KIND "T1C0.3\n", "T1\nX1.0.0Y1.0\n"},
        {"METRIC\n" KIND "T1C0.3\n", "T1\nX9999.0Y1.0\n"}, {"METRIC\n" KIND "T1C0.3\n", "T1\nM30\nX1.0Y1.0\n"},
        {"; #@! TF.FileFunction,Plated,4,1,PTH\nMETRIC\n" KIND "T1C0.3\n", "T1\nX1.0Y1.0\n"},
        {"METRIC\n" KIND "T1C0.9\n" KIND "T1C0.3\n", "T1\nX1.0Y1.0\n"},
        {"METRIC\n" KIND "T1C0.3\n", "T1\nX1.0Y1.0\n; #@! TF.FileFunction,NonPlated,1,4,NPTH\n"},
        {"METRIC\n" KIND "T1C0.3\n", "T1\nX1.0Y1.0\nINCH\nX1.0Y1.0\n"},
        {"METRIC\n" KIND "T1C0.3\n", "T1\nX1.0\n"}, {"METRIC\n" KIND "T1C0.3\n", "T1\nY1.0\n"},
        {"METRIC\n" KIND "T1C0.3\n", "T1\nX1.0Y+1.0\n"}, {"METRIC\n" KIND "T1C0.3\n", "T1\nX1.0Y1.\n"},
        {"METRIC\nT1C0.3\n", "T1\nX1.0Y1.0\n"},
        {"METRIC\n; #@! TD\nT1C0.3\n", "T1\nX1.0Y1.0\n"},
        {"METRIC\n; #@! TA.AperFunction,NonPlated,NPTH,ComponentDrill\nT1C0.3\n", "T1\nX1.0Y1.0\n"},
        {"METRIC\n; #@! TA.AperFunction,Plated,PTH,Drill\nT1C0.3\n", "T1\nX1.0Y1.0\n"},
        {"METRIC\n" KIND "T1C0.3\n", "T1\n; backdrill\nX1.0Y1.0\n"},
        {"METRIC\n" KIND "T1C0.3\n; Post-machining\n", "T1\nX1.0Y1.0\n"}};
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        check(!drill_body(bad[i].header, bad[i].body) && error.status != CP_GERBER_OK, bad[i].body);
    }
    static const struct { const char *text; const char *option; } exports[] = {
        {"M48\n; #@! TF.FileFunction,MixedPlating,1,4\nMETRIC\n", "--excellon-separate-th"},
        {"M48\n; #@! TF.FileFunction,Plated,1,4,PTH\nFMAT,2\nMETRIC,TZ\n" KIND "T1C0.3\n%\nG90\nG05\nT1\nX3500Y-3500\nM30\n",
         "--excellon-zeros-format decimal"},
        {"M48\nMETRIC\nT1C0.3\n%\nG90\nG05\nT1\nX3.5Y-3.5\nM30\n", "without --excellon-min-header"},
        {"M48\nFMAT,2\nMETRIC\n" KIND "T1C0.3\n%\nG90\nG05\nT1\nX3.5Y-3.5\nM30\n", "complete header"}};
    for (size_t i = 0U; i < sizeof exports / sizeof exports[0]; ++i) {
        drills.count = 0U;
        check(!cp_drill_read(exports[i].text, strlen(exports[i].text), 3U, &drills, &error)
              && strstr(error.message, exports[i].option) != NULL, exports[i].option);
    }
    CpDrillSpan span;
    check(cp_drill_span("NonPlated,1,2,NPTH", &span) && !span.plated && span.to == 2U, "span");
    check(!cp_drill_span("Plated,1", &span) && !cp_drill_span("Plated,0,2,PTH", &span)
          && !cp_drill_span("Plated,1,65,PTH", &span) && !cp_drill_span("Copper,L1,Top", &span), "bad span");
}

#define HEADER "M48\n; #@! TF.FileFunction,Plated,1,4,PTH\n"
#define TOOLS HEADER "FMAT,2\nMETRIC\n" KIND "T1C0.3\n"
#define HOLES TOOLS "%\nG90\nG05\nT1\n"

static void test_drill_places(void)
{
    static const char *const lines[] = {
        "M48\n", "; DRILL file KiCad\n", KIND, "FMAT,2\n", "METRIC\n", "T2C0.3\n", "%\n", "G90\n", "G05\n",
        "T1\n", "X1.0Y1.0\n", "X1.0Y1.0G85X2.0Y1.0\n", "G00X1.0Y1.0\n", "M15\n", "G01X2.0Y1.0\n", "M16\n",
        "M30\n"};
    static const Spot spots[] = {
        {"start of a drill file", "", "1................"}, {"header", HEADER, ".1.1............."},
        {"after FMAT", HEADER "FMAT,2\n", "....1............"}, {"tools", TOOLS, "..1...1.........."},
        {"kind of a tool", TOOLS KIND, ".....1..........."}, {"after the header", TOOLS "%\n", ".......1........."},
        {"after G90", TOOLS "%\nG90\n", "........1........"}, {"holes", HOLES, ".........1111...1"},
        {"after a slot", HOLES "X1.0Y1.0G85X2.0Y1.0\n", "........1........"},
        {"start of a route", HOLES "G00X1.0Y1.0\n", ".............1..."},
        {"route", HOLES "G00X1.0Y1.0\nM15\n", "..............1.."},
        {"end of a route", HOLES "G00X1.0Y1.0\nM15\nG01X2.0Y1.0\n", "...............1."},
        {"after a route", HOLES "G00X1.0Y1.0\nM15\nG01X2.0Y1.0\nM16\n", "........1........"},
        {"end of a drill file", HOLES "M30\n", "................."}};
    static const char *const others[] = {
        "M00\n", "M71\n", "M72\n", "M95\n", "G91\n", "G93X0Y0\n", "G02X1.0Y1.0A1.0\n", "R5X1.0\n", "ICI\n",
        "METRIC,TZ,000.000\n", "FMAT,1\n", "; backdrill\n", "; Post-machining front countersink\n"};
    size_t count = sizeof spots / sizeof spots[0];
    try_places(spots, count, lines, sizeof lines / sizeof lines[0], true);
    try_others(spots, count, others, sizeof others / sizeof others[0], true);
}

static bool netlist_lines(const char *lines)
{
    int written = snprintf(input, sizeof input, "P  JOB   x\nP  UNITS CUST 0\n%s999\n", lines);
    return written > 0 && read_kind(NETLIST, (size_t)written);
}

static void test_netlist(void)
{
    static const char good[] =
        "P  NNAMEM0001 Net-(U1-EXT_RST#)\n"
        "317M0001            J1    -2    D0394PA00X+001969Y-004437X0669Y0669R000 S0      \n"
        "327GND              D1    -1          A01X+007874Y-003543X0394Y0472R000 S2      \n"
        "367N/C              H1         MD0866UA00X+001378Y-001378X0866Y0000R000 S0      \n";
    check(netlist_lines(good) && netlist.count == 3U, "netlist");
    check(strcmp(&store.names[netlist.points[0].net_name], "Net-(U1-EXT_RST#)") == 0, "long net name");
    check(netlist.points[0].drill == 394 * 2540 && netlist.points[0].plated
          && netlist.points[0].at.x == 1969 * 2540 && netlist.points[0].at.y == -4437 * 2540
          && netlist.points[1].drill == 0 && netlist.points[1].side == 1U
          && !netlist.points[2].plated && netlist.points[2].net == 0U
          && netlist.points[0].from == 0U, "netlist points");
    /* KiCad writes a blind via with its layers, and its pads as other records. */
    static const char vias[] =
        "307A                VIA        MD0157PA01X+003150Y-005512               S3L01L02\n"
        "027A                VIA               A01X+003150Y-005512X0315Y0000R000 S3      \n";
    check(netlist_lines(vias) && netlist.count == 2U && netlist.points[0].from == 1U
          && netlist.points[0].to == 2U && netlist.points[0].drill == 157 * 2540
          && netlist.points[1].drill == 0, "blind via");
    static const char *const bad[] = {
        "317GND              J1    -2    D0394PA00X+00196", "999 more\n",
        "317GND              J1    -2    D0394PA00Z+001969Y-004437X0669Y0669R000 S0      \n",
        "317GND              J1    -2    D039xPA00X+001969Y-004437X0669Y0669R000 S0      \n",
        "378GND              J1    -2    D0394PA00X+001969Y-004437X0669Y0669R000 S0      \n",
        "307A                VIA        MD0157PA01X+003150Y-005512               S3L02L02\n",
        "307A                VIA        MD0157PA01X+003150Y-005512               S3      \n",
        "307A                VIA        MD0157PA01X+003150Y-005512               S3L00L02\n",
        "307A                VIA        MD0157PA01X+003150Y-005512               S3L0xL02\n",
        "P  NNAME00001\n", "P  NNAME00001 A\nP  NNAME00001 B\n", "P  UNITS CUST 1\n"};
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        check(!netlist_lines(bad[i]) && error.status != CP_GERBER_OK, bad[i]);
    }
    /* The last row ends before the last digit of Y. The reader must not look at the data
     * after the end of the file. */
    static const char shorter[] = "P  UNITS CUST 0\n"
        "317GND              J1    -2    D0394PA00X+001969Y-00443";
    (void)snprintf(input, sizeof input, "%s7\n999\n", shorter);
    check(!read_kind(NETLIST, sizeof shorter - 1U) && netlist.count == 0U
          && strcmp(error.message, "A record of the netlist is not valid.") == 0, "row that is too short");
    check(read_kind(NETLIST, strlen(input)) && netlist.count == 1U, "shortest row");
}

static void test_table(void)
{
    static const char text[] = "\xEF\xBB\xBF" "Ref,\"Val\"\r\n\r\n\"R1\",\"10k, \"\"5%\"\"\"\nR2,\n\"open,1\n";
    static CpFabRow row;
    CpFabTable table;
    cp_fab_table_init(&table, text, sizeof text - 1U);
    check(cp_fab_table_next(&table, &row) == CP_FAB_ROW_OK && row.count == 2U
          && strcmp(row.cells[0], "Ref") == 0 && strcmp(row.cells[1], "Val") == 0, "header");
    check(cp_fab_column(&row, "Value", "Val") == 1U
          && cp_fab_column(&row, "X", "Y") == (size_t)CP_FAB_MAX_COLUMNS, "column");
    check(cp_fab_table_next(&table, &row) == CP_FAB_ROW_OK
          && strcmp(row.cells[1], "10k, \"5%\"") == 0, "quotes");
    check(cp_fab_table_next(&table, &row) == CP_FAB_ROW_OK && row.count == 2U
          && row.cells[1][0] == '\0', "empty cell");
    check(cp_fab_table_next(&table, &row) == CP_FAB_ROW_BAD, "open quote");
    static const char *const bad[] = {"a\"b,c\n", "\"a\"b\n",
        ",,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,\n"};
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        cp_fab_table_init(&table, bad[i], strlen(bad[i]));
        CpFabRowStatus status = cp_fab_table_next(&table, &row);
        check(status == CP_FAB_ROW_BAD || (i == 0U && status == CP_FAB_ROW_OK), bad[i]);
    }
    cp_fab_table_init(&table, "\n\n", 2U);
    check(cp_fab_table_next(&table, &row) == CP_FAB_ROW_END, "no row");
}

static uint32_t random_state = 71U;

static int32_t random_to(int32_t limit)
{
    random_state = (random_state * 1664525U) + 1013904223U;
    return (int32_t)((random_state >> 8U) % (uint32_t)limit);
}

static void random_objects(void)
{
    size_t used = 0U;
    int written = snprintf(input, sizeof input,
        "%%ADD10C,0.3*%%\n%%ADD11R,1X0.6*%%\n%%ADD12O,0.4X1.2*%%\nG75*\n");
    used = written > 0 ? (size_t)written : 0U;
    for (int i = 0; i < (int)RANDOM_OBJECTS; ++i) {
        int x = random_to(20 * MM);
        int y = random_to(20 * MM);
        int size = 100000 + random_to(3 * MM);
        switch (random_to(4)) {
        case 0:
            written = snprintf(&input[used], sizeof input - used, "D%d*\nX%dY%dD03*\n", 10 + random_to(3), x, y);
            break;
        case 1:
            written = snprintf(&input[used], sizeof input - used, "D10*\nG01*\nX%dY%dD02*\nX%dY%dD01*\n", x, y,
                               x + size, y + random_to(3 * MM));
            break;
        case 2:
            written = snprintf(&input[used], sizeof input - used,
                "D10*\nX%dY%dD02*\nG03*\nX%dY%dI%dJ0D01*\nG01*\n", x, y, x + (2 * size), y, size);
            break;
        default:
            written = snprintf(&input[used], sizeof input - used,
                "G36*\nX%dY%dD02*\nX%dY%dD01*\nX%dY%dD01*\nX%dY%dD01*\nG37*\n", x, y, x + size, y,
                x + size, y + size, x, y);
            break;
        }
        used += written > 0 ? (size_t)written : 0U;
    }
}

static bool hit(uint32_t object)
{
    for (size_t i = 0U; i < hits.count; ++i) {
        if (hits.objects[i] == object) {
            return true;
        }
    }
    return false;
}

/* The point starts an edge of an object. The last point of a line does not. */
static bool starts_edge(uint32_t point)
{
    const CpGerberShape *shape = &store.shapes[store.owners[point]];
    return shape->object != CP_GERBER_NO_OBJECT
        && (shape->area || shape->count == 1U || point + 1U < shape->first + shape->count);
}

/* The grid finds the same objects and the same pairs as a complete search. */
static void test_grid(void)
{
    static bool pair[RANDOM_OBJECTS][RANDOM_OBJECTS];
    for (int round = 0; round < (int)ROUNDS; ++round) {
        int32_t margin = 1 + random_to(MM);
        random_objects();
        check(gerber_body(input) && store.object_count == (size_t)RANDOM_OBJECTS, "random objects");
        check(cp_gerber_grid_build(&grid, &store, 0U, store.object_count, margin), "grid");
        for (int i = 0; i < 100; ++i) {
            CpGerberPoint a = {random_to(22 * MM), random_to(22 * MM)};
            CpGerberPoint b = {a.x + random_to(2 * MM), a.y + random_to(2 * MM)};
            CpGerberProbe probe = {a, i % 2 == 0 ? a : b, random_to(MM)};
            cp_gerber_find(&grid, &probe, margin, &hits);
            for (uint32_t object = 0U; object < store.object_count; ++object) {
                check(hit(object) == (cp_gerber_probe_gap(&grid, &probe, object) <= (double)margin),
                      "object near a probe");
            }
        }
        memset(pair, 0, sizeof pair);
        CpGerberPairs pairs;
        cp_gerber_pairs_start(&pairs);
        while (cp_gerber_pairs_next(&grid, &pairs)) {
            uint32_t left = store.shapes[store.owners[pairs.a]].object;
            uint32_t right = store.shapes[store.owners[pairs.b]].object;
            bool close = cp_gerber_pair_gap(&grid, &pairs) <= (double)margin;
            pair[left][right] = pair[left][right] || close;
            pair[right][left] = pair[right][left] || close;
        }
        for (uint32_t a = 0U; a < store.point_count; ++a) {
            for (uint32_t b = a + 1U; b < store.point_count && starts_edge(a); ++b) {
                if (!starts_edge(b)) {
                    continue;
                }
                uint32_t left = store.shapes[store.owners[a]].object;
                uint32_t right = store.shapes[store.owners[b]].object;
                pairs.a = a;
                pairs.b = b;
                if (left != right && !pair[left][right]
                    && cp_gerber_pair_gap(&grid, &pairs) <= (double)margin) {
                    pair[left][right] = true;
                    check(false, "pair of near edges");
                }
            }
        }
    }
}

static void test_probe(void)
{
    CpGerberPoint zero = {0, 0};
    CpGerberPoint right = {10 * MM, 0};
    CpGerberPoint up = {5 * MM, 4 * MM};
    CpGerberPoint top = {5 * MM, 9 * MM};
    CpGerberProbe slot = {zero, right, MM};
    CpGerberProbe other = {up, top, MM};
    check(near(cp_gerber_probe_distance(&slot, &other), 2.0 * MM, 1.0), "gap of two slots");
    CpGerberProbe crossed = {{5 * MM, -4 * MM}, top, MM};
    check(cp_gerber_probe_distance(&slot, &crossed) < 0.0, "slots that cross");
    check(gerber_body("%ADD10C,2*%\nD10*\nX0Y0D03*\n"), "pad");
    CpGerberProbe hole = {{100000, 0}, {100000, 0}, MM / 2};
    check(near(cp_gerber_probe_ring(&grid, &hole, 0U), 400000.0, 600.0), "ring");
    CpGerberProbe outside = {{900000, 0}, {900000, 0}, MM / 2};
    check(cp_gerber_probe_ring(&grid, &outside, 0U) < 0.0, "hole outside of its pad");
}

/* The least width of material of a rectangle with round corners around a point. */
static double pad_depth(double half_x, double half_y, double corner, double x, double y)
{
    double over_x = fabs(x) - (half_x - corner);
    double over_y = fabs(y) - (half_y - corner);
    double outside = hypot(fmax(over_x, 0.0), fmax(over_y, 0.0));
    return corner - outside - fmin(fmax(over_x, over_y), 0.0);
}

/* A slot from -x -y to x y in a pad, compared with 2000 points of the slot. */
static void slot_in_pad(const double pad[3], double x, double y, double radius)
{
    static const char macro[] =
        "%%AMRoundRect*4,1,4,$2,$3,$4,$5,$6,$7,$8,$9,$2,$3,0*1,1,$1+$1,$2,$3*1,1,$1+$1,$4,$5*"
        "1,1,$1+$1,$6,$7*1,1,$1+$1,$8,$9*20,1,$1+$1,$2,$3,$4,$5,0*20,1,$1+$1,$4,$5,$6,$7,0*"
        "20,1,$1+$1,$6,$7,$8,$9,0*20,1,$1+$1,$8,$9,$2,$3,0*%%\n"
        "%%ADD10RoundRect,%.6fX%.6fX%.6fX%.6fX%.6fX%.6fX%.6fX%.6fX%.6fX0*%%\nD10*\nX0Y0D03*\n";
    char body[1024];
    double a = pad[0] - pad[2];
    double b = pad[1] - pad[2];
    double least = 1.0e9;
    int written = snprintf(body, sizeof body, macro, pad[2], -a, b, -a, -b, a, -b, a, b);
    check(written > 0 && (size_t)written < sizeof body && gerber_body(body), "pad with round corners");
    for (int i = -1000; i <= 1000; ++i) {
        double part = (double)i / 1000.0;
        least = fmin(least, pad_depth(pad[0], pad[1], pad[2], part * x, part * y) - radius);
    }
    CpGerberProbe slot = {{(int32_t)lround(-x * MM), (int32_t)lround(-y * MM)},
                          {(int32_t)lround(x * MM), (int32_t)lround(y * MM)},
                          (int32_t)lround(radius * MM)};
    double ring = cp_gerber_probe_ring(&grid, &slot, 0U) / MM;
    if (!near(ring, least, 0.001)) {
        printf("  pad %g %g %g slot %g %g: ring %g, expected %g\n", pad[0], pad[1], pad[2], x, y, ring, least);
        check(false, "ring of a slot");
    }
}

static void test_ring(void)
{
    static const double pads[4][3] = {{1.1, 1.6, 0.9}, {1.1, 1.6, 0.3}, {1.5, 0.8, 0.79}, {1.0, 1.0, 0.25}};
    for (size_t i = 0U; i < sizeof pads / sizeof pads[0]; ++i) {
        for (int step = 0; step < 24; ++step) {
            double angle = 3.14159265358979 * step / 24.0;
            double reach = 0.05 * (step % 7 + 1);
            slot_in_pad(pads[i], pads[i][0] * reach * cos(angle), pads[i][1] * reach * sin(angle), 0.2);
        }
        slot_in_pad(pads[i], 0.0, pads[i][1] - 0.3, 0.2);
        slot_in_pad(pads[i], pads[i][0] - 0.3, 0.0, 0.2);
    }
    static const double tall[3] = {1.1, 1.6, 0.9};
    slot_in_pad(tall, 0.0, 1.0, 0.5);
    /* The copper is narrow in the middle of the slot, not at its ends. */
    check(gerber_body("%AMFreePoly0*4,1,6,-2,-1,0,-0.4,2,-1,2,1,0,0.4,-2,1,-2,-1,$1*%\n"
                      "%ADD10FreePoly0,0*%\n" USED), "pad with a waist");
    CpGerberProbe waist = {{-1200000, 0}, {1200000, 0}, MM / 5};
    check(near(cp_gerber_probe_ring(&grid, &waist, 0U), 200000.0, 1000.0), "ring at a waist");
    check(gerber_body("%AMFreePoly0*4,1,7,-2,-1,2,-1,2,1,0.3,1,0,-0.5,-0.3,1,-2,1,-2,-1,$1*%\n"
                      "%ADD10FreePoly0,0*%\n" USED), "pad with a cut");
    check(cp_gerber_probe_ring(&grid, &waist, 0U) < -200000.0, "slot across a cut");
    /* KiCad writes a turned oval as a line and two circles. */
    check(gerber_body("%AMHorizOval*20,1,$1,$2,$3,$4,$5,0*1,1,$1,$2,$3*1,1,$1,$4,$5*%\n"
                      "%ADD10HorizOval,2X-0.8X-0.6X0.8X0.6X0*%\nD10*\nX0Y0D03*\n"), "turned oval");
    CpGerberProbe slot = {{-MM, -750000}, {MM, 750000}, MM / 2};
    check(near(cp_gerber_probe_ring(&grid, &slot, 0U), 250000.0, 1000.0), "ring of a turned oval");
    /* An oval with two equal sides is a circle, also when it is turned. */
    check(gerber_body("%AMHorizOval*20,1,$1,$2,$3,$4,$5,0*1,1,$1,$2,$3*1,1,$1,$4,$5*%\n"
                      "%ADD10HorizOval,2X0X0X0X0X0*%\nD10*\nX0Y0D03*\n")
          && store.objects[0].shapes == 1U, "turned oval that is a circle");
    distance(3, 0, 2, "turned oval that is a circle");
}

/* A search with more objects than it can keep says so. */
static void test_many_hits(void)
{
    static const char start[] = "%ADD10C,1*%\nD10*\nX0Y0D03*\n";
    static const char flash[] = "X0Y0D03*\n";
    size_t used = sizeof start - 1U;
    memcpy(input, start, used);
    for (int i = 0; i < (int)CP_GERBER_MAX_HITS; ++i) {
        memcpy(&input[used], flash, sizeof flash - 1U);
        used += sizeof flash - 1U;
    }
    input[used] = '\0';
    check(gerber_body(input) && store.object_count == (size_t)CP_GERBER_MAX_HITS + 1U, "many flashes");
    cp_gerber_grid_init(&grid, &store);
    check(cp_gerber_grid_build(&grid, &store, 0U, store.object_count, 1000), "grid of many flashes");
    CpGerberProbe probe = {{0, 0}, {0, 0}, 0};
    cp_gerber_find(&grid, &probe, 0, &hits);
    check(hits.count == (size_t)CP_GERBER_MAX_HITS && grid.incomplete, "too many hits");
}

/* A macro is calculated for each aperture, so the text of all of them counts. */
static void test_macro_budget(void)
{
    static const char body[] = "%AMRotRect*21,1,$1,$2,0,0,$3*%\n%ADD10RotRect,4X2X90*%\n" USED;
    check(gerber_body(body) && store.macro_bytes == sizeof "21,1,$1,$2,0,0,$3*" - 1U, "bytes of a macro");
    int written = snprintf(input, sizeof input,
        "%%TF.FileFunction,Copper,L1,Top*%%\n%%FSLAX46Y46*%%\n%%MOMM*%%\n%%LPD*%%\nG01*\n%sM02*\n", body);
    size_t len = written > 0 ? (size_t)written : 0U;
    cp_gerber_store_init(&store);
    store.macro_bytes = (size_t)CP_GERBER_MACRO_BYTES - 18U;
    check(cp_gerber_read(input, len, 7U, &tables, &store, &file, &error), "last bytes of the macros");
    cp_gerber_store_init(&store);
    store.macro_bytes = (size_t)CP_GERBER_MACRO_BYTES - 17U;
    check(!cp_gerber_read(input, len, 7U, &tables, &store, &file, &error)
          && error.status == CP_GERBER_LIMIT, "too many bytes of macros");
}

/* Too many steps end each search, and the grid says so. */
static void test_steps(void)
{
    CpGerberPairs pairs;
    size_t count = 0U;
    check(gerber_body("%ADD10C,1*%\nD10*\nX0Y0D03*\nX0Y0D03*\nX0Y0D03*\n"), "equal pads");
    cp_gerber_grid_init(&grid, &store);
    check(cp_gerber_grid_build(&grid, &store, 0U, 3U, 1000) && !grid.incomplete, "grid of equal pads");
    CpGerberProbe probe = {{0, 0}, {0, 0}, 0};
    cp_gerber_find(&grid, &probe, 0, &hits);
    check(hits.count == 3U && !grid.incomplete, "all equal pads");
    grid.steps = CP_GERBER_MAX_STEPS;
    cp_gerber_pairs_start(&pairs);
    while (cp_gerber_pairs_next(&grid, &pairs)) {
        count++;
    }
    check(count <= 3U && grid.incomplete, "pairs after the last step");
    cp_gerber_grid_init(&grid, &store);
    check(cp_gerber_grid_build(&grid, &store, 0U, 3U, 1000), "second grid");
    grid.steps = CP_GERBER_MAX_STEPS;
    cp_gerber_find(&grid, &probe, 0, &hits);
    check(hits.count < 3U && grid.incomplete, "search after the last step");
}

/* A measurement counts each point that it reads, also along a slot. */
static void test_measured_steps(void)
{
    enum { TEETH = 100, POINTS = 2 * TEETH + 5 };
    int used = snprintf(input, sizeof input, "G36*\nX0Y-10000000D02*\nG01*\n");
    for (int i = 0; i < (int)TEETH; ++i) {
        used += snprintf(&input[used], sizeof input - (size_t)used, "X%d00000Y%dD01*\n", 2 * i, 0);
        used += snprintf(&input[used], sizeof input - (size_t)used, "X%d00000Y%dD01*\n", 2 * i + 1, 1000000);
    }
    (void)snprintf(&input[used], sizeof input - (size_t)used,
                   "X50000000Y0D01*\nX50000000Y-10000000D01*\nX0Y-10000000D01*\nG37*\n");
    bool read = gerber_body(input);
    check(read && store.shapes[0].count >= (uint32_t)POINTS - 2U, "area with teeth");
    uint64_t points = store.shapes[0].count;
    cp_gerber_grid_init(&grid, &store);
    CpGerberProbe slot = {{5 * MM, 500000}, {15 * MM, 500000}, 1000};
    (void)cp_gerber_probe_gap(&grid, &slot, 0U);
    check(grid.steps >= 2U * points && grid.steps <= 3U * points, "steps of a gap");
    /* The slot goes through the teeth, but both of its ends are in the area. */
    slot.a.x = 5150000;
    slot.b.x = 15150000;
    grid.steps = 0U;
    (void)cp_gerber_probe_ring(&grid, &slot, 0U);
    check(grid.steps >= 4U * points && !grid.incomplete, "steps of a ring");
    grid.steps = CP_GERBER_MAX_STEPS;
    check(cp_gerber_probe_ring(&grid, &slot, 0U) < 0.0 && grid.incomplete, "ring after the last step");
    check(cp_gerber_probe_gap(&grid, &slot, 0U) > (double)CP_GERBER_MAX_NM, "gap after the last step");
}

/* The cells of the grid give the same gap and the same ring as all edges of a
 * large area. They need at least "faster" times fewer steps, and never many more. */
static void compare_searches(uint64_t faster, const char *label)
{
    uint64_t cells = 0U;
    uint64_t edges = 0U;
    for (int i = 0; i < 400; ++i) {
        CpGerberPoint a = {random_to(100 * MM) - (5 * MM), random_to(100 * MM) - (5 * MM)};
        CpGerberPoint b = {a.x + random_to(2 * MM), a.y - random_to(2 * MM)};
        CpGerberProbe probe = {a, i % 2 == 0 ? a : b, random_to(MM)};
        size_t columns = grid.columns;
        grid.steps = 0U;
        double gap = cp_gerber_probe_gap(&grid, &probe, 0U);
        double ring = cp_gerber_probe_ring(&grid, &probe, 0U);
        cells += grid.steps;
        /* Without its columns, the grid has no cells. */
        grid.columns = 0U;
        grid.steps = 0U;
        double all_gap = cp_gerber_probe_gap(&grid, &probe, 0U);
        double all_ring = cp_gerber_probe_ring(&grid, &probe, 0U);
        edges += grid.steps;
        grid.columns = columns;
        check(near(gap, all_gap, 0.0) && near(ring, all_ring, 0.0), label);
    }
    check(cells > 0U && cells * faster < edges && cells < edges * 2U, label);
}

static void test_large_area(void)
{
    enum { CORNERS = 6000, TEETH = 5000, BARS = 50, NOTCHES = 50 };
    int used = snprintf(input, sizeof input, "G36*\n");
    for (int i = 0; i <= (int)CORNERS; ++i) {
        double angle = 2.0 * 3.14159265358979 * (double)(i % (int)CORNERS) / (double)CORNERS;
        double radius = (double)(i % (int)CORNERS == 0 ? 20 * MM : 20 * MM + random_to(20 * MM));
        used += snprintf(&input[used], sizeof input - (size_t)used, "X%ldY%ldD0%d*\n",
                         lround(40.0 * MM + radius * cos(angle)),
                         lround(40.0 * MM + radius * sin(angle)), i == 0 ? 2 : 1);
    }
    (void)snprintf(&input[used], sizeof input - (size_t)used, "G37*\nG36*\nX0Y0D02*\nX90000000Y0D01*\nX90000000Y90000000D01*\nX0Y0D01*\nG37*\n");
    check(gerber_long(input) && store.shapes[0].count >= (uint32_t)CORNERS, "large area");
    cp_gerber_grid_init(&grid, &store);
    check(cp_gerber_grid_build(&grid, &store, 0U, store.object_count, MM), "grid of a large area");
    compare_searches(0U, "search in a large area");
    /* So many long edges need a grid with larger cells. */
    used = snprintf(input, sizeof input, "G36*\nX-1000000Y0D02*\n");
    for (int i = 0; i < (int)TEETH; ++i) {
        used += snprintf(&input[used], sizeof input - (size_t)used, "X0Y%dD01*\nX100000000Y%dD01*\n",
                         i * 20000, i * 20000 + 10000);
    }
    (void)snprintf(&input[used], sizeof input - (size_t)used, "X-1000000Y%dD01*\nX-1000000Y0D01*\nG37*\n",
                   (int)TEETH * 20000 - 10000);
    check(gerber_long(input), "area with long teeth");
    cp_gerber_grid_init(&grid, &store);
    check(cp_gerber_grid_build(&grid, &store, 0U, 1U, MM), "grid with larger cells");
    check(grid.cell > 2 * (int64_t)CP_GERBER_GRID_MIN_CELL_NM, "size of the cells");
    compare_searches(0U, "search with larger cells");
    /* Bars with many small notches, as an area around the pads of other nets. */
    used = snprintf(input, sizeof input, "G36*\nX-1000000Y0D02*\n");
    for (int i = 0; i < (int)BARS * (int)NOTCHES; ++i) {
        int x = i % (int)NOTCHES * 2 * MM;
        int y = i / (int)NOTCHES * 2 * MM;
        used += snprintf(&input[used], sizeof input - (size_t)used,
                         "X%dY%dD01*\nX%dY%dD01*\nX%dY%dD01*\nX%dY%dD01*\n", x + MM, y, x + MM, y + 500000,
                         x + 1500000, y + 500000, x + 1500000, y);
        if ((i + 1) % (int)NOTCHES == 0) {
            used += snprintf(&input[used], sizeof input - (size_t)used,
                             "X100000000Y%dD01*\nX100000000Y%dD01*\nX0Y%dD01*\nX0Y%dD01*\n", y, y + MM, y + MM,
                             y + (2 * MM));
        }
    }
    (void)snprintf(&input[used], sizeof input - (size_t)used, "X-1000000Y%dD01*\nX-1000000Y0D01*\nG37*\n",
                   (int)BARS * 2 * MM);
    check(gerber_long(input), "area with notches");
    cp_gerber_grid_init(&grid, &store);
    check(cp_gerber_grid_build(&grid, &store, 0U, 1U, MM), "grid of an area with notches");
    compare_searches(8U, "search in an area with notches");
}

/* A long name, and a file that selects its apertures or tools without an end. */
static void test_reader_limits(void)
{
    static char name[CP_GERBER_NAME_CAP + 1];
    memset(name, 'N', sizeof name);
    cp_gerber_store_init(&store);
    check(cp_gerber_name(&store, name, sizeof name - 1U) != 0U && !store.full, "longest name");
    check(cp_gerber_name(&store, name, sizeof name) == 0U && store.full, "too long name");
    check(store.names_lost, "lost name");
    /* Each search of a name counts its steps, also for a name that is there. */
    cp_gerber_store_init(&store);
    check(cp_gerber_name(&store, "GND", 3U) != 0U && store.read_steps == 1U, "steps of a new name");
    check(cp_gerber_name(&store, "GND", 3U) != 0U && store.read_steps == 2U, "steps of a name");
    store.read_steps = (uint64_t)CP_GERBER_READ_STEPS - 1U;
    check(cp_gerber_name(&store, "GND", 3U) != 0U && !store.names_lost, "last step");
    check(cp_gerber_name(&store, "GND", 3U) == 0U && store.names_lost, "too many steps");
    /* KiCad writes one macro for each form of a free pad. */
    for (int extra = 0; extra < 2; ++extra) {
        int size = 0;
        for (int i = 0; i < (int)CP_GERBER_MAX_MACROS + extra; ++i) {
            size += snprintf(&input[size], sizeof input - (size_t)size, "%%AMFreePoly%d*4,1,1,0,0,0,0,$1*%%\n", i);
        }
        check(gerber_long(input) == (extra == 0), "largest number of macros");
    }
    static const char drill[] = "M48\n; #@! TF.FileFunction,Plated,1,4,PTH\nFMAT,2\nMETRIC\n"
        "; #@! TA.AperFunction,Plated,PTH,ViaDrill\nT1C0.3\n%\nG90\nG05\n";
    size_t used = sizeof drill - 1U;
    memcpy(input, drill, used);
    for (int i = 0; i <= (int)CP_DRILL_MAX_HOLES; ++i) {
        memcpy(&input[used], "T1\n", 3U);
        used += 3U;
    }
    drills.count = 0U;
    check(!cp_drill_read(input, used, 3U, &drills, &error) && error.status == CP_GERBER_LIMIT,
          "too many tool selections");
    /* The number of the holes is for all files, so the list can be almost full. */
    for (size_t i = 0U; i < 2U; ++i) {
        check(drill_body("METRIC\n" KIND "T1C0.3\n", i == 0U ? "T1\nX1.0Y1.0\n" : "T1\nX1.0Y1.0\nX2.0Y1.0\n"),
              "one hole or two holes");
        drills.count = (size_t)CP_DRILL_MAX_HOLES - 1U;
        bool ok = cp_drill_read(scratch, strlen(scratch), 3U, &drills, &error);
        check(ok == (i == 0U) && (ok || error.status == CP_GERBER_LIMIT), "largest number of holes");
    }
    for (int extra = 0; extra < 2; ++extra) {
        int size = snprintf(input, sizeof input, "M48\n; #@! TF.FileFunction,Plated,1,4,PTH\nFMAT,2\nMETRIC\n");
        for (int i = 1; i <= (int)CP_DRILL_MAX_TOOLS + extra; ++i) {
            size += snprintf(&input[size], sizeof input - (size_t)size, KIND "T%dC0.3\n", i);
        }
        size += snprintf(&input[size], sizeof input - (size_t)size, "%%\nG90\nG05\nT1\nX1.0Y1.0\nM30\n");
        drills.count = 0U;
        bool ok = cp_drill_read(input, (size_t)size, 3U, &drills, &error);
        check(ok == (extra == 0) && (ok || error.status == CP_GERBER_LIMIT), "largest number of tools");
    }
    /* A search before the grid is built finds nothing. */
    cp_gerber_grid_init(&grid, &store);
    const CpGerberProbe probe = {{0, 0}, {0, 0}, 0};
    cp_gerber_find(&grid, &probe, MM, &hits);
    check(hits.count == 0U, "search without a grid");
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        printf("Usage: copperline-fab-tests <fixtures/fab directory>\n");
        return 2;
    }
    cp_gerber_grid_init(&grid, &store);
    test_apertures();
    test_macros();
    test_other_macros();
    test_macro_bytes();
    test_places();
    test_drill_places();
    test_draws();
    test_state();
    test_bad_gerber();
    test_truncation(argv[1]);
    test_drill();
    test_netlist();
    test_table();
    test_grid();
    test_probe();
    test_ring();
    test_many_hits();
    test_steps();
    test_macro_budget();
    test_measured_steps();
    test_large_area();
    test_reader_limits();
    if (failures > 0) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    printf("PASS fab readers and geometry\n");
    return 0;
}
