#ifndef COPPERLINE_GERBER_READ_H
#define COPPERLINE_GERBER_READ_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "gerber_store.h"

enum {
    CP_GERBER_MAX_APERTURES = 1024,
    CP_GERBER_MAX_MACROS = 1024,
    CP_GERBER_MAX_PARAMS = 32,
    CP_GERBER_FUNCTION_CAP = 64,
    CP_GERBER_PROJECT_CAP = 160
};

typedef enum {
    CP_GERBER_OK = 0,
    /* The file does not follow the Gerber format. */
    CP_GERBER_MALFORMED = 1,
    /* The file uses an item that this reader does not know. */
    CP_GERBER_UNSUPPORTED = 2,
    CP_GERBER_LIMIT = 3
} CpGerberStatus;

typedef struct {
    CpGerberStatus status;
    size_t line;
    const char *message;
} CpGerberError;

/* The attributes of one file. function is the value of .FileFunction. */
typedef struct {
    char function[CP_GERBER_FUNCTION_CAP];
    char project[CP_GERBER_PROJECT_CAP];
    char coordinates[CP_GERBER_FUNCTION_CAP];
    bool negative;
    /* The number of decimals of a coordinate. */
    unsigned decimals;
    /* The number of objects that remove material. The reader does not subtract
     * them, so the image is not exact if there is one. */
    size_t clear_objects;
    size_t first_object;
    size_t end_object;
} CpGerberFile;

/* The number and the first shapes of one aperture. */
typedef struct {
    uint32_t number;
    uint32_t shape;
    uint32_t shapes;
    int32_t width;
    bool circle;
    CpGerberFunction function;
} CpGerberAperture;

/* The macros of KiCad 10. */
typedef enum {
    CP_GERBER_MACRO_ROUND_RECT = 0,
    CP_GERBER_MACRO_OVAL,
    CP_GERBER_MACRO_TURNED_RECT,
    CP_GERBER_MACRO_OUTLINE,
    CP_GERBER_MACRO_FREE
} CpGerberMacroKind;

/* The positions of the name and of the body in the file, and the form of the macro. */
typedef struct {
    size_t name;
    size_t name_len;
    size_t body;
    size_t body_len;
    CpGerberMacroKind kind;
    size_t corners;
    size_t params;
} CpGerberMacro;

/* The tables of one read. They are too large for the process stack. */
typedef struct {
    CpGerberAperture apertures[CP_GERBER_MAX_APERTURES];
    size_t aperture_count;
    CpGerberMacro macros[CP_GERBER_MAX_MACROS];
    size_t macro_count;
} CpGerberTables;

/* Read one RS-274X file and add its objects to the store. tag is kept in each
 * object. Return false when the file cannot be used. The store is then not
 * complete. */
bool cp_gerber_read(const char *text, size_t len, uint32_t tag,
                    CpGerberTables *tables, CpGerberStore *store,
                    CpGerberFile *file, CpGerberError *error);

#endif
