#ifndef COPPERLINE_FAB_H
#define COPPERLINE_FAB_H

#include "board_index.h"
#include "drill_read.h"
#include "fab_files.h"
#include "fab_netlist.h"
#include "fab_profile.h"
#include "fab_sweep.h"
#include "fab_table.h"
#include "gerber_grid.h"

/* The memory of one fabrication check. It is one object, because only one check
 * runs at a time. See docs/fabrication-check.md for the checks. */

enum {
    CP_FAB_MAX_PLACED = 16384,
    CP_FAB_MAX_ROTATIONS = 1024,
    CP_FAB_SLOTS = 1048576,
    CP_FAB_MAX_TIES = 1024,
    CP_FAB_MAX_OUTLINE = 8192,
    /* The error of a measured distance. A drill file has steps of 0.001 mm. */
    CP_FAB_MEASURE_NM = 1000,
    /* The tolerance of each shape. KiCad draws the round parts of a free shape as
     * straight lines that are at most 0.005 mm away. */
    CP_FAB_SHAPE_NM = 6000,
    /* The netlist rounds a position to 0.0001 inch. */
    CP_FAB_POSITION_NM = 3000
};

/* The objects of one copper layer in the store. */
typedef struct {
    size_t file;
    size_t first;
    size_t end;
    bool complete;
    /* Why the layer is not complete. */
    CpFabCode reason;
    unsigned decimals;
} CpFabLayer;

/* One row of the placement file. The angle is in 10^-6 degrees,
 * counterclockwise as in KiCad. The names are positions in the store. */
typedef struct {
    uint32_t reference;
    uint32_t value;
    uint32_t footprint;
    CpGerberPoint at;
    int32_t angle;
    bool bottom;
    /* The rotation record of the part, or UINT32_MAX. */
    uint32_t record;
} CpFabPlaced;

/* One part of the BOM. */
typedef struct {
    uint32_t reference;
    uint32_t value;
    uint32_t footprint;
} CpFabBought;

/* How the assembler places one footprint. All angles are in 10^-6 degrees.
 * correction is added to the angle of KiCad. pin_angle is the direction from the
 * middle of the part to the pin, at the angle 0 of the assembler and seen from
 * the top of the board. reviewed is true when the digest of the review fits. */
typedef struct {
    char footprint[CP_NAME_CAP];
    char value[CP_NAME_CAP];
    char pin[CP_FAB_ID_CAP];
    char source[CP_FAB_TEXT_CAP];
    char evidence[CP_FAB_TEXT_CAP];
    char reviewer[CP_FAB_TEXT_CAP];
    int32_t correction;
    int32_t pin_angle;
    bool top;
    bool bottom;
    bool clockwise;
    bool reviewed;
    char digest[32];
} CpFabRotation;

/* A net that a net tie of the board connects. */
typedef struct {
    uint32_t part;
    uint32_t net;
} CpFabTie;

/* What the board says about the offset of a pad from its position. */
typedef enum {
    CP_FAB_OFFSET_UNKNOWN = 0,
    CP_FAB_OFFSET_KNOWN,
    /* Pads with the same name have different offsets. */
    CP_FAB_OFFSET_MIXED
} CpFabOffset;

/* A pad of the Gerber files with the names that the netlist gives it. */
typedef struct {
    uint32_t part;
    uint32_t pin;
    uint32_t object;
    /* The position of the pad in the netlist, if the board gives it. The copper can
     * have an offset from it. */
    CpGerberPoint at;
    CpFabOffset offset;
} CpFabPadName;

/* What the files say about the copper with the name of a point. */
typedef enum {
    /* No copper has this name near the point. */
    CP_FAB_NAMED_NONE = 0,
    /* It is near the point, but nothing says if its offset is correct. */
    CP_FAB_NAMED_NEAR,
    /* It is at the point. */
    CP_FAB_NAMED_HERE,
    /* The point is at the position of the pad. Pads with one number can cover each other. */
    CP_FAB_NAMED_MIDDLE
} CpFabNamed;

/* If the contact of two points is inside one pin. */
typedef enum {
    CP_FAB_PIN_OTHER = 0,
    CP_FAB_PIN_SAME,
    /* The names in the package are not complete. */
    CP_FAB_PIN_UNKNOWN
} CpFabOnePin;

/* What the contact of two objects of one layer means. */
typedef enum {
    /* They are one piece of copper. */
    CP_FAB_TOUCH_JOIN = 0,
    /* The copper of a net tie, which connects two nets on purpose. */
    CP_FAB_TOUCH_TIE,
    /* The copper of a net tie, but the net is not one of its nets. */
    CP_FAB_TOUCH_FOREIGN
} CpFabTouch;

/* The mask at a via, as far as the board says it. */
typedef enum {
    CP_FAB_VIA_UNKNOWN = 0,
    CP_FAB_VIA_COVERED,
    CP_FAB_VIA_OPEN
} CpFabViaMask;

/* The margins of the mask and the paste and the ratio of the paste, in nm and
 * 10^-6: the values of the board, and of the last footprint. joined is true when
 * KiCad joins openings that are near each other. */
enum { CP_FAB_SETTINGS = 3 };
/* known is false for a value that cannot be read. */
typedef struct {
    int32_t value;
    bool known;
} CpFabSetting;
typedef struct {
    uint32_t footprint;
    CpFabSetting board[CP_FAB_SETTINGS];
    CpFabSetting part[CP_FAB_SETTINGS];
    /* The setting of the board for its vias, on the top and on the bottom. */
    CpFabViaMask vias[2];
    bool joined;
} CpFabMargins;

/* The lines of the free shapes of one custom pad, so that the comparison does not
 * calculate them again for each point. */
enum { CP_FAB_EDGES = 4096 };
typedef struct {
    CpFabLocal from[CP_FAB_EDGES];
    CpFabLocal to[CP_FAB_EDGES];
    size_t count;
} CpFabEdges;

/* The outline of the board as straight sides, in the coordinates of the Gerber files. */
enum { CP_FAB_OUTLINE_SIDES = 131072 };
typedef struct {
    CpFabLocal a;
    CpFabLocal b;
    /* How far the curve can be from the side. */
    double bend;
} CpFabOutlineSide;
/* One shape with the box around its sides. */
typedef struct {
    CpFabLocal low;
    CpFabLocal high;
    double bend;
    uint32_t first;
    uint32_t count;
    int32_t width;
} CpFabOutlineShape;
typedef struct {
    CpFabOutlineShape shapes[CP_FAB_MAX_OUTLINE];
    size_t shape_count;
    CpFabOutlineSide sides[CP_FAB_OUTLINE_SIDES];
    size_t side_count;
    bool full;
    /* KiCad does not draw an arc of a polygon as the board has it. */
    bool far_arc;
} CpFabOutline;

typedef struct {
    CpFabFiles files;
    /* The first package of a comparison. */
    CpFabFiles other_files;
    CpFabStack stack;
    int32_t thickness;
    char job_project[CP_GERBER_PROJECT_CAP];
    CpGerberStore store;
    CpGerberTables tables;
    CpGerberGrid grid;
    CpGerberHits hits;
    CpDrillList drills;
    CpFabNetlist netlist;
    /* All drill files and the netlist were read. */
    bool drills_ready;
    bool netlist_ready;
    /* The origin of the netlist in the coordinates of the drill files. */
    CpGerberPoint netlist_origin;
    CpFabLayer layers[CP_FAB_MAX_LAYERS];
    size_t layer_count;
    bool copper_ready;
    /* The copper files have the names of nets. */
    bool has_nets;
    /* The connections: the parent of each object, and the first object that
     * touches each point of the netlist and each hole. */
    uint32_t parents[CP_GERBER_MAX_OBJECTS];
    uint32_t point_objects[CP_FAB_MAX_POINTS];
    uint32_t hole_objects[CP_DRILL_MAX_HOLES];
    /* The net and one point of each piece of copper, for the root object. */
    uint32_t piece_points[CP_GERBER_MAX_OBJECTS];
    uint32_t order[CP_FAB_MAX_POINTS];
    /* The holes by rising x of their middle. */
    uint32_t hole_order[CP_DRILL_MAX_HOLES];
    /* The pads of the outer layers, to find the origin of the netlist: those with
     * a part and a pin, in the order of these names, and the others. */
    CpFabPadName pad_names[CP_DRILL_MAX_HOLES];
    size_t pad_name_count;
    CpDrillList pads;
    uint32_t pad_order[CP_DRILL_MAX_HOLES];
    /* The position of the board that is the origin of the Gerber files. The
     * package does not give it reliably, so the copper comparison finds it. */
    CpBoardPoint origin;
    bool origin_known;
    bool hole_found[CP_DRILL_MAX_HOLES];
    /* The nearest other object of each object, for one check on one layer. */
    int32_t near_gap[CP_GERBER_MAX_OBJECTS];
    uint32_t near_object[CP_GERBER_MAX_OBJECTS];
    CpGerberPoint near_point[CP_GERBER_MAX_OBJECTS];
    /* A hash table of the Gerber objects of one layer, by their position. */
    uint32_t slots[CP_FAB_SLOTS];
    bool matched[CP_GERBER_MAX_OBJECTS];
    /* The objects of the outline, the masks and the legends. */
    CpFabLayer outline;
    /* The shapes of the board on the outline layer. */
    CpFabOutline board_outline;
    /* The looks at a shape or a side in the comparison of the outline. */
    uint64_t outline_work;
    bool outline_closed;
    CpFabLayer masks[2];
    CpFabLayer silks[2];
    CpFabLayer pastes[2];
    CpFabMargins margins;
    CpFabEdges edges;
    CpFabSweep sweep;
    /* For each name of a net, its first pad, if the net has no pad of another pin. */
    uint32_t net_pads[CP_GERBER_NAME_BYTES];
    /* For each name of a part, 1 if one part of the board has it, and 2 for more parts. */
    uint8_t part_counts[CP_GERBER_NAME_BYTES];
    CpFabTie ties[CP_FAB_MAX_TIES];
    size_t tie_count;
    /* The names of the net ties of the board, and the objects of these parts. */
    uint32_t tie_parts[CP_FAB_MAX_TIES];
    size_t tie_part_count;
    bool tied[CP_GERBER_MAX_OBJECTS];
    CpFabPlaced placed[CP_FAB_MAX_PLACED];
    size_t placed_count;
    bool placed_ready;
    CpFabBought bought[CP_FAB_MAX_PLACED];
    size_t bought_count;
    bool bought_ready;
    CpFabRotation rotations[CP_FAB_MAX_ROTATIONS];
    char assembler[CP_FAB_TEXT_CAP];
    size_t rotation_count;
    bool has_rotations;
    CpFabProfile profile;
    CpJsonTree tree;
    /* The nets of the test plan with access, by their node in the tree. */
    bool access[CP_JSON_TREE_MAX_NODES];
    CpFabRow header;
    CpFabRow row;
    /* The board of the user. has_board is false when there is none. */
    CpBoardWorkspace board_file;
    CpBoardIndex board;
    bool has_board;
    /* A net of the board has the name that KiCad writes for an object without a net. */
    bool false_net;
    char board_sha256[CP_SHA256_CAP];
    size_t exceptions;
    CpFabResults results;
    char text[CP_FAB_TEXT_BYTES];
} CpFabWork;

/* The inputs of the check. Each path except directory and profile can be
 * NULL. */
typedef struct {
    const char *directory;
    const char *profile;
    const char *board;
    const char *rotations;
    const char *access;
    /* 0, or a lower limit for the steps of all searches. A test uses this. */
    uint64_t step_limit;
} CpFabInputs;

/* Read a text file of the user, such as a profile, to work->text. */
bool cp_fab_read_input(CpFabWork *work, const char *path, size_t *len, CpError *error);
bool cp_fab_load_profile(CpFabWork *work, const char *path, CpError *error);
/* Run all checks. Return false when an input cannot be used: then there are no
 * results. Failures of the package are in the results. */
bool cp_fab_check(CpFabWork *work, const CpFabInputs *inputs, CpError *error);
/* Compare two exports of one board after the removal of their dates. */
typedef struct {
    char name[CP_NAME_CAP];
    CpFabCode code;
    /* The content of a picture cannot be compared. */
    bool picture;
} CpFabDifference;
typedef struct {
    CpFabDifference differences[CP_FAB_MAX_FILES * 2];
    size_t count;
    size_t compared;
    /* The entries that are pictures. They are not a difference of the board. */
    size_t pictures;
} CpFabSame;
bool cp_fab_same_package(CpFabWork *work, const char *left, const char *right,
                         CpFabSame *same, CpError *error);
/* No check failed. */
bool cp_fab_ok(const CpFabResults *results);
/* Each check passed or does not apply. */
bool cp_fab_complete(const CpFabResults *results);

/* Steps of the check, in this order. Each step writes its results. */
/* The files, the job file and the exports that they come from. */
void cp_fab_check_files(CpFabWork *work);
/* The package record, after all files have their hash. */
void cp_fab_check_record(CpFabWork *work);
/* Read the netlist, the drill files and the copper, and compare them. */
void cp_fab_read_netlist(CpFabWork *work);
void cp_fab_read_drills(CpFabWork *work);
void cp_fab_read_copper(CpFabWork *work);
/* KiCad gives the netlist relative to the drill origin of the board, also when
 * the other files are absolute. Find this origin and correct the netlist. */
void cp_fab_align_netlist(CpFabWork *work);
/* Find the copper with the name of a point on one layer. Copper that has no point yet
 * has priority. */
CpFabNamed cp_fab_named_pad(CpFabWork *work, const CpFabPoint *point, const CpFabLayer *layer,
                            uint32_t *object);
/* Report each pad of the board that has no row in the netlist. This does not use the
 * names in the files. It replaces the names of their pads and the matched marks. */
void cp_fab_missing_rows(CpFabWork *work);
void cp_fab_check_holes(CpFabWork *work);
/* Compare only the number of the holes, when their positions cannot be compared. */
void cp_fab_count_holes(CpFabWork *work);
/* The netlist has plated holes, but the drill files have none. */
bool cp_fab_no_plated_holes(const CpFabWork *work);
void cp_fab_connect(CpFabWork *work);
/* Read the outline, the masks and the legends behind the copper. */
void cp_fab_read_outline(CpFabWork *work);
void cp_fab_read_sides(CpFabWork *work);
/* The limits of the profile. */
void cp_fab_check_sizes(CpFabWork *work);
void cp_fab_check_hole_pairs(CpFabWork *work);
void cp_fab_check_spacing(CpFabWork *work);
void cp_fab_check_silk(CpFabWork *work);

/* A value of a list of the board: the text between its name and its end. */
typedef struct {
    const char *text;
    size_t len;
} CpFabField;
typedef enum {
    CP_FAB_READ_NONE = 0,
    CP_FAB_READ_VALUE,
    /* There is a value, but it is not a number of KiCad. It must not have the effect of a
     * number that is not there. */
    CP_FAB_READ_UNKNOWN
} CpFabReading;
/* Find a list that is directly in this one, for example (name value). A name in
 * a text or in an inner list is another item. The list ends at its last bracket. */
bool cp_fab_find_field(const CpFabWork *work, const CpBoardSource *source, const char *name,
                       CpFabField *field);
/* Take the next number of a field: a length in nm, or a ratio in 10^-6. KiCad has the
 * largest value CP_BOARD_MAX_NM, and uses it for each larger number. */
CpFabReading cp_fab_take_number(CpFabField *field, int32_t *value);
CpFabReading cp_fab_find_number(const CpFabWork *work, const CpBoardSource *source,
                               const char *name, int32_t *value);

/* KiCad draws an arc through these points of a board file as a straight line. */
bool cp_fab_straight_arc(CpBoardPoint start, CpBoardPoint mid, CpBoardPoint end);
/* KiCad draws this arc with a line whose ends it calculates again. */
bool cp_fab_short_arc(const CpBoardSegment *track);
/* A polygon has an arc whose middle is outside of the numbers of KiCad. KiCad does not change
 * it to a line. It moves the middle, and the arc in the file is then another one. */
bool cp_fab_far_arc(const CpBoardIndex *board, const CpBoardShape *shape);
/* Change each arc of the board that KiCad draws as a straight line. Do it one time, directly
 * after the index is ready. */
void cp_fab_read_arcs(CpFabWork *work);

/* The drill origin that is saved in the board. Return false without one. */
bool cp_fab_drill_origin(const CpFabWork *work, CpBoardPoint *origin);

/* The checks that need the board of the user. */
bool cp_fab_open_board(CpFabWork *work, const char *path, CpError *error);
void cp_fab_close_board(CpFabWork *work);
/* The pairs of nets that a net tie of the board connects. */
void cp_fab_find_ties(CpFabWork *work);
/* Find the nets that have only one pin. The next three functions need them. */
void cp_fab_find_pins(CpFabWork *work);
bool cp_fab_no_net(const CpFabWork *work, uint32_t net);
/* Two objects are pads of one pin of one part, and their nets do not differ: they have
 * one net, a pad has no net, or KiCad gave a pin without a connection two nets. */
bool cp_fab_one_pin(const CpFabWork *work, uint32_t left, uint32_t right);
/* The nets of these pads of one pin differ, and nothing says that they are on one part:
 * there is no board, or more than one of its parts has this name. */
bool cp_fab_doubtful_pin(const CpFabWork *work, uint32_t left, uint32_t right);
/* The input that is missing for a doubtful pin. */
const char *cp_fab_pin_input(const CpFabWork *work);
/* The same for two points of the netlist that have copper. */
CpFabOnePin cp_fab_one_point(const CpFabWork *work, uint32_t left, uint32_t right);
/* Compare the parts of the board with the BOM. */
void cp_fab_check_board_bom(CpFabWork *work);
void cp_fab_board_name(const CpFabWork *work, CpBoardText text, char out[CP_FAB_OBJECT_CAP]);
/* The complete text, up to the longest cell of a table. Return false when it is
 * longer. */
bool cp_fab_board_text(const CpFabWork *work, CpBoardText text, char out[CP_FAB_CELL_CAP]);
/* Write the name of a pad of the board, such as "U1 pin 3". */
void cp_fab_pad_name(const CpFabWork *work, uint32_t pad, char out[CP_FAB_OBJECT_CAP]);
/* The name of the reference in the store. A new name is not in a file. */
uint32_t cp_fab_reference(CpFabWork *work, const CpBoardFootprint *part,
                          char name[CP_FAB_OBJECT_CAP]);
/* A position of the board in the Gerber and drill files. */
CpGerberPoint cp_fab_to_gerber(CpBoardPoint origin, CpBoardPoint point);
void cp_fab_check_copper(CpFabWork *work);
/* The thickness of the board. */
CpFabReading cp_fab_board_thickness(const CpFabWork *work, int32_t *thickness);
/* A name of the netlist is this complete name of a net. */
bool cp_fab_short_net(const char *netlist, const char *board);
/* The net of an object in a Gerber file is this net of the board. */
bool cp_fab_same_net(const CpFabWork *work, uint32_t object, CpBoardText net);
/* The whole number of a length, not outside of the largest coordinate. */
int32_t cp_fab_nm(double value);
/* The steps of one look at a shape, and at all shapes of a custom pad. */
uint64_t cp_fab_shape_steps(const CpBoardShape *shape);
uint64_t cp_fab_custom_steps(const CpBoardIndex *board, const CpBoardCopper *copper);
/* The distance of a point from one shape of a custom pad. It is negative inside. */
double cp_fab_primitive_gap(const CpBoardIndex *board, const CpBoardShape *shape, CpFabLocal at);
enum {
    /* The straight lines for an arc and for a curve. */
    CP_FAB_ROUND_PARTS = 64,
    /* The lines that one look at a shape keeps. */
    CP_FAB_LINES_PART = 128
};
/* Some straight lines of a shape of the board, from the line with the number
 * first. */
typedef struct {
    uint32_t first;
    uint32_t count;
    CpFabLocal from[CP_FAB_LINES_PART];
    CpFabLocal to[CP_FAB_LINES_PART];
    /* How far the curve can be from the line. It is 0 for a straight side. */
    double bend[CP_FAB_LINES_PART];
} CpFabLines;
/* The distance of a point from the middle of the nearest line of a shape, less
 * the bend of that line. If lines is not NULL, it gets the lines of the shape from
 * its member first. The shape has one point or more, and is not a circle. */
double cp_fab_shape_lines(const CpBoardIndex *board, const CpBoardShape *shape, CpFabLocal at,
                          CpFabLines *lines);
/* The change of the size on each side of an opening of the mask or the paste. known is
 * false when the board has a value that cannot be read, or when the opening is too large
 * for a comparison. */
typedef struct {
    int32_t x;
    int32_t y;
    bool known;
} CpFabMargin;
/* The shape that the board gives for an object of a Gerber file. */
typedef struct {
    const CpBoardCopper *copper;
    double angle;
    CpFabMargin margin;
} CpFabExpected;
/* The objects of a Gerber file that together are one image. */
typedef struct {
    const uint32_t *objects;
    size_t count;
} CpFabImage;
typedef enum {
    CP_FAB_FIT_SAME = 0,
    CP_FAB_FIT_OTHER,
    /* The image is near the shape, but KiCad does not draw a curve exactly. Or the
     * comparison took too many steps. */
    CP_FAB_FIT_UNKNOWN
} CpFabFit;
/* Compare an image with a shape of the board. The image must contain the shape made
 * smaller by CP_FAB_SHAPE_NM, and be inside the shape made larger by it. */
CpFabFit cp_fab_fit(CpFabWork *work, const CpFabExpected *expected, const CpFabImage *image);
/* An area is completely in the box of a pad or of its opening. */
bool cp_fab_in_box(const CpFabWork *work, const CpGerberObject *object, const CpFabExpected *expected);
/* Read the settings of the board. Do it before the next two functions. */
void cp_fab_read_margins(CpFabWork *work);
CpFabMargin cp_fab_opening_margin(CpFabWork *work, uint32_t pad, bool paste);
CpFabMargin cp_fab_via_margin(const CpFabWork *work, const CpBoardCopper *copper);
/* The mask at a via. Its own setting has priority over the one of the board. */
CpFabViaMask cp_fab_via_mask(const CpFabWork *work, uint32_t via, bool top);
/* Compare the mask and paste openings with the pads and vias of the board. */
void cp_fab_check_openings(CpFabWork *work);
/* Compare the holes of the pads and vias with the drill files. */
void cp_fab_check_board_holes(CpFabWork *work);
/* Compare the outline of the board with the outline file. */
void cp_fab_check_board_outline(CpFabWork *work);
void cp_fab_check_placement(CpFabWork *work);
/* Reviewed rotation records and the plan for the tests. */
bool cp_fab_load_rotations(CpFabWork *work, const char *path, CpError *error);
/* The record for a part, or NULL. A record with a value has priority. */
const CpFabRotation *cp_fab_rotation_find(const CpFabWork *work, const CpFabPlaced *placed);
/* The reviewed correction of a part in 10^-6 degrees, or 0. */
int32_t cp_fab_correction(const CpFabWork *work, const CpFabPlaced *placed);
void cp_fab_check_rotation(CpFabWork *work);
bool cp_fab_check_access(CpFabWork *work, const char *path, CpError *error);
/* The placement file and the BOM. */
void cp_fab_read_placement(CpFabWork *work);
void cp_fab_read_bom(CpFabWork *work);
/* Read a placement file that is not in a package. */
bool cp_fab_placement_file(CpFabWork *work, const char *path, CpError *error);
/* Write the parts with their reviewed corrections to a new CSV file. */
bool cp_fab_placement_write(CpFabWork *work, const char *path, CpError *error);
void cp_fab_check_bom(CpFabWork *work);
/* Compare a footprint name with a name that has no library. */
bool cp_fab_same_footprint(const char *bom, const char *placement);

/* Helpers of the steps. */
size_t cp_fab_placed_find(const CpFabWork *work, uint32_t reference);
size_t cp_fab_bought_find(const CpFabWork *work, uint32_t reference);
/* A measured value of an object, for one check of a limit. */
typedef struct {
    CpFabCheckId check;
    int32_t value;
    CpGerberPoint at;
    const char *object;
    const char *other;
} CpFabMeasure;
/* Compare a value with the limit of the profile. */
void cp_fab_judge(CpFabWork *work, const CpFabMeasure *measure);
/* Say that a check looked at count objects. */
void cp_fab_count(CpFabWork *work, CpFabCheckId check, size_t count);
/* Compare the least material at a hole with the tolerance of the hole. */
void cp_fab_judge_tolerance(CpFabWork *work, const CpFabMeasure *measure);
/* Mark in matched the lines of a layer that are only the sides of an area. */
void cp_fab_find_edges(CpFabWork *work, const CpFabLayer *layer);
/* The width of a line or an arc, or the diameter of a filled circle. */
int32_t cp_fab_line_width(const CpFabWork *work, const CpFabLayer *layer, size_t index);
/* The largest distance that a check must look at. */
int32_t cp_fab_reach(const CpFabWork *work, CpFabCheckId first, CpFabCheckId last);
const char *cp_fab_net_name(const CpFabWork *work, uint32_t object);
/* The first gap of a sort with the gaps 1, 4, 13, 40 and so on. */
size_t cp_fab_first_gap(size_t count);
CpGerberPoint cp_fab_hole_middle(const CpDrillHole *hole);
int64_t cp_fab_difference(int32_t left, int32_t right);
/* The order of the holes from left to right. */
void cp_fab_sort_holes(const CpDrillList *drills, uint32_t *order);
/* The first hole in the order whose middle is not to the left of x. */
size_t cp_fab_first_hole(const CpDrillList *drills, const uint32_t *order, int32_t x);
/* The point and the hole have the same middle, diameter and plating. */
bool cp_fab_same_hole(const CpFabPoint *point, const CpDrillHole *hole);
CpGerberProbe cp_fab_hole_probe(const CpDrillHole *hole);
void cp_fab_place(CpFabFinding *finding, CpGerberPoint at);
/* Write a name such as "U1 pin 3", "via" or "hole" for a point. */
void cp_fab_point_name(const CpFabWork *work, const CpFabPoint *point,
                       char out[CP_FAB_OBJECT_CAP]);
uint32_t cp_fab_root(CpFabWork *work, uint32_t object);
void cp_fab_join(CpFabWork *work, uint32_t left, uint32_t right);
/* The drawing of a net tie, not one of its pads. */
bool cp_fab_tie_drawing(const CpFabWork *work, uint32_t object);
CpFabTouch cp_fab_touch(CpFabWork *work, uint32_t left, uint32_t right);
/* Report a net that touches the drawing of a net tie of other nets. */
void cp_fab_tie_short(CpFabWork *work, uint32_t left, uint32_t right);
/* Two objects of one layer that need no clearance: they are connected and have
 * one net, or a net tie connects them. */
bool cp_fab_one_net(CpFabWork *work, uint32_t left, uint32_t right);
/* The search for near objects reached its limit. No check of the copper is
 * then complete. */
void cp_fab_check_search(CpFabWork *work);
/* A check cannot use a layer that is not complete. name is its function. */
void cp_fab_block_layer(CpFabWork *work, CpFabCheckId check, const CpFabLayer *layer,
                        const char *name);
/* Read one Gerber file of the package behind the objects in the store. */
bool cp_fab_load_gerber(CpFabWork *work, size_t file, CpGerberFile *facts);

#endif
