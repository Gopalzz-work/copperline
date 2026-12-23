/* The edits of single board objects (#62). Each row has the text of one object,
 * one edit, and the complete expected text or the reason of the refusal. The
 * results were compared with KiCad 10.0.9. */
#include "board_number.h"
#include "board_object.h"
#include "text.h"

#include <stdio.h>
#include <string.h>

#define MM INT32_C(1000000)
#define DEG CP_OBJECT_DEGREE
#define U1 "(uuid \"11111111-0000-4000-8000-000000000001\")"
#define TEXT_CAP 8192

typedef enum {
    MOVE = 0,
    CHILD,
    CORNERS,
    LOCK,
    UNLOCK,
    TEXT,
    HIDE,
    SHOW,
    LAYER,
    NET,
    WIDTH,
    VIA,
    POINTS,
    LEAVE,
    LIBRARY,
    CHECK
} Action;

typedef struct {
    const char *label;
    Action action;
    const char *in;
    const char *out;
    const char *reason;
    const char *value;
    CpObjectMotion motion;
    int32_t width;
    int32_t drill;
    size_t points;
    size_t first;
} Row;

#define FLIP .motion = {.mirror = true}
#define TURN(degrees) .motion = {.angle = (degrees) * DEG}
/* A footprint at 10 0 with this angle and this content, and a library footprint. */
#define PART(side, at, content) \
    "(footprint \"L:P\" (layer \"" side "\") " U1 " (at " at ") " content ")"
#define KEEP(content) \
    "(footprint \"P\" (version 20260206) (generator \"pcbnew\") (layer \"F.Cu\")" content ")"
#define WHOLE(content) \
    KEEP(" (duplicate_pad_numbers_are_jumpers no) " content " (embedded_fonts no)")
/* A library with this list before its pads and shapes, or after them. */
#define OWN(content) \
    KEEP(" " content " (duplicate_pad_numbers_are_jumpers no) (embedded_fonts no)")
#define LAST(content) \
    KEEP(" (duplicate_pad_numbers_are_jumpers no) (embedded_fonts no) " content)
/* The layers of a pad stack. */
#define SHAPE(layer) " (layer \"" layer "\" (shape rect) (size 1 1))"
#define SHAPES(ten) SHAPE("In" ten "1.Cu") SHAPE("In" ten "2.Cu") SHAPE("In" ten "3.Cu") \
    SHAPE("In" ten "4.Cu") SHAPE("In" ten "5.Cu") SHAPE("In" ten "6.Cu") \
    SHAPE("In" ten "7.Cu") SHAPE("In" ten "8.Cu") SHAPE("In" ten "9.Cu")
#define EACH_SHAPE SHAPES("") SHAPE("In10.Cu") SHAPES("1") SHAPE("In20.Cu") SHAPES("2") \
    SHAPE("In30.Cu") SHAPE("B.Cu")
#define STACKED(stack) "(pad \"1\" thru_hole circle (at 1 2) (size 1 1) (drill 0.5) (layers" \
    " \"*.Cu\" \"*.Mask\") (remove_unused_layers no) (padstack " stack "))"
#define NO_MOTION .motion = {.angle = 0}
#define STEP(x_mm, y_mm) .motion = {.dx = (x_mm) * MM, .dy = (y_mm) * MM}

static int failures = 0;
static CpObjectLayers layers;
/* An outline, an arc against its direction, and wrong points. From 12: equal
 * neighbours, from 15: a closed outline, from 19: an arc with a radius of
 * 50 km, and from 22: a rectangle without a height. */
static const CpBoardPoint outline[30] = {{0, 0}, {4 * MM, 0}, {4 * MM, 3 * MM},
    {3 * MM, 4 * MM}, {2 * MM, 5 * MM}, {MM, 4 * MM}, {0, 3 * MM}, {4 * MM, 3 * MM},
    {4 * MM, 0}, {0, 0}, {0, 0}, {CP_BOARD_MAX_NM + 1, 0},
    {0, 0}, {0, 0}, {MM, MM}, {0, 0}, {4 * MM, 0}, {4 * MM, 3 * MM}, {0, 0}, {0, 0},
    {10 * MM, 1}, {20 * MM, 0}, {0, MM}, {4 * MM, MM},
    {0, 0}, {MM * 4 / 5, -MM * 12 / 5}, {8 * MM, 0},
    {8 * MM, 0}, {MM * 4 / 5, -MM * 12 / 5}, {0, 0}};

static const char table[] = "(layers (0 \"F.Cu\" signal) (4 \"In1.Cu\" signal) (2 \"B.Cu\" signal)"
    " (1 \"F.Mask\" user) (3 \"B.Mask\" user) (5 \"F.SilkS\" user \"F.Silkscreen\")"
    " (7 \"B.SilkS\" user \"B.Silkscreen\") (31 \"F.CrtYd\" user) (29 \"B.CrtYd\" user)"
    " (17 \"Dwgs.User\" user) (39 \"User.1\" user) (41 \"User.2\" front))";

static const Row rows[] = {
    /* Movement */
    {"flip via with sides", MOVE,
     "(via (at 1 2) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"In1.Cu\") (tenting (front yes) (back no)) (net \"A\") " U1 ")",
     "(via (at -1 2) (size 0.6) (drill 0.3) (layers \"In1.Cu\" \"B.Cu\") (tenting (front no) (back yes)) (net \"A\") " U1 ")",
     NULL, FLIP},
    {"flip via with one side only", MOVE,
     "(via (at 1 2) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\") (tenting (front yes)) (net \"A\") " U1 ")",
     NULL, "edit_unsupported", FLIP},
    {"flip pad with a layer that the board does not have", MOVE,
     "(footprint \"L:P\" (layer \"F.Cu\") " U1 " (at 10 0) (pad \"1\" smd circle (at 1 2)"
     " (size 1 1) (layers \"*.Mask\" \"In14.Cu\" \"F.CrtYd\")))",
     "(footprint \"L:P\" (layer \"B.Cu\") " U1 " (at -10 0 180) (pad \"1\" smd circle (at 1 -2 180)"
     " (size 1 1) (layers \"*.Mask\" \"B.CrtYd\" \"In14.Cu\")))",
     NULL, FLIP},
    {"flip via with pad stack", MOVE,
     "(via (at 1 2) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\") (padstack (mode front_inner_back)) " U1 ")",
     NULL, "edit_unsupported", FLIP},
    {"flip on a user layer of one side", MOVE,
     "(gr_line (start 0 0) (end 1 0) (stroke (width 0.1) (type solid)) (layer \"User.2\") " U1 ")",
     NULL, "edit_unsupported", FLIP},
    {"flip on a common layer", MOVE,
     "(gr_line (start 1 0) (end 2 0) (stroke (width 0.1) (type solid)) (layer \"Dwgs.User\") " U1 ")",
     "(gr_line (start -1 0) (end -2 0) (stroke (width 0.1) (type solid)) (layer \"Dwgs.User\") " U1 ")",
     NULL, FLIP},
    {"flip knockout text", MOVE,
     "(gr_text \"A\" (at 3 4 30) (layer \"F.SilkS\" knockout) " U1 " (effects (font (size 1 1) (thickness 0.1)) (justify left top)))",
     "(gr_text \"A\" (at -3 4 330) (layer \"B.SilkS\" knockout) " U1 " (effects (font (size 1 1) (thickness 0.1)) (justify left top mirror)))",
     NULL, FLIP},
    {"flip dimension", MOVE, "(dimension (type aligned) (layer \"F.SilkS\") " U1 ")", NULL,
     "edit_unsupported", FLIP},
    {"point list with a missing value", MOVE,
     "(segment (start 1) (end 2 0) (width 0.1) (layer \"F.Cu\") " U1 ")", NULL,
     "object_incomplete", STEP(1, 0)},
    {"unclosed object", MOVE, "(segment (start 1 1) (end 2 0)", NULL, "object_incomplete",
     STEP(1, 0)},
    {"end outside the range", MOVE,
     "(segment (start 0 0) (end 2146 0) (width 0.1) (layer \"F.Cu\") " U1 ")", NULL,
     "outside_range", STEP(2, 0)},
    {"no change", MOVE, "(segment (start 1.50 1) (end 2 0) (layer \"F.Cu\"))",
     "(segment (start 1.50 1) (end 2 0) (layer \"F.Cu\"))", NULL, STEP(0, 0)},
    {"flip chamfered pad", MOVE,
     "(footprint \"L:P\" (layer \"F.Cu\") " U1 " (at 10 0) (pad \"1\" smd roundrect (at 1 2)"
     " (size 1 1) (layers \"F.Cu\" \"F.Mask\") (roundrect_rratio 0) (chamfer_ratio 0.2)"
     " (chamfer top_left bottom_right) (tenting (front yes) (back none))))",
     "(footprint \"L:P\" (layer \"B.Cu\") " U1 " (at -10 0 180) (pad \"1\" smd roundrect (at 1 -2 180)"
     " (size 1 1) (layers \"B.Cu\" \"B.Mask\") (roundrect_rratio 0) (chamfer_ratio 0.2)"
     " (chamfer top_right bottom_left) (tenting (front none) (back yes))))",
     NULL, FLIP},
    /* KiCad sorts the layers and the copper of a zone by layer number. */
    {"flip a zone on three copper layers", MOVE,
     "(zone (net \"A\") (layers \"F.Cu\" \"B.Cu\" \"In1.Cu\") " U1 " (polygon (pts (xy 1 0))))",
     "(zone (net \"A\") (layers \"F.Cu\" \"B.Cu\" \"In1.Cu\") " U1 " (polygon (pts (xy -1 0))))",
     NULL, FLIP},
    {"flip a zone on two copper layers", MOVE,
     "(zone (layers \"F.Cu\" \"In1.Cu\") " U1 " (keepout (tracks not_allowed)) (polygon (pts (xy 1 0))))",
     "(zone (layers \"B.Cu\" \"In1.Cu\") " U1 " (keepout (tracks not_allowed)) (polygon (pts (xy -1 0))))",
     NULL, FLIP},
    {"flip the copper of a zone", MOVE,
     "(zone (layers \"F.Cu\" \"B.Cu\" \"In1.Cu\")\n\t(property (layer \"F.Cu\") (hatch_position (xy 1 0)))"
     "\n\t(property (layer \"B.Cu\") (hatch_position (xy 2 0)))\n\t(polygon (pts (xy 1 0)))"
     "\n\t(filled_polygon (layer \"F.Cu\") (pts (xy 3 0)))\n\t(filled_polygon (layer \"F.Cu\") (pts (xy 4 0)))"
     "\n\t(filled_polygon (layer \"B.Cu\") (pts (xy 5 0)))\n\t(filled_polygon (layer \"In1.Cu\") (pts (xy 6 0))))",
     "(zone (layers \"F.Cu\" \"B.Cu\" \"In1.Cu\")\n\t(property (layer \"F.Cu\") (hatch_position (xy 2 0)))"
     "\n\t(property (layer \"B.Cu\") (hatch_position (xy 1 0)))\n\t(polygon (pts (xy -1 0)))"
     "\n\t(filled_polygon (layer \"F.Cu\") (pts (xy -5 0)))\n\t(filled_polygon (layer \"B.Cu\") (pts (xy -3 0)))"
     "\n\t(filled_polygon (layer \"B.Cu\") (pts (xy -4 0)))\n\t(filled_polygon (layer \"In1.Cu\") (pts (xy -6 0))))",
     NULL, FLIP},
    {"flip a list with the same layer two times", MOVE,
     "(zone (layers \"F.Cu\" \"F.Cu\") " U1 " (polygon (pts (xy 1 0))))", NULL,
     "edit_unsupported", FLIP},
    {"flip a pad without a cut corner", MOVE,
     "(footprint \"L:P\" (layer \"F.Cu\") " U1 " (at 10 0) (pad \"1\" smd roundrect (at 1 2)"
     " (size 1 1) (layers \"F.Cu\" \"F.Mask\") (chamfer_ratio 0.2) (chamfer)))",
     "(footprint \"L:P\" (layer \"B.Cu\") " U1 " (at -10 0 180) (pad \"1\" smd roundrect (at 1 -2 180)"
     " (size 1 1) (layers \"B.Cu\" \"B.Mask\") (chamfer_ratio 0.2) (chamfer)))",
     NULL, FLIP},
    {"flip footprint with an image", MOVE,
     "(footprint \"L:P\" (layer \"F.Cu\") " U1 " (at 10 0) (image (at 1 1) (layer \"F.SilkS\")))",
     NULL, "edit_unsupported", FLIP},
    {"flip footprint with a drill from one side", MOVE,
     "(footprint \"L:P\" (layer \"F.Cu\") " U1 " (at 10 0) (pad \"1\" thru_hole circle (at 0 0)"
     " (size 1 1) (backdrill (size 0.5) (layers \"B.Cu\" \"In1.Cu\")) (layers \"*.Cu\")))",
     NULL, "edit_unsupported", FLIP},
    /* A text or graphic of a footprint at 10 20 with an angle of 90 degrees. */
    {"move a field", CHILD,
     "(property \"Reference\" \"R1\" (at 1 2 90) (layer \"F.SilkS\") " U1 " (effects (font (size 1 1))))",
     "(property \"Reference\" \"R1\" (at -2 4 90) (layer \"F.SilkS\") " U1 " (effects (font (size 1 1))))",
     NULL, STEP(2, 3)},
    {"turn a field", CHILD,
     "(property \"Reference\" \"R1\" (at 1 2 90) (layer \"F.SilkS\") " U1 " (effects (font (size 1 1))))",
     "(property \"Reference\" \"R1\" (at 1 2 180) (layer \"F.SilkS\") " U1 " (effects (font (size 1 1))))",
     NULL, .motion = {.angle = 90 * DEG, .center = {12 * MM, 19 * MM}}},
    {"flip a field", CHILD, "(property \"Reference\" \"R1\" (at 1 2 90) (layer \"F.SilkS\"))",
     NULL, "edit_unsupported", FLIP},
    {"move a pad", CHILD, "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\"))",
     NULL, "edit_unsupported", STEP(1, 0)},
    /* Rectangles that are not parallel to the axes */
    {"rectangle as a polygon", CORNERS,
     "(gr_rect (start 0 0) (end 4 2) (stroke (width 0.1) (type solid)) (fill no) (layer \"F.SilkS\") " U1 ")",
     "(gr_poly (pts \t(xy 0 0) (xy 4 0) (xy 4 2) (xy 0 2) ) (stroke (width 0.1) (type solid)) (fill no) (layer \"F.SilkS\") " U1 ")",
     NULL, STEP(0, 0)},
    {"round rectangle as a polygon with arcs", CORNERS,
     "(gr_rect (start 0 0) (end 4 2) (radius 1) (layer \"F.SilkS\"))",
     "(gr_poly (pts \t(arc \t\t(start 0 1) \t\t(mid 0.292893 0.292893) \t\t(end 1 0) \t) "
     "\t(arc \t\t(start 3 0) \t\t(mid 3.707107 0.292893) \t\t(end 4 1) \t) "
     "\t(arc \t\t(start 4 1) \t\t(mid 3.707107 1.707107) \t\t(end 3 2) \t) "
     "\t(arc \t\t(start 1 2) \t\t(mid 0.292893 1.707107) \t\t(end 0 1) \t) ) (layer \"F.SilkS\"))", NULL, STEP(0, 0)},
    {"radius that is more than half of a side", CORNERS,
     "(gr_rect (start 0 0) (end 4 2) (radius 9) (layer \"F.SilkS\"))",
     "(gr_poly (pts \t(arc \t\t(start 0 1) \t\t(mid 0.292893 0.292893) \t\t(end 1 0) \t) "
     "\t(arc \t\t(start 3 0) \t\t(mid 3.707107 0.292893) \t\t(end 4 1) \t) "
     "\t(arc \t\t(start 4 1) \t\t(mid 3.707107 1.707107) \t\t(end 3 2) \t) "
     "\t(arc \t\t(start 1 2) \t\t(mid 0.292893 1.707107) \t\t(end 0 1) \t) ) (layer \"F.SilkS\"))", NULL, STEP(0, 0)},
    {"radius below zero", CORNERS, "(gr_rect (start 0 0) (end 4 2) (radius -1) (layer \"F.SilkS\"))",
     "(gr_poly (pts \t(xy 0 0) (xy 4 0) (xy 4 2) (xy 0 2) ) (layer \"F.SilkS\"))", NULL, STEP(0, 0)},
    {"track without corners", CORNERS, "(segment (start 0 0) (end 4 2))",
     "(segment (start 0 0) (end 4 2))", NULL, STEP(0, 0)},
    /* Properties */
    {"lock a locked object", LOCK, "(segment (start 0 0) (locked yes) (layer \"F.Cu\"))",
     "(segment (start 0 0) (locked yes) (layer \"F.Cu\"))", NULL, STEP(0, 0)},
    {"lock after (locked no)", LOCK, "(segment (start 0 0) (locked no) (layer \"F.Cu\"))",
     "(segment (start 0 0) (locked yes) (layer \"F.Cu\"))", NULL, STEP(0, 0)},
    {"unlock", UNLOCK, "(segment (start 0 0) (locked yes) (layer \"F.Cu\"))",
     "(segment (start 0 0) (layer \"F.Cu\"))", NULL, STEP(0, 0)},
    {"unlock an object without a lock", UNLOCK, "(segment (start 0 0) (layer \"F.Cu\"))",
     "(segment (start 0 0) (layer \"F.Cu\"))", NULL, STEP(0, 0)},
    {"lock a group after its UUID", LOCK, "(group \"g\" " U1 " (lib_id \"a:b\") (members))",
     "(group \"g\" " U1 " (locked yes) (lib_id \"a:b\") (members))", NULL, STEP(0, 0)},
    {"lock a text of a footprint", LOCK, "(fp_text user \"A\" (at 0 0) (layer \"F.SilkS\") " U1 ")",
     "(fp_text user \"A\" (locked yes) (at 0 0) (layer \"F.SilkS\") " U1 ")", NULL, STEP(0, 0)},
    {"lock a field of a footprint", LOCK,
     "(property \"Reference\" \"U1\" (at 0 0 0) (layer \"F.SilkS\") " U1 ")",
     "(property \"Reference\" \"U1\" (locked yes) (at 0 0 0) (layer \"F.SilkS\") " U1 ")", NULL, STEP(0, 0)},
    {"unlock a field of a footprint", UNLOCK,
     "(property \"Reference\" \"U1\" (locked yes) (at 0 0 0) (layer \"F.SilkS\") " U1 ")",
     "(property \"Reference\" \"U1\" (at 0 0 0) (layer \"F.SilkS\") " U1 ")", NULL, STEP(0, 0)},
    {"lock a pad", LOCK, "(pad \"1\" smd rect (at 0 0))", NULL, "edit_unsupported", STEP(0, 0)},
    {"text loses its cache", TEXT,
     "(gr_text \"A\" (at 0 0) (layer \"F.SilkS\") " U1 " (render_cache \"A\" 0 (polygon (pts (xy 0 0) (xy 1 0) (xy 1 1)))))",
     "(gr_text \"B\\\\\" (at 0 0) (layer \"F.SilkS\") " U1 ")", NULL, "B\\", STEP(0, 0)},
    {"text of a footprint", TEXT, "(fp_text user \"A\" (at 0 0) (layer \"F.SilkS\"))",
     "(fp_text user \"a\\nb\" (at 0 0) (layer \"F.SilkS\"))", NULL, "a\nb", STEP(0, 0)},
    {"hide after (hide no)", HIDE, "(property \"Value\" \"1k\" (at 0 0) (layer \"F.Fab\") (hide no) " U1 ")",
     "(property \"Value\" \"1k\" (at 0 0) (layer \"F.Fab\") (hide yes) " U1 ")", NULL, STEP(0, 0)},
    {"hide a hidden field", HIDE, "(property \"Value\" \"1k\" (hide yes) " U1 ")",
     "(property \"Value\" \"1k\" (hide yes) " U1 ")", NULL, STEP(0, 0)},
    {"show", SHOW, "(property \"Value\" \"1k\" (at 0 0) (hide yes) " U1 ")",
     "(property \"Value\" \"1k\" (at 0 0) " U1 ")", NULL, STEP(0, 0)},
    {"hide a field without a position", HIDE, "(property \"ki_fp_filters\" \"R_*\")", NULL,
     "edit_unsupported", STEP(0, 0)},
    {"hide a text of the board", HIDE, "(gr_text \"A\" (at 0 0))", NULL, "edit_unsupported",
     STEP(0, 0)},
    {"track with an opening to the other side", LAYER,
     "(segment (start 0 0) (end 1 0) (width 0.2) (layers \"F.Cu\" \"F.Mask\") (solder_mask_margin 0.1) (net \"A\"))",
     "(segment (start 0 0) (end 1 0) (width 0.2) (layers \"B.Cu\" \"B.Mask\") (solder_mask_margin 0.1) (net \"A\"))",
     NULL, "B.Cu", STEP(0, 0)},
    {"track with an opening to an inner layer", LAYER,
     "(segment (start 0 0) (end 1 0) (width 0.2) (layers \"F.Cu\" \"F.Mask\") (solder_mask_margin 0.1) (net \"A\"))",
     "(segment (start 0 0) (end 1 0) (width 0.2) (layer \"In1.Cu\") (net \"A\"))", NULL, "In1.Cu",
     STEP(0, 0)},
    {"zone loses its copper", LAYER,
     "(zone (net \"A\") (layers \"F.Cu\" \"B.Cu\") " U1 " (fill yes (thermal_gap 0.5)) (polygon (pts (xy 0 0) (xy 1 0) (xy 1 1)))"
     " (filled_polygon (layer \"F.Cu\") (pts (xy 0 0) (xy 1 0) (xy 1 1))) (filled_polygon (layer \"B.Cu\") (pts (xy 0 0) (xy 1 0) (xy 1 1))))",
     "(zone (net \"A\") (layer \"In1.Cu\") " U1 " (fill (thermal_gap 0.5)) (polygon (pts (xy 0 0) (xy 1 0) (xy 1 1))))",
     NULL, "In1.Cu", STEP(0, 0)},
    {"graphic to another layer", LAYER, "(gr_circle (center 0 0) (end 1 0) (layer \"F.SilkS\"))",
     "(gr_circle (center 0 0) (end 1 0) (layer \"B.CrtYd\"))", NULL, "B.CrtYd", STEP(0, 0)},
    {"text to a layer of the same side", LAYER, "(gr_text \"A\" (at 0 0) (layer \"F.SilkS\" knockout))",
     "(gr_text \"A\" (at 0 0) (layer \"F.CrtYd\" knockout))", NULL, "F.CrtYd", STEP(0, 0)},
    {"text to the other side", LAYER, "(gr_text \"A\" (at 0 0) (layer \"F.SilkS\"))", NULL,
     "edit_unsupported", "B.SilkS", STEP(0, 0)},
    {"graphic that leaves the copper", LAYER,
     "(gr_line (start 0 0) (end 1 0) (layers \"F.Cu\" \"F.Mask\") (solder_mask_margin 0.1) (net \"A\") " U1 ")",
     "(gr_line (start 0 0) (end 1 0) (layer \"F.SilkS\") " U1 ")", NULL, "F.SilkS", STEP(0, 0)},
    {"graphic that stays on copper", LAYER, "(gr_line (start 0 0) (layer \"F.Cu\") (net \"A\") " U1 ")",
     "(gr_line (start 0 0) (layer \"B.Cu\") (net \"A\") " U1 ")", NULL, "B.Cu", STEP(0, 0)},
    {"text from a common layer to its side", LAYER, "(gr_text \"A\" (at 0 0) (layer \"Dwgs.User\"))",
     "(gr_text \"A\" (at 0 0) (layer \"F.SilkS\"))", NULL, "F.SilkS", STEP(0, 0)},
    {"text from a common layer to the other side", LAYER,
     "(gr_text \"A\" (at 0 0) (layer \"Dwgs.User\"))", NULL, "edit_unsupported", "B.SilkS",
     STEP(0, 0)},
    {"mirrored text from a common layer to its side", LAYER,
     "(gr_text \"A\" (at 0 0) (layer \"Dwgs.User\") (effects (font (size 1 1)) (justify left mirror)))",
     "(gr_text \"A\" (at 0 0) (layer \"B.SilkS\") (effects (font (size 1 1)) (justify left mirror)))",
     NULL, "B.SilkS", STEP(0, 0)},
    {"mirrored text from a common layer to the other side", LAYER,
     "(gr_text \"A\" (at 0 0) (layer \"Dwgs.User\") (effects (font (size 1 1)) (justify mirror)))",
     NULL, "edit_unsupported", "F.SilkS", STEP(0, 0)},
    {"net of a rule area", NET, "(zone (layer \"F.Cu\") (keepout (tracks not_allowed)))", NULL,
     "edit_unsupported", "A", STEP(0, 0)},
    {"line without a width", WIDTH,
     "(gr_line (start 0 0) (end 1 0) (stroke (width 0.1) (type solid)) (layer \"F.SilkS\"))", NULL,
     "invalid_width", STEP(0, 0), .width = 0},
    {"open rectangle without a width", WIDTH,
     "(gr_rect (start 0 0) (end 1 1) (stroke (width 0.1) (type solid)) (fill no) (layer \"F.SilkS\"))",
     NULL, "invalid_width", STEP(0, 0), .width = 0},
    {"filled area without a line", WIDTH,
     "(gr_rect (start 0 0) (end 1 1) (stroke (width 0.1) (type solid)) (fill yes) (layer \"F.SilkS\"))",
     "(gr_rect (start 0 0) (end 1 1) (stroke (width 0) (type solid)) (fill yes) (layer \"F.SilkS\"))",
     NULL, STEP(0, 0), .width = 0},
    {"layer of a footprint", LAYER, "(footprint \"a\" (layer \"F.Cu\") (at 0 0))", NULL,
     "edit_unsupported", "B.Cu", STEP(0, 0)},
    {"net of a zone", NET, "(zone (net \"A\") (layer \"F.Cu\") (fill yes) (filled_polygon (layer \"F.Cu\") (pts (xy 0 0) (xy 1 0) (xy 1 1))))",
     "(zone (net \"B\") (layer \"F.Cu\") (fill))", NULL, "B", STEP(0, 0)},
    {"zone without a net", NET, "(zone (net \"A\") (layer \"F.Cu\"))", "(zone (layer \"F.Cu\"))",
     NULL, "", STEP(0, 0)},
    {"zone that gets a net", NET, "(zone (layer \"F.Cu\") " U1 ")",
     "(zone (net \"A\") (layer \"F.Cu\") " U1 ")", NULL, "A", STEP(0, 0)},
    {"track that gets a net", NET, "(segment (start 0 0) (layer \"F.Cu\") " U1 ")",
     "(segment (start 0 0) (layer \"F.Cu\") (net \"A\") " U1 ")", NULL, "A", STEP(0, 0)},
    {"track without a place for a net", NET, "(segment (start 0 0))", NULL, "edit_unsupported",
     "A", STEP(0, 0)},
    {"net of a graphic", NET, "(gr_line (start 0 0))", NULL, "edit_unsupported", "A", STEP(0, 0)},
    {"via with a diameter", VIA, "(via (at 0 0) (size 0.6) (drill 0.3))",
     "(via (at 0 0) (size 0.8) (drill 0.4))", NULL, STEP(0, 0), .width = 800000, .drill = 400000},
    {"via without a hole", VIA, "(via (at 0 0) (size 0.6))", NULL, "edit_unsupported",
     STEP(0, 0), .width = 800000, .drill = 400000},
    {"via with a pad stack", VIA, "(via (at 0 0) (size 0.6) (drill 0.3) (padstack (mode custom)))",
     NULL, "edit_unsupported", STEP(0, 0), .width = 800000, .drill = 400000},
    {"width of a text", WIDTH, "(gr_text \"A\" (at 0 0))", NULL, "edit_unsupported", STEP(0, 0),
     .width = MM},
    /* Points */
    {"circle", POINTS, "(gr_circle (center 9 9) (end 8 8) (layer \"F.SilkS\"))",
     "(gr_circle (center 0 0) (end 4 0) (layer \"F.SilkS\"))", NULL, STEP(0, 0), .points = 2U},
    {"arc", POINTS, "(arc (start 9 9) (mid 8 8) (end 7 7) (width 0.2))",
     "(arc (start 0 0) (mid 4 0) (end 4 3) (width 0.2))", NULL, STEP(0, 0), .points = 3U},
    {"arc with two points", POINTS, "(arc (start 9 9) (mid 8 8) (end 7 7) (width 0.2))", NULL,
     "invalid_points", STEP(0, 0), .points = 2U},
    {"arc without a middle", POINTS, "(arc (start 9 9) (end 7 7) (width 0.2))", NULL,
     "invalid_points", STEP(0, 0), .points = 3U},
    {"polygon", POINTS, "(gr_poly (pts (xy 9 9) (xy 8 8) (xy 7 7)) (layer \"F.SilkS\"))",
     "(gr_poly (pts (xy 0 0) (xy 4 0) (xy 4 3) (xy 3 4) (xy 2 5) (xy 1 4) (xy 0 3)) (layer \"F.SilkS\"))",
     NULL, STEP(0, 0), .points = 7U},
    {"polygon with an arc", POINTS,
     "(gr_poly (pts (xy 9 9) (arc (start 8 8) (mid 7 7) (end 6 6))) (layer \"F.SilkS\"))",
     "(gr_poly (pts (xy 0 0) (xy 4 0) (xy 4 3)) (layer \"F.SilkS\"))", NULL, STEP(0, 0),
     .points = 3U},
    {"polygon with two points", POINTS, "(gr_poly (pts (xy 9 9) (xy 8 8) (xy 7 7)))", NULL,
     "invalid_points", STEP(0, 0), .points = 2U},
    {"polygon without points", POINTS, "(gr_poly (layer \"F.SilkS\"))", NULL, "invalid_points",
     STEP(0, 0), .points = 3U},
    {"outline of a zone", POINTS,
     "(zone (net \"A\") (fill yes) (polygon (pts (xy 9 9) (xy 8 8) (xy 7 7))) (filled_polygon (layer \"F.Cu\") (pts (xy 9 9) (xy 8 8) (xy 7 7))))",
     "(zone (net \"A\") (fill) (polygon (pts (xy 0 0) (xy 4 0) (xy 4 3))))", NULL, STEP(0, 0),
     .points = 3U},
    {"zone with two outlines", POINTS,
     "(zone (polygon (pts (xy 9 9) (xy 8 8) (xy 7 7))) (polygon (pts (xy 1 1) (xy 2 1) (xy 2 2))))",
     NULL, "invalid_points", STEP(0, 0), .points = 3U},
    {"points of a text", POINTS, "(gr_text \"A\" (at 0 0))", NULL, "invalid_points", STEP(0, 0),
     .points = 2U},
    {"outline with equal neighbours", POINTS,
     "(gr_poly (pts (xy 9 9) (xy 8 8) (xy 7 7)))", NULL, "invalid_points", NO_MOTION,
     .points = 3U, .first = 12U},
    {"polygon that repeats its first point", POINTS,
     "(gr_poly (pts (xy 9 9) (xy 8 8) (xy 7 7)))",
     "(gr_poly (pts (xy 0 0) (xy 4 0) (xy 4 3) (xy 0 0)))", NULL, NO_MOTION,
     .points = 4U, .first = 15U},
    {"zone that repeats its first point", POINTS,
     "(zone (polygon (pts (xy 9 9) (xy 8 8) (xy 7 7))))", NULL, "invalid_points", NO_MOTION,
     .points = 4U, .first = 15U},
    {"arc that is almost a line", POINTS, "(arc (start 9 9) (mid 8 8) (end 7 7))", NULL,
     "invalid_points", NO_MOTION, .points = 3U, .first = 19U},
    /* The points of these rows are the outline from another corner. */
    {"rectangle that is too small for its corners", POINTS,
     "(gr_rect (start 9 9) (end 5 5) (radius 2) (layer \"F.SilkS\"))",
     "(gr_rect (start 0 3) (end 1 4) (radius 0.5) (layer \"F.SilkS\"))", NULL, NO_MOTION,
     .points = 2U, .first = 5U},
    {"rectangle that has space for its corners", POINTS,
     "(gr_rect (start 9 9) (end 5 5) (radius 0.5) (layer \"F.SilkS\"))",
     "(gr_rect (start 0 3) (end 1 4) (radius 0.5) (layer \"F.SilkS\"))", NULL, NO_MOTION,
     .points = 2U, .first = 5U},
    {"rectangle without a height", POINTS,
     "(gr_rect (start 9 9) (end 5 5) (radius 2) (layer \"F.SilkS\"))",
     "(gr_rect (start 0 1) (end 4 1) (layer \"F.SilkS\"))", NULL, NO_MOTION,
     .points = 2U, .first = 22U},
    {"rectangle of the board", POINTS, "(gr_rect (start 9 9) (end 8 8))",
     "(gr_rect (start 0 3) (end 1 4))", NULL, STEP(0, 0), .points = 2U, .first = 5U},
    {"rectangle of a footprint", POINTS, "(fp_rect (start 9 9) (end 8 8))",
     "(fp_rect (start 1 4) (end 0 3))", NULL, STEP(0, 0), .points = 2U, .first = 5U},
    {"graphic arc", POINTS, "(gr_arc (start 9 9) (mid 8 8) (end 7 7))",
     "(gr_arc (start 0 0) (mid 4 0) (end 4 3))", NULL, STEP(0, 0), .points = 3U},
    {"graphic arc in the other direction", POINTS, "(gr_arc (start 9 9) (mid 8 8) (end 7 7))",
     "(gr_arc (start 0 0) (mid 4 0) (end 4 3))", NULL, STEP(0, 0), .points = 3U, .first = 7U},
    {"track arc in the other direction", POINTS, "(arc (start 9 9) (mid 8 8) (end 7 7))",
     "(arc (start 4 3) (mid 4 0) (end 0 0))", NULL, STEP(0, 0), .points = 3U, .first = 7U},
    {"graphic arc with a middle near its start", POINTS,
     "(gr_arc (start 9 9) (mid 8 8) (end 7 7))",
     "(gr_arc (start 0 0) (mid 4 -4) (end 8 0))", NULL, STEP(0, 0), .points = 3U, .first = 24U},
    {"graphic arc with a middle near its end", POINTS,
     "(gr_arc (start 9 9) (mid 8 8) (end 7 7))",
     "(gr_arc (start 0 0) (mid 4 -4) (end 8 0))", NULL, STEP(0, 0), .points = 3U, .first = 27U},
    {"track arc with a middle near its start", POINTS, "(arc (start 9 9) (mid 8 8) (end 7 7))",
     "(arc (start 0 0) (mid 0.8 -2.4) (end 8 0))", NULL, STEP(0, 0), .points = 3U, .first = 24U},
    {"arc on one line", POINTS, "(arc (start 9 9) (mid 8 8) (end 7 7))", NULL, "invalid_points",
     STEP(0, 0), .points = 3U, .first = 2U},
    {"line with two equal points", POINTS, "(gr_line (start 9 9) (end 8 8))", NULL,
     "invalid_points", STEP(0, 0), .points = 2U, .first = 9U},
    {"point outside the range", POINTS, "(gr_line (start 9 9) (end 8 8))", NULL,
     "outside_range", STEP(0, 0), .points = 2U, .first = 10U},
    /* A rectangle without a height is a line after an oblique turn. */
    {"corners of a rectangle without a height", CORNERS,
     "(gr_rect (start 0 1) (end 4 1) (radius 1) (stroke (width 0.1) (type solid)) (fill no) (layer \"F.SilkS\") " U1 ")",
     "(gr_line (start 0 1) (end 4 1) (stroke (width 0.1) (type solid)) (layer \"F.SilkS\") " U1 ")",
     NULL, NO_MOTION},
    /* KiCad keeps the width 0 of a filled rectangle, but not of a line. */
    {"corners of a filled rectangle of width 0", CORNERS,
     "(gr_rect (start 0 1) (end 4 1) (stroke (width 0) (type solid)) (fill yes) (layer \"F.SilkS\") " U1 ")",
     "(gr_line (start 0 1) (end 4 1) (stroke (width 0.1) (type solid)) (layer \"F.SilkS\") " U1 ")",
     NULL, NO_MOTION},
    {"corners of a filled footprint line of width 0", CORNERS,
     PART("F.Cu", "0 0", "(fp_rect (start 0 1) (end 4 1) (stroke (width 0) (type solid)) (fill yes) (layer \"F.SilkS\") " U1 ")"),
     PART("F.Cu", "0 0", "(fp_line (start 0 1) (end 4 1) (stroke (width 0.1) (type solid)) (layer \"F.SilkS\") " U1 ")"),
     NULL, NO_MOTION},
    {"corners of a filled rectangle of a width below 0", CORNERS,
     "(gr_rect (start 0 1) (end 4 1) (stroke (width -0.05) (type solid)) (fill yes) (layer \"F.SilkS\") " U1 ")",
     "(gr_line (start 0 1) (end 4 1) (stroke (width 0.1) (type solid)) (layer \"F.SilkS\") " U1 ")",
     NULL, NO_MOTION},
    {"corners of a filled rectangle of 1 nm width", CORNERS,
     "(gr_rect (start 0 1) (end 4 1) (stroke (width 0.000001) (type solid)) (fill yes) (layer \"F.SilkS\") " U1 ")",
     "(gr_line (start 0 1) (end 4 1) (stroke (width 0.000001) (type solid)) (layer \"F.SilkS\") " U1 ")",
     NULL, NO_MOTION},
    /* Text boxes of a footprint */
    {"turn a text box to 90 degrees", MOVE,
     PART("F.Cu", "0 0", "(fp_text_box \"A\" (start 1 2) (end 5 4) (layer \"F.SilkS\"))"),
     PART("F.Cu", "0 0 90", "(fp_text_box \"A\" (start 1 2) (end 5 4) (layer \"F.SilkS\"))"),
     NULL, TURN(90)},
    {"turn a text box to 30 degrees", MOVE,
     PART("F.Cu", "0 0", "(fp_text_box \"A\" (start 1 2) (end 5 4) (layer \"F.SilkS\"))"),
     PART("F.Cu", "0 0 30", "(fp_text_box \"A\" (pts \t(xy 1 2) (xy 5 2) (xy 5 4) (xy 1 4) ) (layer \"F.SilkS\"))"),
     NULL, TURN(30)},
    {"turn a text box back to 0 degrees", MOVE,
     PART("F.Cu", "0 0 30", "(fp_text_box \"A\" (pts (xy 1 2) (xy 5 2) (xy 5 4) (xy 1 4)) (layer \"F.SilkS\"))"),
     PART("F.Cu", "0 0", "(fp_text_box \"A\" (start 1 2) (end 5 4) (layer \"F.SilkS\"))"),
     NULL, TURN(-30)},
    {"flip a text box at 90 degrees", MOVE,
     PART("F.Cu", "0 0 90", "(fp_text_box \"A\" (start 1 2) (end 5 4) (layer \"F.SilkS\"))"),
     PART("B.Cu", "0 0 90", "(fp_text_box \"A\" (start 5 -2) (end 1 -4) (angle 180) (layer \"B.SilkS\"))"),
     NULL, FLIP},
    {"an angle of a text box is less than one turn", MOVE,
     PART("F.Cu", "0 0 90", "(fp_text_box \"A\" (pts (xy 0 0) (xy 4 0) (xy 4 2)) (angle 225) (layer \"F.SilkS\"))"),
     PART("F.Cu", "0 0 -90", "(fp_text_box \"A\" (pts (xy 0 0) (xy 4 0) (xy 4 2)) (angle 225) (layer \"F.SilkS\"))"),
     NULL, TURN(180)},
    {"a half turn of a text box", MOVE,
     PART("F.Cu", "0 0 90", "(fp_text_box \"A\" (start 1 2) (end 5 4) (layer \"F.SilkS\"))"),
     PART("F.Cu", "0 0 -90", "(fp_text_box \"A\" (start 1 2) (end 5 4) (layer \"F.SilkS\"))"),
     NULL, TURN(180)},
    {"turn one text box in a footprint", CHILD,
     "(fp_text_box \"A\" (start 1 2) (end 5 4) (layer \"F.SilkS\"))",
     "(fp_text_box \"A\" (pts \t(xy 13.009619 7.892305) (xy 14.009619 9.624356) (xy 10.545517 11.624356)"
     " (xy 9.545517 9.892305) ) (angle 30) (layer \"F.SilkS\"))",
     NULL, TURN(30)},
    /* Shapes of a pad */
    {"flip the shapes of a pad", MOVE,
     PART("F.Cu", "0 0", "(pad \"1\" smd custom (at 0 0) (size 1 1) (layers \"F.Cu\") (primitives"
     " (gr_rect (start -1 -2) (end 1 3) (width 0) (fill yes)) (gr_bbox (start -1 -2) (end 1 3) (fill yes))))"),
     PART("B.Cu", "0 0 180", "(pad \"1\" smd custom (at 0 0 180) (size 1 1) (layers \"B.Cu\") (primitives"
     " (gr_rect (start -1 -3) (end 1 2) (width 0) (fill yes)) (gr_bbox (start -1 -3) (end 1 2) (fill yes))))"),
     NULL, FLIP},
    /* The text of a dimension has its lock. */
    {"lock a dimension with a locked text", LOCK,
     "(dimension (type aligned) (layer \"F.SilkS\") (gr_text \"1\" (locked yes) (at 0 0)))",
     "(dimension (type aligned) (locked yes) (layer \"F.SilkS\") (gr_text \"1\" (locked yes) (at 0 0)))",
     NULL, NO_MOTION},
    /* The net of a zone without copper */
    {"net of a zone on a mask layer", NET,
     "(zone (layer \"F.Mask\") " U1 " (hatch edge 0.5))", NULL, "layer_not_copper", NO_MOTION,
     .value = "GND"},
    {"net of a zone on two layers", NET,
     "(zone (layers \"F.Mask\" \"In1.Cu\") " U1 " (hatch edge 0.5))",
     "(zone (net \"GND\") (layers \"F.Mask\" \"In1.Cu\") " U1 " (hatch edge 0.5))", NULL, NO_MOTION,
     .value = "GND"},
    /* The width of the border moves the letters of a text box. */
    {"width of a text box with outlines", WIDTH,
     "(gr_text_box \"A\" (start 0 0) (end 9 9) (render_cache \"A\" 0 (polygon)) (border yes) (stroke (width 0.1) (type solid)))",
     "(gr_text_box \"A\" (start 0 0) (end 9 9) (border yes) (stroke (width 0.6) (type solid)))", NULL,
     NO_MOTION, .width = 600000},
    {"width of a text box with outlines after its line", WIDTH,
     "(gr_text_box \"A\" (start 0 0) (end 9 9) (stroke (width 0.1) (type solid)) (render_cache \"A\" 0 (polygon)) (knockout no))",
     "(gr_text_box \"A\" (start 0 0) (end 9 9) (stroke (width 0.6) (type solid)) (knockout no))", NULL,
     NO_MOTION, .width = 600000},
    /* The outlines of letters stay only in a move. */
    {"text box with outlines after a move", MOVE,
     "(gr_text_box \"A\" (start 0 0) (end 2 1) (render_cache \"A\" 0 (polygon (pts (xy 1 0)))))",
     "(gr_text_box \"A\" (start 3 4) (end 5 5) (render_cache \"A\" 0 (polygon (pts (xy 4 4)))))",
     NULL, STEP(3, 4)},
    {"text of a footprint with outlines after a move", MOVE,
     PART("F.Cu", "1 1", "(fp_text user \"A\" (at 1 2 0) (layer \"F.SilkS\") (render_cache \"A\" 0 (polygon (pts (xy 2 3)))))"),
     PART("F.Cu", "4 5", "(fp_text user \"A\" (at 1 2 0) (layer \"F.SilkS\") (render_cache \"A\" 0 (polygon (pts (xy 5 7)))))"),
     NULL, STEP(3, 4)},
    {"text with outlines after a half turn", MOVE,
     "(gr_text \"A\" (at 1 0 0) (layer \"F.SilkS\") (render_cache \"A\" 0 (polygon (pts (xy 1 0)))))",
     "(gr_text \"A\" (at -1 0 180) (layer \"F.SilkS\"))", NULL, TURN(180)},
    {"turn a footprint with outlines of a text", MOVE,
     PART("F.Cu", "0 0", "(fp_text user \"A\" (at 1 2 0) (layer \"F.SilkS\") (render_cache \"A\" 0 (polygon (pts (xy 2 3)))))"),
     PART("F.Cu", "0 0 90", "(fp_text user \"A\" (at 1 2 90) (layer \"F.SilkS\"))"), NULL, TURN(90)},
    {"new layer of a text with outlines", LAYER,
     "(gr_text \"${LAYER}\" (at 0 0) (layer \"F.SilkS\") (render_cache \"F.Silkscreen\" 0 (polygon)))",
     "(gr_text \"${LAYER}\" (at 0 0) (layer \"F.Mask\"))", NULL, NO_MOTION, .value = "F.Mask"},
    {"library texts with outlines", LIBRARY,
     KEEP(" (property \"A\" \"1\" (render_cache \"1\" 0 (polygon))) (fp_text user \"${REFERENCE}\" (at 0 0 0)"
          " (layer \"F.Fab\") (render_cache \"REF**\" 0 (polygon)))"),
     KEEP(" (property \"A\" \"1\") (fp_text user \"${REFERENCE}\" (at 0 0 0) (layer \"F.Fab\"))"),
     NULL, NO_MOTION},
    {"text box with outlines after a quarter turn", MOVE,
     "(gr_text_box \"A\" (start 0 0) (end 2 1) (angle 90) (render_cache \"A\" 90 (polygon (pts (xy 1 0)))))",
     "(gr_text_box \"A\" (start 0 0) (end 1 -2) (angle 180))",
     NULL, TURN(90)},
    {"text box with outlines at another angle", MOVE,
     "(gr_text_box \"A\" (pts (xy 0 0) (xy 2 0)) (angle 0) (render_cache \"A\" 0 (polygon (pts (xy 1 0)))))",
     "(gr_text_box \"A\" (pts (xy 0 0) (xy 1.732051 -1)) (angle 30))", NULL, TURN(30)},
    /* Library footprints: KiCad saves these forms on a board. */
    {"library without old lists", LIBRARY,
     KEEP(" (descr \"\") (tags \"a\") (solder_paste_ratio -0.1) (pad \"1\" smd rect (at 1 2 -90) (size 1 1) (layers \"F.Cu\" \"F.Mask\"))"),
     KEEP(" (tags \"a\") (solder_paste_margin_ratio -0.1) (pad \"1\" smd rect (at 1 2 270) (size 1 1) (layers \"F.Cu\" \"F.Mask\"))"),
     NULL, NO_MOTION},
    {"library pads without copper", LIBRARY,
     KEEP(" (pad \"1\" smd rect (at 1 2) (size 1 1) (layers \"F.Mask\")) (pad \"2\" np_thru_hole circle (at 1 2) (size 1 1) (layers \"*.Cu\")) (pad \"3\" thru_hole circle (at 1 2) (size 1 1) (layers \"*.Cu\"))"),
     KEEP(" (pad \"\" smd rect (at 1 2) (size 1 1) (layers \"F.Mask\")) (pad \"\" np_thru_hole circle (at 1 2) (size 1 1) (layers \"*.Cu\")) (pad \"3\" thru_hole circle (at 1 2) (size 1 1) (layers \"*.Cu\"))"),
     NULL, NO_MOTION},
    {"library pad on some copper layers", LIBRARY,
     KEEP(" (pad \"1\" thru_hole circle (at 1 2) (size 1 1) (layers \"*.Cu\") (remove_unused_layers yes) (keep_end_layers yes))"),
     KEEP(" (pad \"1\" thru_hole circle (at 1 2) (size 1 1) (layers \"*.Cu\") (remove_unused_layers yes) (keep_end_layers yes) (zone_layer_connections))"),
     NULL, NO_MOTION},
    {"library pad stack on a board with fewer layers", LIBRARY, KEEP(STACKED("(mode custom)" EACH_SHAPE)),
     KEEP(STACKED("(mode custom)" SHAPE("In1.Cu") SHAPE("B.Cu"))), NULL, NO_MOTION},
    {"library pad stack with a common inner layer", LIBRARY,
     KEEP(STACKED("(mode front_inner_back)" SHAPE("Inner") SHAPE("B.Cu"))),
     KEEP(STACKED("(mode front_inner_back)" SHAPE("Inner") SHAPE("B.Cu"))), NULL, NO_MOTION},
    {"library zone with copper on a missing layer", LIBRARY,
     KEEP(" (zone (layers \"F.Cu\" \"In5.Cu\") (property (layer \"F.Cu\") (hatch_position (xy 1 2))) (property (layer \"In5.Cu\") (hatch_position (xy 1 2))) (fill yes (island_removal_mode 0)) (filled_polygon (layer \"F.Cu\")) (filled_polygon (layer \"In5.Cu\")))"),
     KEEP(" (zone (layer \"F.Cu\") (property (layer \"F.Cu\") (hatch_position (xy 1 2))) (fill yes (island_removal_mode 0)) (filled_polygon (layer \"F.Cu\")))"),
     NULL, NO_MOTION},
    {"library number box without a fill", LIBRARY,
     KEEP(" (pad \"1\" smd custom (at 1 2) (size 1 1) (layers \"F.Cu\") (primitives (gr_bbox (start 0 0) (end 1 1)) (gr_bbox (start 0 0) (end 1 1) (fill no))))"),
     KEEP(" (pad \"1\" smd custom (at 1 2) (size 1 1) (layers \"F.Cu\") (primitives (gr_bbox (start 0 0) (end 1 1) (fill yes)) (gr_bbox (start 0 0) (end 1 1) (fill no))))"),
     NULL, NO_MOTION},
    {"library shapes without a fill", LIBRARY,
     KEEP(" (pad \"1\" smd custom (at 1 2) (size 1 1) (layers \"F.Cu\") (primitives (gr_circle (center 0 0) (end 1 0) (width 0)) (gr_circle (center 0 0) (end 1 0) (width 0.1)) (gr_poly (pts (xy 0 0) (xy 1 0) (xy 1 1)) (width 0.1))))"),
     KEEP(" (pad \"1\" smd custom (at 1 2) (size 1 1) (layers \"F.Cu\") (primitives (gr_circle (center 0 0) (end 1 0) (width 0) (fill yes)) (gr_circle (center 0 0) (end 1 0) (width 0.1) (fill no)) (gr_poly (pts (xy 0 0) (xy 1 0) (xy 1 1)) (width 0.1) (fill yes))))"),
     NULL, NO_MOTION},
    {"library zone on all copper layers", LIBRARY,
     KEEP(" (zone (net 0) (net_name \"\") (layers \"*.Cu\") (name \"\") (hatch edge 0.5) (filled_areas_thickness no) (fill (thermal_gap 0.5)) (polygon (pts (xy 0 0) (xy 1 0) (xy 1 1))))"),
     KEEP(" (zone (layers \"F.Cu\" \"B.Cu\" \"In1.Cu\") (hatch edge 0.5) (fill (thermal_gap 0.5) (island_removal_mode 0)) (polygon (pts (xy 0 0) (xy 1 0) (xy 1 1))))"),
     NULL, NO_MOTION},
    {"library zone on the outer layers", LIBRARY,
     KEEP(" (zone (layers \"F&B.Cu\" \"In7.Cu\") (polygon (pts (xy 0 0) (xy 1 0) (xy 1 1))))"),
     KEEP(" (zone (layers \"F.Cu\" \"B.Cu\") (polygon (pts (xy 0 0) (xy 1 0) (xy 1 1))))"),
     NULL, NO_MOTION},
    {"library zones on layers that the board does not have", LIBRARY,
     KEEP(" (zone (layer \"In7.Cu\") (polygon (pts (xy 0 0) (xy 1 0) (xy 1 1)))) (zone (layers \"In7.Cu\" \"In8.Cu\") (polygon (pts (xy 0 0) (xy 1 0) (xy 1 1))))"),
     KEEP(""), NULL, NO_MOTION},
    {"library with two fields of one name", LIBRARY,
     KEEP(" (property \"A\" \"1\") (property \"B\" \"2\") (property \"A\" \"3\")"),
     KEEP(" (property \"B\" \"2\") (property \"A\" \"3\")"), NULL, NO_MOTION},
    {"library text box with an angle of zero", LIBRARY,
     KEEP(" (fp_text_box \"A\" (start 0 0) (end 1 1) (angle 0) (layer \"F.Fab\"))"),
     KEEP(" (fp_text_box \"A\" (start 0 0) (end 1 1) (layer \"F.Fab\"))"), NULL, NO_MOTION},
    /* Library footprints that KiCad can open, and others. */
    {"library line", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0) (stroke (width 0.1) (type solid)) (layer \"F.Fa"
         "b\"))"),
     "", NULL, NO_MOTION},
    {"library line on a user layer", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0) (stroke (width 0.1) (type solid)) (layer \"User"
         ".45\"))"),
     "", NULL, NO_MOTION},
    {"library line with a UUID and a lock", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0) (stroke (width 0.1) (type solid)) (locked yes) (layer \"F.Fa"
         "b\") (uuid \"aaaaaaaa-0000-4000-8000-000000000001\"))"),
     "", NULL, NO_MOTION},
    {"library line without an end", CHECK,
     WHOLE("(fp_line (start 0 0)  (stroke (width 0.1) (type solid)) (layer \"F.Fab\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library line without a layer", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0) (stroke (width 0.1) (type solid)) )"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library line without a stroke", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0)  (layer \"F.Fab\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library line with two starts", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0) (start 0 0) (stroke (width 0.1) (type solid)) ("
         "layer \"F.Fab\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library line with a center", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0) (stroke (width 0.1) (type solid)) (layer \"F.Fa"
         "b\") (center 0 0))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library point with one number", CHECK,
     WHOLE("(fp_line (start 0) (end 1 0) (stroke (width 0.1) (type solid)) (layer \"F.Fab"
         "\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library point with three numbers", CHECK,
     WHOLE("(fp_line (start 0 0 0) (end 1 0) (stroke (width 0.1) (type solid)) (layer \"F."
         "Fab\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library point with a word", CHECK,
     WHOLE("(fp_line (start 0 b) (end 1 0) (stroke (width 0.1) (type solid)) (layer \"F.Fa"
         "b\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library point with seven decimals", CHECK,
     WHOLE("(fp_line (start 0 1.0000001) (end 1 0) (stroke (width 0.1) (type solid)) (laye"
         "r \"F.Fab\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library point with an exponent", CHECK,
     WHOLE("(fp_line (start 0 1e2) (end 1 0) (stroke (width 0.1) (type solid)) (layer \"F."
         "Fab\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library point outside the board", CHECK,
     WHOLE("(fp_line (start 0 2147.483637) (end 1 0) (stroke (width 0.1) (type solid)) (la"
         "yer \"F.Fab\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library stroke without a width", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0) (stroke (width) (type solid)) (layer \"F.Fab\")"
         ")"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library stroke with a negative width", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0) (stroke (width -0.1) (type solid)) (layer \"F.F"
         "ab\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library line on the layer F.Gold", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0) (stroke (width 0.1) (type solid)) (layer \"F.Go"
         "ld\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library line on the layer In31.Cu", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0) (stroke (width 0.1) (type solid)) (layer \"In31"
         ".Cu\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library line on the layer User.46", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0) (stroke (width 0.1) (type solid)) (layer \"User"
         ".46\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library line on the layer *.Cu", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0) (stroke (width 0.1) (type solid)) (layer \"*.Cu"
         "\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library line on the layer *.Mask", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0) (stroke (width 0.1) (type solid)) (layer \"*.Ma"
         "sk\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library line on the layer *.SilkS", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0) (stroke (width 0.1) (type solid)) (layer \"*.Si"
         "lkS\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library line on the layer F&B.Cu", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0) (stroke (width 0.1) (type solid)) (layer \"F&B."
         "Cu\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library line on the layer Inner", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0) (stroke (width 0.1) (type solid)) (layer \"Inne"
         "r\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library line with a layer without quotes", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0) (stroke (width 0.1) (type solid)) (layer F.Fab)"
         ")"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library line with a damaged UUID", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0) (stroke (width 0.1) (type solid)) (layer \"F.Fa"
         "b\") (uuid \"aaaaaaaa-0000-4000-8000-00000000000g\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library unknown list", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0) (stroke (width 0.1) (type solid)) (layer \"F.Fa"
         "b\")) (foo 1)"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library second format", CHECK,
     WHOLE("(version 20260206)"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library polygon", CHECK,
     WHOLE("(fp_poly (pts (xy 0 0) (xy 1 0) (arc (start 1 1) (mid 0.5 1.5) (end 0 1))) (st"
         "roke (width 0.1) (type solid)) (fill yes) (layer \"F.Fab\"))"),
     "", NULL, NO_MOTION},
    {"library polygon with two points", CHECK,
     WHOLE("(fp_poly (pts (xy 0 0) (xy 1 0)) (stroke (width 0.1) (type solid)) (fill yes) "
         "(layer \"F.Fab\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library polygon with two equal points", CHECK,
     WHOLE("(fp_poly (pts (xy 0 0) (xy 1 0) (xy 1 0) (xy 1 1)) (stroke (width 0.1) (type s"
         "olid)) (fill yes) (layer \"F.Fab\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library polygon that ends at its start", CHECK,
     WHOLE("(fp_poly (pts (xy 0 0) (xy 1 0) (xy 1 1) (xy 0 0)) (stroke (width 0.1) (type s"
         "olid)) (fill yes) (layer \"F.Fab\"))"),
     "", NULL, NO_MOTION},
    {"library polygon without a fill", CHECK,
     WHOLE("(fp_poly (pts (xy 0 0) (xy 1 0) (xy 1 1)) (stroke (width 0.1) (type solid)) (l"
         "ayer \"F.Fab\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library curve with three points", CHECK,
     WHOLE("(fp_curve (pts (xy 0 0) (xy 1 0) (xy 1 1)) (stroke (width 0.1) (type solid)) ("
         "layer \"F.Fab\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library arc", CHECK,
     WHOLE("(fp_arc (start 0 -10) (mid 7.071068 -7.071068) (end 10 0) (stroke (width 0.1) "
         "(type solid)) (layer \"F.Fab\"))"),
     "", NULL, NO_MOTION},
    {"library arc of a full circle", CHECK,
     WHOLE("(fp_arc (start 0 -10) (mid 7.071068 -7.071068) (end 0 -10) (stroke (width 0.1) "
         "(type solid)) (layer \"F.Fab\"))"),
     "", NULL, NO_MOTION},
    {"library arc without a size", CHECK,
     WHOLE("(fp_arc (start 0 -10) (mid 0 -10) (end 0 -10) (stroke (width 0.1) "
         "(type solid)) (layer \"F.Fab\"))"),
     "", NULL, NO_MOTION},
    {"library arc with a middle point near its end", CHECK,
     WHOLE("(fp_arc (start 0 -10) (mid 6 8) (end 10 0) (stroke (width 0.1) (type solid)) ("
         "layer \"F.Fab\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library arc in the other direction", CHECK,
     WHOLE("(fp_arc (start 10 0) (mid 7.071068 -7.071068) (end 0 -10) (stroke (width 0.1) "
         "(type solid)) (layer \"F.Fab\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library flat arc", CHECK,
     WHOLE("(fp_arc (start 0 0) (mid 1 0) (end 2 0) (stroke (width 0.1) (type solid)) (lay"
         "er \"F.Fab\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library text", CHECK,
     WHOLE("(fp_text user \"A\" (at 0 0 0) (layer \"F.Fab\" knockout) (effects (font (size"
         " 1 1) (thickness 0.1))))"),
     "", NULL, NO_MOTION},
    {"library text without an angle", CHECK,
     WHOLE("(fp_text user \"A\" (at 0 0) (layer \"F.Fab\") (effects (font (size 1 1) (thic"
         "kness 0.1))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library text without letters", CHECK,
     WHOLE("(fp_text user \"A\" (at 0 0 0) (layer \"F.Fab\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library text of an unknown kind", CHECK,
     WHOLE("(fp_text foo \"A\" (at 0 0 0) (layer \"F.Fab\") (effects (font (size 1 1) (thi"
         "ckness 0.1))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library text box", CHECK,
     WHOLE("(fp_text_box \"A\" (start 0 0) (end 1 1) (margins 0 0 0 0) (layer \"F.Fab\") ("
         "effects (font (size 1 1) (thickness 0.1))) (border yes) (stroke (width 0.1) (t"
         "ype solid)) (knockout no))"),
     "", NULL, NO_MOTION},
    {"library text box without an end", CHECK,
     WHOLE("(fp_text_box \"A\" (start 0 0) (margins 0 0 0 0) (layer \"F.Fab\") (effects (f"
         "ont (size 1 1) (thickness 0.1))) (border yes) (stroke (width 0.1) (type solid)"
         ") (knockout no))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library text box with two forms", CHECK,
     WHOLE("(fp_text_box \"A\" (start 0 0) (end 1 1) (pts (xy 0 0) (xy 1 0) (xy 1 1) (xy 0"
         " 1)) (margins 0 0 0 0) (layer \"F.Fab\") (effects (font (size 1 1) (thickness "
         "0.1))) (border yes) (stroke (width 0.1) (type solid)) (knockout no))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library field", CHECK,
     WHOLE("(property \"A\" \"B\" (at 0 0 0) (layer \"F.Fab\") (effects (font (size 1 1) ("
         "thickness 0.1))))"),
     "", NULL, NO_MOTION},
    {"library field with KiCad escapes", CHECK,
     WHOLE("(property \"a\\\"\\\\\\n\" \"B\" (at 0 0 0) (layer \"F.Fab\") (effects (font ("
         "size 1 1) (thickness 0.1))))"),
     "", NULL, NO_MOTION},
    {"library filter", CHECK,
     WHOLE("(property ki_fp_filters \"R_*\")"),
     "", NULL, NO_MOTION},
    {"library field without quotes", CHECK,
     WHOLE("(property A \"B\" (at 0 0 0) (layer \"F.Fab\") (effects (font (size 1 1) (thic"
         "kness 0.1))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library field with another escape", CHECK,
     WHOLE("(property \"\\x41\" \"B\" (at 0 0 0) (layer \"F.Fab\") (effects (font (size 1 "
         "1) (thickness 0.1))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library field without a name", CHECK,
     WHOLE("(property)"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library field with an empty name", CHECK,
     WHOLE("(property \"\" \"B\" (at 0 0 0) (layer \"F.Fab\") (effects (font (size 1 1) (t"
         "hickness 0.1))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library two fields with one name", CHECK,
     WHOLE("(property \"A\" \"B\" (at 0 0 0) (layer \"F.Fab\") (effects (font (size 1 1) ("
         "thickness 0.1)))) (property \"A\" \"B\" (at 0 0 0) (layer \"F.Fab\") (effects "
         "(font (size 1 1) (thickness 0.1))))"),
     "", NULL, NO_MOTION},
    {"library field without a place", CHECK,
     WHOLE("(property \"A\" \"B\")"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library pad", CHECK,
     WHOLE("(pad \"1\" smd rect (at 1 2) (size 1 1) (layers \"F.Cu\"))"),
     "", NULL, NO_MOTION},
    {"library pad of an unknown kind", CHECK,
     WHOLE("(pad \"1\" gold rect (at 1 2) (size 1 1) (layers \"F.Cu\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library pad with an unknown shape", CHECK,
     WHOLE("(pad \"1\" smd star (at 1 2) (size 1 1) (layers \"F.Cu\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library pad without a size", CHECK,
     WHOLE("(pad \"1\" smd rect (at 1 2)  (layers \"F.Cu\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library pad with one size", CHECK,
     WHOLE("(pad \"1\" smd rect (at 1 2) (size 1) (layers \"F.Cu\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library pad with a negative size", CHECK,
     WHOLE("(pad \"1\" smd rect (at 1 2) (size 1 -1) (layers \"F.Cu\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library pad without a layer", CHECK,
     WHOLE("(pad \"1\" smd rect (at 1 2) (size 1 1) (layers))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library pad number without quotes", CHECK,
     WHOLE("(pad 1 smd rect (at 1 2) (size 1 1) (layers \"F.Cu\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library round pad without a ratio", CHECK,
     WHOLE("(pad \"1\" smd roundrect (at 1 2) (size 1 1) (layers \"F.Cu\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library round pad with an empty ratio", CHECK,
     WHOLE("(pad \"1\" smd roundrect (at 1 2) (size 1 1) (layers \"F.Cu\") (roundrect_rrat"
         "io))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library round pad with a large ratio", CHECK,
     WHOLE("(pad \"1\" smd roundrect (at 1 2) (size 1 1) (layers \"F.Cu\") (roundrect_rrat"
         "io 0.6))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library hole", CHECK,
     WHOLE("(pad \"1\" thru_hole circle (at 1 2) (size 1 1) (drill 0.5) (layers \"*.Cu\" "
         "\"*.Mask\") (remove_unused_layers no))"),
     "", NULL, NO_MOTION},
    {"library oval hole", CHECK,
     WHOLE("(pad \"1\" thru_hole circle (at 1 2) (size 1 1) (drill oval 0.5 0.6 (offset 0.1 0)) (layers \"*.Cu\" "
         "\"*.Mask\") (remove_unused_layers no))"),
     "", NULL, NO_MOTION},
    {"library hole without a drill", CHECK,
     WHOLE("(pad \"1\" thru_hole circle (at 1 2) (size 1 1) (layers \"*.Cu\" \"*.Mask\")  "
         "(remove_unused_layers no))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library drill without a size", CHECK,
     WHOLE("(pad \"1\" thru_hole circle (at 1 2) (size 1 1) (drill) (layers \"*.Cu\" "
         "\"*.Mask\") (remove_unused_layers no))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library oval drill with one size", CHECK,
     WHOLE("(pad \"1\" thru_hole circle (at 1 2) (size 1 1) (drill oval 0.5) (layers \"*.Cu\" "
         "\"*.Mask\") (remove_unused_layers no))"),
     "", NULL, NO_MOTION},
    {"library oval drill without a size", CHECK,
     WHOLE("(pad \"1\" thru_hole circle (at 1 2) (size 1 1) (drill oval) (layers \"*.Cu\" "
         "\"*.Mask\") (remove_unused_layers no))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library surface pad with a hole", CHECK,
     WHOLE("(pad \"1\" smd circle (at 1 2) (size 1 1) (drill 0.5) (layers \"F.Cu\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library surface pad with an oval offset", CHECK,
     WHOLE("(pad \"1\" smd circle (at 1 2) (size 1 1) (drill oval (offset 0.1 0)) (layers \"F.Cu\"))"),
     "", NULL, NO_MOTION},
    {"library drill with two sizes", CHECK,
     WHOLE("(pad \"1\" thru_hole circle (at 1 2) (size 1 1) (drill 0.5 0.6) (layers \"*.Cu\" "
         "\"*.Mask\") (remove_unused_layers no))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library hole without its unused layers", CHECK,
     WHOLE("(pad \"1\" thru_hole circle (at 1 2) (size 1 1) (layers \"*.Cu\" \"*.Mask\") ("
         "drill 0.5))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library custom pad", CHECK,
     WHOLE("(pad \"1\" smd custom (at 1 2) (size 1 1) (layers \"F.Cu\") (options (clearanc"
         "e outline) (anchor circle)) (primitives (gr_line (start 0 0) (end 1 0) (width "
         "0.1))))"),
     "", NULL, NO_MOTION},
    {"library pad with a line of width 0", CHECK,
     WHOLE("(pad \"1\" smd custom (at 1 2) (size 1 1) (layers \"F.Cu\") (primitives (gr_line (start 0 0) (end 1 0) (width 0))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library pad with an open rect of width 0", CHECK,
     WHOLE("(pad \"1\" smd custom (at 1 2) (size 1 1) (layers \"F.Cu\") (primitives (gr_rect (start 0 0) (end 1 1) (width 0) (fill no))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library pad with a filled rect of width 0", CHECK,
     WHOLE("(pad \"1\" smd custom (at 1 2) (size 1 1) (layers \"F.Cu\") (primitives (gr_rect (start 0 0) (end 1 1) (width 0) (fill yes))))"),
     "", NULL, NO_MOTION},
    {"library pad with an open circle of width 0", CHECK,
     WHOLE("(pad \"1\" smd custom (at 1 2) (size 1 1) (layers \"F.Cu\") (primitives (gr_circle (center 0 0) (end 1 0) (width 0) (fill no))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library pad with a filled circle of width 0", CHECK,
     WHOLE("(pad \"1\" smd custom (at 1 2) (size 1 1) (layers \"F.Cu\") (primitives (gr_circle (center 0 0) (end 1 0) (width 0) (fill yes))))"),
     "", NULL, NO_MOTION},
    {"library pad with an arc of width 0", CHECK,
     WHOLE("(pad \"1\" smd custom (at 1 2) (size 1 1) (layers \"F.Cu\") (primitives (gr_arc (start 1 0) (mid 0.5 0.5) (end 0 0) (width 0))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library pad with an open poly of width 0", CHECK,
     WHOLE("(pad \"1\" smd custom (at 1 2) (size 1 1) (layers \"F.Cu\") (primitives (gr_poly (pts (xy 0 0) (xy 1 0) (xy 1 1)) (width 0) (fill no))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library pad with a filled poly of width 0", CHECK,
     WHOLE("(pad \"1\" smd custom (at 1 2) (size 1 1) (layers \"F.Cu\") (primitives (gr_poly (pts (xy 0 0) (xy 1 0) (xy 1 1)) (width 0) (fill yes))))"),
     "", NULL, NO_MOTION},
    {"library pad with a curve of width 0", CHECK,
     WHOLE("(pad \"1\" smd custom (at 1 2) (size 1 1) (layers \"F.Cu\") (primitives (gr_curve (pts (xy 0 0) (xy 1 0) (xy 1 1) (xy 2 1)) (width 0))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library pad stack with a line of width 0", CHECK,
     WHOLE(STACKED("(mode front_inner_back)" SHAPE("Inner") "(layer \"B.Cu\" (shape custom) (size 1 1) (options (anchor circle)) (primitives (gr_line (start 0 0) (end 1 0) (width 0))))")),
     NULL, "invalid_footprint", NO_MOTION},
    {"library pad stack with a line", CHECK,
     WHOLE(STACKED("(mode front_inner_back)" SHAPE("Inner") "(layer \"B.Cu\" (shape custom) (size 1 1) (options (anchor circle)) (primitives (gr_line (start 0 0) (end 1 0) (width 0.1))))")),
     "", NULL, NO_MOTION},
    {"library pad with shapes of width 0 without a fill list", CHECK,
     WHOLE("(pad \"1\" smd custom (at 1 2) (size 1 1) (layers \"F.Cu\") (primitives (gr_rect (start 0 0) (end 1 1) (width 0)) (gr_circle (center 0 0) (end 1 0) (width 0)) (gr_poly (pts (xy 0 0) (xy 1 0) (xy 1 1)) (width 0))))"),
     "", NULL, NO_MOTION},
    {"library custom pad without shapes", CHECK,
     WHOLE("(pad \"1\" smd custom (at 1 2) (size 1 1) (layers \"F.Cu\") (options (anchor c"
         "ircle)))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library custom pad with an empty anchor", CHECK,
     WHOLE("(pad \"1\" smd custom (at 1 2) (size 1 1) (layers \"F.Cu\") (options (anchor))"
         " (primitives (gr_line (start 0 0) (end 1 0) (width 0.1))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library pad stack with inner layers", CHECK,
     WHOLE(STACKED("(mode front_inner_back)" SHAPE("Inner") SHAPE("B.Cu"))),
     "", NULL, NO_MOTION},
    {"library pad stack without its back", CHECK,
     WHOLE(STACKED("(mode front_inner_back)" SHAPE("Inner"))),
     NULL, "invalid_footprint", NO_MOTION},
    {"library pad stack with a layer two times", CHECK,
     WHOLE(STACKED("(mode front_inner_back)" SHAPE("Inner") SHAPE("B.Cu") SHAPE("B.Cu"))),
     NULL, "invalid_footprint", NO_MOTION},
    {"library pad stack with each layer", CHECK,
     WHOLE(STACKED("(mode custom)" EACH_SHAPE)),
     "", NULL, NO_MOTION},
    {"library pad stack with a common inner layer", CHECK,
     WHOLE(STACKED("(mode custom)" SHAPE("Inner") SHAPE("B.Cu"))),
     NULL, "invalid_footprint", NO_MOTION},
    {"library pad stack without all layers", CHECK,
     WHOLE(STACKED("(mode custom)" SHAPE("In1.Cu") SHAPE("B.Cu"))),
     NULL, "invalid_footprint", NO_MOTION},
    {"library pad stack with a silkscreen", CHECK,
     WHOLE(STACKED("(mode custom)" EACH_SHAPE SHAPE("F.SilkS"))),
     NULL, "invalid_footprint", NO_MOTION},
    {"library pad stack of an unknown kind", CHECK,
     WHOLE(STACKED("(mode all)" SHAPE("Inner") SHAPE("B.Cu"))),
     NULL, "invalid_footprint", NO_MOTION},
    {"library zone", CHECK,
     WHOLE("(zone (layers \"*.Cu\") (hatch edge 0.5) (connect_pads (clearance 0)) (min_thi"
         "ckness 0.25) (fill (thermal_gap 0.5) (thermal_bridge_width 0.5)) (polygon (pts"
         " (xy 0 0) (xy 1 0) (xy 1 1))))"),
     "", NULL, NO_MOTION},
    {"library zone with the largest priority", CHECK,
     WHOLE("(zone (layers \"*.Cu\") (hatch edge 0.5) (priority 2147483647) (connect_pads (clearance 0))"
         " (min_thickness 0.25) (fill (thermal_gap 0.5) (thermal_bridge_width 0.5))"
         " (polygon (pts (xy 0 0) (xy 1 0) (xy 1 1))))"),
     "", NULL, NO_MOTION},
    {"library zone with a short priority", CHECK,
     WHOLE("(zone (layers \"*.Cu\") (hatch edge 0.5) (priority 999999999) (connect_pads (clearance 0))"
         " (min_thickness 0.25) (fill (thermal_gap 0.5) (thermal_bridge_width 0.5))"
         " (polygon (pts (xy 0 0) (xy 1 0) (xy 1 1))))"),
     "", NULL, NO_MOTION},
    {"library zone with a priority of more than 32 bits", CHECK,
     WHOLE("(zone (layers \"*.Cu\") (hatch edge 0.5) (priority 2147483648) (connect_pads (clearance 0))"
         " (min_thickness 0.25) (fill (thermal_gap 0.5) (thermal_bridge_width 0.5))"
         " (polygon (pts (xy 0 0) (xy 1 0) (xy 1 1))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library zone with a priority of 11 digits", CHECK,
     WHOLE("(zone (layers \"*.Cu\") (hatch edge 0.5) (priority 10000000000) (connect_pads (clearance 0))"
         " (min_thickness 0.25) (fill (thermal_gap 0.5) (thermal_bridge_width 0.5))"
         " (polygon (pts (xy 0 0) (xy 1 0) (xy 1 1))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library zone without a layer", CHECK,
     WHOLE("(zone  (hatch edge 0.5) (connect_pads (clearance 0)) (min_thickness 0.25) (fil"
         "l (thermal_gap 0.5) (thermal_bridge_width 0.5)) (polygon (pts (xy 0 0) (xy 1 0"
         ") (xy 1 1))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library zone without an outline", CHECK,
     WHOLE("(zone (layers \"*.Cu\") (hatch edge 0.5) (connect_pads (clearance 0)) (min_thi"
         "ckness 0.25) (fill (thermal_gap 0.5) (thermal_bridge_width 0.5)) )"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library zone with two layer lists", CHECK,
     WHOLE("(zone (layer \"F.Cu\") (layers \"F.Cu\") (hatch edge 0.5) (connect_pads (clear"
         "ance 0)) (min_thickness 0.25) (fill (thermal_gap 0.5) (thermal_bridge_width 0."
         "5)) (polygon (pts (xy 0 0) (xy 1 0) (xy 1 1))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library zone with an empty fill", CHECK,
     WHOLE("(zone (layers \"*.Cu\") (hatch edge 0.5) (connect_pads (clearance 0)) (min_thi"
         "ckness 0.25) (fill) (polygon (pts (xy 0 0) (xy 1 0) (xy 1 1))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library zone with an incomplete rule area", CHECK,
     WHOLE("(zone (layers \"*.Cu\") (hatch edge 0.5) (connect_pads (clearance 0)) (keepout"
         " (tracks allowed) (vias)) (min_thickness 0.25) (fill (thermal_gap 0.5) (therma"
         "l_bridge_width 0.5)) (polygon (pts (xy 0 0) (xy 1 0) (xy 1 1))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library model", CHECK,
     LAST("(model \"a.step\" (offset (xyz 0 0 0)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 0)"
         "))"),
     "", NULL, NO_MOTION},
    {"library model without numbers", CHECK,
     LAST("(model \"a.step\" (offset (xyz)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 0)))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library model without a scale", CHECK,
     LAST("(model \"a.step\" (offset (xyz 0 0 0)) (rotate (xyz 0 0 0)))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library two groups", CHECK,
     WHOLE("(group \"\" (members \"aaaaaaaa-0000-4000-8000-000000000001\")) (group \"\" (m"
         "embers \"aaaaaaaa-0000-4000-8000-000000000001\"))"),
     "", NULL, NO_MOTION},
    {"library group without members", CHECK,
     WHOLE("(group \"\" (members))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library jumpers", CHECK,
     WHOLE("(jumper_pad_groups (\"1\" \"2\") (\"3\" \"4\"))"),
     "", NULL, NO_MOTION},
    {"library embedded file", CHECK,
     LAST("(embedded_files (file (name \"a\") (type other) (data |KLUv|) (checksum \"0\")"
         "))"),
     "", NULL, NO_MOTION},
    {"library barcode without margins", CHECK,
     WHOLE("(barcode (at 0 0 0) (layer \"F.SilkS\") (size 40 40) (text \"x\") (text_height 1"
         ".27) (type qr) (ecc_level L) (hide no) (knockout no) (uuid \"b4eaa8ef-b34b-4e2f-"
         "bc9b-bcdc08165eb9\"))"),
     "", NULL, NO_MOTION},
    {"library barcode with margins", CHECK,
     WHOLE("(barcode (at 0 0 0) (layer \"F.SilkS\") (size 40 40) (text \"x\") (text_height 1"
         ".27) (type qr) (ecc_level L) (hide no) (knockout no) (margins 1 1) (uuid \"b4eaa"
         "8ef-b34b-4e2f-bc9b-bcdc08165eb9\"))"),
     "", NULL, NO_MOTION},
    {"library barcode of an unknown type", CHECK,
     WHOLE("(barcode (at 0 0 0) (layer \"F.SilkS\") (size 40 40) (text \"x\") (text_height 1"
         ".27) (type ean) (ecc_level L) (hide no) (knockout no) (uuid \"b4eaa8ef-b34b-4e2f"
         "-bc9b-bcdc08165eb9\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library table", CHECK,
     WHOLE("(table (column_count 2) (layer \"F.SilkS\") (border (external yes) (header yes) "
         "(stroke (width 0.1) (type solid))) (separators (rows yes) (cols yes) (stroke (wi"
         "dth 0.1) (type solid))) (column_widths 5 5) (row_heights 3) (cells (table_cell "
         "\"a\" (start 0 0) (end 5 3) (margins 0.1 0.1 0.1 0.1) (span 1 1) (layer \"F.Silk"
         "S\") (effects (font (size 1 1) (thickness 0.15)))) (table_cell \"b\" (start 5 0)"
         " (end 10 3) (margins 0.1 0.1 0.1 0.1) (span 1 1) (layer \"F.SilkS\") (effects (f"
         "ont (size 1 1) (thickness 0.15))))))"),
     "", NULL, NO_MOTION},
    {"library table without columns", CHECK,
     WHOLE("(table (column_count 0) (layer \"F.SilkS\") (border (external yes) (header yes) "
         "(stroke (width 0.1) (type solid))) (separators (rows yes) (cols yes) (stroke (wi"
         "dth 0.1) (type solid))) (column_widths 5 5) (row_heights 3) (cells (table_cell "
         "\"a\" (start 0 0) (end 5 3) (margins 0.1 0.1 0.1 0.1) (span 1 1) (layer \"F.Silk"
         "S\") (effects (font (size 1 1) (thickness 0.15)))) (table_cell \"b\" (start 5 0)"
         " (end 10 3) (margins 0.1 0.1 0.1 0.1) (span 1 1) (layer \"F.SilkS\") (effects (f"
         "ont (size 1 1) (thickness 0.15))))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library table with a wrong number of columns", CHECK,
     WHOLE("(table (column_count 1) (layer \"F.SilkS\") (border (external yes) (header yes) "
         "(stroke (width 0.1) (type solid))) (separators (rows yes) (cols yes) (stroke (wi"
         "dth 0.1) (type solid))) (column_widths 5 5) (row_heights 3) (cells (table_cell "
         "\"a\" (start 0 0) (end 5 3) (margins 0.1 0.1 0.1 0.1) (span 1 1) (layer \"F.Silk"
         "S\") (effects (font (size 1 1) (thickness 0.15)))) (table_cell \"b\" (start 5 0)"
         " (end 10 3) (margins 0.1 0.1 0.1 0.1) (span 1 1) (layer \"F.SilkS\") (effects (f"
         "ont (size 1 1) (thickness 0.15))))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library table without a height", CHECK,
     WHOLE("(table (column_count 2) (layer \"F.SilkS\") (border (external yes) (header yes) "
         "(stroke (width 0.1) (type solid))) (separators (rows yes) (cols yes) (stroke (wi"
         "dth 0.1) (type solid))) (column_widths 5 5) (row_heights 3 3) (cells (table_cell"
         " \"a\" (start 0 0) (end 5 3) (margins 0.1 0.1 0.1 0.1) (span 1 1) (layer \"F.Sil"
         "kS\") (effects (font (size 1 1) (thickness 0.15)))) (table_cell \"b\" (start 5 0"
         ") (end 10 3) (margins 0.1 0.1 0.1 0.1) (span 1 1) (layer \"F.SilkS\") (effects ("
         "font (size 1 1) (thickness 0.15))))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library table without all cells", CHECK,
     WHOLE("(table (column_count 2) (layer \"F.SilkS\") (border (external yes) (header yes) "
         "(stroke (width 0.1) (type solid))) (separators (rows yes) (cols yes) (stroke (wi"
         "dth 0.1) (type solid))) (column_widths 5 5) (row_heights 3) (cells (table_cell "
         "\"a\" (start 0 0) (end 5 3) (margins 0.1 0.1 0.1 0.1) (span 1 1) (layer \"F.Silk"
         "S\") (effects (font (size 1 1) (thickness 0.15))))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library table cell with a knockout word", CHECK,
     WHOLE("(table (column_count 2) (layer \"F.SilkS\") (border (external yes) (header yes) "
         "(stroke (width 0.1) (type solid))) (separators (rows yes) (cols yes) (stroke (wi"
         "dth 0.1) (type solid))) (column_widths 5 5) (row_heights 3) (cells (table_cell "
         "\"a\" (start 0 0) (end 5 3) (margins 0.1 0.1 0.1 0.1) (span 1 1) (layer \"F.Silk"
         "S\" knockout) (effects (font (size 1 1) (thickness 0.15)))) (table_cell \"b\" (s"
         "tart 5 0) (end 10 3) (margins 0.1 0.1 0.1 0.1) (span 1 1) (layer \"F.SilkS\") (e"
         "ffects (font (size 1 1) (thickness 0.15))))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library aligned dimension", CHECK,
     WHOLE("(dimension (type aligned) (layer \"Dwgs.User\") (uuid \"042ee7d8-4d8f-496e-8b34-"
         "cfeb6cffbc07\") (pts (xy 0 0) (xy 5 3)) (height 2) (format (prefix \"\") (suffix"
         " \"\") (units 0) (units_format 1) (precision 4)) (style (thickness 0.2) (arrow_l"
         "ength 1.27) (text_position_mode 0) (arrow_direction outward) (extension_height 0"
         ".58642) (extension_offset 0) (keep_text_aligned yes)) (gr_text \"0.2296 in\" (at"
         " 2.206094 1.989843 329.0362435) (layer \"Dwgs.User\") (uuid \"042ee7d8-4d8f-496e"
         "-8b34-cfeb6cffbc07\") (effects (font (size 1.27 1.27)))))"),
     "", NULL, NO_MOTION},
    {"library dimension with the most decimals", CHECK,
     WHOLE("(dimension (type aligned) (layer \"Dwgs.User\") (uuid \"042ee7d8-4d8f-496e-8b34-"
         "cfeb6cffbc07\") (pts (xy 0 0) (xy 5 3)) (height 2) (format (prefix \"\") (suffix"
         " \"\") (units 0) (units_format 1) (precision 9)) (style (thickness 0.2) (arrow_l"
         "ength 1.27) (text_position_mode 0) (arrow_direction outward) (extension_height 0"
         ".58642) (extension_offset 0) (keep_text_aligned yes)) (gr_text \"0.2296 in\" (at"
         " 2.206094 1.989843 329.0362435) (layer \"Dwgs.User\") (uuid \"042ee7d8-4d8f-496e"
         "-8b34-cfeb6cffbc07\") (effects (font (size 1.27 1.27)))))"),
     "", NULL, NO_MOTION},
    {"library dimension with too many decimals", CHECK,
     WHOLE("(dimension (type aligned) (layer \"Dwgs.User\") (uuid \"042ee7d8-4d8f-496e-8b34-"
         "cfeb6cffbc07\") (pts (xy 0 0) (xy 5 3)) (height 2) (format (prefix \"\") (suffix"
         " \"\") (units 0) (units_format 1) (precision 10)) (style (thickness 0.2) (arrow_l"
         "ength 1.27) (text_position_mode 0) (arrow_direction outward) (extension_height 0"
         ".58642) (extension_offset 0) (keep_text_aligned yes)) (gr_text \"0.2296 in\" (at"
         " 2.206094 1.989843 329.0362435) (layer \"Dwgs.User\") (uuid \"042ee7d8-4d8f-496e"
         "-8b34-cfeb6cffbc07\") (effects (font (size 1.27 1.27)))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library orthogonal dimension", CHECK,
     WHOLE("(dimension (type orthogonal) (layer \"Dwgs.User\") (uuid \"0b2385a7-3964-4779-b1"
         "9d-5d0907970b6f\") (pts (xy 0 0) (xy 5 3)) (height 2) (orientation 0) (format (p"
         "refix \"\") (suffix \"\") (units 0) (units_format 1) (precision 4)) (style (thic"
         "kness 0.2) (arrow_length 1.27) (text_position_mode 0) (arrow_direction outward) "
         "(extension_height 0.58642) (extension_offset 0) (keep_text_aligned yes)) (gr_tex"
         "t \"0.1969 in\" (at 2.5 0.57125 0) (layer \"Dwgs.User\") (uuid \"0b2385a7-3964-4"
         "779-b19d-5d0907970b6f\") (effects (font (size 1.27 1.27)))))"),
     "", NULL, NO_MOTION},
    {"library leader dimension", CHECK,
     WHOLE("(dimension (type leader) (layer \"Dwgs.User\") (uuid \"b8b09d3b-2107-407d-86f6-6"
         "7169ecdff78\") (pts (xy 0 0) (xy 5 3)) (format (prefix \"\") (suffix \"\") (unit"
         "s 0) (units_format 0) (precision 4) (override_value \"Leader\")) (style (thickne"
         "ss 0.2) (arrow_length 1.27) (text_position_mode 0) (text_frame 2) (extension_off"
         "set 0)) (gr_text \"Leader\" (at 0 0 0) (layer \"Dwgs.User\") (uuid \"b8b09d3b-21"
         "07-407d-86f6-67169ecdff78\") (effects (font (size 1.27 1.27)))))"),
     "", NULL, NO_MOTION},
    {"library center dimension", CHECK,
     WHOLE("(dimension (type center) (layer \"Dwgs.User\") (uuid \"d914ee85-3fc8-4912-b27c-b"
         "0d24da4a328\") (pts (xy 0 0) (xy 5 3)) (style (thickness 0.2) (arrow_length 1.27"
         ") (text_position_mode 0) (extension_offset 0) (keep_text_aligned yes)))"),
     "", NULL, NO_MOTION},
    {"library radial dimension", CHECK,
     WHOLE("(dimension (type radial) (layer \"Dwgs.User\") (uuid \"6ffe20b9-a239-4b3c-9b3f-4"
         "163385d05e4\") (pts (xy 0 0) (xy 5 3)) (leader_length 3.81) (format (prefix \"R "
         "\") (suffix \"\") (units 0) (units_format 0) (precision 4)) (style (thickness 0."
         "2) (arrow_length 1.27) (text_position_mode 0) (extension_offset 0) (keep_text_al"
         "igned yes)) (gr_text \"R 0.2296\" (at 0 0 -31) (layer \"Dwgs.User\") (uuid \"6ff"
         "e20b9-a239-4b3c-9b3f-4163385d05e4\") (effects (font (size 1.27 1.27)))))"),
     "", NULL, NO_MOTION},
    {"library radial dimension with an extension", CHECK,
     WHOLE("(dimension (type radial) (layer \"Dwgs.User\") (uuid \"6ffe20b9-a239-4b3c-9b3f-4"
         "163385d05e4\") (pts (xy 0 0) (xy 5 3)) (leader_length 3.81) (format (prefix \"R "
         "\") (suffix \"\") (units 0) (units_format 0) (precision 4)) (style (thickness 0."
         "2) (arrow_length 1.27) (text_position_mode 0) (extension_height 0.5) (extension_"
         "offset 0) (keep_text_aligned yes)) (gr_text \"R 0.2296\" (at 0 0 -31) (layer \"D"
         "wgs.User\") (uuid \"6ffe20b9-a239-4b3c-9b3f-4163385d05e4\") (effects (font (size"
         " 1.27 1.27)))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library radial dimension with a frame", CHECK,
     WHOLE("(dimension (type radial) (layer \"Dwgs.User\") (uuid \"6ffe20b9-a239-4b3c-9b3f-4"
         "163385d05e4\") (pts (xy 0 0) (xy 5 3)) (leader_length 3.81) (format (prefix \"R "
         "\") (suffix \"\") (units 0) (units_format 0) (precision 4)) (style (thickness 0."
         "2) (arrow_length 1.27) (text_position_mode 0) (text_frame 0) (extension_offset 0"
         ") (keep_text_aligned yes)) (gr_text \"R 0.2296\" (at 0 0 -31) (layer \"Dwgs.User"
         "\") (uuid \"6ffe20b9-a239-4b3c-9b3f-4163385d05e4\") (effects (font (size 1.27 1."
         "27)))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library center dimension with an extension", CHECK,
     WHOLE("(dimension (type center) (layer \"Dwgs.User\") (uuid \"d914ee85-3fc8-4912-b27c-b"
         "0d24da4a328\") (pts (xy 0 0) (xy 5 3)) (style (thickness 0.2) (arrow_length 1.27"
         ") (text_position_mode 0) (extension_height 0.5) (extension_offset 0) (keep_text_"
         "aligned yes)))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library center dimension with a height", CHECK,
     WHOLE("(dimension (type center) (layer \"Dwgs.User\") (uuid \"d914ee85-3fc8-4912-b27c-b"
         "0d24da4a328\") (pts (xy 0 0) (xy 5 3)) (height 2) (style (thickness 0.2) (arrow_"
         "length 1.27) (text_position_mode 0) (extension_offset 0) (keep_text_aligned yes)"
         "))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library aligned dimension without a height", CHECK,
     WHOLE("(dimension (type aligned) (layer \"Dwgs.User\") (uuid \"042ee7d8-4d8f-496e-8b34-"
         "cfeb6cffbc07\") (pts (xy 0 0) (xy 5 3)) (format (prefix \"\") (suffix \"\") (uni"
         "ts 0) (units_format 1) (precision 4)) (style (thickness 0.2) (arrow_length 1.27)"
         " (text_position_mode 0) (arrow_direction outward) (extension_height 0.58642) (ex"
         "tension_offset 0) (keep_text_aligned yes)) (gr_text \"0.2296 in\" (at 2.206094 1"
         ".989843 329.0362435) (layer \"Dwgs.User\") (uuid \"042ee7d8-4d8f-496e-8b34-cfeb6"
         "cffbc07\") (effects (font (size 1.27 1.27)))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library aligned dimension without an extension", CHECK,
     WHOLE("(dimension (type aligned) (layer \"Dwgs.User\") (uuid \"042ee7d8-4d8f-496e-8b34-"
         "cfeb6cffbc07\") (pts (xy 0 0) (xy 5 3)) (height 2) (format (prefix \"\") (suffix"
         " \"\") (units 0) (units_format 1) (precision 4)) (style (thickness 0.2) (arrow_l"
         "ength 1.27) (text_position_mode 0) (arrow_direction outward) (extension_offset 0"
         ") (keep_text_aligned yes)) (gr_text \"0.2296 in\" (at 2.206094 1.989843 329.0362"
         "435) (layer \"Dwgs.User\") (uuid \"042ee7d8-4d8f-496e-8b34-cfeb6cffbc07\") (effe"
         "cts (font (size 1.27 1.27)))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library aligned dimension without a format", CHECK,
     WHOLE("(dimension (type aligned) (layer \"Dwgs.User\") (uuid \"042ee7d8-4d8f-496e-8b34-"
         "cfeb6cffbc07\") (pts (xy 0 0) (xy 5 3)) (height 2) (style (thickness 0.2) (arrow"
         "_length 1.27) (text_position_mode 0) (arrow_direction outward) (extension_height"
         " 0.58642) (extension_offset 0) (keep_text_aligned yes)) (gr_text \"0.2296 in\" ("
         "at 2.206094 1.989843 329.0362435) (layer \"Dwgs.User\") (uuid \"042ee7d8-4d8f-49"
         "6e-8b34-cfeb6cffbc07\") (effects (font (size 1.27 1.27)))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library aligned dimension without a text", CHECK,
     WHOLE("(dimension (type aligned) (layer \"Dwgs.User\") (uuid \"042ee7d8-4d8f-496e-8b34-"
         "cfeb6cffbc07\") (pts (xy 0 0) (xy 5 3)) (height 2) (format (prefix \"\") (suffix"
         " \"\") (units 0) (units_format 1) (precision 4)) (style (thickness 0.2) (arrow_l"
         "ength 1.27) (text_position_mode 0) (arrow_direction outward) (extension_height 0"
         ".58642) (extension_offset 0) (keep_text_aligned yes)))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library image", CHECK,
     WHOLE("(image (at 3 4) (layer \"F.SilkS\") (data \"iVBORw0KGgoAAAANSUhEUgAAAAQAAAAECAIA"
         "AAAmkwkpAAAAHElEQVR4nGNgYGD4DwMMDA4OSJyG\" \"BiTOgQNwDgCobybdRRGGNgAAAABJRU5ErkJ"
         "ggg==\"))"),
     "", NULL, NO_MOTION},
    {"library image of an unknown type", CHECK,
     WHOLE("(image (at 3 4) (layer \"F.SilkS\") (data \"AAAAAAAAAAAAAAANSUhEUgAAAAQAAAAECAIA"
         "AAAmkwkpAAAAHElEQVR4nGNgYGD4DwMMDA4OSJyG\" \"BiTOgQNwDgCobybdRRGGNgAAAABJRU5ErkJ"
         "ggg==\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library image that is not in base 64", CHECK,
     WHOLE("(image (at 3 4) (layer \"F.SilkS\") (data \"iVBORw0KGgoAAAANSUhEUgAAAAQAAAAECAIA"
         "AAAmkwkpAAAAHElEQVR4nGNgYGD4DwMMDA4OSJyG\" \"B!TOgQNwDgCobybdRRGGNgAAAABJRU5ErkJ"
         "ggg==\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library point", CHECK,
     WHOLE("(point (at 1 2) (size 1) (layer \"F.Fab\"))"),
     "", NULL, NO_MOTION},
    {"library with four own layers", CHECK,
     OWN("(stackup (layer \"F.Cu\") (layer \"B.Cu\") (layer \"In1.Cu\") (layer \"In2.Cu\")"
         ")"),
     "", NULL, NO_MOTION},
    {"library with three own layers", CHECK,
     OWN("(stackup (layer \"F.Cu\") (layer \"B.Cu\") (layer \"In1.Cu\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library with a gap in its own layers", CHECK,
     OWN("(stackup (layer \"F.Cu\") (layer \"B.Cu\") (layer \"In3.Cu\") (layer \"In2.Cu\")"
         ")"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library without its own back layer", CHECK,
     OWN("(stackup (layer \"F.Cu\") (layer \"In3.Cu\") (layer \"In1.Cu\") (layer \"In2.Cu"
         "\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library with a silkscreen as own layer", CHECK,
     OWN("(stackup (layer \"F.Cu\") (layer \"B.Cu\") (layer \"In1.Cu\") (layer \"F.SilkS\""
         "))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library without own layers", CHECK,
     OWN("(stackup)"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library text box with a knockout word", CHECK,
     WHOLE("(fp_text_box \"A\" (start 0 0) (end 5 3) (margins 1 1 1 1) (layer \"F.SilkS\" kn"
         "ockout) (effects (font (size 1 1) (thickness 0.15))) (border yes) (stroke (width"
         " 0.1) (type solid)) (knockout no))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library line with its UUID first", CHECK,
     WHOLE("(fp_line (uuid \"aaaaaaaa-0000-4000-8000-000000000001\") (start 0 0) (end 1 0) ("
         "stroke (width 0.1) (type solid)) (layer \"F.Fab\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library line with its layer first", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0) (layer \"F.Fab\") (stroke (width 0.1) (type solid"
         ")))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library with a line and then its jumpers", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0) (stroke (width 0.1) (type solid)) (layer \"F.Fab"
         "\")) (jumper_pad_groups (\"1\" \"2\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library with its shapes in another order", CHECK,
     WHOLE("(fp_text user \"A\" (at 0 0 0) (layer \"F.Fab\") (effects (font (size 1 1)))) (f"
         "p_line (start 0 0) (end 1 0) (stroke (width 0.1) (type solid)) (layer \"F.Fab\")"
         ")"),
     "", NULL, NO_MOTION},
    {"library pads with other layers", LIBRARY,
     KEEP("(pad \"2\" thru_hole circle (at 0 2) (size 1 1) (drill 0.5) (layers \"In1.Cu\" \"*.M"
         "ask\")) (pad \"3\" thru_hole circle (at 1 2) (size 1 1) (drill 0.5) (layers \"F.Cu\""
         " \"B.Cu\" \"In1.Cu\" \"In5.Cu\" \"F.Fab\")) (pad \"4\" thru_hole circle (at 2 2) (si"
         "ze 1 1) (drill 0.5) (layers \"F.Mask\")) (pad \"5\" np_thru_hole circle (at 3 2) (si"
         "ze 1 1) (drill 0.5) (layers \"F.Cu\" \"In5.Cu\")) (pad \"6\" smd circle (at 4 2) (si"
         "ze 1 1) (layers \"In5.Cu\")) (pad \"7\" smd circle (at 5 2) (size 1 1) (layers \"Use"
         "r.9\" \"F.Paste\" \"F.Mask\" \"F.Cu\")) (pad \"8\" smd circle (at 6 2) (size 1 1) (l"
         "ayers \"F.Mask\" \"B.Cu\" \"B.Mask\" \"F.Cu\" \"In5.Cu\")) (pad \"9\" connect circle"
         " (at 7 2) (size 1 1) (layers \"B.Cu\" \"In1.Cu\" \"F.Cu\"))"),
     KEEP("(pad \"2\" thru_hole circle (at 0 2) (size 1 1) (drill 0.5) (layers \"*.Cu\" \"*.Mas"
         "k\")) (pad \"3\" thru_hole circle (at 1 2) (size 1 1) (drill 0.5) (layers \"*.Cu\" "
         "\"F.Fab\")) (pad \"\" thru_hole circle (at 2 2) (size 1 1) (drill 0.5) (layers \"*.C"
         "u\" \"F.Mask\")) (pad \"\" np_thru_hole circle (at 3 2) (size 1 1) (drill 0.5) (laye"
         "rs \"F.Cu\" \"In5.Cu\")) (pad \"6\" smd circle (at 4 2) (size 1 1) (layers \"In5.Cu"
         "\")) (pad \"7\" smd circle (at 5 2) (size 1 1) (layers \"F.Cu\" \"F.Mask\" \"F.Paste"
         "\" \"User.9\")) (pad \"8\" smd circle (at 6 2) (size 1 1) (layers \"*.Cu\" \"*.Mask"
         "\")) (pad \"9\" connect circle (at 7 2) (size 1 1) (layers \"*.Cu\"))"),
     NULL, NO_MOTION},
    {"library text box without a line", CHECK,
     WHOLE("(fp_text_box \"A\" (start 0 0) (end 5 3) (margins 1 1 1 1) (layer \"F.SilkS\") (effe"
         "cts (font (size 1 1) (thickness 0.15))) (border yes) (stroke (width -0.000001) (type"
         " solid)) (knockout no))"),
     "", NULL, NO_MOTION},
    {"library line with a width below 0", CHECK,
     WHOLE("(fp_line (start 0 0) (end 5 0) (stroke (width -0.1) (type solid)) (layer \"F.Fab\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library jumper group without a pad", CHECK,
     KEEP(" (duplicate_pad_numbers_are_jumpers no)"
          " (jumper_pad_groups (\"1\" \"2\") ()) (embedded_fonts no)"),
     "", NULL, NO_MOTION},
    {"library text box with corners and an angle of 90", CHECK,
     WHOLE("(fp_text_box \"A\" (start 0 0) (end 5 3) (margins 0 0 0 0) (angle 90) (layer \"F."
         "Fab\") (effects (font (size 1 1) (thickness 0.1))) (border yes) (stroke (width "
         "0.1) (type solid)) (knockout no))"),
     "", NULL, NO_MOTION},
    {"library text box with points and an angle of 20", CHECK,
     WHOLE("(fp_text_box \"A\" (pts (xy 0 0) (xy 5 0) (xy 5 3) (xy 0 3)) (margins 0 0 0 0) ("
         "angle 20) (layer \"F.Fab\") (effects (font (size 1 1) (thickness 0.1))) (border "
         "yes) (stroke (width 0.1) (type solid)) (knockout no))"),
     "", NULL, NO_MOTION},
    {"library text box with corners and an angle of 20", CHECK,
     WHOLE("(fp_text_box \"A\" (start 0 0) (end 5 3) (margins 0 0 0 0) (angle 20) (layer \"F."
         "Fab\") (effects (font (size 1 1) (thickness 0.1))) (border yes) (stroke (width "
         "0.1) (type solid)) (knockout no))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library text box with corners and an angle of -45", CHECK,
     WHOLE("(fp_text_box \"A\" (start 0 0) (end 5 3) (margins 0 0 0 0) (angle -45) (layer \"F"
         ".Fab\") (effects (font (size 1 1) (thickness 0.1))) (border yes) (stroke (width"
         " 0.1) (type solid)) (knockout no))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library table cell with corners and an angle of 0", CHECK,
     WHOLE("(table (column_count 1) (layer \"F.SilkS\") (border (external no) (header no) (s"
         "troke (width 0.1) (type solid))) (separators (rows no) (cols no) (stroke (widt"
         "h 0.1) (type solid))) (column_widths 5) (row_heights 3) (cells (table_cell \"a\""
         " (start 0 0) (end 5 3) (margins 1 1 1 1) (span 1 1) (angle 0) (layer \"F.SilkS\""
         ") (effects (font (size 1 1) (thickness 0.15))))))"),
     "", NULL, NO_MOTION},
    {"library table cell with corners and an angle of 20", CHECK,
     WHOLE("(table (column_count 1) (layer \"F.SilkS\") (border (external no) (header no) (s"
         "troke (width 0.1) (type solid))) (separators (rows no) (cols no) (stroke (widt"
         "h 0.1) (type solid))) (column_widths 5) (row_heights 3) (cells (table_cell \"a\""
         " (start 0 0) (end 5 3) (margins 1 1 1 1) (span 1 1) (angle 20) (layer \"F.SilkS"
         "\") (effects (font (size 1 1) (thickness 0.15))))))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library line on F.Cu and F.Mask", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0) (stroke (width 0.1) (type solid)) (layers \"F.Cu"
         "\" \"F.Mask\"))"),
     "", NULL, NO_MOTION},
    {"library line on B.Cu and B.Mask", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0) (stroke (width 0.1) (type solid)) (layers \"B.Cu"
         "\" \"B.Mask\"))"),
     "", NULL, NO_MOTION},
    {"library line on F.SilkS and F.Mask", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0) (stroke (width 0.1) (type solid)) (layers \"F.Si"
         "lkS\" \"F.Mask\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library line on F.Cu and B.Mask", CHECK,
     WHOLE("(fp_line (start 0 0) (end 1 0) (stroke (width 0.1) (type solid)) (layers \"F.Cu"
         "\" \"B.Mask\"))"),
     NULL, "invalid_footprint", NO_MOTION},
    {"library parts with nets and locks", LIBRARY,
     KEEP(" (fp_line (start 0 0) (end 1 0) (locked yes) (layer \"F.Cu\") (net \"GND\")) (fp_t"
         "ext user \"a\" (at 0 0 0) (locked yes) (layer \"F.Fab\")) (pad \"1\" smd rect (at 1 "
         "2) (locked yes) (size 1 1) (layers \"F.Cu\") (net \"GND\")) (zone (net \"GND\") (loc"
         "ked yes) (layer \"F.Cu\")) (group \"g\" (locked yes) (members))"),
     KEEP(" (fp_line (start 0 0) (end 1 0) (layer \"F.Cu\")) (fp_text user \"a\" (at 0 0 0) ("
         "layer \"F.Fab\")) (pad \"1\" smd rect (at 1 2) (size 1 1) (layers \"F.Cu\")) (zone ("
         "layer \"F.Cu\")) (group \"g\" (members))"), NULL, NO_MOTION},
    {"library field with a lock", CHECK,
     WHOLE("(property \"A\" \"B\" (locked yes) (at 0 0 0) (layer \"F.Fab\") (effects (font (size"
         " 1 1) (thickness 0.1))))"),
     "", NULL, NO_MOTION},
    {"flip a text box with outlines", MOVE,
     "(gr_text_box \"A\" (start 1 0) (end 3 1) (layer \"Dwgs.User\")"
         " (render_cache \"A\" 0 (polygon (pts (xy 1 0)))))",
     "(gr_text_box \"A\" (start -1 0) (end -3 1) (layer \"Dwgs.User\"))", NULL, FLIP},
    {"library hole with an offset on a missing layer", LIBRARY,
     KEEP("(pad \"1\" thru_hole circle (at 1 2) (size 1 1) (drill 0.5 (offset 0 0)) (layers \"*.Cu\")"
          " (remove_unused_layers no) (padstack (mode custom)" " (layer \"In1.Cu\" (shape rect) (size 1 1)) (layer \"In5.Cu\" (shape rect) (size 1 1) (offset 0.1 0)) (layer \"B.Cu\" (shape rect) (size 1 1))" "))"),
     KEEP("(pad \"1\" thru_hole circle (at 1 2) (size 1 1) (drill 0.5) (layers \"*.Cu\")"
          " (remove_unused_layers no) (padstack (mode custom)" " (layer \"In1.Cu\" (shape rect) (size 1 1)) (layer \"B.Cu\" (shape rect) (size 1 1))" "))"), NULL, NO_MOTION},
    {"library surface pad with an offset on a missing layer", LIBRARY,
     KEEP("(pad \"1\" smd rect (at 1 2) (size 1 1) (drill (offset 0 0)) (layers \"F.Cu\")"
          " (padstack (mode custom) (layer \"In5.Cu\" (shape rect) (size 1 1) (offset 0.1 0))))"),
     KEEP("(pad \"1\" smd rect (at 1 2) (size 1 1) (layers \"F.Cu\") (padstack (mode custom)))"),
     NULL, NO_MOTION},
    {"library surface pads with an oval form without a size", LIBRARY,
     KEEP("(pad \"1\" smd rect (at 1 2) (size 1 1) (drill oval (offset 0 0)) (layers \"F.Cu\"))"
          " (pad \"2\" smd rect (at 1 2) (size 1 1) (drill oval) (layers \"F.Cu\"))"
          " (pad \"3\" smd rect (at 1 2) (size 1 1) (drill oval (offset 0.2 0)) (layers \"F.Cu\"))"
          " (pad \"4\" thru_hole oval (at 1 2) (size 2 1) (drill oval 1 0.5 (offset 0 0)) (layers \"*.Cu\"))"),
     KEEP("(pad \"1\" smd rect (at 1 2) (size 1 1) (layers \"F.Cu\"))"
          " (pad \"2\" smd rect (at 1 2) (size 1 1) (layers \"F.Cu\"))"
          " (pad \"3\" smd rect (at 1 2) (size 1 1) (drill oval (offset 0.2 0)) (layers \"F.Cu\"))"
          " (pad \"4\" thru_hole oval (at 1 2) (size 2 1) (drill oval 1 0.5) (layers \"*.Cu\"))"),
     NULL, NO_MOTION},
    {"library hole with an offset on a layer", LIBRARY,
     KEEP("(pad \"1\" thru_hole circle (at 1 2) (size 1 1) (drill 0.5 (offset 0 0)) (layers \"*.Cu\")"
          " (remove_unused_layers no) (padstack (mode custom)" " (layer \"In1.Cu\" (shape rect) (size 1 1)) (layer \"B.Cu\" (shape rect) (size 1 1) (offset 0.1 0))" "))"),
     KEEP("(pad \"1\" thru_hole circle (at 1 2) (size 1 1) (drill 0.5 (offset 0 0)) (layers \"*.Cu\")"
          " (remove_unused_layers no) (padstack (mode custom)" " (layer \"In1.Cu\" (shape rect) (size 1 1)) (layer \"B.Cu\" (shape rect) (size 1 1) (offset 0.1 0))" "))"), NULL, NO_MOTION},
    {"library hole with an offset on the inner layers", LIBRARY,
     KEEP("(pad \"1\" thru_hole circle (at 1 2) (size 1 1) (drill 0.5 (offset 0 0)) (layers \"*.Cu\")"
          " (remove_unused_layers no) (padstack (mode custom)" " (layer \"Inner\" (shape rect) (size 1 1) (offset 0.1 0)) (layer \"B.Cu\" (shape rect) (size 1 1))" "))"),
     KEEP("(pad \"1\" thru_hole circle (at 1 2) (size 1 1) (drill 0.5 (offset 0 0)) (layers \"*.Cu\")"
          " (remove_unused_layers no) (padstack (mode custom)" " (layer \"Inner\" (shape rect) (size 1 1) (offset 0.1 0)) (layer \"B.Cu\" (shape rect) (size 1 1))" "))"), NULL, NO_MOTION},
    {"library with a second footprint", CHECK, WHOLE("") " (footprint \"B\")", NULL,
     "invalid_footprint", NO_MOTION},
    {"library without an end", CHECK, "(footprint \"P\" (version 20260206)", NULL,
     "invalid_footprint", NO_MOTION},
    {"library without its last lists", CHECK, KEEP(""), NULL, "invalid_footprint", NO_MOTION},
    /* Members of a group */
    {"leave a group", LEAVE, "(group \"\" " U1 " (members \"" "a0000000-0000-4000-8000-000000000001"
     "\" \"" "b0000000-0000-4000-8000-000000000001" "\"))",
     "(group \"\" " U1 " (members \"" "a0000000-0000-4000-8000-000000000001" "\"))", NULL,
     "B0000000-0000-4000-8000-000000000001", STEP(0, 0)},
    {"leave another group", LEAVE, "(group \"\" " U1 " (members \"" "a0000000-0000-4000-8000-000000000001" "\"))",
     NULL, "edit_unsupported", "b0000000-0000-4000-8000-000000000001", STEP(0, 0)}
};

static CpObjectText text_of(const char *value)
{
    CpObjectText text = {value, strlen(value)};
    return text;
}

static void fail(const char *label, const char *detail)
{
    failures++;
    printf("FAIL %s: %s\n", label, detail);
}

static bool run_row(const Row *row, CpText *out, CpError *error)
{
    static const CpObjectPlace place = {{10 * MM, 20 * MM}, 90 * CP_OBJECT_DEGREE};
    CpObjectText in = text_of(row->in);
    bool empty = false;
    switch (row->action) {
    case MOVE:
        return cp_object_move(in, &row->motion, &layers, out, error);
    case CHILD:
        return cp_object_move_child(in, &place, &row->motion, &layers, out, error);
    case CORNERS:
        return cp_object_add_corners(in, out);
    case LOCK:
        return cp_object_set_locked(in, true, out, error);
    case UNLOCK:
        return cp_object_set_locked(in, false, out, error);
    case TEXT:
        return cp_object_set_text(in, row->value, out, error);
    case HIDE:
        return cp_object_set_hidden(in, true, out, error);
    case SHOW:
        return cp_object_set_hidden(in, false, out, error);
    case LAYER:
        return cp_object_set_layer(in, row->value, out, error);
    case NET:
        return cp_object_set_net(in, row->value, out, error);
    case WIDTH:
        return cp_object_set_width(in, row->width, out, error);
    case VIA:
        return cp_object_set_via(in, row->width, row->drill, out, error);
    case POINTS:
        return cp_object_set_points(in, &outline[row->first], row->points, out, error);
    case LIBRARY:
        return cp_object_library_read(in, &layers, out, error);
    case CHECK:
        return cp_object_library_check(in, &layers, error);
    case LEAVE:
        return cp_object_remove_member(in, row->value, &empty, out, error);
    default:
        return false;
    }
}

/* Each result must also be the same after a text before it, because a batch
 * collects its texts in one buffer. With less space, no result is complete. */
static void check_row(const Row *row)
{
    static char data[TEXT_CAP];
    CpText out;
    CpError error = {0};
    cp_text_init(&out, data, sizeof data);
    cp_text_add(&out, "before");
    size_t start = out.len;
    bool done = run_row(row, &out, &error);
    if (row->out == NULL) {
        if (done || !cp_text_is(error.reason, row->reason)) {
            fail(row->label, done ? data + start : error.reason);
        }
        return;
    }
    if (!done || out.failed || !cp_text_is(data + start, row->out)
        || memcmp(data, "before", start) != 0) {
        fail(row->label, done ? data + start : error.reason);
        return;
    }
    size_t need = out.len + 1U;
    cp_text_init(&out, data, need - 1U);
    cp_text_add(&out, "before");
    if (run_row(row, &out, &error) && !out.failed) {
        fail(row->label, "a result without enough space");
    }
}

typedef struct {
    const char *in;
    const char *out;
} Angle;

static void test_angles(void)
{
    static const Angle angles[] = {{"0", "0"}, {"-90", "-90"}, {"45.5", "45.5"},
        {"0.0000000001", "1e-10"}, {"1e-05", "1e-05"}, {"-0.0000123", "-1.23e-05"}, {"0.0001", "0.0001"}, {"1.5e+02", "150"}, {"-0", "0"},
        {"3e2", "300"}, {"359.9999999999", "0"}, {"359.999999", "359.999999"}, {"12.3456789", "12.3456789"}, {"", NULL}, {"-", NULL}, {".", NULL},
        {"1e", NULL}, {"1e+", NULL}, {"1ex", NULL}, {"1e9999", NULL}, {"4000000", NULL},
        {"1x", NULL}, {"1.2.3", NULL}};
    for (size_t i = 0U; i < sizeof angles / sizeof angles[0]; ++i) {
        char data[64];
        CpText out;
        int64_t angle = 0;
        cp_text_init(&out, data, sizeof data);
        bool read = cp_object_angle_parse(angles[i].in, strlen(angles[i].in), &angle);
        if (read) {
            cp_object_angle_add(&out, angle);
        }
        if (read != (angles[i].out != NULL) || (read && !cp_text_is(data, angles[i].out))) {
            fail(angles[i].in, read ? data : "not read");
        }
    }
}

/* A library footprint has no checked numbers. */
static void test_lengths(void)
{
    static const char *const good[] = {"1", "-1.0", ".1e1", "1.", "10e-1", "1E+0"};
    static const char *const wrong[] = {"", "-", ".", "1.2.3", "1e", "1e+", "20_track", "1e((((",
                                        "+1", "e5", "\"1\""};
    int32_t nm = 0;
    for (size_t i = 0U; i < sizeof good / sizeof good[0]; ++i) {
        if (!cp_object_length_parse(text_of(good[i]), &nm) || (nm != MM && nm != -MM)) {
            fail("length", good[i]);
        }
    }
    for (size_t i = 0U; i < sizeof wrong / sizeof wrong[0]; ++i) {
        if (cp_object_length_parse(text_of(wrong[i]), &nm)) {
            fail("length", wrong[i]);
        }
    }
}

/* A layer table that is not complete is not used. */
static void test_layers(void)
{
    static const char *const wrong[] = {"(layers (0 \"F.Cu\" signal)", "(layers)",
                                        "(layers (1 \"F.Mask\" user))", "(layers (0))"};
    static CpObjectLayers other;
    for (size_t i = 0U; i < sizeof wrong / sizeof wrong[0]; ++i) {
        if (cp_object_layers_read(text_of(wrong[i]), &other)) {
            fail("layer table", wrong[i]);
        }
    }
    if (!cp_object_layer_known(&layers, text_of("User.1"))
        || cp_object_layer_known(&layers, text_of("User.3"))
        || !cp_object_layer_named(&layers, "User.1")
        || cp_object_layer_named(&layers, "\"User.1\"")
        || cp_object_layer_named(&layers, "")
        || cp_object_layer_copper(&layers, text_of("\"B.Cu\"")) != 2U) {
        fail("layer table", "names");
    }
}

/* The table of the UUIDs is in their order, and equal ones are counted. */
static void test_uuids(void)
{
    enum { COUNT = 61, SIZE = CP_OBJECT_UUID_RECORD };
    static char records[COUNT * SIZE + 1];
    char wanted[SIZE + 1];
    for (size_t i = 0U; i < (size_t)COUNT; ++i) {
        /* Each number from 0 to 59 one time, and 0 a second time. */
        (void)snprintf(&records[i * (size_t)SIZE], (size_t)SIZE + 1U, " \"%036lu\"",
                       (unsigned long)((i * 7U) % 60U));
    }
    cp_object_uuids_sort(records, (size_t)COUNT);
    for (size_t i = 0U; i <= 60U; ++i) {
        size_t count = i == 0U ? 2U : 1U;
        (void)snprintf(wanted, sizeof wanted, " \"%036lu\"", (unsigned long)i);
        if (cp_object_uuids_count(records, (size_t)COUNT, wanted) != (i == 60U ? 0U : count)) {
            fail("count of a UUID", wanted);
        }
    }
    if (cp_object_uuids_count(records, 0U, wanted) != 0U) {
        fail("count of a UUID", "in an empty table");
    }
}

int main(void)
{
    if (!cp_object_layers_read(text_of(table), &layers)) {
        fail("layer table", "not read");
    }
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        check_row(&rows[i]);
    }
    test_angles();
    test_lengths();
    test_layers();
    test_uuids();
    printf("%lu rows, %d failures\n", (unsigned long)(sizeof rows / sizeof rows[0]), failures);
    return failures == 0 ? 0 : 1;
}
