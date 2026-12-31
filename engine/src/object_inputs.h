#ifndef COPPERLINE_OBJECT_INPUTS_H
#define COPPERLINE_OBJECT_INPUTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "drawings_map.h"
#include "project_inputs.h"
#include "rule_inputs.h"
#include "sexpr_walk.h"
#include "snapshot.h"
#include "symbol_inputs.h"

/* The inputs of a rule that are not nets: the texts of an object, its symbol
 * definition, and what a text variable of them can use. A text with a variable
 * has all texts of the object, of the sheet symbols and of the title blocks as
 * inputs. */
enum {
    /* Two objects for each finding. */
    CP_OBJECT_PER_FINDING = 2,
    CP_OBJECT_MAX_SLOTS = CP_OBJECT_PER_FINDING * CP_SNAP_MAX_FINDINGS
};

/* An object that KiCad names. uuid is the hash of its UUID or cp_objects_place.
 * file is the number of its sheet file, or 0 for an object of any file. found is
 * the number of the file that has it. */
typedef struct {
    uint64_t uuid;
    unsigned inputs;
    uint32_t file;
    uint32_t found;
    bool twice;
    /* The library of the object, and that Copperline cannot read all of it. */
    bool outside;
    uint64_t library;
    CpTextInputs text;
} CpObjectSlot;

typedef enum {
    CP_OBJECT_GOOD = 0,
    CP_OBJECT_ABSENT = 1,
    CP_OBJECT_TWICE = 2,
    CP_OBJECT_UNKNOWN = 3,
    CP_OBJECT_LIMIT = 4,
    CP_OBJECT_OUTSIDE = 5
} CpObjectResult;

typedef struct {
    CpProjectInputs project;
    /* All sheet files: the texts of the sheet symbols and the title blocks. */
    uint64_t sheets;
    uint32_t file;
    bool lost;
    /* The last sheet file. */
    CpSymbolInputs definitions[CP_RV_MAX_DEFINITIONS];
    size_t definition_count;
    /* A slot without inputs is not used. */
    CpObjectSlot slots[CP_OBJECT_MAX_SLOTS];
    size_t slot_order[CP_OBJECT_MAX_SLOTS];
    size_t slot_count;
    char text[CP_RV_TEXT_CAP];
} CpObjectInputs;

/* Start the sheets, after the project. Set the slots, and then sort them before
 * the first file. */
void cp_objects_start(CpObjectInputs *work);
void cp_objects_sort(CpObjectInputs *work);
uint64_t cp_objects_place(size_t start);
/* Read each sheet file one time, with numbers from one. */
void cp_objects_read(CpObjectInputs *work, const char *file, const char *text,
                     size_t length);
/* The units and the pins of a definition of the last file, or 0 without one. */
uint64_t cp_objects_pins(const CpObjectInputs *work, const char *name);
/* The inputs of an object after the last file. */
CpObjectResult cp_objects_value(const CpObjectInputs *work, size_t slot,
                                uint64_t *hash);

#endif
