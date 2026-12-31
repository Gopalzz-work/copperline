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

/* One stock symbol that no proved difference rules out. reason says why it
 * stays open. named is true when the record names the symbol or its name is
 * similar. differences is the number of findings, and numbers counts the
 * unexpected findings about pin numbers. */
typedef struct {
    char library_id[CP_BINDING_ID_CAP];
    char definition_hash[32];
    const char *reason;
    const char *basis;
    CpPackageFit fit;
    size_t differences;
    size_t numbers;
    bool named;
    bool compatible;
} CpPartOpen;

/* order lists the items with the best agreement first. spare is work storage of
 * the sort. count includes the symbols that items does not hold. required is
 * the number of symbols that need an entry in named_symbols. digest is empty
 * when the list or the search is not complete. */
typedef struct {
    CpPartOpen items[CP_PART_MAX_OPEN];
    unsigned short order[CP_PART_MAX_OPEN];
    unsigned short spare[CP_PART_MAX_OPEN];
    size_t count;
    size_t required;
    char digest[32];
} CpPartOpenList;

/* The state of the reviewed_rejection statement of the record. Only
 * CP_REJECTION_ACCEPTED lets a miss rest on it. */
typedef enum {
    CP_REJECTION_NONE = 0,
    CP_REJECTION_ACCEPTED = 1,
    CP_REJECTION_STALE = 2,
    CP_REJECTION_PARTIAL = 3,
    CP_REJECTION_CONTRADICTORY = 4,
    CP_REJECTION_LIMIT = 5,
    CP_REJECTION_NOT_COMPARED = 6,
    CP_REJECTION_NAMED_LIMIT = 7
} CpRejectionStatus;

/* unlisted holds the compatible symbols, excluded the compatible symbols whose
 * footprint statements exclude the reviewed footprint, and unconfirmed the
 * symbols that agree only in part. type_or_unit holds the symbols with another
 * type or unit. Each of them blocks a miss. open has all of them and also the
 * open candidates. */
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
    CpPartOpenList open;
    CpRejectionStatus rejection;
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
    /* True only for a match or a miss. search.status describes the search. */
    bool complete;
    bool generation_permitted;
    bool list_open;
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
    size_t differences;
    size_t numbers;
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
    bool list_open;
    /* When root is not NULL, each input file must open inside this canonical
     * directory. */
    const char *root;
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
/* True when a statement must name this open symbol in named_symbols. */
bool cp_part_needs_entry(const CpPartOpen *item);
const char *cp_part_outcome_name(CpPartOutcome outcome);
const char *cp_search_status_name(CpSearchStatus status);
const char *cp_review_status_name(CpReviewStatus status);
const char *cp_rejection_status_name(CpRejectionStatus status);

#endif
