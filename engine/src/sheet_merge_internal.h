#ifndef COPPERLINE_SHEET_MERGE_INTERNAL_H
#define COPPERLINE_SHEET_MERGE_INTERNAL_H

#include <stdint.h>
#include "sheet_merge.h"

/* The index of one revision of a sheet file, shared by the files of the merge.
 *
 * An object is a statement below the root, or one embedded symbol definition.
 * A node is a statement of an object, or a container with more nodes. All
 * offsets are in the text of the revision, which has at most 16 MiB. */
enum {
    CP_MERGE_LEVELS = 8,
    /* The keywords of the objects of one file. */
    CP_MERGE_KINDS = 64,
    CP_MERGE_NO_NODE = -1,
    CP_MERGE_MAX_SPLICES = CP_MERGE_MAX_ATTRIBUTES
};

typedef struct {
    uint32_t start;
    uint32_t end;
} CpMergeSpan;

typedef enum {
    /* The words before the first group of a container. */
    CP_NODE_WORDS = 0,
    CP_NODE_GROUP = 1,
    CP_NODE_CONTAINER = 2
} CpMergeNodeKind;

/* hash is 0 for an absent statement and for a statement with the default that
 * KiCad writes. The hash of a container is the sum of its nodes. essence is
 * the same sum without positions and text styles. raw includes the defaults,
 * and weight binds it to the object for the final check. */
typedef struct {
    uint64_t key;
    /* The key without the numbers of repeated statements. */
    uint64_t path;
    uint64_t hash;
    uint64_t essence;
    uint64_t raw;
    CpMergeSpan span;
    CpMergeSpan word;
    /* The name of a property or of a variant, the number of a pin or the path
     * of an instance. */
    CpMergeSpan name;
    /* The end of the words of a container. A new node goes there or after a
     * node that both files have. */
    uint32_t words_end;
    int32_t parent;
    uint32_t ordinal;
    uint8_t kind;
    uint8_t class_of;
    /* The person has precedence for this statement. */
    bool place;
    /* A statement that no item shows. */
    bool silent;
} CpMergeNode;

typedef struct {
    uint64_t id;
    /* The identity for the final check. Equal objects without a UUID have the
     * same one. */
    uint64_t bind;
    uint64_t unique;
    /* The keyword. The tool of KiCad that changes the kind of a label can keep
     * the UUID. */
    uint64_t kind;
    uint64_t hash;
    uint64_t essence;
    /* The sum of all positions and text styles. */
    uint64_t position;
    /* The name of a definition. For a symbol, the definition is that of
     * library_name, or else that of library. */
    uint64_t library;
    uint64_t library_name;
    CpMergeSpan span;
    CpMergeSpan word;
    CpMergeSpan uuid;
    uint32_t first;
    uint32_t count;
    uint32_t words_end;
    uint8_t class_of;
    /* The first reference of an instance or the property. */
    CpMergeSpan reference;
    bool named;
    bool definition;
    bool locked;
    bool power;
    bool instanced;
    /* The merge does not compare this statement. */
    bool ignored;
} CpMergeObject;

typedef struct {
    const char *text;
    size_t length;
    CpMergeNode nodes[CP_MERGE_MAX_ATTRIBUTES];
    size_t node_count;
    /* The nodes of each object in the order of their keys. */
    size_t by_key[CP_MERGE_MAX_ATTRIBUTES];
    CpMergeObject objects[CP_MERGE_MAX_OBJECTS];
    size_t object_count;
    size_t order[CP_MERGE_MAX_OBJECTS];
    /* The objects without a UUID in the order of their content. */
    size_t alike[CP_MERGE_MAX_OBJECTS];
    CpSexprReader reader;
    CpMergeSpan file_uuid;
    CpMergeSpan version;
    /* The group (lib_symbols ...). end is 0 without one. */
    CpMergeSpan library;
    size_t close;
    bool returns;
    /* Two objects have one identity. */
    bool ambiguous;
} CpMergeSide;

/* Replace the span of the current text with the span of the proposal. */
typedef struct {
    CpMergeSpan target;
    CpMergeSpan source;
    uint32_t sequence;
} CpMergeSplice;

/* One statement in the three revisions. A missing one is NULL. whole is true
 * for a complete object and for a symbol definition. */
typedef struct {
    const CpMergeObject *object[3];
    const CpMergeNode *node[3];
    bool whole;
} CpMergeTriple;

struct CpMergeWork {
    CpMergeSide baseline;
    CpMergeSide current;
    CpMergeSide proposed;
    CpMergeSide result;
    CpMergeSplice splices[CP_MERGE_MAX_SPLICES];
    size_t splice_order[CP_MERGE_MAX_SPLICES];
    size_t splice_count;
    /* The definitions of the proposal that the result needs. */
    bool needed[CP_MERGE_MAX_OBJECTS];
    /* The definitions of the current file that the result uses. */
    bool used[CP_MERGE_MAX_OBJECTS];
    /* What the result takes from the proposal, by the object of the current
     * file. */
    uint8_t taken[CP_MERGE_MAX_OBJECTS];
    /* The place in the current file for a new object of the proposal. */
    size_t anchor[CP_MERGE_MAX_OBJECTS];
    /* The last new statement and its place. The next one can go there too. */
    const CpMergeNode *inserted;
    size_t inserted_at;
    /* The reference field of one object. */
    CpMergeTriple silent;
    /* The items of the positions of one object, by their source. */
    size_t places[4];
    uint64_t expected;
    const char *file;
    CpMergeChoices *choices;
    CpMergeList *list;
    bool overflow;
};

/* Hashes, in sheet_merge_hash.c. They find differences. They are not a
 * protection against a file that somebody made to collide. */
uint64_t cp_merge_mix(uint64_t left, uint64_t right);
uint64_t cp_merge_hash_text(const char *text);
/* The meaning of one word: a number by its value in 0.0001 mm, and a text
 * without its escapes. */
uint64_t cp_merge_hash_word(const char *text, const CpSexprToken *token);
/* Read the rest of an open group and give its hash. The order of its groups
 * makes no difference, but the order of points does. raw keeps the defaults. */
CpKlibStatus cp_merge_hash_group(CpSexprReader *reader, uint64_t word,
                                 uint64_t *hash, uint64_t *raw);

/* The index, in sheet_merge_read.c. */
/* Read the first word of the child group with this keyword. CP_KLIB_END means
 * that the open group has no such child. The reader does not move. */
CpKlibStatus cp_merge_child(const CpSexprReader *reader, const char *keyword,
                            CpSexprToken *token);
CpKlibStatus cp_merge_read(CpMergeSide *side, const char *text, size_t length);
/* Give an object without a UUID the identity of an equal object of current.
 * KiCad adds a UUID to each object without one when it saves the file. */
void cp_merge_adopt(CpMergeSide *side, const CpMergeSide *current);
void cp_merge_sort(CpMergeSide *side);
/* The index of the object with this identity, or CP_MERGE_NO_NODE. */
int cp_merge_find(const CpMergeSide *side, uint64_t id);
int cp_merge_find_node(const CpMergeSide *side, const CpMergeObject *object,
                       uint64_t key);
/* The index after a node and its nodes. */
size_t cp_merge_after(const CpMergeSide *side, const CpMergeObject *object,
                      size_t index);
bool cp_merge_span_is(const CpMergeSide *side, CpMergeSpan span,
                      const char *word);
/* The class of each node, and the sums, in sheet_merge_class.c. */
void cp_merge_classify(CpMergeSide *side, CpMergeObject *object);
/* The sum over all objects for the final check, and the part of one object or
 * of one node in it. */
uint64_t cp_merge_weigh(const CpMergeSide *side);
uint64_t cp_merge_object_weight(const CpMergeSide *side,
                                const CpMergeObject *object);
uint64_t cp_merge_node_weight(const CpMergeSide *side,
                              const CpMergeObject *object, size_t index);

enum { CP_SIDE_BASELINE = 0, CP_SIDE_CURRENT = 1, CP_SIDE_PROPOSED = 2 };
enum {
    CP_TAKEN_LIBRARY = 1,
    CP_TAKEN_NAME = 2,
    CP_TAKEN_OBJECT = 4,
    CP_TAKEN_REFERENCE = 8
};

typedef struct {
    CpMergeSource source;
    CpMergeClass class_of;
    CpMergeAction action;
    bool position_kept;
} CpMergeFinding;

/* Record one item and return the decision of the caller, in
 * sheet_merge_item.c. */
CpMergeDecision cp_merge_record(CpMergeWork *work, const CpMergeTriple *at,
                                const CpMergeFinding *finding);
/* Mark the last item: the result does not follow its decision. */
void cp_merge_overrule(CpMergeWork *work);

/* The changes of the text, in sheet_merge_write.c. The nodes and objects are
 * indexes. Each change also updates the expected sum. */
void cp_merge_replace_node(CpMergeWork *work, const CpMergeTriple *at);
void cp_merge_remove_node(CpMergeWork *work, const CpMergeTriple *at);
void cp_merge_insert_node(CpMergeWork *work, const CpMergeTriple *at);
void cp_merge_remove_object(CpMergeWork *work, const CpMergeObject *object);
void cp_merge_insert_object(CpMergeWork *work, const CpMergeObject *object);
void cp_merge_replace_object(CpMergeWork *work, const CpMergeObject *current,
                             const CpMergeObject *proposed);
/* Find the place for each object that only the proposal has. */
void cp_merge_place_objects(CpMergeWork *work);
/* Write the current text with all changes. False means that out is full. */
bool cp_merge_write(CpMergeWork *work, char *out, size_t cap, size_t *length);

#endif
