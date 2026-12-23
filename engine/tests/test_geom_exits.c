/* The places where copper leaves a pad, and the width of the contacts there. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "geom_board_testing.h"

/* The exits of one pad. The first ones are the middles, one for each layer. */
static CpGeomPort ports[GT_PORTS];
static uint32_t count;

static CpGeomStatus exits_of(const char *uuid)
{
    return cp_geom_board_exits(&gt.index, gt_object(uuid), gt.meshes, &gt.list, ports, GT_PORTS,
                               &count);
}

/* ---- The positions ------------------------------------------------------------- */

/* The distance from a point to the copper of the pad in the list. */
static double pad_distance(CpBoardPoint point)
{
    const CpGeomShape one = {&point, 1U, 0, false};
    double least = 1e30;
    for (uint32_t i = 0U; i < gt.list.shape_count; ++i) {
        CpGeomGap gap;
        if (cp_geom_distance(&one, &gt.list.shapes[i], &gap) == CP_GEOM_OK) {
            least = fmin(least, (double)gap.distance);
        }
    }
    return least;
}

/* A way of the width goes from the middle of the pad in 36 directions. At least one
 * exit is in each of them. */
static bool all_directions(double width)
{
    static const double turn = 6.28318530717958647692;
    for (int i = 0; i < 36; ++i) {
        const double x = cos(turn * (double)i / 36.0);
        const double y = sin(turn * (double)i / 36.0);
        bool found = false;
        for (uint32_t j = 1U; j < count; ++j) {
            const double dx = (double)(ports[j].at.x - ports[0].at.x);
            const double dy = (double)(ports[j].at.y - ports[0].at.y);
            found = found || (dx * x + dy * y > 0.0 && fabs(dx * y - dy * x) <= 0.5 * width);
        }
        if (!found) {
            return false;
        }
    }
    return true;
}

/* A pad in a pour. width is its smallest width, and middles is the number of its layers. */
typedef struct {
    const char *uuid;
    double width;
    uint32_t middles;
} Pad;

static void check_pad_in_pour(const Pad *pad)
{
    const CpBoardRef ref = gt_object(pad->uuid);
    gt_check((bool)(exits_of(pad->uuid) == CP_GEOM_OK && count >= pad->middles + 8U), pad->uuid);
    cp_geom_shapes_clear(&gt.list);
    gt_check((bool)(cp_geom_board_shapes(&gt.index, ref, 0U, &gt.list) == CP_GEOM_OK), pad->uuid);
    for (uint32_t i = 0U; i < count; ++i) {
        /* The lines of a round edge are up to 1 um inside it. */
        const double distance = pad_distance(ports[i].at);
        const bool middle = (bool)(i < pad->middles);
        gt_check(middle ? (bool)(distance <= 0.0) : (bool)(fabs(distance - 2000.0) <= 1002.0),
                 "the distance of an exit");
        gt_check((bool)(middle || ports[i].layer == 0U), "the layer of an exit");
        gt_check((bool)(ports[i].width == 0), "a contact all around has no limit");
    }
    gt_check((bool)(pad->middles != 1U || all_directions(pad->width)),
             "the directions of the exits");
    gt_check((bool)(cp_geom_board_exits(&gt.index, ref, gt.meshes, &gt.list, ports, count - 1U,
                                        &count) == CP_GEOM_FULL), "too few places for the exits");
}

/* The exits go around each kind of pad, 2 um outside its edge. A pad of several shapes is
 * one pad: "cross", "halves" and "corner". */
static void test_exits_in_pour(void)
{
    static const char body[] =
        "(footprint a (layer F.Cu) (at 50 50 30)\n"
        "(pad 1 smd circle (at 0 0) (size 1 1) (layers F.Cu) (net A) (uuid round))\n"
        "(pad 2 smd oval (at 10 0 30) (size 3 0.5) (layers F.Cu) (net A) (uuid oval))\n"
        "(pad 3 smd rect (at 0 10 45) (size 2 0.25) (layers F.Cu) (net A) (uuid rect))\n"
        "(pad 4 smd roundrect (at 10 10) (size 1 2) (layers F.Cu) (roundrect_rratio 0.25)\n"
        "  (net A) (uuid soft))\n"
        "(pad 5 smd trapezoid (at -10 0) (size 2 2) (rect_delta 0 1) (layers F.Cu) (net A)\n"
        "  (uuid slope))\n"
        "(pad 6 smd custom (at -10 10) (size 0.5 0.5) (layers F.Cu) (net A)\n"
        "  (options (clearance outline) (anchor circle)) (primitives\n"
        "  (gr_line (start 0 0) (end 2 0) (width 0.4))\n"
        "  (gr_line (start 0 0) (end 0 2) (width 0.4)))\n"
        "  (uuid cross))\n"
        "(pad 8 smd custom (at 20 0) (size 0.2 0.2) (layers F.Cu) (net A)\n"
        "  (options (clearance outline) (anchor rect)) (primitives\n"
        "  (gr_poly (pts (xy -1 -1) (xy 1 -1) (xy 1 1) (xy -1 1)) (width 0) (fill yes)))\n"
        "  (uuid clockwise))\n"
        "(pad 9 smd custom (at 20 10) (size 0.2 0.2) (layers F.Cu) (net A)\n"
        "  (options (clearance outline) (anchor rect)) (primitives\n"
        "  (gr_poly (pts (xy -1 1) (xy 1 1) (xy 1 -1) (xy -1 -1)) (width 0) (fill yes)))\n"
        "  (uuid other_way))\n"
        "(pad 10 smd custom (at 20 -10) (size 0.2 0.2) (layers F.Cu) (net A)\n"
        "  (options (clearance outline) (anchor rect)) (primitives\n"
        "  (gr_poly (pts (xy -1 -1) (xy 0 -1) (xy 0 1) (xy -1 1)) (width 0) (fill yes))\n"
        "  (gr_poly (pts (xy 0 -1) (xy 1 -1) (xy 1 1) (xy 0 1)) (width 0) (fill yes)))\n"
        "  (uuid halves))\n"
        "(pad 11 smd custom (at 10 -10) (size 0.2 0.2) (layers F.Cu) (net A)\n"
        "  (options (clearance outline) (anchor rect)) (primitives\n"
        "  (gr_poly (pts (xy -1 -1) (xy 1 -1) (xy 1 0) (xy 0 0) (xy 0 1) (xy -1 1))\n"
        "   (width 0.2) (fill yes))) (uuid corner))\n"
        "(pad 12 smd roundrect (at -10 -10) (size 1 1) (layers F.Cu) (roundrect_rratio 0.5)\n"
        "  (net A) (uuid all_round))\n"
        "(pad 13 smd rect (at 0 25) (size 40 0.2) (layers F.Cu) (net A) (uuid long))\n"
        "(pad 7 thru_hole circle (at 0 -10) (size 2 2) (drill 1) (layers *.Cu) (net A)\n"
        "  (uuid hole)))\n"
        "(zone (net A) (layer F.Cu) (uuid pour) (polygon (pts (xy 0 0) (xy 99 0) (xy 99 99)))\n"
        "(filled_polygon (layer F.Cu) (pts (xy 0 0) (xy 99 0) (xy 99 99) (xy 0 99))))\n";
    static const Pad pads[] = {
        {"round", 1e6, 1U}, {"oval", 5e5, 1U}, {"rect", 2.5e5, 1U}, {"soft", 1e6, 1U},
        {"slope", 1.5e6, 1U}, {"cross", 5e5, 1U}, {"clockwise", 2e6, 1U},
        {"other_way", 2e6, 1U}, {"halves", 2e6, 1U}, {"corner", 1.2e6, 1U},
        {"all_round", 1e6, 1U}, {"hole", 2e6, 4U}
    };
    if (!gt_open(body) || gt_net_meshes("A") != CP_GEOM_OK) {
        gt_check(false, "open the board with pads in a pour");
        return;
    }
    for (size_t i = 0U; i < sizeof pads / sizeof pads[0]; ++i) {
        check_pad_in_pour(&pads[i]);
    }
    /* The same round pad in two forms. */
    gt_check((bool)(exits_of("round") == CP_GEOM_OK), "a round pad");
    const uint32_t round = count;
    gt_check((bool)(exits_of("all_round") == CP_GEOM_OK && count == round),
             "a rectangle with only round corners");
    gt_check((bool)(exits_of("long") == CP_GEOM_OK && count == 1U + 64U),
             "the largest number of positions");
    gt_close();
}

/* Exits are only where other copper leaves the pad. The distance between two
 * positions around this pad is less than 0.4 mm, so each of the tracks has one. */
static void test_exits_to_tracks(void)
{
    static const char body[] =
        "(footprint a (layer F.Cu) (at 0 0)\n"
        "(pad 1 smd rect (at 0 0) (size 1 0.6) (layers F.Cu) (net A) (uuid from))\n"
        "(pad 2 smd rect (at 20 0) (size 1 0.6) (layers F.Cu) (net A) (uuid to))\n"
        "(pad 3 smd rect (at 0 9) (size 1 0.6) (layers F.Cu) (net B) (uuid alone)))\n"
        "(segment (start 0 0) (end 10 0) (width 0.6) (layer F.Cu) (net A))\n"
        "(segment (start 10 0) (end 20 0) (width 0.6) (layer F.Cu) (net A))\n"
        "(segment (start 0 0) (end 0 5) (width 0.4) (layer F.Cu) (net A))\n"
        "(footprint c (layer B.Cu) (at 40 0)\n"
        "(pad 1 smd rect (at 0 0) (size 1 0.6) (layers B.Cu) (net C) (uuid back)))\n"
        "(segment (start 40 0) (end 45 0) (width 0.6) (layer B.Cu) (net C))\n";
    bool down = false;
    bool right = false;
    if (!gt_open(body) || gt_net_meshes("A") != CP_GEOM_OK) {
        gt_check(false, "open the board with pads on tracks");
        return;
    }
    gt_check((bool)(exits_of("from") == CP_GEOM_OK && count > 2U), "exits to tracks");
    for (uint32_t i = 1U; i < count; ++i) {
        const bool below = (bool)(ports[i].at.y == 302000 && abs(ports[i].at.x) <= 200000);
        const bool beside = (bool)(ports[i].at.x >= 500000 && ports[i].at.x <= 502000);
        gt_check((bool)(below || beside), "an exit without copper");
        down = down || below;
        right = right || beside;
    }
    gt_check((bool)(down && right), "an exit on each track");
    const GtResult result = gt_measure("from", "to");
    gt_check((bool)(result.neck_status == CP_GEOM_OK && result.neck.width >= 599990
                    && result.neck.width <= 600000), "the width of the wide track");
    gt_check((bool)(gt_net_meshes("B") == CP_GEOM_OK && exits_of("alone") == CP_GEOM_OK
                    && count == 1U), "a pad without a track has only its middle");
    gt_check((bool)(gt_net_meshes("C") == CP_GEOM_OK && exits_of("back") == CP_GEOM_OK
                    && count > 1U && ports[0].layer == 3U && ports[1].layer == 3U),
             "a pad on the back has its exits there");
    gt_close();
}

/* A part of a pad without an area has no copper, so a track over it does not touch the pad. */
static void test_part_without_area(void)
{
    static const char body[] =
        "(footprint a (layer F.Cu) (at 0 0)\n"
        "(pad 1 smd custom (at 0 0) (size 1 1) (layers F.Cu) (net A) (uuid flat)\n"
        " (options (clearance outline) (anchor rect)) (primitives\n"
        " (gr_poly (pts (xy 0 0) (xy 3 0) (xy 1 0)) (width 0) (fill yes)))))\n"
        "(segment (start 2 -3) (end 2 3) (width 0.4) (layer F.Cu) (net A))\n"
        "(segment (start 0 0) (end 1 0) (width 0.4) (layer F.Cu) (net A))\n";
    if (!gt_open(body) || gt_net_meshes("A") != CP_GEOM_OK) {
        gt_check(false, "open the board with a flat part");
        return;
    }
    gt_check((bool)(exits_of("flat") == CP_GEOM_OK && count == 2U && ports[1].at.x == 502000
                    && ports[1].at.y == 0 && abs(ports[1].width - 400000) <= 100),
             "the exit of a pad with a flat part");
    gt_close();
}

/* A mesh or a memory that is not sufficient gives a status. The other meshes stay valid. */
static void test_exits_without_result(void)
{
    static const char body[] =
        "(footprint a (layer F.Cu) (at 0 0)\n"
        "(pad 1 smd roundrect (at 0 0) (size 1 1) (layers F.Cu) (roundrect_rratio 0.25) (net A)\n"
        " (uuid soft)))\n"
        "(segment (start 0 0) (end 9 0) (width 0.4) (layer F.Cu) (net A))\n";
    static const CpGeomMesh none[GT_LAYERS] = {{.status = CP_GEOM_NOT_READY}};
    const uint32_t complete = gt.memory.vertex_capacity;
    if (!gt_open(body) || gt_net_meshes("A") != CP_GEOM_OK) {
        gt_check(false, "open the board for small arrays");
        return;
    }
    const CpBoardRef ref = gt_object("soft");
    const uint32_t used = gt.memory.vertices_used;
    const uint32_t triangles = gt.memory.triangles_used;
    CpGeomMesh failed[GT_LAYERS] = {{.status = CP_GEOM_CROSSED}};
    gt_check((bool)(cp_geom_board_exits(&gt.index, ref, none, &gt.list, ports, GT_PORTS, &count)
                    == CP_GEOM_NOT_READY && count == 1U), "a mesh that is not ready");
    gt_check((bool)(cp_geom_board_exits(&gt.index, ref, failed, &gt.list, ports, GT_PORTS, &count)
                    == CP_GEOM_CROSSED && count == 1U), "a mesh with a problem");
    CpGeomStatus status = CP_GEOM_FULL;
    uint32_t more = 0U;
    for (; status == CP_GEOM_FULL && more < 200U; ++more) {
        gt.memory.vertex_capacity = used + more;
        status = exits_of("soft");
        gt_check((bool)(status == CP_GEOM_OK || (status == CP_GEOM_FULL && count == 1U)),
                 "a memory that is too small");
        gt_check((bool)(gt.memory.vertices_used == used && !gt.memory.building
                        && gt.memory.triangles_used == triangles),
                 "the memory of the pad is free again");
    }
    gt_check((bool)(status == CP_GEOM_OK && count == 2U && more > 20U),
             "a memory that is sufficient");
    gt.memory.vertex_capacity = complete;
    gt_check((bool)(cp_geom_net_init(&gt.net) == CP_GEOM_OK
                    && gt.meshes[0].status == CP_GEOM_OK && gt.meshes[0].piece_count == 1U),
             "the meshes are valid after the exits");
    gt_close();
}

void test_geom_exits(void)
{
    test_exits_in_pour();
    test_exits_to_tracks();
    test_part_without_area();
    test_exits_without_result();
}

/* ---- The contacts -------------------------------------------------------------- */

/* The round end of a track is only a little in the pad. The contact is then the
 * narrowest place, at each position along the edge and also at a round pad. */
static void test_thin_contact(void)
{
    static const double depths[] = {0.005, 0.02, 0.06};
    static const double width = 0.5;
    for (uint32_t i = 0U; i < 3U * 7U * 2U; ++i) {
        static char body[GT_TEXT / 2];
        const double deep = depths[i % 3U];
        const double y = 0.05 * (double)(i / 3U % 7U);
        const bool round = (bool)(i / 21U == 1U);
        const double edge = round ? sqrt(0.25 - y * y) : 0.5;
        const int written = snprintf(body, sizeof body,
            "(footprint a (layer F.Cu) (at 0 0)\n"
            "(pad 1 smd %s (at 0 0) (size 1 1) (layers F.Cu) (net A) (uuid left)))\n"
            "(footprint b (layer F.Cu) (at 10 0)\n"
            "(pad 1 smd rect (at 0 0) (size 1 1) (layers F.Cu) (net A) (uuid right)))\n"
            "(segment (start %.6f %.6f) (end 10 %.6f) (width %.1f) (layer F.Cu) (net A))\n",
            round ? "circle" : "rect",
            round ? (0.5 + 0.5 * width - deep) * edge * 2.0 : edge + 0.5 * width - deep,
            round ? (0.5 + 0.5 * width - deep) * y * 2.0 : y,
            round ? (0.5 + 0.5 * width - deep) * y * 2.0 : y, width);
        if (written <= 0 || (size_t)written >= sizeof body || !gt_open(body)) {
            gt_check(false, "open the board with a thin contact");
            return;
        }
        /* Half of the width of a circle with the radius r at the depth h is
         * sqrt(2 * r * h - h * h). Around a round pad, the depth of both circles
         * together is deep. The errors are those of three times the error of a curve. */
        const double radius = round ? 1.0 / (1.0 / (0.5 * width) + 1.0 / 0.5) : 0.5 * width;
        const double low = 1.98 * sqrt(2.0 * radius * (deep - 0.002) - deep * deep);
        const double high = 2.02 * sqrt(2.0 * radius * (deep + 0.0002));
        const GtResult away = gt_measure("left", "right");
        const GtResult back = gt_measure("right", "left");
        gt_check((bool)(away.neck_status == CP_GEOM_OK && back.neck_status == CP_GEOM_OK
                     && (double)away.neck.width >= low * (double)GT_MM
                     && (double)away.neck.width <= high * (double)GT_MM
                     && away.neck.width == back.neck.width), "the width of a thin contact");
        gt_check((bool)(away.neck.from.x < GT_MM && back.neck.from.x < GT_MM),
                 "the place of the contact");
        gt_close();
    }
}

/* The end of a wide track around two corners of a pad. The largest distance in the
 * contact is not the one between its two ends. */
static void check_wide_tracks(double off)
{
    static const char *const names[] = {"right", "left", "up", "down"};
    static char body[GT_TEXT / 2];
    const int written = snprintf(body, sizeof body,
        "(footprint a (layer F.Cu) (at 0 0)\n"
        "(pad 1 smd rect (at 0 0) (size 1 0.6) (layers F.Cu) (net A) (uuid right))\n"
        "(pad 2 smd rect (at 0 9) (size 1 0.6) (layers F.Cu) (net A) (uuid left))\n"
        "(pad 3 smd rect (at 20 0) (size 0.6 1) (layers F.Cu) (net A) (uuid up))\n"
        "(pad 4 smd rect (at 20 9) (size 0.6 1) (layers F.Cu) (net A) (uuid down)))\n"
        "(segment (start 0.6 %.3f) (end 5 %.3f) (width 1) (layer F.Cu) (net A))\n"
        "(segment (start -0.6 %.3f) (end -5 %.3f) (width 1) (layer F.Cu) (net A))\n"
        "(segment (start %.3f -0.6) (end %.3f -5) (width 1) (layer F.Cu) (net A))\n"
        "(segment (start %.3f 9.6) (end %.3f 15) (width 1) (layer F.Cu) (net A))\n",
        off, off, 9.0 + off, 9.0 + off, 20.0 + off, 20.0 + off, 20.0 + off, 20.0 + off);
    if (written <= 0 || (size_t)written >= sizeof body || !gt_open(body)
        || gt_net_meshes("A") != CP_GEOM_OK) {
        gt_check(false, "open the board with wide tracks");
        return;
    }
    /* The contact ends 0.302 mm from the middle of the pad, at 0.6 - sqrt(0.5^2 -
     * (0.302 - off)^2) in the other direction. The far corner is at 0.502 mm. */
    const double side = 0.302 - fabs(off);
    const double expected = hypot(0.604, 0.502 - 0.6 + sqrt(0.25 - side * side)) * (double)GT_MM;
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        gt_check((bool)(exits_of(names[i]) == CP_GEOM_OK && count > 2U), names[i]);
        for (uint32_t j = 1U; j < count; ++j) {
            gt_check((bool)(fabs((double)ports[j].width - expected) <= 3000.0),
                  "the width of a contact around corners");
        }
    }
    gt_close();
}

static void test_contact_around_corners(void)
{
    check_wide_tracks(0.0);
    check_wide_tracks(0.05);
    check_wide_tracks(-0.05);
}

/* The line around a large round pad has more than 100 sides. */
static void test_large_round_pad(void)
{
    static const char body[] =
        "(footprint a (layer F.Cu) (at 0 0)\n"
        "(pad 1 smd circle (at 0 0) (size 40 40) (layers F.Cu) (net A) (uuid large)))\n"
        "(segment (start 0 0) (end 30 0) (width 0.5) (layer F.Cu) (net A))\n"
        "(segment (start 0 0) (end 0 30) (width 0.2) (layer F.Cu) (net A))\n";
    if (!gt_open(body) || gt_net_meshes("A") != CP_GEOM_OK) {
        gt_check(false, "open the board with a large round pad");
        return;
    }
    gt_check((bool)(exits_of("large") == CP_GEOM_OK && count == 3U
                 && abs(ports[1].width - ports[2].width) >= 299990
                 && abs(ports[1].width - ports[2].width) <= 300010), "one exit for each track");
    gt_close();
}

/* A track beside the pad with a gap of 1.5 um does not touch it. */
static void test_no_contact(void)
{
    static const char body[] =
        "(footprint a (layer F.Cu) (at 0 0)\n"
        "(pad 1 smd rect (at 0 0) (size 1 1) (layers F.Cu) (net A) (uuid left)))\n"
        "(segment (start 0.6015 -3) (end 0.6015 3) (width 0.2) (layer F.Cu) (net A))\n"
        "(segment (start -0.6 -3) (end -0.6 3) (width 0.2) (layer F.Cu) (net A))\n";
    if (!gt_open(body) || gt_net_meshes("A") != CP_GEOM_OK) {
        gt_check(false, "open the board with a small gap");
        return;
    }
    gt_check((bool)(exits_of("left") == CP_GEOM_OK && count > 1U), "exits to one track");
    for (uint32_t i = 1U; i < count; ++i) {
        gt_check((bool)(ports[i].at.x < 0 && ports[i].width >= GT_MM
                        && ports[i].width <= GT_MM + 10000),
                 "the contact with the side of a track");
    }
    gt_close();
}

/* ---- A pad as one shape and as several shapes ------------------------------------ */

typedef struct {
    double x;
    double y;
} Place;

/* The text of a board. */
typedef struct {
    char text[GT_TEXT - 1024];
    size_t used;
} Body;

static void add_text(Body *body, const char *text)
{
    const int written =
        snprintf(body->text + body->used, sizeof body->text - body->used, "%s", text);
    body->used += written > 0 ? (size_t)written : 0U;
    gt_check((bool)(body->used < sizeof body->text), "the size of a board text");
    body->used = body->used < sizeof body->text ? body->used : 0U;
}

static void add_place(Body *body, const char *name, Place at)
{
    char text[80];
    const int written = snprintf(text, sizeof text, "(%s %.6f %.6f)", name, at.x, at.y);
    gt_check((bool)(written > 0 && (size_t)written < sizeof text), "the text of a point");
    add_text(body, text);
}

/* width is the width of the line around it. */
static void add_polygon(Body *body, const Place *places, size_t size, double width)
{
    char text[48];
    const int written = snprintf(text, sizeof text, ") (width %.3f) (fill yes))\n", width);
    gt_check((bool)(written > 0 && (size_t)written < sizeof text), "the text of a width");
    add_text(body, "(gr_poly (pts ");
    for (size_t i = 0U; i < size; ++i) {
        add_place(body, "xy", places[i]);
    }
    add_text(body, text);
}

/* The kinds of one pad with the same edge at its inside corner. */
typedef enum {
    ONE_OUTLINE,
    TWO_OUTLINES,
    WIDE_OUTLINE, /* The line of the outline has a width. */
    WIDE_LINE,    /* A rectangle and a line. */
    KINDS
} Kind;

/* The pad is an L. One leg goes to the right, and the other one has its edge at
 * x = lean * y. The inside corner is 0.5 mm from the middle of the pad in x and y. */
static void add_corner_pad(Body *body, Kind kind, double lean)
{
    const Place corners[7] = {{-0.5, -0.5}, {8.5, -0.5}, {8.5, 0.5}, {0.5, 0.5},
                              {8.0 * lean + 0.5, 8.5}, {8.0 * lean - 0.5, 8.5}, {-0.5, 0.5}};
    const Place low[4] = {corners[0], corners[1], corners[2], corners[6]};
    const double size = hypot(1.0, lean);
    if (kind == ONE_OUTLINE) {
        add_polygon(body, corners, 7U, 0.0);
    } else if (kind == TWO_OUTLINES) {
        add_polygon(body, low, 4U, 0.0);
        add_polygon(body, &corners[3], 4U, 0.0);
    } else if (kind == WIDE_OUTLINE) {
        /* Each corner is 0.3 mm from the edges. */
        const double x = 0.5 - 0.3 * lean - 0.3 * size;
        const Place inner[6] = {{-0.2, -0.2}, {8.2, -0.2}, {8.2, 0.2}, {x, 0.2},
                                {x + 8.0 * lean, 8.2}, {x + 8.0 * lean - 0.1, 8.2}};
        add_polygon(body, inner, 6U, 0.6);
    } else {
        const Place from = {0.5 - (0.2 + 0.4 * lean) / size, 0.5 + (0.2 * lean - 0.4) / size};
        const Place to = {from.x + 8.0 * lean, from.y + 8.0};
        add_polygon(body, low, 4U, 0.0);
        add_text(body, "(gr_line ");
        add_place(body, "start", from);
        add_place(body, "end", to);
        add_text(body, " (width 0.4))\n");
    }
}

/* A contact from the inside corner along one leg. The other copper is a zone, from a line
 * that is almost the other leg. */
typedef struct {
    Kind kind;
    double length;
    double lean;
    double turn;
} Corner;

static void add_corner_zone(Body *body, const Corner *corner)
{
    const double lean = corner->lean + 0.0625;
    const Place places[8] = {
        {-0.05 * lean, -0.05}, {corner->length, -0.05}, {corner->length, 0.02}, {8.5, 0.3},
        {20.0, 0.3}, {20.0, 12.0}, {12.0 * lean, 12.0}, {4.0 * lean, 4.0}};
    add_text(body, "(zone (net A) (layer F.Cu) (uuid pour)\n"
                   "(polygon (pts (xy 0 0) (xy 9 0) (xy 9 9)))\n"
                   "(filled_polygon (layer F.Cu) (pts ");
    for (size_t i = 0U; i < sizeof places / sizeof places[0]; ++i) {
        const CpBoardPoint local = {(int32_t)lround(places[i].x * (double)GT_MM),
                                    (int32_t)lround(places[i].y * (double)GT_MM)};
        const CpBoardPoint turned = cp_board_rotate(local, corner->turn);
        const Place at = {(double)turned.x / (double)GT_MM, (double)turned.y / (double)GT_MM};
        add_place(body, "xy", at);
    }
    add_text(body, ")))\n");
}

static bool open_corner(const Corner *corner)
{
    static Body body;
    char part[512];
    const int written = snprintf(part, sizeof part,
        "(footprint a (layer F.Cu) (at 0 0 %.0f)\n"
        "(pad 2 smd rect (at 16 8 %.0f) (size 6 6) (layers F.Cu) (net A) (uuid right))\n"
        "(pad 1 smd custom (at -0.5 -0.5 %.0f) (size 0.1 0.1) (layers F.Cu) (net A) (uuid left)\n"
        " (options (clearance outline) (anchor rect)) (primitives\n",
        corner->turn, corner->turn, corner->turn);
    body.used = 0U;
    if (written <= 0 || (size_t)written >= sizeof part) {
        return false;
    }
    add_text(&body, part);
    add_corner_pad(&body, corner->kind, corner->lean);
    add_text(&body, ")))\n");
    add_corner_zone(&body, corner);
    return gt_open(body.text);
}

static void check_corner(const Corner *corner)
{
    if (!open_corner(corner) || gt_net_meshes("A") != CP_GEOM_OK) {
        gt_check(false, "open the board with an inside corner");
        return;
    }
    /* The line around the pad is 2 um outside its edge. The way has the width of the contact,
     * or less when the zone gets narrower beside it. */
    const double width = corner->length - 0.002 * (corner->lean + hypot(1.0, corner->lean));
    const double lean = fmax(corner->lean + 0.0625, 0.0);
    const double neck = fmin(width, (corner->length - 0.02 * lean) / hypot(1.0, lean));
    gt_check((bool)(exits_of("left") == CP_GEOM_OK && count > 1U), "a contact at a corner");
    for (uint32_t i = 1U; i < count; ++i) {
        gt_check((bool)(fabs((double)ports[i].width / (double)GT_MM - width) <= 0.002),
                 "the width of a contact at a corner");
    }
    const GtResult away = gt_measure("left", "right");
    const GtResult back = gt_measure("right", "left");
    gt_check((bool)(away.neck_status == CP_GEOM_OK && away.neck.width == back.neck.width
                    && fabs((double)away.neck.width / (double)GT_MM - neck) <= 0.003),
             "the neck at a corner");
    gt_close();
}

/* The contact starts at the inside corner of the pad. Its width is the same for each kind of
 * pad, and has no part that is in the pad. */
static void test_inside_corner(void)
{
    static const double lengths[] = {0.3, 0.7, 1.7};
    static const double leans[] = {-0.3, 0.0, 0.3};
    static const double turns[] = {0.0, 17.0, 135.0};
    for (uint32_t i = 0U; i < 27U; ++i) {
        for (int kind = 0; kind < (int)KINDS; ++kind) {
            const Corner corner = {
                (Kind)kind, lengths[i % 3U], leans[i / 3U % 3U], turns[i / 9U]};
            check_corner(&corner);
        }
    }
}

/* The copper goes over a plate of 0.4 mm x 2 mm at the end of a thin arm. The middle of the
 * pad is at the other end of the arm. The width of the contact is the same when the plate
 * has several shapes. */
static void test_divided_plate(void)
{
    for (int pieces = 1; pieces <= 4; ++pieces) {
        static Body body;
        const Place arm[4] = {{0.0, -0.1}, {3.1, -0.1}, {3.1, 0.1}, {0.0, 0.1}};
        body.used = 0U;
        add_text(&body,
            "(footprint a (layer F.Cu) (at 0 0)\n"
            "(pad 2 smd rect (at 12 0) (size 4 4) (layers F.Cu) (net A) (uuid right))\n"
            "(pad 1 smd custom (at -3 0) (size 0.1 0.1) (layers F.Cu) (net A) (uuid left)\n"
            " (options (clearance outline) (anchor rect)) (primitives\n");
        add_polygon(&body, arm, 4U, 0.0);
        for (int i = 0; i < pieces; ++i) {
            const double low = -1.0 + 2.0 * (double)i / (double)pieces;
            const double high = -1.0 + 2.0 * (double)(i + 1) / (double)pieces;
            const Place plate[4] = {{3.0, low}, {3.4, low}, {3.4, high}, {3.0, high}};
            add_polygon(&body, plate, 4U, 0.0);
        }
        add_text(&body, ")))\n(zone (net A) (layer F.Cu) (uuid pour)\n"
                        "(polygon (pts (xy 0 0) (xy 9 0) (xy 9 9)))\n(filled_polygon (layer F.Cu)\n"
                        "(pts (xy 0.3 -1) (xy 12 -1) (xy 12 1) (xy 0.3 1))))\n");
        if (!gt_open(body.text)) {
            gt_check(false, "open the board with a plate");
            return;
        }
        const GtResult away = gt_measure("left", "right");
        const GtResult back = gt_measure("right", "left");
        gt_check((bool)(away.neck_status == CP_GEOM_OK && away.neck.width == back.neck.width
                        && away.neck.width >= 1995000 && away.neck.width <= 2005000),
                 "the width at a plate");
        gt_close();
    }
}

/* ---- Limits of a contact --------------------------------------------------------- */

/* The other copper touches only one end of the pad and goes away from it at a very small
 * angle. The gap is smaller than 2 um at each place, so all of it is one contact. */
static void test_contact_at_one_end(void)
{
    static const char body[] =
        "(footprint a (layer F.Cu) (at 0 0)\n"
        "(pad 1 smd rect (at 0 0) (size 1 1) (layers F.Cu) (net A) (uuid left))\n"
        "(pad 2 smd rect (at 9 0) (size 1 1) (layers F.Cu) (net A) (uuid right)))\n"
        "(zone (net A) (layer F.Cu) (uuid pour) (polygon (pts (xy 0 0) (xy 9 0) (xy 9 9)))\n"
        "(filled_polygon (layer F.Cu) (pts (xy 0.4999 -0.5) (xy 9 -0.5) (xy 9 0.5)\n"
        "(xy 0.5019 0.5))))\n";
    if (!gt_open(body) || gt_net_meshes("A") != CP_GEOM_OK) {
        gt_check(false, "open the board with a contact at one end");
        return;
    }
    gt_check((bool)(exits_of("left") == CP_GEOM_OK && count > 1U), "a position at the end");
    for (uint32_t i = 1U; i < count; ++i) {
        gt_check((bool)(ports[i].at.y < -400000), "the position is where the copper touches");
    }
    const GtResult result = gt_measure("left", "right");
    gt_check((bool)(result.neck_status == CP_GEOM_OK && result.neck.width >= 45000
                    && result.neck.width <= 80000), "the width at the end");
    gt_close();
}

/* A pad of 150 mm x 1 mm with tracks on one of its long sides, or on both. The first and the
 * last track are at the distance end from the middle. */
typedef struct {
    int tracks;
    bool both;
    double end;
} Comb;

static CpGeomStatus exits_to_comb(Comb comb)
{
    static Body body;
    body.used = 0U;
    add_text(&body, "(footprint a (layer F.Cu) (at 0 0)\n"
                    "(pad 1 smd rect (at 0 0) (size 150 1) (layers F.Cu) (net A) (uuid comb)))\n");
    for (int i = 0; i < comb.tracks; ++i) {
        const Place from = {(2.0 * (double)i / (double)(comb.tracks - 1) - 1.0) * comb.end,
                            comb.both ? -5.0 : 0.0};
        const Place to = {from.x, 5.0};
        add_text(&body, "(segment ");
        add_place(&body, "start", from);
        add_place(&body, "end", to);
        add_text(&body, "(width 0.1)(layer F.Cu)(net A))\n");
    }
    if (!gt_open(body.text) || gt_net_meshes("A") != CP_GEOM_OK) {
        return CP_GEOM_NOT_READY;
    }
    const CpGeomStatus status = exits_of("comb");
    gt_close();
    return status;
}

/* 128 contacts are possible, with a gap at each end of the side, or with contacts around all
 * corners. Tracks at both ends have one contact with both sides. */
static void test_many_contacts(void)
{
    static const struct {
        Comb comb;
        uint32_t contacts;
    } cases[] = {
        {{128, false, 74.0}, 128U}, {{128, false, 75.0}, 128U}, {{129, false, 74.0}, 0U},
        {{140, false, 74.0}, 0U}, {{64, true, 74.0}, 128U}, {{65, true, 75.0}, 128U},
        {{66, true, 75.0}, 0U}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const CpGeomStatus status = exits_to_comb(cases[i].comb);
        gt_check(cases[i].contacts > 0U
                     ? (bool)(status == CP_GEOM_OK && count >= 1U + cases[i].contacts)
                     : (bool)(status == CP_GEOM_FULL), "the number of contacts");
    }
}

/* The two ends of the contact are at a slot in the zone near one corner. The other corner is
 * 2.19 m away, which is more than a width can be. */
static void test_very_long_contact(void)
{
    static const char body[] =
        "(footprint a (layer F.Cu) (at 0 0)\n"
        "(pad 1 smd rect (at 0 0) (size 1600 1600) (layers F.Cu) (net A) (uuid large)))\n"
        "(zone (net A) (layer F.Cu) (uuid pour) (polygon (pts (xy 0 0) (xy 9 0) (xy 9 9)))\n"
        "(filled_polygon (layer F.Cu) (pts (xy -900 -900) (xy 900 -900) (xy 900 900)\n"
        "(xy 750 900) (xy 750 790) (xy 700 790) (xy 700 900) (xy -900 900))))\n";
    if (!gt_open(body) || gt_net_meshes("A") != CP_GEOM_OK) {
        gt_check(false, "open the board with a very large pad");
        return;
    }
    gt_check((bool)(exits_of("large") == CP_GEOM_OK && count > 8U), "a very long contact");
    for (uint32_t i = 1U; i < count; ++i) {
        gt_check((bool)(ports[i].width == INT32_MAX), "the width of a very long contact");
    }
    gt_close();
}

void test_geom_contacts(void)
{
    test_thin_contact();
    test_no_contact();
    test_large_round_pad();
    test_contact_around_corners();
    test_inside_corner();
    test_divided_plate();
    test_contact_at_one_end();
    test_many_contacts();
    test_very_long_contact();
}
