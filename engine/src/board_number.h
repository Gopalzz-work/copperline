#ifndef COPPERLINE_BOARD_NUMBER_H
#define COPPERLINE_BOARD_NUMBER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    /* The largest board coordinate that KiCad keeps, in nanometres. */
    CP_BOARD_MAX_NM = 2147483637,
    CP_BOARD_LENGTH_CAP = 16
};

/* Convert a decimal length in millimetres to integer nanometres without
 * floating point. The result is the value that KiCad stores: the number is
 * rounded as a binary64 value, multiplied, clamped and rounded half away from
 * zero. Return false when KiCad cannot read the number: it starts with '+', or
 * it is outside the binary64 range. text must be a number token. */
bool cp_board_length_nm(const char *text, size_t len, int32_t *nm);

/* Write a positive length in the form that KiCad writes: no exponent, at most
 * six decimals and no zeros at the end. */
bool cp_board_length_format(char out[CP_BOARD_LENGTH_CAP], int32_t nm);

#endif
