#ifndef COPPERLINE_FREEROUTING_RESULT_H
#define COPPERLINE_FREEROUTING_RESULT_H

#include <stdbool.h>
#include <stddef.h>

enum {
    CP_ROUTER_WORD_CAP = 32
};

/* The facts that Copperline uses from the result file of Freerouting. */
typedef struct {
    char version[CP_ROUTER_WORD_CAP];
    char state[CP_ROUTER_WORD_CAP];
    bool written;
} CpRouterResult;

/* Read the outer members "app_version", "final_state" and "output_written" of
 * one JSON object. Return false if the object is not complete, or if one of
 * them is missing, double or of a wrong type. */
bool cp_router_result_read(const char *text, size_t len, CpRouterResult *result);

#endif
