#ifndef COPPERLINE_PART_IMPORT_H
#define COPPERLINE_PART_IMPORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "json_tree.h"
#include "part_record.h"
#include "status.h"

/* Import of one saved datasheets.md response into a draft part record. The
 * engine has no network code and no credentials. Each text of the response is
 * data of an untrusted supplier.
 *
 * Fixed budgets. Keep docs/datasheets-md.md in step. */
enum {
    CP_IMPORT_MAX_BYTES = 4194304,
    CP_IMPORT_MAX_REQUEST_BYTES = 16384,
    CP_IMPORT_MAX_FINDINGS = 256,
    CP_IMPORT_DEFAULT_AGE_DAYS = 180,
    CP_IMPORT_MAX_AGE_DAYS = 3650,
    CP_IMPORT_LOCATOR_CAP = 80,
    CP_IMPORT_UUID_CAP = 40,
    CP_IMPORT_REVISION_CAP = 33,
    CP_IMPORT_MAX_TABLES = 4,
    CP_IMPORT_MAX_SECTIONS = 40,
    CP_IMPORT_MAX_ANCHORS = 65536
};

typedef enum {
    CP_IMPORT_NONE = 0,
    CP_IMPORT_DRAFT = 1,
    CP_IMPORT_UNRESOLVED = 2,
    CP_IMPORT_UNAVAILABLE = 3
} CpImportOutcome;

/* What the caller says about the retrieval. */
typedef struct {
    char manufacturer[CP_PART_ID_CAP];
    char part_number[CP_PART_ID_CAP];
    char retrieved[CP_PART_DATE_CAP];
    char outcome[32];
    char title[CP_PART_TEXT_CAP];
    char locator[CP_IMPORT_LOCATOR_CAP];
    char revision[CP_PART_NAME_CAP];
    char sha256[CP_PART_HASH_CAP];
} CpImportStatement;

typedef enum {
    CP_IMPORT_FINDING_MISSING = 0,
    CP_IMPORT_FINDING_CONFLICT = 1,
    CP_IMPORT_FINDING_NOTICE = 2
} CpImportFindingKind;

/* code and message are texts of Copperline. subject is a text of the supplier:
 * a pin number, a parameter or a warning code. */
typedef struct {
    CpImportFindingKind kind;
    const char *code;
    const char *message;
    char subject[CP_PART_NAME_CAP];
} CpImportFinding;

/* The counts include the findings that items does not hold. When items is full,
 * a conflict takes the place of another kind of finding. */
typedef struct {
    CpImportFinding items[CP_IMPORT_MAX_FINDINGS];
    size_t stored;
    size_t count;
    size_t missing;
    size_t conflicts;
} CpImportFindings;

/* One pin of the supplier. An empty text and CP_PIN_TYPE_NONE are missing. row
 * is the node of the supplier row in the JSON tree. supply tells that the row
 * says only that this is a supply pin, so type is missing. */
typedef struct {
    int row;
    char number[CP_PART_NUMBER_CAP];
    char function[CP_PART_NAME_CAP];
    CpPinType type;
    bool supply;
} CpImportPin;

typedef struct {
    CpImportPin items[CP_PART_MAX_PINS];
    size_t count;
} CpImportPins;

/* One rating row. Limits without a usable unit or number are absent. */
typedef struct {
    char parameter[CP_PART_NAME_CAP];
    char conditions[CP_PART_TEXT_CAP];
    char evidence[CP_PART_TEXT_CAP];
    CpUnit unit;
    bool has_min;
    bool has_max;
    int64_t min;
    int64_t max;
} CpImportRating;

typedef struct {
    CpImportRating items[CP_PART_MAX_RATINGS];
    size_t count;
    /* Rows without a value. */
    size_t empty_rows;
    /* Rows with only a typical value that repeat a row of items. */
    size_t repeated_rows;
} CpImportRatings;

typedef struct {
    char name[CP_PART_NAME_CAP];
    char evidence[CP_PART_TEXT_CAP];
    bool has_leads;
    unsigned leads;
    bool has_terminals;
    unsigned terminals;
    bool has_pitch;
    int64_t pitch;
    bool has_body;
    int64_t body[2];
} CpImportPackage;

/* The part data of one response in the terms of a part record. */
typedef struct {
    char uuid[CP_IMPORT_UUID_CAP];
    char revision[CP_IMPORT_REVISION_CAP];
    CpImportPins pins;
    char pin_evidence[CP_PART_TEXT_CAP];
    CpImportRatings recommended;
    CpImportRatings absolute_maximum;
    CpImportPackage package;
} CpImportPart;

typedef enum {
    CP_COMPARE_NONE = 0,
    CP_COMPARE_AGREES = 1,
    CP_COMPARE_DIFFERS = 2,
    CP_COMPARE_PARTIAL = 3
} CpCompareStatus;

/* not_compared counts the statements of the record without a usable value in
 * the response, and the unusable rows of the response. */
typedef struct {
    CpCompareStatus status;
    size_t pins;
    size_t ratings;
    size_t not_compared;
    bool document;
    char content_hash[32];
} CpImportComparison;

typedef struct {
    CpImportOutcome outcome;
    char reason[40];
    char as_of[CP_PART_DATE_CAP];
    unsigned max_age_days;
    int64_t age_days;
    bool has_age;
    CpImportStatement statement;
    char response_hash[32];
    char markdown_hash[32];
    CpImportPart part;
    CpImportFindings findings;
    CpImportComparison comparison;
    /* The conflicts of the draft from the check of the part record. missing
     * counts the members that the draft does not state. */
    CpPartIssues issues;
    size_t draft_length;
    bool written;
    CpError error;
    char error_path[CP_PART_PATH_CAP];
} CpPartImport;

/* offset is the first byte after the braces of one anchor. */
typedef struct {
    size_t offset;
    unsigned long page;
} CpImportAnchor;

typedef struct {
    CpImportAnchor items[CP_IMPORT_MAX_ANCHORS];
    size_t count;
} CpImportIndex;

/* Fixed work storage for one import. */
typedef struct {
    char response[CP_IMPORT_MAX_BYTES + 1];
    char markdown[CP_IMPORT_MAX_BYTES + 1];
    char kept[CP_JSON_TREE_MAX_BYTES + 1];
    char draft[CP_PART_MAX_BYTES + 1];
    size_t response_length;
    size_t markdown_length;
    size_t kept_length;
    CpJsonTree tree;
    CpPartRecord record;
    CpPartIssues record_issues;
    CpImportPins other_pins;
    CpImportIndex index;
} CpImportWork;

typedef struct {
    const char *request_path;
    const char *response_path;
    const char *markdown_path;
    const char *reviewed_path;
    const char *output_path;
    const char *as_of;
    unsigned max_age_days;
} CpImportRequest;

/* One bounded import. It writes at most one new file: output_path. The return
 * value is the exit status. */
CpStatus cp_part_import_run(const CpImportRequest *request, CpImportWork *work,
                            CpPartImport *import);

/* Set the error of a failed write. removed tells if the partial file is gone. */
void cp_import_output_error(CpPartImport *import, bool removed);

void cp_import_add(CpImportFindings *findings, const CpImportFinding *finding);
/* Add one finding. subject is a checked text. */
void cp_import_note(CpImportFindings *findings, CpImportFindingKind kind,
                     const char *code, const char *subject,
                     const char *message);

/* Input. A day number counts from 1970-01-01. */
bool cp_import_date(const char *text, int64_t *day);
/* True when the bytes contain a text that looks like a credential. */
bool cp_import_has_credential(const char *data, size_t len);
/* Read the strict statement of the caller. */
bool cp_import_statement_read(const CpJsonTree *tree, CpImportStatement *out,
                              CpPartLoadError *error);
/* Copy only the members that the import reads, because a full response is
 * larger than the JSON tree. Of the ordering information, only the rows of
 * part_number stay. The member _sections of param_data gets the name of each
 * section with content that the import does not read. An item is null when
 * there are more sections. Return a stable reason, or NULL. */
const char *cp_import_filter(const char *text, size_t len,
                             const char *part_number, char *out, size_t cap,
                             size_t *out_len);
/* Copy a supplier text. Return false for a wrong kind, a control or invisible
 * character, or a text that does not fit. An absent or null member and an
 * empty text give an empty text and true. */
bool cp_import_text(const CpJsonTree *tree, int node, char *out, size_t cap);

/* A partial result has no contradiction, but one text states a size or an item
 * of its list that the other text does not state. */
typedef enum {
    CP_PACKAGE_DIFFERS = 0,
    CP_PACKAGE_PARTIAL = 1,
    CP_PACKAGE_SAME = 2
} CpPackageMatch;

/* Compare two package names. The words of an item can have another order. */
CpPackageMatch cp_import_match_package(const char *left, const char *right);
/* The names of a pin table and of a pinout can have other separators and
 * another case. Return the length of the start of text that is word, or 0 when
 * text does not start with the full word. */
size_t cp_import_match_name(const char *text, const char *word);
/* True when both texts are one name with other separators or another case. */
bool cp_import_same_name(const char *left, const char *right);
/* True when exact is a more exact statement of the plain direction of stated,
 * such as open_collector for output. */
bool cp_import_type_covers(CpPinType stated, CpPinType exact);

/* The place of one element of the data sheet. */
typedef struct {
    unsigned long page;
    char kind[8];
    char id[CP_PART_NAME_CAP];
    char table[CP_PART_NAME_CAP];
} CpImportPlace;

/* List the anchors {{kind:id ...}} with the page heading above each of them.
 * Return false when the text has too many anchors. */
bool cp_import_index(const char *markdown, size_t len, CpImportIndex *index);
/* Find one identifier. An identifier on two pages is ambiguous and is not
 * found. */
bool cp_import_locate(const char *markdown, size_t len,
                      const CpImportIndex *index, const char *id,
                      CpImportPlace *place);

typedef struct {
    const CpJsonTree *tree;
    const char *markdown;
    size_t markdown_length;
    const CpImportIndex *index;
    CpImportPins *other_pins;
} CpImportSource;

/* Convert the kept members. Return a stable reason for a refused response, or
 * NULL. A reason of the filter or of the conversion can be the name of one
 * limit. The report then has the reason limit_exceeded and names the limit. */
const char *cp_import_convert(const CpImportSource *source,
                              const CpImportStatement *statement,
                              CpImportPart *part, CpImportFindings *findings);
/* Compare the converted part with a completed record. */
void cp_import_compare(const CpImportStatement *statement,
                       const CpImportPart *part, const CpPartRecord *record,
                       CpImportComparison *comparison, CpImportFindings *findings);

#endif
