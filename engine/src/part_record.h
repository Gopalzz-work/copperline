#ifndef COPPERLINE_PART_RECORD_H
#define COPPERLINE_PART_RECORD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "cp_limits.h"
#include "json_tree.h"
#include "requirements.h"

/* Fixed budgets for one part record. Keep docs/part-evidence.md in step. */
enum {
    CP_PART_MAX_BYTES = CP_JSON_TREE_MAX_BYTES,
    CP_PART_MAX_PINS = 512,
    CP_PART_MAX_PADS = 1024,
    CP_PART_MAX_PIN_PADS = 64,
    CP_PART_MAX_ALIASES = 4,
    CP_PART_MAX_SYMBOLS = 8,
    CP_PART_MAX_ALTERNATES = 4,
    CP_PART_MAX_ALTERNATE_PINS = 1024,
    CP_PART_MAX_RATINGS = 64,
    CP_PART_MAX_ISSUES = 64,
    CP_PART_MAX_UNIT = 64,
    CP_PART_NUMBER_CAP = 16,
    CP_PART_NAME_CAP = 64,
    CP_PART_ID_CAP = 128,
    CP_PART_TEXT_CAP = 256,
    CP_PART_HASH_CAP = 65,
    CP_PART_PATH_CAP = 96,
    CP_PART_MESSAGE_CAP = 192,
    CP_PART_MAX_NAMED = 1024,
    CP_PART_MAX_OPEN = 32768,
    CP_PART_DATE_CAP = 16
};

/* The electrical types are the KiCad pin types. */
typedef enum {
    CP_PIN_TYPE_NONE = 0,
    CP_PIN_INPUT = 1,
    CP_PIN_OUTPUT = 2,
    CP_PIN_BIDIRECTIONAL = 3,
    CP_PIN_TRI_STATE = 4,
    CP_PIN_PASSIVE = 5,
    CP_PIN_FREE = 6,
    CP_PIN_UNSPECIFIED = 7,
    CP_PIN_POWER_IN = 8,
    CP_PIN_POWER_OUT = 9,
    CP_PIN_OPEN_COLLECTOR = 10,
    CP_PIN_OPEN_EMITTER = 11,
    CP_PIN_NO_CONNECT = 12,
    CP_PIN_TYPE_COUNT = 13
} CpPinType;

typedef enum {
    CP_POLARITY_UNSET = 0,
    CP_POLARITY_NONE = 1,
    CP_POLARITY_ANODE = 2,
    CP_POLARITY_CATHODE = 3,
    CP_POLARITY_POSITIVE = 4,
    CP_POLARITY_NEGATIVE = 5
} CpPolarity;

typedef enum {
    CP_NUMBERING_UNSET = 0,
    CP_NUMBERING_COUNTERCLOCKWISE = 1,
    CP_NUMBERING_TWO_TERMINAL = 2,
    CP_NUMBERING_OTHER = 3
} CpNumbering;

typedef struct {
    char number[CP_PART_NUMBER_CAP];
    char function[CP_PART_NAME_CAP];
    char aliases[CP_PART_MAX_ALIASES][CP_PART_NAME_CAP];
    size_t alias_count;
    CpPinType type;
    CpPolarity polarity;
    bool has_unit;
    unsigned unit;
    bool has_exposed_pad;
    bool exposed_pad;
    bool has_no_connect;
    bool no_connect;
    size_t pad_start;
    size_t pad_count;
} CpPartPin;

typedef struct {
    char number[CP_PART_NUMBER_CAP];
    size_t pin;
} CpPartPad;

typedef struct {
    char number[CP_PART_NUMBER_CAP];
    char function[CP_PART_NAME_CAP];
} CpPartAlternatePin;

typedef struct {
    char name[CP_PART_NAME_CAP];
    char evidence[CP_PART_TEXT_CAP];
    size_t pin_start;
    size_t pin_count;
} CpPartAlternate;

typedef struct {
    char parameter[CP_PART_NAME_CAP];
    char conditions[CP_PART_TEXT_CAP];
    char evidence[CP_PART_TEXT_CAP];
    bool has_min;
    bool has_max;
    CpQuantity min;
    CpQuantity max;
} CpPartRating;

typedef struct {
    CpPartRating items[CP_PART_MAX_RATINGS];
    size_t count;
} CpPartRatings;

typedef struct {
    bool applicable;
    char name[CP_PART_ID_CAP];
    char revision[CP_PART_NAME_CAP];
    char sha256[CP_PART_HASH_CAP];
    char reason[CP_PART_TEXT_CAP];
} CpPartModel;

/* Lengths are in nanometres: one millionth of a millimetre. */
typedef struct {
    char name[CP_PART_NAME_CAP];
    char evidence[CP_PART_TEXT_CAP];
    bool has_terminals;
    unsigned terminals;
    bool has_pitch;
    int64_t pitch;
    bool has_body;
    int64_t body[2];
    CpNumbering numbering;
} CpPartPackage;

/* A reviewer examined the stock symbols that no proof rules out, and rejects
 * them. digest and count bind the statement to the list that the reviewer
 * read. The digest is not a signature and the statement is not an approval. */
typedef struct {
    bool stated;
    char reviewer[CP_PART_ID_CAP];
    char date[CP_PART_DATE_CAP];
    char reason[CP_PART_TEXT_CAP];
    unsigned count;
    char digest[32];
    char named[CP_PART_MAX_NAMED][CP_PART_TEXT_CAP];
    size_t named_count;
} CpPartRejection;

/* content_hash covers each member except reviewed_rejection. hash covers all
 * bytes of the file. */
typedef struct {
    char manufacturer[CP_PART_ID_CAP];
    char orderable_id[CP_PART_ID_CAP];
    char source_title[CP_PART_TEXT_CAP];
    char source_locator[CP_PART_TEXT_CAP];
    char source_revision[CP_PART_NAME_CAP];
    char source_sha256[CP_PART_HASH_CAP];
    char symbols_revision[CP_PART_NAME_CAP];
    char footprints_revision[CP_PART_NAME_CAP];
    char footprint[CP_FOOTPRINT_CAP];
    char pin_evidence[CP_PART_TEXT_CAP];
    char symbol_names[CP_PART_MAX_SYMBOLS][CP_LIB_ID_CAP];
    size_t symbol_name_count;
    char generic[CP_PART_MAX_SYMBOLS][CP_LIB_ID_CAP];
    size_t generic_count;
    CpPartPackage package;
    CpPartModel model;
    CpPartPin pins[CP_PART_MAX_PINS];
    size_t pin_count;
    CpPartPad pads[CP_PART_MAX_PADS];
    size_t pad_count;
    CpPartAlternate alternates[CP_PART_MAX_ALTERNATES];
    size_t alternate_count;
    CpPartAlternatePin alternate_pins[CP_PART_MAX_ALTERNATE_PINS];
    size_t alternate_pin_count;
    CpPartRatings recommended;
    CpPartRatings absolute_maximum;
    CpPartRejection rejection;
    char content_hash[32];
    char hash[32];
} CpPartRecord;

typedef enum {
    CP_PART_ISSUE_MISSING = 0,
    CP_PART_ISSUE_CONFLICT = 1
} CpPartIssueKind;

/* pin is the physical number, or empty when the issue has no pin. */
typedef struct {
    CpPartIssueKind kind;
    char code[40];
    char path[CP_PART_PATH_CAP];
    char pin[CP_PART_NUMBER_CAP];
    char message[CP_PART_MESSAGE_CAP];
} CpPartIssue;

/* items holds the first stored issues. The counts include all issues. */
typedef struct {
    CpPartIssue items[CP_PART_MAX_ISSUES];
    size_t stored;
    size_t count;
    size_t missing;
    size_t conflicts;
    bool truncated;
} CpPartIssues;

typedef enum {
    CP_PART_LOAD_OK = 0,
    CP_PART_LOAD_INVALID = 1
} CpPartLoadStatus;

/* reason is a stable word, for example unsupported_field. */
typedef struct {
    char reason[40];
    char path[CP_PART_PATH_CAP];
} CpPartLoadError;

const char *cp_pin_type_name(CpPinType type);
/* Accept the KiCad type words. Text of len bytes; no null terminator needed. */
CpPinType cp_pin_type_parse(const char *text, size_t len);
const char *cp_polarity_name(CpPolarity polarity);
const char *cp_numbering_name(CpNumbering numbering);

/* Load one record. CP_PART_LOAD_INVALID gives an error for a malformed,
 * unknown or repeated member. Each omitted or contradictory statement goes to
 * issues; the caller must not use a record with issues as evidence. */
CpPartLoadStatus cp_part_record_load(const char *text, size_t len,
                                     CpJsonTree *tree, CpPartRecord *record,
                                     CpPartIssues *issues,
                                     CpPartLoadError *error);
void cp_part_issue_add(CpPartIssues *issues, const CpPartIssue *issue);
/* Check statements against each other. The loader calls it. */
void cp_part_record_check(const CpPartRecord *record, CpPartIssues *issues);
/* True when the pin accepts this symbol pin name. */
bool cp_part_pin_accepts(const CpPartPin *pin, const char *name);
/* True for the two passive terminals of a part with exactly two pins and
 * without polarity. They can change places. */
bool cp_part_interchangeable(const CpPartRecord *record);
/* Add the length and the bytes of one text. The length keeps two neighbour
 * texts apart. */
void cp_part_digest_text(uint64_t *hash, const char *text);
/* Add one JSON value without the member skip_member of it. The kind, the key,
 * the text and the number of children of each node describe the value without
 * its spaces. */
void cp_part_digest_json(uint64_t *hash, const CpJsonTree *tree, int root,
                         const char *skip_member);
/* True for an empty text and for a placeholder such as TBD. It is not
 * evidence. */
bool cp_part_placeholder(const char *value);
/* True for YYYY-MM-DD with a month and a day in range. */
bool cp_part_date_ok(const char *text);
/* True for fnv1a64: and 16 small hexadecimal digits. */
bool cp_part_hash_ok(const char *text);
/* Return the pad index, or CP_PART_MAX_PADS. */
size_t cp_part_find_pad(const CpPartRecord *record, const char *number);

#endif
