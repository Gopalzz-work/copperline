#include "test_measure_protection.h"

/* Shared parts of the boards with a protection part or a filter. */

CpBoardPoint tp_at(int64_t x, int64_t y)
{
    const CpBoardPoint point = {(int32_t)x, (int32_t)y};
    return point;
}

void tp_part(const char *name, CpBoardPoint place)
{
    mt_add("(footprint \"T:Part\" (layer \"F.Cu\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n",
           name, (double)place.x / 1e6, (double)place.y / 1e6, name);
}

/* A pad of 1 mm x 1 mm of the part. y is its place. */
void tp_pad(const char *name, int number, double y, const char *net)
{
    mt_add("(pad \"%d\" smd rect (at 0 %.6f) (size 1 1) (layers \"F.Cu\" \"F.Mask\")"
           " (net \"%s\") (uuid %s_%d))\n", number, y, net, name, number);
}

void tp_two_pins(const char *name, CpBoardPoint place, const char *net)
{
    tp_part(name, place);
    tp_pad(name, 1, 0.0, net);
    tp_pad(name, 2, 10.0, "GND");
    mt_add(")\n");
}

void tp_ends(void)
{
    tp_two_pins("J1", tp_at(10 * MM, 40 * MM), "LINE");
    tp_two_pins("U1", tp_at(50 * MM, 40 * MM), "LINE");
}

void tp_ground_plane(void)
{
    const CpBoardBox box = {{1 * MM, 1 * MM}, {99 * MM, 79 * MM}};
    mt_plane("GND", "In1.Cu", box, NULL, 0U);
}

/* D1 with its ground via 1.5 mm below pad 2. */
void tp_protection(CpBoardPoint place)
{
    const CpBoardPoint ground = tp_at(place.x, place.y + 800 * UM);
    const CpBoardPoint via = tp_at(place.x, place.y + 2300 * UM);
    mt_two_pads("D1", "TVS", place, 270, "LINE", "GND");
    mt_track("F.Cu", ground, via, 500 * UM, "GND");
    mt_via("G1", via, "GND");
}

