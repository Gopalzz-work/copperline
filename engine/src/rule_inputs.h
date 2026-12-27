#ifndef COPPERLINE_RULE_INPUTS_H
#define COPPERLINE_RULE_INPUTS_H

#include <stdbool.h>
#include <stddef.h>

/* What each rule of the electrical rules check of KiCad 10.0.9 reads, from its
 * files erc.cpp and connection_graph.cpp.
 *
 * A finding is the same one only if each input of its rule is the same. The
 * severities, the map of the pin conflicts, the grid and the bus aliases are not
 * in this list, because the comparison has them for all rules. */
typedef enum {
    /* The complete nets of the objects that KiCad names. */
    CP_INPUT_NETS = 1,
    /* The nets of all pins of the part. */
    CP_INPUT_PART = 2,
    /* The units of the part that are placed. */
    CP_INPUT_UNITS = 4,
    /* All units of the symbol definition, with the number, the name and the type
     * of each pin. */
    CP_INPUT_PINS = 8,
    /* Which ends of a line or pins of a symbol are off the grid, and the types of
     * the pins. */
    CP_INPUT_ENDS = 16,
    /* The text of a label, the value of a power symbol or the name of a sheet. */
    CP_INPUT_NAME = 32,
    CP_INPUT_FIELD_NAMES = 64,
    CP_INPUT_FOOTPRINT = 128,
    /* The field with the net class. */
    CP_INPUT_CLASS = 256,
    CP_INPUT_LIBRARY_ID = 512,
    /* All texts of the object. */
    CP_INPUT_TEXTS = 1024,
    /* The complete symbol definition of the sheet, and two parts of it. */
    CP_INPUT_DEFINITION = 2048,
    CP_INPUT_FILTERS = 4096,
    CP_INPUT_SYMBOL_TEXTS = 8192,
    /* The net classes of the project file. */
    CP_INPUT_CLASSES = 16384,
    /* The library tables and the libraries of the project and of KiCad. */
    CP_INPUT_LIBRARIES = 32768,
    /* The text of the finding. */
    CP_INPUT_WORDS = 65536,
    /* All files of the project, because Copperline does not know or cannot read
     * each input. */
    CP_INPUT_PROJECT = 131072
} CpInput;

enum { CP_INPUT_COUNT = 18 };

/* objects is the number of the objects of KiCad whose texts the rule reads. A
 * rule with nets reads those of all of them. anywhere is true for a rule that
 * KiCad reports at the root sheet, also for an object of another sheet. silent is
 * true for a rule that kicad-cli never reports. */
typedef struct {
    const char *rule;
    unsigned inputs;
    unsigned objects;
    bool anywhere;
    bool silent;
} CpRuleInputs;

/* A rule that is not in the list has CP_INPUT_PROJECT. */
const CpRuleInputs *cp_rule_inputs(const char *rule);
size_t cp_rule_inputs_count(void);
/* NULL after the last one. */
const CpRuleInputs *cp_rule_inputs_at(size_t index);
/* The words for the input with this bit number, as the documentation has them. */
const char *cp_rule_input_name(size_t bit);

#endif
