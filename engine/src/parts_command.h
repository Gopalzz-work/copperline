#ifndef COPPERLINE_PARTS_COMMAND_H
#define COPPERLINE_PARTS_COMMAND_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

/* A command from engine/parts. If accepts is not NULL and returns false, main.c
 * handles the arguments itself. */
typedef struct {
    const char *name;
    bool (*accepts)(int argc, char **argv);
    int (*run)(int argc, char **argv, FILE *out);
} CpPartsCommand;

#endif
