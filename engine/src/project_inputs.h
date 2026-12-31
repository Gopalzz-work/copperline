#ifndef COPPERLINE_PROJECT_INPUTS_H
#define COPPERLINE_PROJECT_INPUTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "json_pull.h"
#include "part_record.h"
#include "roundtrip.h"

/* The inputs of the rules that are not in a sheet file: the text variables and the
 * net classes of the project file, and the libraries. */
enum { CP_PROJECT_MAX_VARIABLES = 4096, CP_PROJECT_MAX_LIBRARIES = 1024 };

typedef struct {
    uint64_t name;
    uint64_t value;
    /* The value has a variable. */
    bool variable;
} CpProjectVariable;

/* The table of the symbol libraries, or that of the footprint libraries. */
typedef enum {
    CP_TABLE_SYMBOLS = 0,
    CP_TABLE_FOOTPRINTS = 1,
    CP_TABLE_COUNT = 2
} CpTableKind;

/* A row of a library table of the project. files is the sum of its files. outside
 * says that Copperline cannot read all of the library. */
typedef struct {
    uint64_t name;
    uint64_t files;
    CpTableKind table;
    bool outside;
} CpProjectLibrary;

/* The first part of an identifier such as "Device:R". any says that only KiCad
 * knows the name, so it can be each library. */
typedef struct {
    uint64_t name;
    bool any;
} CpLibraryName;

typedef struct {
    CpProjectVariable variables[CP_PROJECT_MAX_VARIABLES];
    size_t variable_count;
    uint64_t classes;
    CpProjectLibrary libraries[CP_PROJECT_MAX_LIBRARIES];
    size_t library_count;
    /* The version of KiCad and the fingerprint of its libraries. */
    uint64_t tool;
    uint64_t tables[CP_TABLE_COUNT];
    /* The table has rows that Copperline does not have. */
    bool open[CP_TABLE_COUNT];
    /* The project file cannot be read, or it is over a limit. */
    bool lost;
    char text[CP_FOOTPRINT_CAP];
} CpProjectInputs;

/* The project file. The reader is work storage. This clears the libraries. */
void cp_project_read(CpProjectInputs *work, const char *text, size_t length,
                     CpJsonPull *pull);
void cp_project_tool(CpProjectInputs *work, uint64_t tool);
/* A library table of the project. files has all files of the project. */
void cp_project_table(CpProjectInputs *work, CpTableKind table,
                      const char *text, size_t length, const CpCopyList *files);
CpLibraryName cp_project_library_name(const char *identifier);
/* What KiCad reads for an object with this library: the table, the files of the
 * library, and KiCad itself. False if Copperline cannot read all of it. */
bool cp_project_library(const CpProjectInputs *work, CpTableKind table,
                        CpLibraryName library, uint64_t *hash);

/* Texts. The sum does not depend on their order. variable says that a text has a
 * text variable, and unknown that only KiCad knows its value.
 *
 * KiCad resolves a variable from the fields of the object, from the sheets and
 * their title blocks, and from the project file. The sum has each name with its
 * value in the project file, or without one. A variable that needs another part, a
 * net or an expression is unknown. */
typedef struct {
    uint64_t sum;
    bool variable;
    bool unknown;
} CpTextInputs;

void cp_text_inputs_add(const CpProjectInputs *project, CpTextInputs *out,
                        const char *text, size_t length);
void cp_text_inputs_join(CpTextInputs *out, const CpTextInputs *other);
void cp_input_number(uint64_t *hash, uint64_t number);

#endif
