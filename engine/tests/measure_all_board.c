#include "measure_all.h"
#include <stdio.h>
#include <string.h>

/* A board of 100 mm x 80 mm with a circuit for each family of rules:
 *
 *   x 0 to 30    a chip with its capacitors, a crystal, and a connector with a protection part
 *                and a pair
 *   x 33 to 70   a converter with a thermal pad, an inductor, a sense resistor and a load
 *   x 73 to 100  an optocoupler, and a connector on the isolated side
 *   y 38 to 80   a choke, a test pad with a guard ring, and the objects of each feature
 *
 * With four layers, In1.Cu is a ground plane, and In2.Cu is a plane of VDD on the left and of
 * the ground on the right. With two layers, B.Cu is a ground plane around its tracks.
 *
 * KiCad accepts each board: see test_measure_valid.c. All numbers are in micrometres. */

enum {
    TWO = 1 << 20,  /* Only on a board with two layers. */
    MORE = 1 << 21 /* Only on the others. */
};

static const MaBoard *now = NULL;

static bool is_here(unsigned when)
{
    const unsigned layers = now->layers == 2U ? (unsigned)TWO : (unsigned)MORE;
    return (bool)((when & (unsigned)(TWO | MORE) & ~layers) == 0U
                  && (when & (unsigned)MA_ALL_FEATURES & ~now->features) == 0U);
}

/* ---- Parts ------------------------------------------------------------------------------- */

typedef struct {
    unsigned when;
    const char *name;
    const char *value;
    int32_t x;
    int32_t y;
    int32_t angle;
    int32_t half_x; /* Of the courtyard. */
    int32_t half_y;
} Part;

static const Part parts[] = {
    {0, "U1", "MCU", 10000, 10000, 0, 3900, 2600},
    {0, "C1", "100n", 7300, 6495, 0, 1500, 750},
    {0, "C2", "100n", 13500, 6495, 0, 1500, 750},
    {0, "C3", "10u", 10000, 3500, 0, 1500, 750},
    {0, "Y1", "25MHz", 3500, 10000, 90, 1500, 750},
    {0, "C4", "10p", 3500, 13500, 90, 1500, 750},
    {0, "C5", "10p", 3500, 6500, 90, 1500, 750},
    {0, "J1", "USB", 16250, 24000, 0, 2100, 800},
    {0, "D1", "TVS", 11500, 24000, 0, 1500, 750},
    {0, "U2", "Buck", 44000, 22000, 0, 3900, 2600},
    {0, "C6", "10u", 38500, 23105, 90, 1500, 750},
    {0, "L1", "4u7", 53000, 23270, 0, 3200, 1500},
    {0, "R1", "30k", 42000, 17000, 0, 1500, 750},
    {0, "R2", "10k", 38200, 17000, 0, 1500, 750},
    {0, "R3", "10m", 60000, 23270, 0, 2300, 1300},
    {0, "C7", "22u", 64500, 24070, 90, 1500, 750},
    {0, "J2", "Load", 68000, 34000, 0, 2500, 1300},
    {0, "R4", "330", 65800, 9365, 0, 1500, 750},
    {0, "U3", "PC817", 80000, 10000, 0, 5700, 2300},
    {0, "J3", "Out", 93000, 10000, 0, 1300, 2500},
    {0, "L2", "Choke", 10000, 50000, 0, 3500, 2500},
    {0, "TP1", "Test", 20000, 50000, 0, 800, 800},
    {MA_NET_TIE, "NT1", "Tie", 30000, 45000, 0, 1700, 800},
    {MA_ARCS, "TP2", "Test", 25000, 70000, 0, 600, 600},
    {MA_ARCS, "TP3", "Test", 31000, 70000, 0, 600, 600},
    {MA_BLIND_VIAS, "TP4", "Test", 57000, 45000, 0, 600, 600},
    {MA_NO_NET_PADS, "R5", "0", 70000, 50000, 0, 1500, 750},
};

typedef struct {
    const char *part;
    const char *number;
    const char *net;
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
    int32_t drill;
} Pad;

static const Pad pads[] = {
    {"U1", "1", "VDD", -2700, -1905, 1500, 600, 0},
    {"U1", "2", "XI", -2700, -635, 1500, 600, 0},
    {"U1", "3", "XO", -2700, 635, 1500, 600, 0},
    {"U1", "4", "GND", -2700, 1905, 1500, 600, 0},
    {"U1", "5", "DP", 2700, 1905, 1500, 600, 0},
    {"U1", "6", "DN", 2700, 635, 1500, 600, 0},
    {"U1", "7", "CLK", 2700, -635, 1500, 600, 0},
    {"U1", "8", "VDD", 2700, -1905, 1500, 600, 0},
    {"C1", "1", "VDD", -800, 0, 800, 900, 0},
    {"C1", "2", "GND", 800, 0, 800, 900, 0},
    {"C2", "1", "VDD", -800, 0, 800, 900, 0},
    {"C2", "2", "GND", 800, 0, 800, 900, 0},
    {"C3", "1", "VDD", -800, 0, 800, 900, 0},
    {"C3", "2", "GND", 800, 0, 800, 900, 0},
    {"Y1", "1", "XO", -800, 0, 800, 900, 0},
    {"Y1", "2", "XI", 800, 0, 800, 900, 0},
    {"C4", "1", "GND", -800, 0, 800, 900, 0},
    {"C4", "2", "XO", 800, 0, 800, 900, 0},
    {"C5", "1", "XI", -800, 0, 800, 900, 0},
    {"C5", "2", "GND", 800, 0, 800, 900, 0},
    {"J1", "1", "VBUS", -1500, 0, 300, 1000, 0},
    {"J1", "2", "DP", -250, 0, 300, 1000, 0},
    {"J1", "3", "DN", 250, 0, 300, 1000, 0},
    {"J1", "4", "GND", 1500, 0, 300, 1000, 0},
    {"D1", "1", "GND", -800, 0, 800, 900, 0},
    {"D1", "2", "VBUS", 800, 0, 800, 900, 0},
    {"U2", "1", "VBUS", -2700, 1905, 1500, 600, 0},
    {"U2", "2", "GND", -2700, 635, 1500, 600, 0},
    {"U2", "3", "FB", -2700, -635, 1500, 600, 0},
    {"U2", "4", "EN", -2700, -1905, 1500, 600, 0},
    {"U2", "5", "VOUT", 2700, -1905, 1500, 600, 0},
    {"U2", "6", "OUT", 2700, -635, 1500, 600, 0},
    {"U2", "7", "SW", 2700, 635, 1500, 600, 0},
    {"U2", "8", "SW", 2700, 1905, 1500, 600, 0},
    {"U2", "9", "GND", 0, 0, 2400, 3200, 0},
    {"C6", "1", "VBUS", -800, 0, 800, 900, 0},
    {"C6", "2", "GND", 800, 0, 800, 900, 0},
    {"L1", "1", "SW", -2000, 0, 1500, 2000, 0},
    {"L1", "2", "OUT", 2000, 0, 1500, 2000, 0},
    {"R1", "1", "FB", -800, 0, 800, 900, 0},
    {"R1", "2", "OUT", 800, 0, 800, 900, 0},
    {"R2", "1", "GND", -800, 0, 800, 900, 0},
    {"R2", "2", "FB", 800, 0, 800, 900, 0},
    {"R3", "1", "OUT", -1500, 0, 1000, 2000, 0},
    {"R3", "2", "VOUT", 1500, 0, 1000, 2000, 0},
    {"C7", "1", "GND", -800, 0, 800, 900, 0},
    {"C7", "2", "VOUT", 800, 0, 800, 900, 0},
    {"J2", "1", "VOUT", -1270, 0, 1700, 1700, 1000},
    {"J2", "2", "GND", 1270, 0, 1700, 1700, 1000},
    {"R4", "1", "CLK", -800, 0, 800, 900, 0},
    {"R4", "2", "OPTO", 800, 0, 800, 900, 0},
    {"U3", "1", "OPTO", -4500, -1270, 1500, 1000, 0},
    {"U3", "2", "GND", -4500, 1270, 1500, 1000, 0},
    {"U3", "3", "GND_ISO", 4500, 1270, 1500, 1000, 0},
    {"U3", "4", "ISO_OUT", 4500, -1270, 1500, 1000, 0},
    {"J3", "1", "ISO_OUT", 0, -1270, 1700, 1700, 1000},
    {"J3", "2", "GND_ISO", 0, 1270, 1700, 1700, 1000},
    {"L2", "1", "CM1", -2000, -1000, 1000, 1000, 0},
    {"L2", "2", "CM2", -2000, 1000, 1000, 1000, 0},
    {"L2", "3", "CM3", 2000, -1000, 1000, 1000, 0},
    {"L2", "4", "CM4", 2000, 1000, 1000, 1000, 0},
    {"TP1", "1", "SENS", 0, 0, 1000, 1000, 0},
    {"NT1", "1", "GND", -1000, 0, 800, 800, 0},
    {"NT1", "2", "AGND", 1000, 0, 800, 800, 0},
    {"TP2", "1", "ARC", 0, 0, 800, 800, 0},
    {"TP3", "1", "ARC", 0, 0, 800, 800, 0},
    {"TP4", "1", "BLIND", 0, 0, 800, 800, 0},
    {"R5", "1", "", -800, 0, 800, 900, 0},
    {"R5", "2", "", 800, 0, 800, 900, 0},
};

static double mm(int64_t um)
{
    return (double)um / 1e3;
}

static void write_pad(const Part *part, const Pad *pad)
{
    const bool supply = (bool)(strcmp(pad->net, "VDD") == 0 || strcmp(pad->net, "GND") == 0);
    mt_add("(pad \"%s\" %s (at %.3f %.3f %d) (size %.3f %.3f)", pad->number,
           pad->drill > 0 ? "thru_hole circle" : "smd rect", mm(pad->x), mm(pad->y),
           (int)part->angle, mm(pad->width), mm(pad->height));
    if (pad->drill > 0) {
        mt_add(" (drill %.3f) (layers \"*.Cu\" \"*.Mask\")", mm(pad->drill));
    } else {
        mt_add(" (layers \"F.Cu\" \"F.Mask\")");
    }
    if (pad->net[0] != '\0' && !now->no_nets) {
        mt_add(" (net \"%s\")", pad->net);
    }
    if (part->name[0] == 'U') {
        mt_add(" (pintype \"%s\")", supply ? "power_in" : "passive");
    }
    mt_add(" (uuid %s_%s))\n", part->name, pad->number);
}

/* The silk screen of a diode has a line at its cathode. */
static void write_marks(const Part *part)
{
    if (part->name[0] == 'D' && !now->other_facts) {
        mt_add("(fp_line (start -1.4 -0.7) (end -1.4 0.7) (stroke (width 0.12) (type solid))\n"
               " (layer \"F.SilkS\") (uuid %s_mark))\n", part->name);
    }
    if (strcmp(part->name, "NT1") == 0) {
        mt_add("(net_tie_pad_groups \"1, 2\")\n"
               "(fp_poly (pts (xy -1 -0.2) (xy 1 -0.2) (xy 1 0.2) (xy -1 0.2))\n"
               " (stroke (width 0) (type solid)) (fill yes) (layer \"F.Cu\") (uuid NT1_tie))\n");
    }
}

/* Only the copper of the part: each pad is a copper shape of its net, or a via if it has a hole. */
static void write_only_pads(const Part *part, CpBoardPoint at)
{
    const bool turned = (bool)(part->angle == 90);
    for (size_t i = 0U; i < sizeof pads / sizeof pads[0]; ++i) {
        const Pad *pad = &pads[i];
        const double x = at.x / 1e6 + mm(turned ? pad->y : pad->x);
        const double y = at.y / 1e6 + mm(turned ? -pad->x : pad->y);
        const double half_x = mm(turned ? pad->height : pad->width) / 2.0;
        const double half_y = mm(turned ? pad->width : pad->height) / 2.0;
        if (strcmp(pad->part, part->name) != 0) {
            continue;
        }
        if (pad->drill > 0) {
            mt_add("(via (at %.6f %.6f) (size %.3f) (drill %.3f) (layers \"F.Cu\" \"B.Cu\") (net \"%s\")"
                   " (uuid X%s_%s))\n", x, y, mm(pad->width), mm(pad->drill), pad->net, part->name, pad->number);
            continue;
        }
        mt_add("(gr_poly (pts (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f))\n"
               " (stroke (width 0) (type solid)) (fill yes) (layer \"F.Cu\")", x - half_x, y - half_y,
               x + half_x, y - half_y, x + half_x, y + half_y, x - half_x, y + half_y);
        if (pad->net[0] != '\0' && !now->no_nets) {
            mt_add(" (net \"%s\")", pad->net);
        }
        mt_add(" (uuid X%s_%s))\n", part->name, pad->number);
    }
}

static void write_part(const Part *part)
{
    CpBoardPoint at = {part->x * UM, part->y * UM};
    const bool changed = (bool)(now->other_facts && strcmp(part->name, "C3") == 0);
    if (now->moved != NULL && strcmp(now->moved, part->name) == 0) {
        at.x += now->by.x;
        at.y += now->by.y;
    }
    if (now->only_pads != NULL && strcmp(now->only_pads, part->name) == 0) {
        write_only_pads(part, at);
        return;
    }
    mt_add("(footprint \"T:%s\" (layer \"F.Cu\") (uuid %s) (at %.6f %.6f %d)\n", part->name,
           part->name, at.x / 1e6, at.y / 1e6, (int)part->angle);
    mt_add("(property \"Reference\" \"%s\" (at 0 0) (layer \"F.Fab\") (uuid %s_r))\n"
           "(property \"Value\" \"%s\" (at 0 0) (layer \"F.Fab\") (uuid %s_v))\n"
           "(property \"Height\" \"%s\" (at 0 0) (layer \"F.Fab\") (hide yes) (uuid %s_h))\n",
           part->name, part->name, changed ? "47u" : part->value, part->name,
           changed ? "2.5 mm" : "1.2 mm", part->name);
    write_marks(part);
    mt_add("(fp_rect (start %.3f %.3f) (end %.3f %.3f) (stroke (width 0.05) (type solid))\n"
           " (fill no) (layer \"F.CrtYd\") (uuid %s_yard))\n", -mm(part->half_x),
           -mm(part->half_y), mm(part->half_x), mm(part->half_y), part->name);
    for (size_t i = 0U; i < sizeof pads / sizeof pads[0]; ++i) {
        if (strcmp(pads[i].part, part->name) == 0) {
            write_pad(part, &pads[i]);
        }
    }
    mt_add(")\n");
}

/* ---- Tracks and vias ---------------------------------------------------------------------- */

typedef struct {
    unsigned when;
    const char *net;
    const char *layer;
    int32_t x1;
    int32_t y1;
    int32_t x2;
    int32_t y2;
    int32_t width;
} Track;

static const Track tracks[MA_TRACKS] = {
    {0, "VDD", "F.Cu", 6500, 6495, 6500, 8095, 200},
    {0, "VDD", "F.Cu", 5000, 8095, 7300, 8095, 200},
    {0, "VDD", "F.Cu", 12700, 6495, 12700, 8095, 200},
    {0, "VDD", "F.Cu", 12700, 8095, 14800, 8095, 200},
    {0, "VDD", "F.Cu", 9200, 3500, 7800, 3500, 200},
    {0, "GND", "F.Cu", 8100, 6495, 9200, 6495, 200},
    {0, "GND", "F.Cu", 14300, 6495, 15600, 6495, 200},
    {0, "GND", "F.Cu", 10800, 3500, 12200, 3500, 200},
    {0, "GND", "F.Cu", 7300, 11905, 9200, 11905, 200},
    {0, "GND", "F.Cu", 3500, 14300, 3500, 15600, 200},
    {0, "GND", "F.Cu", 3500, 5700, 3500, 4400, 200},
    {0, "GND", "F.Cu", 17750, 24000, 17750, 25500, 200},
    {0, "GND", "F.Cu", 10700, 24000, 9200, 24000, 200},
    {0, "XI", "F.Cu", 3500, 9200, 7300, 9365, 200},
    {0, "XI", "F.Cu", 3500, 9200, 3500, 7300, 200},
    {0, "XO", "F.Cu", 3500, 10800, 7300, 10635, 200},
    {0, "XO", "F.Cu", 3500, 10800, 3500, 12700, 200},
    {0, "DP", "F.Cu", 12700, 11905, 16000, 11905, 200},
    {0, "DP", "F.Cu", 16000, 11905, 16000, 24000, 200},
    {0, "DN", "F.Cu", 12700, 10635, 16500, 10635, 200},
    {0, "DN", "F.Cu", 16500, 10635, 16500, 24000, 200},
    {MORE, "CLK", "F.Cu", 12700, 9365, 33000, 9365, 200},
    {MORE, "CLK", "B.Cu", 33000, 9365, 64000, 9365, 200},
    {0, "CLK", "F.Cu", 64000, 9365, 65000, 9365, 200},
    {TWO, "CLK", "F.Cu", 12700, 9365, 64000, 9365, 200},
    {0, "VBUS", "F.Cu", 14750, 24000, 12300, 24000, 300},
    {0, "VBUS", "F.Cu", 12300, 24000, 12300, 27000, 800},
    {0, "VBUS", "F.Cu", 12300, 27000, 38500, 27000, 800},
    {0, "VBUS", "F.Cu", 38500, 27000, 38500, 23905, 800},
    {0, "VBUS", "F.Cu", 38500, 23905, 41300, 23905, 600},
    {0, "GND", "F.Cu", 38500, 22305, 40000, 22305, 400},
    {0, "GND", "F.Cu", 40000, 22305, 41300, 22635, 400},
    {0, "GND", "F.Cu", 38500, 22305, 38500, 21000, 400},
    {0, "FB", "F.Cu", 41300, 21365, 39800, 21365, 200},
    {0, "FB", "F.Cu", 39800, 21365, 39800, 17000, 200},
    {0, "FB", "F.Cu", 39000, 17000, 41200, 17000, 200},
    {0, "GND", "F.Cu", 37400, 17000, 36200, 17000, 200},
    {0, "OUT", "F.Cu", 42800, 17000, 44000, 17000, 200},
    {0, "OUT", "B.Cu", 44000, 17000, 55000, 17000, 200},
    {0, "OUT", "B.Cu", 55000, 17000, 55000, 26000, 200},
    {0, "OUT", "F.Cu", 55000, 26000, 55000, 23270, 200},
    {0, "SW", "F.Cu", 46700, 22635, 46700, 23905, 600},
    {0, "SW", "F.Cu", 46700, 23270, 51000, 23270, 1000},
    {0, "OUT", "F.Cu", 55000, 23270, 58500, 23270, 1500},
    {0, "VOUT", "F.Cu", 61500, 23270, 64500, 23270, 1000},
    {0, "OPTO", "F.Cu", 66600, 9365, 75500, 8730, 200},
    {0, "GND", "F.Cu", 75500, 11270, 73500, 11270, 200},
    {0, "ISO_OUT", "F.Cu", 84500, 8730, 93000, 8730, 200},
    {0, "GND_ISO", "F.Cu", 84500, 11270, 93000, 11270, 200},
};

/* These do not get a number: no test removes them. */
static const Track more_tracks[] = {
    {0, "OUT", "F.Cu", 58500, 23270, 58500, 20600, 200},
    {0, "OUT", "F.Cu", 58500, 20600, 49000, 20600, 200},
    {0, "OUT", "F.Cu", 49000, 20600, 48200, 21365, 200},
    {0, "OUT", "F.Cu", 48200, 21365, 46700, 21365, 200},
    {0, "VOUT", "F.Cu", 61500, 23270, 61500, 20200, 200},
    {0, "VOUT", "F.Cu", 61500, 20200, 48600, 20200, 200},
    {0, "VOUT", "F.Cu", 48600, 20200, 46700, 20095, 200},
    {0, "VOUT", "F.Cu", 61500, 23270, 61500, 27000, 1000},
    {0, "VOUT", "F.Cu", 61500, 27000, 60300, 27000, 600},
    {0, "VOUT", "B.Cu", 61500, 27000, 60300, 27000, 600},
    {0, "VOUT", "B.Cu", 61500, 27000, 61500, 34000, 1000},
    {0, "VOUT", "B.Cu", 61500, 34000, 66730, 34000, 1000},
    {0, "GND", "F.Cu", 64500, 24870, 64500, 26200, 400},
    {0, "GND", "F.Cu", 18000, 48000, 22000, 48000, 300},
    {0, "GND", "F.Cu", 22000, 48000, 22000, 52000, 300},
    {0, "GND", "F.Cu", 22000, 52000, 18000, 52000, 300},
    {0, "GND", "F.Cu", 18000, 52000, 18000, 48000, 300},
    {TWO, "VDD", "B.Cu", 5000, 8095, 5000, 1500, 200},
    {TWO, "VDD", "B.Cu", 5000, 1500, 14800, 1500, 200},
    {TWO, "VDD", "B.Cu", 7800, 1500, 7800, 3500, 200},
    {TWO, "VDD", "B.Cu", 14800, 1500, 14800, 8095, 200},
    {MA_NET_TIE, "GND", "F.Cu", 29000, 45000, 27000, 45000, 200},
    {MA_BLIND_VIAS, "BLIND", "F.Cu", 57000, 45000, 57000, 47000, 200},
};

typedef struct {
    unsigned when;
    const char *net;
    int32_t x;
    int32_t y;
} Via;

static const Via vias[MA_VIAS] = {
    {0, "VDD", 5000, 8095},       {0, "VDD", 14800, 8095},     {0, "VDD", 7800, 3500},
    {0, "GND", 9200, 6495},       {0, "GND", 15600, 6495},     {0, "GND", 12200, 3500},
    {0, "GND", 9200, 11905},      {0, "GND", 3500, 15600},     {0, "GND", 3500, 4400},
    {0, "GND", 17750, 25500},     {0, "GND", 9200, 24000},     {MORE, "CLK", 33000, 9365},
    {MORE, "CLK", 64000, 9365},   {0, "GND", 38500, 21000},    {0, "GND", 36200, 17000},
    {0, "OUT", 44000, 17000},     {0, "OUT", 55000, 26000},    {0, "VOUT", 60300, 27000},
    {0, "VOUT", 61500, 27000},    {0, "GND", 64500, 26200},    {0, "GND", 43400, 21000},
    {0, "GND", 44600, 21000},     {0, "GND", 43400, 23000},    {0, "GND", 44600, 23000},
    {0, "GND", 73500, 11270},     {0, "GND", 18000, 48000},
};

static const Via more_vias[] = {
    {MA_NET_TIE, "GND", 27000, 45000}, {MA_LARGE_ZONE, "GND", 50000, 67000}};

static void write_track(const Track *track, const char *name)
{
    if (is_here(track->when)) {
        mt_add("(segment (start %.3f %.3f) (end %.3f %.3f) (width %.3f) (layer \"%s\")"
               " (net \"%s\") (uuid %s))\n", mm(track->x1), mm(track->y1), mm(track->x2),
               mm(track->y2), mm(track->width), track->layer, track->net, name);
    }
}

static void write_via(const Via *via, const char *name)
{
    if (is_here(via->when)) {
        const CpBoardPoint at = {via->x * UM, via->y * UM};
        mt_via(name, at, via->net);
    }
}

static void write_routes(void)
{
    char name[16];
    for (unsigned i = 0U; i < (unsigned)MA_TRACKS; ++i) {
        (void)snprintf(name, sizeof name, "t%u", i + 1U);
        if (i + 1U != now->gone_track) {
            write_track(&tracks[i], name);
        }
    }
    for (unsigned i = 0U; i < (unsigned)(sizeof more_tracks / sizeof more_tracks[0]); ++i) {
        (void)snprintf(name, sizeof name, "m%u", i + 1U);
        write_track(&more_tracks[i], name);
    }
    for (unsigned i = 0U; i < (unsigned)MA_VIAS; ++i) {
        (void)snprintf(name, sizeof name, "v%u", i + 1U);
        if (i + 1U != now->gone_via) {
            write_via(&vias[i], name);
        }
    }
    for (unsigned i = 0U; i < (unsigned)(sizeof more_vias / sizeof more_vias[0]); ++i) {
        (void)snprintf(name, sizeof name, "w%u", i + 1U);
        write_via(&more_vias[i], name);
    }
}

bool ma_next_drill(const MaBoard *wanted, size_t *place, MaDrill *drill)
{
    enum { PADS = sizeof pads / sizeof pads[0], PARTS = sizeof parts / sizeof parts[0] };
    now = wanted;
    for (; *place < (size_t)MA_VIAS + (size_t)PADS; ++*place) {
        const size_t pad = *place - (size_t)MA_VIAS;
        if (*place < (size_t)MA_VIAS && is_here(vias[*place].when)) {
            const MaDrill via = {vias[*place].net, vias[*place].x, vias[*place].y, 300};
            *drill = via;
        } else if (*place >= (size_t)MA_VIAS && pads[pad].drill > 0) {
            size_t part = 0U;
            while (part + 1U < (size_t)PARTS && strcmp(parts[part].name, pads[pad].part) != 0) {
                part++;
            }
            const MaDrill hole = {pads[pad].net, parts[part].x + pads[pad].x,
                                  parts[part].y + pads[pad].y, pads[pad].width / 2};
            *drill = hole;
        } else {
            continue;
        }
        ++*place;
        return true;
    }
    return false;
}

void ma_pin_of(const char *net, char *out, size_t cap)
{
    out[0] = '\0';
    for (size_t i = 0U; i < sizeof pads / sizeof pads[0]; ++i) {
        if (strcmp(pads[i].net, net) == 0) {
            (void)snprintf(out, cap, "%s.%s", pads[i].part, pads[i].number);
            return;
        }
    }
}

/* ---- The board ---------------------------------------------------------------------------- */

static void write_layers(void)
{
    static const char *const rest =
        " (1 \"F.Mask\" user) (3 \"B.Mask\" user)\n (5 \"F.SilkS\" user) (7 \"B.SilkS\" user)"
        " (25 \"Edge.Cuts\" user)\n (31 \"F.CrtYd\" user) (29 \"B.CrtYd\" user)"
        " (35 \"F.Fab\" user) (33 \"B.Fab\" user))\n";
    mt_add("(kicad_pcb (version 20260206) (generator \"pcbnew\") (generator_version \"10.0\")\n"
           "(general (thickness 1.6))\n(layers (0 \"F.Cu\" signal)");
    for (unsigned i = 1U; i + 1U < now->layers; ++i) {
        mt_add(" (%u \"In%u.Cu\" signal)", 2U * i + 2U, i);
    }
    mt_add(" (2 \"B.Cu\" signal)%s", rest);
}

static void write_stackup(void)
{
    const double between = (1.51 - 0.0175 * (now->layers - 2U)) / (now->layers - 1U);
    mt_add("(setup (stackup (layer \"F.Mask\" (type \"Top Solder Mask\") (thickness 0.01))\n"
           "(layer \"F.Cu\" (type \"copper\") (thickness 0.035))\n");
    for (unsigned i = 1U; i < now->layers; ++i) {
        const bool last = (bool)(i + 1U == now->layers);
        const bool outer = (bool)(now->layers == 4U && (i == 1U || last));
        const double middle = now->layers == 4U ? 1.075 : between;
        mt_add("(layer \"dielectric %u\" (type \"core\") (thickness %.4f) (material \"FR4\")"
               " (epsilon_r 4.5) (loss_tangent 0.02))\n", i, outer ? 0.2 : middle);
        if (!last) {
            mt_add("(layer \"In%u.Cu\" (type \"copper\") (thickness 0.0175))\n", i);
        }
    }
    mt_add("(layer \"B.Cu\" (type \"copper\") (thickness 0.035))\n"
           "(layer \"B.Mask\" (type \"Bottom Solder Mask\") (thickness 0.01))))\n");
}

/* The rule area for the height of the parts. */
static void write_area(void)
{
    mt_add("(zone (net \"\") (layer \"F.Cu\") (uuid area) (name \"Low\") (hatch edge 0.5)\n"
           "(connect_pads (clearance 0)) (min_thickness 0.25)\n"
           "(keepout (tracks allowed) (vias allowed) (pads allowed) (copperpour allowed)\n"
           " (footprints allowed)) (fill (thermal_gap 0.5) (thermal_bridge_width 0.5))\n"
           "(polygon (pts (xy 35 14) (xy 49 14) (xy 49 26) (xy 35 26))))\n");
}

void ma_board(const MaBoard *wanted)
{
    now = wanted;
    mt_again_empty();
    write_layers();
    if (!now->no_stackup) {
        write_stackup();
    }
    for (size_t i = 0U; i < sizeof parts / sizeof parts[0] && !now->no_parts; ++i) {
        const bool gone = (bool)(now->gone_part != NULL && strcmp(now->gone_part, parts[i].name) == 0);
        if (is_here(parts[i].when) && !gone) {
            write_part(&parts[i]);
        }
    }
    if (!now->no_copper) {
        write_routes();
    }
    if (!now->no_copper && !now->no_zones) {
        ma_zones(now);
        write_area();
    }
    ma_features(now);
}
