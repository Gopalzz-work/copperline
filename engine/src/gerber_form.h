#ifndef COPPERLINE_GERBER_FORM_H
#define COPPERLINE_GERBER_FORM_H

#include <stdbool.h>
#include <stddef.h>

/* The commands that KiCad 10 writes in a Gerber file. The reader refuses each other
 * command, and each of these commands at a place where KiCad does not write it.
 * docs/fabrication-check.md has the same list with the source files of KiCad. */
typedef enum {
    CP_GERBER_CMD_OTHER = 0,
    /* TF.<name>,<values> */
    CP_GERBER_CMD_FILE_ATTRIBUTE,
    /* FSLAX45Y45 or FSLAX46Y46 */
    CP_GERBER_CMD_FORMAT,
    /* MOMM */
    CP_GERBER_CMD_UNIT,
    /* LPD */
    CP_GERBER_CMD_DARK,
    /* LPC */
    CP_GERBER_CMD_CLEAR,
    /* AM<name>, only the macros of gerber_macro.c */
    CP_GERBER_CMD_MACRO,
    /* ADD<number><shape>,<parameters> */
    CP_GERBER_CMD_APERTURE,
    /* TA.AperFunction,<values> */
    CP_GERBER_CMD_APERTURE_ATTRIBUTE,
    /* TO.P, TO.N or TO.C */
    CP_GERBER_CMD_OBJECT_ATTRIBUTE,
    /* TD or TD.AperFunction */
    CP_GERBER_CMD_DELETE_ATTRIBUTE,
    /* G04 <text> */
    CP_GERBER_CMD_COMMENT,
    /* D<number> */
    CP_GERBER_CMD_SELECT,
    /* G01, G02, G03 and G75 */
    CP_GERBER_CMD_LINEAR,
    CP_GERBER_CMD_CLOCKWISE,
    CP_GERBER_CMD_COUNTER_CLOCKWISE,
    CP_GERBER_CMD_MULTI_QUADRANT,
    /* G36 and G37 */
    CP_GERBER_CMD_REGION,
    CP_GERBER_CMD_REGION_END,
    /* X<number>Y<number>D01, D02 or D03. D01 can have I<number>J<number> */
    CP_GERBER_CMD_DRAW,
    CP_GERBER_CMD_MOVE,
    CP_GERBER_CMD_FLASH,
    /* M02 */
    CP_GERBER_CMD_END,
    CP_GERBER_COMMANDS
} CpGerberCommand;

/* The parts of a file in the order in which KiCad writes them. */
typedef enum {
    CP_GERBER_PHASE_REFUSED = 0,
    /* The file attributes. */
    CP_GERBER_PHASE_START,
    /* After the format, the unit and the first polarity. */
    CP_GERBER_PHASE_FORMAT,
    CP_GERBER_PHASE_UNIT,
    CP_GERBER_PHASE_POLARITY,
    /* The macros, and after them the apertures. */
    CP_GERBER_PHASE_MACROS,
    CP_GERBER_PHASE_APERTURES,
    CP_GERBER_PHASE_IMAGE,
    /* After D02 or D01, so that a line can follow. */
    CP_GERBER_PHASE_PEN,
    /* After G36, and in the contour of the region. */
    CP_GERBER_PHASE_REGION,
    CP_GERBER_PHASE_CONTOUR,
    CP_GERBER_PHASE_END,
    CP_GERBER_PHASES
} CpGerberPhase;

/* Find the command of a statement without its asterisk. extended is true between
 * percent signs. Only the start of a statement with parameters is examined. */
CpGerberCommand cp_gerber_command(const char *text, size_t len, bool extended);
/* The phase after a command, or CP_GERBER_PHASE_REFUSED when KiCad does not write the
 * command in this phase. */
CpGerberPhase cp_gerber_next_phase(CpGerberPhase phase, CpGerberCommand command);

#endif
