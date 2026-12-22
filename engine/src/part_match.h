#ifndef COPPERLINE_PART_MATCH_H
#define COPPERLINE_PART_MATCH_H

#include <stdbool.h>
#include <stddef.h>
#include "kicad_library.h"
#include "part_record.h"

enum {
    CP_MATCH_MAX_FINDINGS = 48
};

typedef enum {
    CP_MATCH_COMPATIBLE = 0,
    CP_MATCH_UNCONFIRMED = 1,
    CP_MATCH_INCOMPATIBLE = 2
} CpMatchStatus;

typedef struct {
    char code[32];
    char number[CP_PART_NUMBER_CAP];
    char expected[CP_FOOTPRINT_CAP];
    char actual[CP_FOOTPRINT_CAP];
} CpFinding;

/* count and unconfirmed include the findings that items does not hold. */
typedef struct {
    CpFinding items[CP_MATCH_MAX_FINDINGS];
    size_t stored;
    size_t count;
    size_t unconfirmed;
} CpFindings;

/* sym_unit[u] is the symbol unit for record unit u, or 0 when it is unused. */
typedef struct {
    CpMatchStatus status;
    unsigned sym_unit[CP_PART_MAX_UNIT + 1];
    char alternate[CP_PART_NAME_CAP];
    CpFindings findings;
} CpSymbolMatch;

typedef enum {
    CP_FIT_ACCEPTED = 0,
    CP_FIT_NOT_STATED = 1,
    CP_FIT_EXCLUDED = 2
} CpPackageFit;

typedef enum {
    CP_CHECK_NOT_CHECKED = 0,
    CP_CHECK_PASS = 1,
    CP_CHECK_FAIL = 2
} CpCheckState;

typedef struct {
    CpCheckState pads;
    CpCheckState pitch_state;
    CpCheckState body;
    CpCheckState pad_order;
    CpCheckState exposed_pad;
    bool has_pitch;
    int64_t pitch;
    CpFindings findings;
} CpFootprintMatch;

/* Compare physical numbers, functions, electrical types, polarity and units.
 * With detail false, stop at the first difference that proves a mismatch. */
void cp_part_match_symbol(const CpPartRecord *record,
                          const CpKlibSymbol *symbol, bool detail,
                          CpSymbolMatch *match);
/* Compare the reviewed footprint with the footprint statements of a symbol. */
CpPackageFit cp_part_package_fit(const char *footprint_id,
                                 const char *symbol_footprint,
                                 const char *filters);
void cp_part_match_footprint(const CpPartRecord *record,
                             const CpKlibFootprint *footprint,
                             CpFootprintMatch *match);
/* True when a symbol name is the orderable identifier or a leading part of it.
 * The letter x in a symbol name stands for any one character. */
bool cp_part_similar_name(const char *orderable_id, const char *symbol_name);
const char *cp_match_status_name(CpMatchStatus status);
const char *cp_package_fit_name(CpPackageFit fit);
const char *cp_check_state_name(CpCheckState state);

#endif
