#ifndef COPPERLINE_PARTS_COMMAND_H
#define COPPERLINE_PARTS_COMMAND_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

/* A command from engine/parts. If accepts is not NULL and returns false, the next
 * part with the same command gets the arguments, and main.c gets them last. */
typedef struct {
    const char *name;
    bool (*accepts)(int argc, char **argv);
    int (*run)(int argc, char **argv, FILE *out);
} CpPartsCommand;

#endif
