#ifndef COPPERLINE_KICAD_RUN_H
#define COPPERLINE_KICAD_RUN_H

#include <stdbool.h>
#include <stddef.h>
#include "inspect.h"
#include "kicad_library.h"
#include "platform/platform.h"
#include "status.h"

/* Run kicad-cli in a private temporary directory. KiCad gets its own
 * configuration with a fixed language and with library tables that name only
 * the installed libraries that the project uses. Thus the settings of the
 * user have no effect on a result, and KiCad starts fast. KiCad also gets its
 * own directory for temporary files: it has a lock file there, and two runs
 * at one time can fail because of it. If a signal ends this process during a
 * run of KiCad, the platform removes the directory first. */
enum {
    CP_KICAD_TEMP_COUNT = 3,
    CP_KICAD_ENV_COUNT = 9,
    CP_KICAD_CONFIG_BYTES = 65536,
    CP_KICAD_BOARD_TIMES = 30
};

typedef struct {
    bool present;
    char value[CP_PATH_CAP];
} CpKicadSaved;

typedef struct {
    CpKlibTable table;
    bool used[CP_KLIB_MAX_ROWS];
    bool loaded;
} CpKicadTable;

typedef struct {
    char base[CP_PATH_CAP];
    char name[CP_NAME_CAP];
    char path[CP_PATH_CAP];
    CpDirRef parent;
    CpDirRef root;
    CpDirIdentity owned;
    bool open;
    CpCandidate tool;
    unsigned timeout_ms;
    CpKicadTable symbols;
    CpKicadTable footprints;
    CpKicadSaved saved[CP_KICAD_ENV_COUNT];
    size_t saved_count;
    char text[CP_MAX_TABLE_BYTES + 1];
    char config[CP_KICAD_CONFIG_BYTES];
    char output[CP_PATH_CAP];
} CpKicadRun;

/* Create the directory. Each later run of KiCad, also one that only looks for
 * its version, has its temporary files in it. The caller must call cp_kicad_close after success. */
bool cp_kicad_open(CpKicadRun *run, CpError *error);
/* Restore the environment and remove the directory. */
bool cp_kicad_close(CpKicadRun *run, CpError *error);
/* The path of an item in the directory. */
bool cp_kicad_path(const CpKicadRun *run, const char *name,
                   char out[CP_PATH_CAP], CpError *error);
/* Note the installed libraries that this project uses. The first project also
 * sets the toolchain, and each other project must have the same one. */
bool cp_kicad_use(CpKicadRun *run, const CpContext *context, CpError *error);
/* Note one symbol identifier. Power symbols are not parts of the project. */
void cp_kicad_use_symbol(CpKicadRun *run, const char *id);
/* Note the library of one footprint. */
void cp_kicad_use_footprint(CpKicadRun *run, const char *id);
/* Write the configuration and set the environment for KiCad. */
bool cp_kicad_configure(CpKicadRun *run, CpError *error);

/* Each function runs one command. A start failure, a nonzero exit, a signal, a
 * timeout, too much output and a missing file are different errors. The output
 * must not exist before, so an old file is never a result. */
bool cp_kicad_netlist(CpKicadRun *run, const char *schematic, const char *name,
                      char *text, size_t cap, size_t *length, CpError *error);
bool cp_kicad_rules(CpKicadRun *run, const char *schematic, const char *name,
                    char *text, size_t cap, size_t *length, CpError *error);
/* The design rules check of a board with the comparison with its schematic. With
 * refill, KiCad fills the zones first and saves the board. This run gets
 * CP_KICAD_BOARD_TIMES times the time limit of the other ones. */
bool cp_kicad_board_rules(CpKicadRun *run, const char *board, const char *name,
                          bool refill, char *text, size_t cap, size_t *length,
                          CpError *error);
/* Draw each sheet to a new directory. */
bool cp_kicad_draw(CpKicadRun *run, const char *schematic, const char *name,
                   CpError *error);
/* Draw each sheet in black on white for a review, with an arc where two wires
 * cross without a connection. */
bool cp_kicad_draw_review(CpKicadRun *run, const char *schematic,
                          const char *name, CpError *error);
/* Save one sheet file again in the format of this KiCad. */
bool cp_kicad_resave(CpKicadRun *run, const char *file, CpError *error);

/* Remove the time of the export from the title of a drawing. */
size_t cp_kicad_drawing_settle(char *text, size_t length);
/* The drawing sheet of KiCad has the version of KiCad as a text. Remove it for
 * a comparison: it is not a part of the design. */
size_t cp_kicad_drawing_unversion(char *text, size_t length);
/* True for a complete SVG document. */
bool cp_kicad_drawing_complete(const char *text, size_t length);

#endif
