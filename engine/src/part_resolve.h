#ifndef COPPERLINE_PART_RESOLVE_H
#define COPPERLINE_PART_RESOLVE_H

#include <stdbool.h>
#include <stddef.h>
#include "json_tree.h"
#include "kicad_library.h"
#include "part_binding.h"
#include "part_match.h"
#include "part_record.h"
#include "status.h"
#include "toolchain.h"

/* Fixed budgets for one part check. Keep docs/part-evidence.md in step. */
enum {
    CP_PART_MAX_CANDIDATES = 32,
    CP_PART_MAX_NOTES = 32,
    CP_PART_MAX_UNLISTED = 16,
    CP_PART_NOTE_TEXT_CAP = 256
};

typedef enum {
    CP_OUTCOME_NONE = 0,
    CP_OUTCOME_VERIFIED_MATCH = 1,
    CP_OUTCOME_CONFIRMED_MISS = 2,
    CP_OUTCOME_UNRESOLVED = 3,
    CP_OUTCOME_UNAVAILABLE = 4
} CpPartOutcome;

typedef struct {
    char code[40];
    char subject[CP_BINDING_ID_CAP];
    char message[CP_PART_NOTE_TEXT_CAP];
} CpPartNote;

/* count includes the notes that items does not hold. */
typedef struct {
    CpPartNote items[CP_PART_MAX_NOTES];
    size_t stored;
    size_t count;
} CpPartNotes;

/* One stock symbol that the record names, or that has a similar name. */
typedef struct {
    char library_id[CP_BINDING_ID_CAP];
    char base[CP_LIB_ID_CAP];
    char basis[16];
    unsigned tier;
    CpPackageFit fit;
    CpSymbolMatch match;
    char library_hash[32];
    char definition_hash[32];
    CpBindingPin pins[CP_PART_MAX_PADS];
    size_t pin_count;
} CpPartCandidate;

typedef enum {
    CP_SEARCH_NOT_RUN = 0,
    CP_SEARCH_INCOMPLETE = 1,
    CP_SEARCH_COMPLETE = 2
} CpSearchStatus;

/* Symbols that the record does not name and that the comparison does not rule
 * out. count includes the symbols that ids does not hold. */
typedef struct {
    char ids[CP_PART_MAX_UNLISTED][CP_BINDING_ID_CAP];
    size_t count;
} CpPartUnlisted;

/* unlisted holds the compatible symbols, excluded the compatible symbols whose
 * footprint statements exclude the reviewed footprint, and unconfirmed the
 * symbols that agree only in part. type_or_unit holds the symbols with another
 * type or unit in which the record confirms half of the names or more. These
 * four lists block a miss. ruled_out does not: it holds the symbols for the
 * reviewed footprint with another type or unit and fewer confirmed names. */
typedef struct {
    CpSearchStatus status;
    size_t libraries;
    size_t libraries_read;
    size_t symbols;
    size_t aliases;
    char symbol_table_hash[32];
    char symbols_hash[32];
    CpPartNotes problems;
    CpPartCandidate candidates[CP_PART_MAX_CANDIDATES];
    size_t candidate_count;
    CpPartUnlisted unlisted;
    CpPartUnlisted excluded;
    CpPartUnlisted unconfirmed;
    CpPartUnlisted type_or_unit;
    CpPartUnlisted ruled_out;
    bool reviewed_library_found;
    bool reviewed_library_read;
    bool reviewed_found;
    CpPartCandidate reviewed;
} CpPartSearch;

typedef struct {
    bool found;
    char table_hash[32];
    char definition_hash[32];
    CpKlibFootprint definition;
    CpFootprintMatch match;
} CpPartFootprint;

typedef enum {
    CP_REVIEW_NONE = 0,
    CP_REVIEW_CURRENT = 1,
    CP_REVIEW_STALE = 2,
    CP_REVIEW_NOT_COMPARED = 3
} CpReviewStatus;

typedef struct {
    CpReviewStatus status;
    CpPartBinding binding;
    CpBindingChanges changes;
    int substitution;
    CpBindingChanges substitution_changes;
} CpPartReview;

/* The full result. selected points into search, or is NULL. */
typedef struct {
    CpPartOutcome outcome;
    char reason[40];
    bool complete;
    bool generation_permitted;
    CpPartRecord record;
    CpPartIssues issues;
    CpToolchain toolchain;
    bool toolchain_ok;
    CpPartSearch search;
    CpPartFootprint footprint;
    const CpPartCandidate *selected;
    CpPartNotes blockers;
    CpPartReview review;
    bool has_binding;
    CpPartBinding binding;
    CpError error;
    char error_path[CP_PART_PATH_CAP];
} CpPartCheck;

/* Fixed work storage for one search. */
typedef struct {
    char name[CP_LIB_ID_CAP];
    char extends[CP_LIB_ID_CAP];
    char footprint[CP_FOOTPRINT_CAP];
    char filters[CP_KLIB_FILTER_CAP];
    size_t start;
    size_t end;
    CpMatchStatus status;
    bool type_or_unit;
} CpPartEntry;

typedef struct {
    char text[CP_KLIB_MAX_BYTES + 1];
    CpJsonTree tree;
    CpKlibTable table;
    CpKlibReader reader;
    CpKlibSymbol symbol;
    CpSymbolMatch match;
    CpPartEntry entries[CP_KLIB_MAX_SYMBOLS];
    size_t entry_count;
    CpPartBinding target;
    CpPartNotes notes;
} CpPartWork;

typedef struct {
    const char *record_path;
    const char *reviewed_path;
} CpPartRequest;

/* One bounded, read-only part check. The return value is the exit status. */
CpStatus cp_part_check_run(const CpPartRequest *request, CpPartWork *work,
                           CpPartCheck *check);

/* Steps of the check. share is the installed library directory. */
void cp_part_note(CpPartNotes *notes, const char *code, const char *subject,
                  const char *message);
void cp_part_search_run(const CpPartRecord *record, const char *share,
                        const char *reviewed_symbol, CpPartWork *work,
                        CpPartSearch *search);
void cp_part_footprint_run(const CpPartRecord *record, const char *share,
                           CpPartWork *work, CpPartFootprint *footprint,
                           CpPartNotes *blockers);
/* Return the candidate index, or -1. Add a blocker for ambiguous or
 * unconfirmed evidence. */
int cp_part_select(const CpPartRecord *record, const CpPartSearch *search,
                   CpPartNotes *blockers);
/* Give the outcome from the search, the footprint, the blockers and the
 * review. */
void cp_part_decide(CpPartCheck *check, CpPartWork *work);
const char *cp_part_outcome_name(CpPartOutcome outcome);
const char *cp_search_status_name(CpSearchStatus status);
const char *cp_review_status_name(CpReviewStatus status);

#endif
