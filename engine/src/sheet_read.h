#ifndef COPPERLINE_SHEET_READ_H
#define COPPERLINE_SHEET_READ_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "kicad_library.h"
#include "schem.h"

/* Read a flat KiCad 10 project back from its files, and find the pins of each
 * net from the positions only. It uses no placement and no text of the writer.
 * Both use the same S-expression scanner, symbol parser, hash and text
 * functions, so a defect in one of these can hide from this comparison. The
 * tests with KiCad cover it. It accepts the subset that Copperline writes and that KiCad writes for it: symbols
 * without rotation, sheets in one directory, and no buses. Each other element
 * that can change a connection is a refusal. */
enum {
    CP_READ_MAX_FILES = CP_SCHEM_MAX_SHEETS,
    CP_READ_MAX_SYMBOLS = 8192,
    CP_READ_MAX_USES = 16384,
    CP_READ_MAX_DEFINITIONS = 2048,
    CP_READ_MAX_PINS = 65536,
    CP_READ_MAX_POINTS = 65536,
    CP_READ_MAX_WIRES = 32768,
    CP_READ_MAX_CHILDREN = 1024,
    CP_READ_MAX_NODES = 262144,
    CP_READ_MAX_UUIDS = 131072,
    CP_READ_FILE_BYTES = 16777216
};

typedef struct {
    size_t start;
    size_t count;
} CpReadRange;

typedef struct {
    char number[CP_PART_NUMBER_CAP];
    char name[CP_PART_NAME_CAP];
    CpPinType type;
    unsigned unit;
    unsigned style;
    bool hidden;
    int64_t x;
    int64_t y;
} CpReadPin;

/* hash is the hash of the tokens of the definition. */
typedef struct {
    char id[CP_SCHEM_ID_CAP];
    char hash[32];
    bool power;
    CpKlibUse use;
    CpReadRange pins;
} CpReadDefinition;

/* One use of a symbol in an instance of its sheet. */
typedef struct {
    char path[CP_INSTANCE_CAP];
    char reference[CP_NAME_CAP];
    unsigned unit;
} CpReadUse;

typedef struct {
    char id[CP_SCHEM_ID_CAP];
    char value[CP_NAME_CAP];
    char footprint[CP_FOOTPRINT_CAP];
    char manufacturer[CP_PART_ID_CAP];
    char mpn[CP_PART_ID_CAP];
    unsigned unit;
    bool fitted;
    CpKlibUse use;
    int64_t x;
    int64_t y;
    size_t definition;
    CpReadRange uses;
    size_t node_start;
} CpReadSymbol;

typedef enum {
    CP_POINT_LABEL = 0,
    CP_POINT_PORT = 1,
    CP_POINT_GLOBAL = 2,
    CP_POINT_SHEET_PIN = 3,
    CP_POINT_JUNCTION = 4,
    CP_POINT_NO_CONNECT = 5
} CpPointKind;

/* child is the child sheet of a sheet pin. */
typedef struct {
    CpPointKind kind;
    char name[CP_NAME_CAP];
    int64_t x;
    int64_t y;
    size_t child;
} CpReadPoint;

typedef struct {
    int64_t x1;
    int64_t y1;
    int64_t x2;
    int64_t y2;
} CpReadWire;

typedef struct {
    char name[CP_NAME_CAP];
    char file[CP_SCHEM_FILE_CAP];
    char uuid[CP_UUID_CAP];
} CpReadChild;

/* The local nodes of a file are its wires, then its points and then the pins
 * of its symbols. */
typedef struct {
    char name[CP_SCHEM_FILE_CAP];
    char uuid[CP_UUID_CAP];
    CpReadRange symbols;
    CpReadRange definitions;
    CpReadRange points;
    CpReadRange wires;
    CpReadRange children;
    size_t node_start;
    size_t node_count;
} CpReadSheet;

/* One instance of a file. node_start is its first node in set. */
typedef struct {
    size_t file;
    int parent;
    size_t child;
    char path[CP_INSTANCE_CAP];
    size_t node_start;
} CpReadInstance;

typedef struct {
    char project[CP_STEM_CAP];
    CpReadSheet files[CP_READ_MAX_FILES];
    size_t file_count;
    CpReadInstance instances[CP_READ_MAX_FILES];
    size_t instance_count;
    CpReadSymbol symbols[CP_READ_MAX_SYMBOLS];
    size_t symbol_count;
    CpReadUse uses[CP_READ_MAX_USES];
    size_t use_count;
    CpReadDefinition definitions[CP_READ_MAX_DEFINITIONS];
    size_t definition_count;
    CpReadPin pins[CP_READ_MAX_PINS];
    size_t pin_count;
    CpReadPoint points[CP_READ_MAX_POINTS];
    size_t point_count;
    CpReadWire wires[CP_READ_MAX_WIRES];
    size_t wire_count;
    CpReadChild children[CP_READ_MAX_CHILDREN];
    size_t child_count;
    char uuids[CP_READ_MAX_UUIDS][CP_UUID_CAP];
    size_t uuid_count;
    /* The union of connected nodes: first the nodes of the files and then the
     * nodes of the instances. */
    unsigned local[CP_READ_MAX_NODES];
    size_t local_count;
    unsigned set[CP_READ_MAX_NODES];
    size_t set_count;
    CpKlibSymbol symbol;
    char text[CP_READ_FILE_BYTES + 1];
} CpReadProject;

/* Get the text of one file of the project. */
typedef bool (*CpReadFile)(void *context, const char *name, char *text,
                           size_t cap, size_t *length);
typedef struct {
    CpReadFile read;
    void *context;
} CpReadSource;

/* Read the root sheet and each sheet below it. */
bool cp_read_project(CpReadProject *project, const char *name,
                     const CpReadSource *source, CpSchemError *error);
/* Parse one sheet from project->text into the next file. */
bool cp_read_sheet(CpReadProject *project, const char *file, size_t length,
                   CpSchemError *error);
/* Join the nodes of all files and instances. */
bool cp_read_connect(CpReadProject *project, CpSchemError *error);
/* The net of one symbol pin in one instance. Two pins are connected when the
 * numbers are equal. */
unsigned cp_read_pin_net(CpReadProject *project, size_t instance,
                         size_t symbol, size_t pin);
/* The net of a label or a sheet pin in one instance. */
unsigned cp_read_point_net(CpReadProject *project, size_t instance,
                           size_t point);
/* The net of a wire in one instance. */
unsigned cp_read_wire_net(CpReadProject *project, size_t instance, size_t wire);
/* True when a pin of the definition belongs to this unit and body style 1. */
bool cp_read_pin_used(const CpReadPin *pin, unsigned unit);

#endif
