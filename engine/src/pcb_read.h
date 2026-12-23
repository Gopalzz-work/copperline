#ifndef COPPERLINE_PCB_READ_H
#define COPPERLINE_PCB_READ_H

#include "pcb_model.h"

/* Readers of single JSON values for the constraint model and the process
 * profile. Each one records the first error with its path. */
typedef struct {
    const CpJsonTree *tree;
    CpPcbModel *model;
    CpPlanError *error;
} CpPcbLoader;

/* Call read for each item of an array. */
typedef bool (*CpPcbReadItem)(const CpPcbLoader *l, int node, void *context);

typedef struct {
    const char *const *keys;
    size_t count;
    size_t required; /* The first keys are necessary. */
} CpPcbShape;

bool cp_pcb_fail(const CpPcbLoader *l, int node, const char *reason);
/* The object has no other member, and it has each necessary one. */
bool cp_pcb_shape(const CpPcbLoader *l, int object, const CpPcbShape *shape);
int cp_pcb_member(const CpPcbLoader *l, int object, const char *key);
/* Free text. A placeholder such as TBD gives an empty text. */
bool cp_pcb_text(const CpPcbLoader *l, int object, const char *key, char *out,
                 size_t cap);
/* A name of the circuit: printable ASCII without a space. An absent member
 * leaves out unchanged. */
bool cp_pcb_token(const CpPcbLoader *l, int object, const char *key, char *out,
                  size_t cap);
/* An identifier: letters, digits, minus and underscore. */
bool cp_pcb_name(const CpPcbLoader *l, int object, const char *key,
                 char out[CP_PCB_NAME_CAP]);
/* The index of the word in the list, or 0 for an absent member. The list
 * starts with an empty text and ends with NULL. */
bool cp_pcb_word(const CpPcbLoader *l, int object, const char *key,
                 const char *const *words, unsigned *out);
/* A number without a unit in 10^-6. */
bool cp_pcb_micro(const CpPcbLoader *l, int object, const char *key,
                  int64_t *out);
/* A positive or zero number with the unit of the object. */
bool cp_pcb_quantity(const CpPcbLoader *l, int object, const char *key,
                     CpPcbQuantity quantity, int64_t *out);
/* A number with min, max, unit and evidence, or with not_applicable. */
bool cp_pcb_number(const CpPcbLoader *l, int object, const char *key,
                   CpPcbQuantity quantity, CpPcbNumber *out);
bool cp_pcb_each(const CpPcbLoader *l, int array, CpPcbReadItem read,
                 void *context);
/* The names of an array. Each name is there one time. */
bool cp_pcb_nets(const CpPcbLoader *l, int object, const char *key,
                 CpRailSpan *span);
/* Start an item: its evidence, review and digest. id can be NULL if the object
 * has the member id. */
bool cp_pcb_item(const CpPcbLoader *l, int object, CpPcbItemKind kind,
                 const char *id, size_t *index);

#endif
