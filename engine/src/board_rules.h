#ifndef COPPERLINE_BOARD_RULES_H
#define COPPERLINE_BOARD_RULES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "sink.h"
#include "status.h"

/* The custom rules of a board (.kicad_dru). KiCad applies the last rule that
 * matches, not the strictest one, and it gives no message for a file that it
 * cannot read. See docs/board-proof.md. */
enum {
    CP_RULES_MAX_BYTES = 1048576,
    CP_RULES_MAX_RULES = 4096,
    CP_RULES_MAX_CONSTRAINTS = 8192,
    CP_RULES_TYPES = 35
};

/* A part of the rules text. len is 0 for a missing part. */
typedef struct {
    size_t start;
    size_t len;
} CpRuleSpan;

/* LIMIT: a minimum or a maximum. SWITCH: the rule turns a check off or on.
 * OTHER: a rule that no later rule can hide, or that is not a limit. */
typedef enum {
    CP_RULE_OTHER = 0,
    CP_RULE_LIMIT = 1,
    CP_RULE_SWITCH = 2
} CpRuleKind;

/* One end of a limit. known is false if Copperline cannot calculate the value,
 * for example "1mm + 1mm". */
typedef struct {
    CpRuleSpan text;
    /* A length in millionths of a nanometre. */
    int64_t value;
    bool known;
    /* A time, not a length. */
    bool time;
} CpRuleValue;

typedef struct {
    /* An index of the constraint types. */
    size_t type;
    CpRuleKind kind;
    size_t rule;
    CpRuleSpan body;
    CpRuleValue min;
    CpRuleValue max;
    /* The skew option for the two tracks of a differential pair. */
    bool within_pairs;
    /* The expression of an assertion with its quotes. */
    CpRuleSpan test;
    /* KiCad can calculate this expression in another way than it looks. */
    bool unsafe_test;
    /* The same as of_override and of_identity of CpRule, for the expression. */
    bool test_override;
    bool test_identity;
} CpRuleConstraint;

typedef enum {
    CP_RULE_SEVERITY_NONE = 0,
    CP_RULE_SEVERITY_ERROR = 1,
    CP_RULE_SEVERITY_WARNING = 2,
    /* The rule hides its violations: "ignore" leaves no mark in the report. */
    CP_RULE_SEVERITY_IGNORE = 3,
    CP_RULE_SEVERITY_EXCLUDE = 4
} CpRuleSeverity;

/* The objects that the condition of a rule can tell apart. Each value includes
 * less than the one before it. */
typedef enum {
    /* Two objects of one net. */
    CP_RULE_SCOPE_ANY = 0,
    /* Two nets, also those of a differential pair. */
    CP_RULE_SCOPE_NETS = 1,
    /* Two net classes or two differential pairs. */
    CP_RULE_SCOPE_PAIR = 2,
    /* The rule has no condition. */
    CP_RULE_SCOPE_BOARD = 3
} CpRuleScope;

typedef struct {
    CpRuleSpan name;
    CpRuleSpan condition;
    CpRuleSpan layer;
    CpRuleSpan severity_text;
    CpRuleSeverity severity;
    /* The condition possibly selects a zone but not the copy of its area. */
    bool of_zones;
    /* The condition possibly has another result on the board of the stricter
     * checks: it uses the local clearance, which this board does not have, or it
     * finds an object by its UUID or its path, and the copy of a filled area has
     * the UUID and the net of its zone. */
    bool of_override;
    bool of_identity;
    CpRuleScope scope;
    /* The condition uses the second object, or the layer. */
    bool second;
    bool by_layer;
    /* KiCad can calculate the condition in another way than it looks. */
    bool unsafe;
    /* The list of layers is "outer" or "F.Cu". */
    bool front;
    size_t line;
    size_t first;
    size_t count;
} CpRule;

typedef struct {
    CpRule rules[CP_RULES_MAX_RULES];
    size_t rule_count;
    CpRuleConstraint constraints[CP_RULES_MAX_CONSTRAINTS];
    size_t constraint_count;
    /* The file has a list, so it needs no version statement before the
     * canary. */
    bool started;
    /* False if a part has an unknown form or a text variable. Copperline then cannot compare the
     * rules. */
    bool understood;
    /* The line of the first unknown part. */
    size_t problem_line;
} CpRules;

/* Read the rules file. An unknown form is not an error: understood is then
 * false. The spans point into text. */
bool cp_rules_read(const char *text, size_t len, CpRules *rules, CpError *error);

/* True if KiCad can calculate a condition or an assertion in another way than it
 * looks. text is the expression without its quotes. */
bool cp_rules_expression_unsafe(const char *text, size_t len);

/* The name of a constraint type, for example "clearance". */
const char *cp_rules_type_name(size_t type);

typedef enum {
    /* A release does not need the check of this type, so the severity of a rule
     * decides if its violation blocks. */
    CP_RULE_OPTIONAL = 1,
    /* KiCad examines the objects of one rule as a group, for example for a skew.
     * A second rule takes its objects out of the group of the first one, so the
     * order of the values does not show if it hides a violation. */
    CP_RULE_GROUPED = 2,
    /* KiCad gives the condition one object, "A". A comparison with "B" is then
     * false, so KiCad does not use the rule. */
    CP_RULE_ONE_OBJECT = 4,
    /* KiCad gives the condition no layer or only one layer of the object, so a
     * comparison with "L" can be false. */
    CP_RULE_NO_LAYER = 8,
    /* KiCad examines a via and a courtyard on "F.Cu", and a silkscreen on the
     * layer of the other object. It does not use a rule for other layers. */
    CP_RULE_FRONT = 16,
    /* KiCad examines a via only on its first layer. */
    CP_RULE_NO_LIST = 32,
    /* KiCad reads the rule and never uses it. */
    CP_RULE_NEVER = 64,
    /* KiCad uses only the minimum, or only the maximum. */
    CP_RULE_MIN_ONLY = 128,
    CP_RULE_MAX_ONLY = 256
} CpRuleTrait;

bool cp_rules_type_is(size_t type, CpRuleTrait trait);
/* KiCad examines only one place or one object for a creepage, a differential
 * pair and a connection width, and it uses the rule of this one. A rule that is
 * stricter for another object then shows no violation. This is the scope that a
 * rule of the type must have. */
CpRuleScope cp_rules_type_scope(size_t type);

/* Find a word of lower case letters. The letter case of the text has no meaning,
 * because KiCad compares some names and all UUIDs without it. */
bool cp_rules_text_has(const char *text, size_t len, const char *word, size_t size);

/* What KiCad can hide with these rules. */
typedef struct {
    /* A custom limit can replace a stricter net class or board limit. */
    bool limits;
    /* A later rule has a weaker limit of the same type, or a rule hides its
     * violations. */
    bool weaker;
    /* The number of rules that hide their violations. */
    size_t suppressing;
    /* The types whose limits have no known order. */
    bool unordered[CP_RULES_TYPES];
    /* The types with a weaker later limit, or with a rule that hides its
     * violations. */
    bool weaker_of[CP_RULES_TYPES];
    /* The types that have a rule with a condition of this kind. See CpRule. */
    bool of_zones[CP_RULES_TYPES];
    bool of_override[CP_RULES_TYPES];
    bool of_identity[CP_RULES_TYPES];
} CpRulesFacts;

typedef struct {
    size_t order[CP_RULES_MAX_CONSTRAINTS];
} CpRulesWork;

void cp_rules_facts(const CpRules *rules, CpRulesFacts *facts);

/* The net classes of a project. A net can have two or more of them, and KiCad
 * then uses the value of the class with the highest priority, not the strictest
 * one. The class "Default" gives the values that the classes of a net do not
 * have. */
enum { CP_RULES_MAX_CLASSES = 64, CP_RULES_CLASS_NAME = 128 };

typedef struct {
    char name[CP_RULES_CLASS_NAME];
    int64_t priority;
    bool has_priority;
    /* In nanometres, or -1 for a missing value. */
    int64_t clearance;
    int64_t microvia;
    int64_t gap;
    /* The name of the tuning profile, or an empty text. */
    char profile[CP_RULES_CLASS_NAME];
} CpRulesClass;

typedef struct {
    CpRulesClass items[CP_RULES_MAX_CLASSES];
    size_t count;
    /* The minimum clearance of the board in nanometres. */
    int64_t minimum;
    /* There are more classes, or a name is too long. */
    bool too_many;
} CpRulesClasses;

typedef enum {
    /* No class can hide a limit of another one. */
    CP_RULES_CLASSES_SAFE = 0,
    /* A test must show if a net has two of the classes. */
    CP_RULES_CLASSES_TEST = 1,
    /* Copperline cannot write this test. */
    CP_RULES_CLASSES_UNKNOWN = 2
} CpRulesClassUse;

CpRulesClassUse cp_rules_classes_use(const CpRulesClasses *classes);

/* Write rules that find each object whose net has two classes with an unsafe
 * order, and each object of a differential pair whose gap is below the clearance
 * of the class. An assertion hides no other rule. The clearance rules are for a
 * pair with two different classes, because an assertion sees only one net. */
void cp_rules_write_classes(const CpRulesClasses *classes, CpSink *sink);

/* The three rules files of the checks. */
typedef enum {
    /* The file of the user without a change, then a copy of each assertion as a
     * condition, and then the canary. KiCad stops at an error in a condition, but
     * not at an error in an assertion. */
    CP_RULES_AS_SAVED = 0,
    /* Without the limits of the custom rules, so the limits of the net classes
     * and the board are active. It has the rules for the classes too. */
    CP_RULES_BOARD_LIMITS = 1,
    /* The strictest limit of each type is last, and no rule hides its
     * violations. */
    CP_RULES_STRICTEST = 2
} CpRulesFile;

/* Write one rules file. The canary is always the last rule: KiCad stops at the
 * first wrong rule, and the rules before it can stay active. classes has an
 * effect only for the file with the board limits, and it can be NULL. */
void cp_rules_write(const char *text, size_t len, const CpRules *rules,
                    CpRulesFile file, const CpRulesClasses *classes,
                    CpRulesWork *work, CpSink *sink);

#endif
