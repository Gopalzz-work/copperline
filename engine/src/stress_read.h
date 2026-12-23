#ifndef COPPERLINE_STRESS_READ_H
#define COPPERLINE_STRESS_READ_H

#include "stress_model.h"

/* Readers for the members of the stress model. Each one reads one member of an
 * object. An absent member is an error only when it is necessary. The first
 * error stays. */
typedef struct {
    const CpJsonTree *tree;
    CpStressModel *model;
    CpPlanError *error;
} CpStressReader;

typedef enum {
    CP_STRESS_OPTIONAL = 0,
    CP_STRESS_NECESSARY = 1
} CpStressNeed;

/* One member of an object. */
typedef struct {
    int object;
    const char *key;
    CpStressNeed need;
} CpStressMember;

bool cp_stress_fail(const CpStressReader *r, int node, const char *reason);
/* The members are known. keys ends with NULL. */
bool cp_stress_known(const CpStressReader *r, int object,
                     const char *const *keys);
/* The node of a member, or CP_JSON_TREE_NONE. ok is false when a necessary
 * member is absent. */
int cp_stress_member(const CpStressReader *r, const CpStressMember *m,
                     bool *ok);
/* Free text. A placeholder counts as absent, so that it is not evidence. */
bool cp_stress_text(const CpStressReader *r, const CpStressMember *m,
                    char *out, size_t cap);
/* An identifier: printable ASCII without a space or a quotation mark. */
bool cp_stress_token(const CpStressReader *r, const CpStressMember *m,
                     char *out, size_t cap);
/* The index of a word. words starts with an empty text and ends with NULL. */
bool cp_stress_word(const CpStressReader *r, const CpStressMember *m,
                    const char *const *words, unsigned *out);
/* A decimal number with six fractional digits, as an integer. */
bool cp_stress_ratio(const CpStressReader *r, const CpStressMember *m,
                     int64_t *out);
bool cp_stress_names(const CpStressReader *r, const CpStressMember *m,
                     CpRailSpan *span);
/* Add the text of one member to a span of names. */
bool cp_stress_add_name(const CpStressReader *r, const CpStressMember *m,
                        CpRailSpan *span);
/* One number, or an array of numbers for different cases. */
bool cp_stress_numbers(const CpStressReader *r, const CpStressMember *m,
                       CpStressSlot slot);
bool cp_stress_curve(const CpStressReader *r, const CpStressMember *m,
                     CpStressSlot slot);
bool cp_stress_resistor(const CpStressReader *r, const CpStressMember *m,
                        CpStressResistor *out);
bool cp_stress_review(const CpStressReader *r, const CpStressMember *m,
                      CpStressDeclaration *d);

#endif
