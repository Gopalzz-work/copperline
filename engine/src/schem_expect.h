#ifndef COPPERLINE_SCHEM_EXPECT_H
#define COPPERLINE_SCHEM_EXPECT_H

#include <stdbool.h>
#include "schem.h"
#include "snapshot.h"

/* State what KiCad must read from a project that Copperline generates from
 * this design. The source is the plan, the circuit and the part records. No
 * file of a generated project is read. The statement has the fields
 * Manufacturer and MPN only, and no findings. */
bool cp_schem_expect(const CpSchematic *design, CpSnapshot *snapshot);
/* True for a rule that KiCad ignores in a new project. */
bool cp_schem_default_ignored(const char *rule);

#endif
