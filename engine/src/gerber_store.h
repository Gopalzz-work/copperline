#ifndef COPPERLINE_GERBER_STORE_H
#define COPPERLINE_GERBER_STORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The images of one or more Gerber files as simple shapes. All coordinates are
 * whole nanometres in the axes of the Gerber file: y increases upwards. */
enum {
    CP_GERBER_MAX_POINTS = 4194304,
    CP_GERBER_MAX_SHAPES = 524288,
    CP_GERBER_MAX_OBJECTS = 524288,
    CP_GERBER_NAME_BYTES = 4194304,
    /* The longest name. */
    CP_GERBER_NAME_CAP = 1024,
    CP_GERBER_NAME_SLOTS = 131072,
    /* Names with the same slot are searched one after the other. */
    CP_GERBER_NAME_STEPS = 4096,
    CP_GERBER_MAX_NM = 1000000000,
    /* The text of the macros of all apertures. A macro is calculated again for
     * each aperture. */
    CP_GERBER_MACRO_BYTES = 536870912,
    /* The names and the apertures that all searches in all files go through. */
    CP_GERBER_READ_STEPS = 1000000000,
    /* A circle becomes a polygon that differs by at most this distance. */
    CP_GERBER_ARC_ERROR_NM = 250,
    CP_GERBER_ARC_POINTS = 1024
};

#define CP_GERBER_NO_OBJECT UINT32_MAX
/* The largest part of the distance to the middle of an arc: 1 km. */
#define CP_GERBER_MAX_RADIUS 1.0e12

typedef struct {
    int32_t x;
    int32_t y;
} CpGerberPoint;

typedef struct {
    int32_t left;
    int32_t bottom;
    int32_t right;
    int32_t top;
} CpGerberBox;

/* A path is a line of points and an area is a filled closed contour. Both are
 * thick: they include each location that is not farther than radius. */
typedef struct {
    uint32_t first;
    uint32_t count;
    int32_t radius;
    uint32_t object;
    CpGerberBox box;
    bool area;
} CpGerberShape;

typedef enum {
    CP_GERBER_FLASH = 0,
    CP_GERBER_LINE = 1,
    CP_GERBER_ARC = 2,
    CP_GERBER_REGION = 3,
    CP_GERBER_HOLE = 4
} CpGerberKind;

/* The aperture function of the X2 format, as far as the checks need it. */
typedef enum {
    CP_GERBER_FUNCTION_NONE = 0,
    CP_GERBER_FUNCTION_CONDUCTOR = 1,
    CP_GERBER_FUNCTION_VIA_PAD = 2,
    CP_GERBER_FUNCTION_COMPONENT_PAD = 3,
    CP_GERBER_FUNCTION_SMD_PAD = 4,
    CP_GERBER_FUNCTION_TEST_PAD = 5,
    CP_GERBER_FUNCTION_OTHER_PAD = 6,
    CP_GERBER_FUNCTION_OTHER = 7
} CpGerberFunction;

/* One graphical object. It has one or more shapes, and all of them are one
 * piece. a is the position of a flash or the start of a line, and b is the end
 * of a line. The names are positions in the store. Position 0 is empty. */
typedef struct {
    CpGerberKind kind;
    CpGerberFunction function;
    uint32_t file;
    uint32_t shape;
    uint32_t shapes;
    CpGerberPoint a;
    CpGerberPoint b;
    int32_t width;
    uint32_t net;
    uint32_t part;
    uint32_t pin;
} CpGerberObject;

typedef struct {
    CpGerberPoint points[CP_GERBER_MAX_POINTS];
    /* The shape of each point. */
    uint32_t owners[CP_GERBER_MAX_POINTS];
    CpGerberShape shapes[CP_GERBER_MAX_SHAPES];
    CpGerberObject objects[CP_GERBER_MAX_OBJECTS];
    char names[CP_GERBER_NAME_BYTES];
    uint32_t slots[CP_GERBER_NAME_SLOTS];
    size_t point_count;
    size_t shape_count;
    size_t object_count;
    size_t name_bytes;
    size_t macro_bytes;
    uint64_t read_steps;
    /* A new shape belongs to the last object. */
    bool open;
    /* A budget is exhausted, or a point is outside the largest coordinate. The
     * content is not complete. */
    bool full;
    /* There was no place for a name. It then has the position 0. */
    bool names_lost;
} CpGerberStore;

void cp_gerber_store_init(CpGerberStore *store);
/* Remove all objects, but keep the names. */
void cp_gerber_store_clear(CpGerberStore *store);
/* Count the steps of a search in a file. Return false when there are too many. */
bool cp_gerber_read_step(CpGerberStore *store, uint64_t steps);
/* The position of an equal name. A full store returns 0 and sets full
 * and names_lost. */
uint32_t cp_gerber_name(CpGerberStore *store, const char *text, size_t len);
/* Each add function returns false when the store is full. A shape gets the
 * points that are added after it, and an object the shapes after it. */
bool cp_gerber_add_object(CpGerberStore *store, const CpGerberObject *object);
bool cp_gerber_add_shape(CpGerberStore *store, bool area, int32_t radius);
bool cp_gerber_add_point(CpGerberStore *store, CpGerberPoint point);
/* Start shapes that are not a part of an object, such as an aperture. */
void cp_gerber_end_object(CpGerberStore *store);
/* Add a line object with one shape. */
bool cp_gerber_add_line(CpGerberStore *store, const CpGerberObject *object);

#endif
