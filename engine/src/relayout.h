#ifndef COPPERLINE_RELAYOUT_H
#define COPPERLINE_RELAYOUT_H

#include <stdio.h>
#include "inspect.h"
#include "platform/platform.h"
#include "relayout_blocks.h"

/* Change the layout of one existing sheet. The result is a full copy of the
 * project in a new directory. Only coordinates in the named sheet differ. */
enum {
    CP_RELAYOUT_MAX_LOCKS = 64,
    CP_RELAYOUT_REL_CAP = 512
};

typedef struct {
    const char *project;
    const char *sheet;
    const char *output;
    /* NULL, or the reference of a part: only its group of blocks moves. */
    const char *block;
    const char *locks[CP_RELAYOUT_MAX_LOCKS];
    size_t lock_count;
} CpRelayoutRequest;

/* parent is the index of the directory above. Entry 0 is the project. */
typedef struct {
    char path[CP_RELAYOUT_REL_CAP];
    char name[CP_NAME_CAP];
    size_t parent;
    unsigned depth;
} CpRelayoutFolder;

typedef struct {
    char path[CP_RELAYOUT_REL_CAP];
    char name[CP_NAME_CAP];
    size_t folder;
} CpRelayoutFile;

typedef struct {
    CpRelayoutFolder folders[CP_MAX_PROJECT_DIRS];
    size_t folder_count;
    CpRelayoutFile files[CP_MAX_TREE_FILES];
    size_t file_count;
    unsigned long long bytes;
} CpRelayoutTree;

typedef struct {
    size_t blocks;
    size_t moved_blocks;
    size_t stretched_blocks;
    size_t locked_blocks;
    size_t elements;
    size_t moved_elements;
    size_t locked_elements;
    size_t longer_wires;
    size_t free_texts;
    size_t moved_texts;
    size_t files;
    size_t changed_files;
} CpRelayoutCounts;

/* What the source has, for the comparison with the copy. The nodes are all
 * wires, labels and pins of all instances, also open pins. */
typedef struct {
    unsigned nets[CP_READ_MAX_NODES];
    size_t node_count;
    uint64_t symbols;
    uint64_t names;
    uint64_t identifiers;
} CpRelayoutFacts;

/* context has the paths of the source, and its sheet_buffer holds the text of
 * the source sheet. */
typedef struct {
    CpContext *context;
    CpReadProject project;
    CpMoveMap map;
    CpBlocks blocks;
    CpRelayoutTree tree;
    CpRelayoutFacts before;
    CpRelayoutFacts after;
    CpRelayoutCounts counts;
    CpSchemError error;
    char sheet[CP_SCHEM_FILE_CAP];
    char destination[CP_PATH_CAP];
    size_t source_length;
    /* Copies for the report, because the comparison reads the project again. */
    char instances[CP_READ_MAX_FILES][CP_INSTANCE_CAP];
    size_t instance_count;
    bool published;
} CpRelayout;

/* context is ready from cp_context_init. */
CpStatus cp_relayout_run(CpContext *context, const CpRelayoutRequest *request,
                         CpRelayout *run);
/* Write the report copperline.relayout.v1. */
bool cp_relayout_report_write(const CpRelayout *run, FILE *out);
int cp_relayout_cli_run(CpContext *context, int argc, char **argv, FILE *out);

/* Steps of a run. */

/* Refuse an output that exists or that is in the source project. */
bool cp_relayout_destination(const char *output, CpRelayout *run);
/* Copy the project with the changed sheet, read it back, compare it and give
 * it its final name. */
bool cp_relayout_publish(const char *output, CpRelayout *run);
/* Give the text of the changed sheet piece by piece. */
typedef bool (*CpRelayoutPut)(void *context, const char *data, size_t length);
bool cp_relayout_splice(const CpMoveMap *map, const char *text, size_t length,
                        CpRelayoutPut put, void *context);
/* Read a project and take its facts. */
bool cp_relayout_read(CpRelayout *run, const CpReadSource *source,
                      CpRelayoutFacts *facts);
/* True when the reader finds the element at its new place. */
bool cp_relayout_placed(const CpReadProject *p, const CpReadSheet *file,
                        const CpMoveElement *e);
/* Compare the project that was read last with the source and the shifts. */
bool cp_relayout_compare(CpRelayout *run);

#endif
