#ifndef COPPERLINE_LAYOUT_OBLIGATION_FILE_H
#define COPPERLINE_LAYOUT_OBLIGATION_FILE_H

#include <stdbool.h>
#include <stddef.h>
#include "json_tree.h"
#include "json_write.h"
#include "layout_obligation.h"
#include "layout_profile.h"
#include "sink.h"
#include "status.h"

/* The project keeps two files next to the board: <board>.obligations.jsonl
 * and <board>.layout-profile.json. KiCad does not read them, and the board
 * file has no Copperline data. The caller reads and writes the bytes.
 *
 * The obligations have one JSON object in each line: first a header, then the
 * obligations in the order of their numbers, then the decisions. After a load
 * the set is not derived and no decision is proven, so do a round and then call
 * cp_obl_verify. A file with one error gives an empty set. cp_obl_write returns
 * false if the text would be too large for a load. */
bool cp_obl_load(CpOblSet *set, const char *text, size_t len, CpJsonTree *tree,
                 CpError *error);
bool cp_obl_write(const CpOblSet *set, CpSink *out);

/* Write one obligation as its line of the file. If stored is false, this is the
 * content that an engineer decides on: without the dispute and the origins, and
 * with the hash of the design if a value of an agent can depend on it. */
void cp_obl_item_write(CpJsonWriter *w, const CpOblSet *set,
                       const CpObligation *item, bool stored);

/* Read a layout profile. text must stay valid while the profile is in use. */
bool cp_profile_load(CpLayoutProfile *profile, const char *text, size_t len,
                     CpJsonTree *tree, CpError *error);

/* Write one finding as a JSON object: the state, the value, the limit, all
 * sources, the objects, the fit and the question for an open limit. It also has
 * all that an engineer must know before a decision: unconfirmed,
 * object_unknown, the limits that were taken back, and who waived it with which
 * risk. */
void cp_obl_result_write(CpJsonWriter *w, const char *key, const CpOblSet *set,
                         const CpOblResult *result);
void cp_obl_release_write(CpJsonWriter *w, const char *key,
                          const CpOblRelease *release);

#endif
