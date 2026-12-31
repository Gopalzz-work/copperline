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
    unsigned style;
    char expected[CP_FOOTPRINT_CAP];
    char actual[CP_FOOTPRINT_CAP];
} CpFinding;

/* style is the symbol body style of the next finding, or 0 when the symbol has
 * one style. mismatch, open and type_or_unit describe that style only: a proved
 * difference, a statement that the record does not confirm, and another
 * electrical type or unit. count includes the findings that items does not
 * hold. */
typedef struct {
    CpFinding items[CP_MATCH_MAX_FINDINGS];
    size_t stored;
    size_t count;
    unsigned style;
    bool mismatch;
    bool open;
    bool type_or_unit;
} CpFindings;

/* sym_unit[u] is the symbol unit for record unit u, or 0 when it is unused.
 * type_or_unit is true when a style has another type or unit and no proved
 * difference. Only a proved difference in each style gives
 * CP_MATCH_INCOMPATIBLE. numbers is the number of open findings about a pin
 * number that only the record or only the symbol has. It does not include a
 * pin without a connection, an exposed pad or a repeated terminal. */
typedef struct {
    CpMatchStatus status;
    size_t numbers;
    unsigned sym_unit[CP_PART_MAX_UNIT + 1];
    bool type_or_unit;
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
    size_t unnumbered;
    bool has_pitch;
    int64_t pitch;
    CpFindings findings;
} CpFootprintMatch;

/* Compare physical numbers, functions, electrical types, polarity and units.
 * Compare each body style alone. A symbol of which only some styles agree is
 * unconfirmed, because a sheet can show each style.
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
