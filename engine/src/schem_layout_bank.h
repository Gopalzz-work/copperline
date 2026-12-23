#ifndef COPPERLINE_SCHEM_LAYOUT_BANK_H
#define COPPERLINE_SCHEM_LAYOUT_BANK_H

#include "schem_layout_parts.h"

/* A bank is a drawing of parts with two vertical pins, such as resistors and
 * capacitors. Parts in series are one column, from the upper to the lower net.
 * Columns next to each other join their equal nets with a wire. Symbols are
 * never turned, so the pin order of the circuit gives the direction. */

/* top and bottom are local nets, or CP_SCHEM_NONE for an open pin. */
typedef struct {
    size_t component;
    size_t pins[2];
    int nets[2];
    bool marked[2];
    /* The pins are vertical, so the part can be in a bank. */
    bool vertical;
    /* Parts with an equal set share a net that is not a supply. */
    size_t set;
    bool used;
} CpBankPart;

/* The parts of a column are parts of the order list. row is the row of its
 * upper end relative to the other columns of its bank. left and right are the
 * space at both sides of its axis. */
typedef struct {
    size_t first;
    size_t count;
    int row;
    size_t set;
    int64_t left;
    int64_t right;
} CpBankColumn;

/* late is true for a part that does not start a bank if another part can, for
 * example a feedback part. The caller sets it after cp_bank_join. */
typedef struct {
    size_t sheet;
    CpBankPart parts[CP_CIRCUIT_MAX_COMPONENTS];
    size_t part_count;
    bool late[CP_CIRCUIT_MAX_COMPONENTS];
    size_t order[CP_CIRCUIT_MAX_COMPONENTS];
    CpBankColumn columns[CP_CIRCUIT_MAX_COMPONENTS];
    size_t column_count;
} CpBankSet;

/* The columns from first are one bank. equal is true for a row of single equal
 * columns. shape is that of the first column, and signature that of the bank.
 * entry puts the label of the upper net of the first column at the left side,
 * where the signal comes in. through gives this net a label at the right side
 * too, where it goes out again. */
typedef struct {
    size_t first;
    size_t count;
    uint64_t signature;
    uint64_t shape;
    bool equal;
    bool entry;
    bool through;
} CpBankRange;

/* True for a part with one unit and two pins with different nets. */
bool cp_bank_part(const CpSchematic *design, size_t sheet, size_t component,
                  CpBankPart *part);
/* Find the sets of the parts. rails is true for each supply net of the graph. */
void cp_bank_join(CpBankSet *set, const CpSchematic *design, const bool *rails);
/* Make the columns, in the order of the parts. */
void cp_bank_columns(CpBankSet *set, const CpSchematic *design,
                     const bool *rails);
/* The next bank from this column: a set, or single equal columns with the same
 * supply nets, for example repeated input channels. A wide set is more than one
 * bank, and labels connect them. */
CpBankRange cp_bank_next(const CpBankSet *set, const CpSchematic *design,
                         const bool *rails, size_t column);
/* The bank of one set alone, for a signal path. It starts at the first column of
 * the set. count is zero for a set that needs more than one bank. */
CpBankRange cp_bank_whole(const CpBankSet *set, const CpSchematic *design,
                          const bool *rails, size_t column);
/* The columns of the set that starts at this column. */
size_t cp_bank_set_size(const CpBankSet *set, size_t column);
/* The signal at the upper left end of a bank, or CP_SCHEM_NONE. */
int cp_bank_entry(const CpBankSet *set, const CpBankRange *range,
                  const CpSchematic *design, const bool *rails);
/* True if the bank has this net. */
bool cp_bank_has(const CpBankSet *set, const CpBankRange *range, int net);
/* True if this net is below a part of the bank, so the signal comes out there.
 * A net that is only at upper ends goes in. */
bool cp_bank_gives(const CpBankSet *set, const CpBankRange *range, int net);
/* Find the space for the texts of each column. Equal banks get equal space, so
 * that all channels have the same drawing. */
void cp_bank_measure(CpBankSet *set, const CpBankRange *ranges, size_t count,
                     const CpSchematic *design);
/* Append the elements of one bank at the origin. */
bool cp_bank_draw(const CpBankSet *set, const CpBankRange *range,
                  const CpSchematic *design, CpLayout *layout,
                  CpSchemBox *area);

#endif
