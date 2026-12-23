#ifndef COPPERLINE_NATIVE_H
#define COPPERLINE_NATIVE_H

#include <stdbool.h>
#include <stddef.h>
#include "relayout_blocks.h"
#include "session.h"
#include "sink.h"

/* Fast local answers from the project files: the pins of a net, and the result
 * of one edit before it is made. They start no KiCad process with a warm
 * session, and they write no file. A preview is not a verification: the report
 * lists each external check as not checked. */
#define CP_LOOKUP_SCHEMA "copperline.lookup.v1"
#define CP_NATIVE_PREVIEW_SCHEMA "copperline.native-preview.v1"

enum {
    /* One name gives at most one net for each instance of a sheet. */
    CP_NATIVE_MAX_NETS = CP_READ_MAX_FILES,
    CP_NATIVE_PATH_CAP = 1024,
    CP_NATIVE_COMMAND_CAP = 8192
};

typedef enum {
    CP_NATIVE_LOOKUP = 0,
    CP_NATIVE_VALUE = 1,
    CP_NATIVE_BLOCK = 2
} CpNativeKind;

/* name is the name of a net. sheet is the file of the sheet with the part that
 * has this reference. */
typedef struct {
    CpNativeKind kind;
    CpSessionRequest session;
    const char *name;
    const char *sheet;
    const char *reference;
    const char *value;
} CpNativeRequest;

/* What an edit can change. symbol is the index of the symbol with another
 * value, or CP_SCHEM_NONE. moved is the index of the file with other places, or
 * CP_SCHEM_NONE. */
typedef struct {
    int symbol;
    int moved;
} CpNativeChange;

typedef struct {
    size_t blocks;
    size_t parts;
    size_t elements;
    size_t moved_elements;
    size_t longer_wires;
} CpNativeCounts;

/* The storage is too large for the stack. The models stay in the session. */
typedef struct {
    CpNativeRequest request;
    CpSession *session;
    CpSchemError error;
    unsigned nets[CP_NATIVE_MAX_NETS];
    size_t net_count;
    int file;
    CpNativeChange change;
    char old_value[CP_TEXT_CAP];
    CpNativeCounts counts;
    CpMoveMap map;
    CpBlocks blocks;
    char text[CP_READ_FILE_BYTES + 1];
    size_t length;
} CpNative;

/* A check that the report names, with its reason. */
typedef struct {
    const char *code;
    const char *message;
} CpNativeNote;

/* The external checks that no operation of this kind runs. */
size_t cp_native_open_count(CpNativeKind kind);
const CpNativeNote *cp_native_open_at(CpNativeKind kind, size_t index);

/* The storage of this process, in command_storage.h. */
CpNative *cp_native(void);
/* Run one operation. The result is only in the storage, and it stays there for
 * the report. */
CpStatus cp_native_run(CpNative *n, const CpNativeRequest *request);
bool cp_native_report_write(const CpNative *n, CpSink *sink);
int cp_native_cli_run(int argc, char **argv, FILE *out);

/* Steps of a run. */
bool cp_native_find_net(CpNative *n);
bool cp_native_preview_value(CpNative *n);
bool cp_native_preview_block(CpNative *n);
/* Compare two reads of a project. Only the allowed change can differ. Return
 * NULL, or the name of the first group with a difference. */
const char *cp_native_difference(const CpReadProject *left,
                                 const CpReadProject *right,
                                 const CpNativeChange *allowed);
/* The names of the sheets from the root to the instance, for example "/CH_A".
 * The root is "/". */
void cp_native_sheet_path(const CpReadProject *p, size_t instance,
                          char out[CP_NATIVE_PATH_CAP]);
/* The use of the symbol in this instance, or NULL. */
const CpReadUse *cp_native_use(const CpReadProject *p, size_t instance,
                               size_t symbol);

#endif
