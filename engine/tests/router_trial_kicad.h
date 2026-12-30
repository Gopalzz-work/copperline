#ifndef COPPERLINE_ROUTER_TRIAL_KICAD_H
#define COPPERLINE_ROUTER_TRIAL_KICAD_H

#include "../src/dsn_board.h"
#include "../src/status.h"

/* Make the job of a KiCad board. Next to <path> are the project file and the
 * file <path>.reserved, with one net name on each line that is not for the
 * routers. The memory of the board stays until the program ends. */
bool trial_kicad_open(const char *path, CpDsnBoard *board, CpError *error);

/* Write the names that turn a session into KiCad tracks: the origin, the layers,
 * the nets and the via types of the job. */
bool trial_kicad_names(const char *directory, const CpDsnBoard *board);

#endif
